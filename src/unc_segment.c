/*
 * unc_segment.c — presents the parts of a segmented archive as one
 * stream.
 *
 * The engine sequences; the host opens. Everything here works through
 * UncVolumeSource callbacks, so no file is touched from the engine and
 * the whole joiner is a caller-provided struct — no allocation, no
 * global state, one part open at a time (a Mac Plus with one floppy
 * drive cannot mount two, and System 6 counts its FCBs).
 *
 * Part sizes are not stored anywhere in the formats, so the map from a
 * logical offset to a part is discovered by opening parts in order:
 * start[i] is known only once parts 1..i-1 have been seen. That is why
 * a backward seek can cost a re-open, and why the joiner counts those
 * crossings — see unc_segment_stats() and DECISIONS.md.
 *
 * There are two modes, and which one a scheme wants follows from how
 * it addresses itself.
 *
 *   FLAT (StuffIt, and a plain NAME.001 split). The payload is one byte
 *   stream that happens to be cut up, and nothing inside it refers to a
 *   part. So the parts are presented as one address space, `start[]`
 *   maps an offset to a part, and it is discovered by opening parts in
 *   order — start[i] is known only once 1..i-1 have been seen. StuffIt
 *   declares its payload TOTAL in part 1, so the walk knows when to
 *   stop; a split declares nothing anywhere, and the host's part sizes
 *   are what end it.
 *
 *   ADDRESSED (spanned zip). The archive already stores (part, offset)
 *   pairs, so they are kept as pairs: position at one, read, and roll
 *   into the next part at EOF. No `start[]`, no sizes, no pass over the
 *   set to learn them. The set declares a part COUNT instead of a size,
 *   which is all this mode needs.
 *
 * Flattening the addressed case was the first implementation and it
 * cost a pass over every part before extraction began, to build a table
 * that only existed to undo the pairs the format had already given us
 * — on a one-drive Mac, a disk swap each (DECISIONS.md 2026-08-09).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"
#include "fmt_ddseg_priv.h"      /* DS_CRC, for the stored CRC below */

/* ------------------------------------------------------------------ */
/* The join schemes                                                   */
/*                                                                    */
/* One row each. Everything that used to be a scheme test in the      */
/* middle of the joiner is a named property here, so adding a sixth   */
/* scheme is a row rather than a search (DECISIONS.md 2026-08-27, the */
/* shapes that were left). Which set a file belongs to — describe and */
/* match — is unc_segid.c's.                                          */
/* ------------------------------------------------------------------ */

#define SEG_HEAD_MAX 106              /* the longest header a hook reads */

/* What a part's own header tells the joiner, for the three schemes whose
 * parts have one it reads. Every other scheme has row 0, all NULL. */
typedef struct SegHooks {
    /* This part's payload length out of its OWN header. NULL means the
     * host's part size is all there is to go on. */
    int      (*payload)(const UncSegmentDesc *d, const uint8_t *head,
                        int32_t len, int part, uint32_t size,
                        uint32_t *out);
    /* The CRC a part stores, checked for free when the stream is read
     * straight through. NULL for none. `crc_fold` is which CRC it is -
     * the two schemes that store one differ - and `crc_runs` is what it
     * covers: 0, the part's own payload (`SPLT`); 1, the bytes of ONE
     * FORK across parts 1..this one (StuffIt), so the sum is carried
     * from part to part and the last part's is the whole fork's. A
     * StuffIt part stores two: the resource fork's and the data fork's,
     * which `fork` selects (0 the one the stream starts with, 1 the
     * other); the joiner never reads across the fork boundary, so each read
     * is in one sum (seg_read). 2 is Split & Join's: a part's own bytes, a
     * sum for each fork. */
    uint16_t (*stored_crc)(const uint8_t *head, int fork);
    uint16_t (*crc_fold)(uint16_t crc, const uint8_t *buf, int32_t len);
    /* How many bytes this part spends on its header, when that is not
     * the same for every part of the set. NULL means desc->head_len,
     * which is every scheme but message/partial: mail headers differ
     * in length from part to part, and the hook re-proves the part's
     * identity while it is in there. `out` is three numbers: the header's
     * length; the payload's, where the part says it; and how many bytes
     * that are neither lie where the first fork of the joined file ends and
     * the second begins, if that is in this part. */
    int      (*hdr)(const UncSegmentDesc *d, UncIO *io, int part,
                    uint32_t size, uint32_t *out);
    uint8_t   head_len;      /* bytes payload() and stored_crc() read */
    uint8_t   crc_runs;
    /* The joined stream starts with the DATA fork. StuffIt's split puts
     * the resource fork first; DiskDoubler's puts the data fork. */
    uint8_t   data_first;
    /* The parts hold `total` bytes and no more. For a scheme that has no
     * checksum, a part of another length is all there is to notice. */
    uint8_t   exact;
} SegHooks;

/* The two running CRC-16/ARCs a part stores (the file comment): at 96
 * over the resource fork's bytes cut so far, at 98 the data fork's.
 * The joiner folds the same sums as the parts go past and holds each
 * part to the one its last payload byte falls in (unc_segment.c). */
uint16_t unc_sitseg_stored_crc(const uint8_t *head, int fork)
{
    return unc_get_u16be(head + 96 + fork + fork);    /* fork is 0 or 1 */
}

uint16_t unc_ddseg_stored_crc(const uint8_t *head, int fork)
{
    (void)fork;                      /* one sum, over the part's payload */
    return unc_get_u16be(head + DS_CRC);
}

/* Split & Join's, the sum of the bytes. It stores 32 bits and the lower
 * half is what is held to: the joiner's sums are 16. Source:
 * fmt_asdgseg_probe.c, 68 and 102. */
static uint16_t asdg_stored_sum(const uint8_t *head, int fork)
{
    return unc_get_u16be(head + (fork ? 104 : 70));
}

static uint16_t asdg_sum(uint16_t sum, const uint8_t *buf, int32_t len)
{
    const uint8_t *end = buf + len;
    while (buf < end) sum = (uint16_t)(sum + *buf++);
    return sum;
}

enum { SEG_PLAIN, SEG_HOOK_SIT, SEG_HOOK_DD, SEG_HOOK_MIME, SEG_HOOK_ASDG,
       SEG_HOOK_FRAG, SEG_HOOK_SV };

static const SegHooks seg_hooks[] = {
    /* SEG_PLAIN */    { NULL, NULL, NULL, NULL, 0, 0, 0, 0 },
    /* SEG_HOOK_SIT */ { NULL, unc_sitseg_stored_crc, unc_crc16_arc, NULL,
                         UNC_SEG_HEAD, 1, 0, 0 },
    /* DiskDoubler's `SPLT`, the only scheme whose parts state their own
     * payload length; its CRC is each part's own, where StuffIt's runs
     * across the set. */
    /* SEG_HOOK_DD */  { unc_ddseg_payload, unc_ddseg_stored_crc,
                         unc_crc16_xmodem, NULL, UNC_DDSEG_HEAD, 0, 1, 0 },
    /* SEG_HOOK_MIME */{ NULL, NULL, NULL, unc_mimeseg_head, 0, 0, 0, 0 },
    /* SEG_HOOK_ASDG */{ NULL, asdg_stored_sum, asdg_sum, unc_asdgseg_head,
                         106, 2, 1, 0 },
    /* SEG_HOOK_FRAG */{ NULL, NULL, NULL, unc_fragseg_head, 0, 0, 1, 0 },
    /* SEG_HOOK_SV */  { NULL, NULL, NULL, NULL, 0, 0, 1, 1 }
};

/* A scheme's flags, beside its hooks' row in the low three bits. */
#define SEG_HOOKS     0x07
/* The archive stores (part, offset) pairs, so the joiner keeps them as
 * pairs instead of flattening the set. See the file header. */
#define SEG_ADDRESSED 0x40
/* A part carries no header at all - no identity, no length, not even a
 * magic. The host's names and sizes are the whole map, and the
 * descriptor is the host's to build. */
#define SEG_ANONYMOUS 0x08
/* Nothing says how many parts there are, and the reader knows when it has
 * had the last (a Diamond set's directory says what is in it). */
#define SEG_OPEN_ENDED 0x20
/* The parts hold an ARCHIVE, read by the reader SEG_READ names. Without
 * it they join into one FILE, which unc_sitseg_emit writes. */
#define SEG_READER    0x10

/* A row is the scheme and its flags, two bytes, and on every build but
 * the Macintosh's with images the reader too. There the reader is found
 * by the scheme itself, which UncCtx.fmt carries (mac/ovl_shim.c, gRun),
 * so a new scheme costs two bytes there (DECISIONS.md 2026-11-12, *the
 * format table that became three bitmaps*). */
typedef struct SegScheme {
    uint8_t    scheme;
    uint8_t    flags;
#ifndef UNC_AT_OVERLAY
    UncExtract reader;
#endif
} SegScheme;

#ifndef UNC_AT_OVERLAY
#define SEG_READ(fn) | SEG_READER, fn
#define SEG_EMITS    , NULL
#else
#define SEG_READ(fn) | SEG_READER
#define SEG_EMITS
#endif

/* A row for every FORMAT of src/unc_formats.h whose join column is not
 * NOJOIN, in that list's order. */
#define SEG_JOIN_NOJOIN              SEG_JOIN_NONE_, 0
#define SEG_JOIN_JOIN_READ(fl, fn)   SEG_JOIN_ROW, fl SEG_READ(fn)
#define SEG_JOIN_JOIN_EMIT(fl)       SEG_JOIN_ROW, fl SEG_EMITS
#define SEG_JOIN_ROW(f, ...)         { f, __VA_ARGS__ },
#define SEG_JOIN_NONE_(f, ...)
#define SEG_JOIN_CALL(f, j)          SEG_JOIN_CALL2(f, SEG_JOIN_##j)
#define SEG_JOIN_CALL2(f, ...)       SEG_JOIN_CALL3(f, __VA_ARGS__)
#define SEG_JOIN_CALL3(f, m, ...)    m(f, __VA_ARGS__)
#define SEG_SCHEME_ROW(f, n, k, x, run, keep, join) SEG_JOIN_CALL(f, join)
static const SegScheme seg_schemes[] = {
    UNC_FORMATS(SEG_SCHEME_ROW)
};

static const SegScheme *seg_scheme(UncFormat f)
{
    const SegScheme *s = seg_schemes;
    for (; s < seg_schemes + sizeof seg_schemes / sizeof seg_schemes[0]; s++)
        if (s->scheme == f) return s;
    return NULL;
}

typedef struct SegJoin {
    UncIO                 io;      /* what the engine reads through */
    const UncSegmentDesc *desc;
    const SegHooks       *hk;      /* the scheme's, seg_hooks[] */
    UncVolumeSource      *vs;

    /* SPLIT only: the caller's descriptor with the sizes filled in.
     * The joined length is learned here — from the volume source —
     * rather than by the host, and the emitter needs it in a desc.
     * In the scratch block because a 1 MB Mac has 8 KB of stack. */
    UncSegmentDesc        split;

    UncIO    cur;                  /* stream of the open part, if any */
    int      curpart;              /* 0 = none open */
    uint32_t cursize;              /* length of that part */
    uint32_t curhdr;               /* and what its header costs, which is
                                    * desc->head_len for every scheme
                                    * whose parts agree on that */
    uint32_t curgap;               /* bytes between its two forks' payload */

    int      addressed;            /* mode: see the header comment */

    /* FLAT mode only. start[i] = logical offset of part i's payload,
     * 1-based. Valid for i <= known; start[known] is the total payload
     * seen so far, i.e. where the next unopened part would begin. */
    uint32_t start[UNC_SEG_MAX_PARTS + 2];
    int      known;

    /* Where the walk stops: `total` in flat mode, `last` in addressed
     * mode (where the total is nobody's business and often unknowable
     * — it would take seeing every part). */
    uint32_t total;
    int      last;                 /* highest part that may exist */

    uint32_t off;                  /* ADDRESSED: cursor within curpart */
    uint32_t pos;                  /* FLAT: logical read cursor */

    /* Schemes with a stored CRC: the sum of the payload bytes that have
     * gone past, over the open part (`SPLT`) or over the set so far
     * (StuffIt, crc_runs). Valid only while the stream has been read
     * from where the sum starts with no gap — crc_ok goes to 0 the
     * moment a read starts anywhere else, because the sum can no longer
     * be completed without re-reading, which on a one-drive Mac is a
     * disk swap. See the check in seg_read. */
    uint16_t crc;
    uint32_t crc_pos;
    int      crc_ok;
    uint32_t switches;             /* parts opened */
    uint32_t backward;             /* opens forced by a backward seek */
    int      err;                  /* sticky: UNC_ERR_SEGMENTED etc. */
    int      open;                 /* an open-ended split: see UNC_SEG_ENDS */
    /* The progress state, so that a total learned part by part reaches
     * the bar (seg_progress_estimate). Never read for the stream. */
    UncProgressState *ps;
    uint32_t told;                 /* the total last given it, open-ended */
} SegJoin;

uint32_t unc_segment_scratch_size(void)
{
    return (uint32_t)sizeof(SegJoin);
}

/* ------------------------------------------------------------------ */
/* The two schemes that are nothing but a naming convention            */
/*                                                                    */
/* Source: Info-ZIP Zip 3.0's manual, -s: "archive.z01, archive.z02,  */
/*   and archive.zip", the .zip last; measured 2026-11-22, zip -s 64k  */
/*   wrote Set.z01 ... Set.z04 and Set.zip.                            */
/* Source: 7-Zip 25.01, measured 2026-11-22: a -v64k set is S7.7z.001, */
/*   S7.7z.002, S7.7z.003 (the stem keeps its own extension).          */
/* Source: RAR.DOC of RAR 1.51 and 2.00: "extension .RAR, following      */
/*   volumes are numbered from .R00 to .R99"; and two sets whose first    */
/*   part extracts itself, game.exe and INSTALL.EXE (docs/formats/rar.md).*/
/* Source: RAR 3.93's rar.txt, -vn, and the sets it and RAR 6.24 wrote: */
/*   since RAR 3 NAME.part1.rar, NAME.part2.rar...                      */
/* XADMaster's two +volumesForHandle: patterns agree; compared, not    */
/* borrowed.                                                           */
/* A member is the stem, a '.' and the extension: three bytes, or four */
/* for a zip part past 99 — Zip 3.0 goes on from .z99 to .z100         */
/* (measured 2026-11-22) — up to .z255, the joiner's own limit         */
/* (UNC_SEG_MAX_PARTS). Two departures, the hosts' before this         */
/* function was theirs: there is no part zero (".000", ".z00"), and an */
/* empty stem (".001", ".zip") names no family.                        */
/*                                                                    */
/* Case folds A-Z only, as both hosts' copies did byte for byte (the   */
/* CLI's ascii_lower, the Mac shell's PLowerByte): a MacRoman letter   */
/* above 0x7F is compared exactly, though HFS itself would fold it.    */
/* ------------------------------------------------------------------ */

#define SEG_LOWER(c) ((c) >= 'A' && (c) <= 'Z' ? (c) + ('a' - 'A') : (c))

/* Where a stem that ends `.partN` has the 'p' of it; 0 for any other. */
static uint32_t seg_rar_numbered(const uint8_t *s, uint32_t n)
{
    static const char part[5] = "part";
    uint32_t i, at = n;
    while (at && s[at - 1] >= '0' && s[at - 1] <= '9') at--;
    if (at == n || at < 6 || s[at - 5] != '.') return 0;
    for (i = 0; i < 4; i++)
        if (SEG_LOWER(s[at - 4 + i]) != (uint8_t)part[i]) return 0;
    return at - 4;
}

/* RAR's own: .rar, or .exe where it extracts itself; then .r00 to .r99. Or,
 * where the stem says so, .part1.rar (or .exe), .part2.rar and on. A
 * function of its own because only the scan for a set's parts asks it: on the
 * Macintosh that is an image, which has this copy, and the application's one
 * of the function below goes without (it is resident). */
int unc_rar_name_part(const uint8_t *stem, uint32_t stemlen,
                      const uint8_t *name, uint32_t namelen)
{
    uint32_t i, at = seg_rar_numbered(stem, stemlen);
    int a, b, c, n = 0;

    if (at) {
        if (namelen < 5 || name[namelen - 4] != '.' ||
            seg_rar_numbered(name, namelen - 4) != at) return 0;
        for (i = 0; i < at; i++)
            if (SEG_LOWER(name[i]) != SEG_LOWER(stem[i])) return 0;
        for (i = at + 4; i < namelen - 4; i++) {
            n = n * 10 + name[i] - '0';
            if (n > 9999) return 0;
        }
        a = SEG_LOWER(name[namelen - 3]);
        b = SEG_LOWER(name[namelen - 2]);
        c = SEG_LOWER(name[namelen - 1]);
        return (a == 'r' && b == 'a' && c == 'r') ||
               (n == 1 && a == 'e' && b == 'x' && c == 'e') ? n : 0;
    }
    if (stemlen == 0 || namelen != stemlen + 4 || name[stemlen] != '.')
        return 0;
    for (i = 0; i < stemlen; i++)
        if (SEG_LOWER(name[i]) != SEG_LOWER(stem[i])) return 0;
    a = SEG_LOWER(name[i + 1]);
    b = SEG_LOWER(name[i + 2]);
    c = SEG_LOWER(name[i + 3]);
    if ((a == 'r' && b == 'a' && c == 'r') ||
        (a == 'e' && b == 'x' && c == 'e')) return 1;
    if (a != 'r' || b < '0' || b > '9' || c < '0' || c > '9') return 0;
    return (b - '0') * 10 + c - '0' + 2;
}

int unc_segment_name_part(UncFormat scheme,
                          const uint8_t *stem, uint32_t stemlen,
                          const uint8_t *name, uint32_t namelen)
{
    const uint8_t *e;
    uint32_t i;
    int n = 0;
    uint32_t x = namelen - stemlen - 1;      /* the extension's length */

#ifndef UNC_AT_OVERLAY
    if (scheme == UNC_FORMAT_RARSEG)
        return unc_rar_name_part(stem, stemlen, name, namelen);
#endif
    /* ship's parts are part0001 and on: four digits and no '.'. */
    if (stemlen == 0 || namelen < stemlen + 4 ||
        (scheme != UNC_FORMAT_SHIP && name[stemlen] != '.'))
        return 0;
    for (i = 0; i < stemlen; i++)
        if (SEG_LOWER(name[i]) != SEG_LOWER(stem[i])) return 0;
    e = name + stemlen + 1;
    i = 0;
    if (scheme == UNC_FORMAT_SHIP) {
        if (x != 3) return 0;
        e--;
        x = 4;
    } else
    if (scheme == UNC_FORMAT_ZIPSEG) {
        if (SEG_LOWER(e[0]) != 'z') return 0;
        if (x == 3 && SEG_LOWER(e[1]) == 'i' && SEG_LOWER(e[2]) == 'p')
            return UNC_SEG_NAME_LAST;
        /* .z01-.z99, then .z100-.z255 with no leading zero */
        if (x > 4 || (x == 4 && e[1] == '0')) return 0;
        i = 1;
    } else if (scheme != UNC_FORMAT_SPLIT || x != 3) {
        return 0;
    }
    for (; i < x; i++) {
        if (e[i] < '0' || e[i] > '9') return 0;
        n = n * 10 + (e[i] - '0');
    }
    if (x == 4 && n >= UNC_SEG_MAX_PARTS) return 0;
    return n;                         /* 0 for ".000" and ".z00" */
}

void unc_segment_stats(const void *scratch, uint32_t *part_switches,
                       uint32_t *backward_crossings)
{
    const SegJoin *j = (const SegJoin *)scratch;
    if (!j) return;
    if (part_switches) *part_switches = j->switches;
    if (backward_crossings) *backward_crossings = j->backward;
}

/* The progress bar's total when the set's own is not known: on a Mac
 * with one drive the parts on the other disks have no size until they are
 * seen, so a spanned zip or a Compact Pro set read from floppies showed
 * "estimating" from first part to last (the maintainer's LC 475,
 * 2026-10-30). The parts measured so far count as they are, and each one
 * not yet seen as a measured part that is not the last: Info-ZIP's -s and
 * Compact Pro cut equal parts and put the remainder last, so the estimate
 * is at most one part high, and exact once every part has been seen. Only
 * the bar: j->total, the joined stream's length, is left alone, so a wrong
 * estimate moves the bar and nothing else. Needs a part count, so not for
 * an open-ended split. */
static void seg_progress_estimate(SegJoin *j)
{
    uint32_t sum = 0, ref = UNC_SIZE_UNKNOWN;
    int p, unseen = 0;

    if (!j->ps) return;
    if (j->open) {
        /* Every part but the last is cut to one length: a last one known that
         * is shorter than the one before it ends the set, as far as anything
         * says. Otherwise there may be more, and only the part is told. */
        uint32_t s = 0;
        /* A reader that knows better has said so itself (Diamond's). */
        if (j->ps->total != j->told) return;
        ref = 0;
        for (p = 1; j->vs->size && p <= j->last; p++) {
            uint32_t n = j->vs->size(j->vs->ctx, j->desc, p);
            if (n == UNC_SIZE_UNKNOWN) break;
            ref = s;
            s = n;
            sum += n;
        }
        j->told = j->ps->total = s < ref ? sum
                       : UNC_PROGRESS_OPEN + (uint32_t)(j->curpart ? j->curpart : 1);
        return;
    }
    if (j->total != UNC_SIZE_UNKNOWN || !j->vs->size) return;
    for (p = 1; p <= j->last; p++) {
        uint32_t s = j->vs->size(j->vs->ctx, j->desc, p);
        if (s == UNC_SIZE_UNKNOWN) { unseen++; continue; }
        if (p < j->last && ref == UNC_SIZE_UNKNOWN) ref = s;
        sum += s;
    }
    if (unseen && ref == UNC_SIZE_UNKNOWN) return;
    j->ps->total = sum + (uint32_t)unseen * ref;
}

static void seg_release(SegJoin *j)
{
    if (j->curpart && j->vs->release) j->vs->release(j->vs->ctx, &j->cur);
    j->curpart = 0;
}

/* Make `part` the open one. Returns UNC_OK, UNC_ERR_SEGMENTED (the
 * host cannot produce it), or another negative error. */
static int seg_open(SegJoin *j, int part)
{
    uint32_t size, stated;
    int err;

    if (j->curpart == part) return UNC_OK;
    if (part < 1 || part > j->last) return UNC_ERR_SEGMENTED;
    /* Flat mode can only reach a part whose predecessors have been
     * measured; addressed mode may open any part in the set, which is
     * the whole reason it exists. */
    if (!j->addressed && part > j->known) return UNC_ERR_CORRUPT;

    if (j->curpart && part < j->curpart) j->backward++;
    seg_release(j);

    err = j->vs->need(j->vs->ctx, j->desc, part, &j->cur);
    /* "There is no such part" ends an open-ended split, and only where the
     * set may end: past the first part, at the next one to be measured.
     * Anywhere else it is a part the host could not produce. */
    if (err == UNC_SEG_ENDS && !(j->open && part > 1 && part == j->known))
        err = UNC_ERR_SEGMENTED;
    if (err == UNC_SEG_ENDS) return err;
    if (err != UNC_OK) {
        /* A part the host could not produce is the ARCHIVE's verdict,
         * not the entry's, however the caller happened to ask for it.
         * Recorded here rather than at each call site: addressed mode
         * reaches this through three of them, and the flat reader's
         * conversion to EOF would otherwise be the only path that
         * remembered. */
        if (err == UNC_ERR_SEGMENTED) j->err = err;
        return err;
    }
    j->curpart = part;
    j->switches++;
    seg_progress_estimate(j);      /* this part, at least, has a size now */

    /* A part shorter than its own header carries no payload and would
     * make start[] non-monotonic. */
    size = unc_io_size32(&j->cur);
    j->curhdr = j->desc->head_len;
    j->curgap = 0;
    stated = UNC_SIZE_UNKNOWN;
    if (j->hk->hdr && size != UNC_SIZE_UNKNOWN) {
        uint32_t h[3];
        int e;
        h[0] = j->curhdr;
        h[1] = UNC_SIZE_UNKNOWN;
        h[2] = 0;
        e = j->hk->hdr(j->desc, &j->cur, part, size, h);
        if (e != UNC_OK) { seg_release(j); return e; }
        j->curhdr = h[0];
        stated = h[1];
        j->curgap = h[2];
    }
    if (size == UNC_SIZE_UNKNOWN || size < j->curhdr) {
        seg_release(j);
        return UNC_ERR_CORRUPT;
    }
    j->cursize = size;
    if (j->addressed) return UNC_OK;
    if (part == j->known) {
        uint32_t payload = size - j->curhdr;
        uint32_t end;
        /* A `SPLT` part declares its own payload length, so the file's
         * size is a bound on it and not a measurement of it — and the
         * same header re-proves that this file belongs to this set and
         * is this part. Every other scheme here has to take what the
         * host handed it. */
        if (j->hk->payload) {
            uint8_t h[SEG_HEAD_MAX];
            int e = unc_read_at(&j->cur, 0, h, (int32_t)j->hk->head_len);
            if (e == UNC_OK)
                e = j->hk->payload(j->desc, h, (int32_t)j->hk->head_len,
                                   part, size, &payload);
            if (e != UNC_OK) { seg_release(j); return e; }
        }
        if (stated != UNC_SIZE_UNKNOWN) payload = stated;
        end = j->start[part] + payload;
        if (end < j->start[part] || (j->hk->exact && end > j->total)) {
            seg_release(j);
            return UNC_ERR_CORRUPT;
        }
        j->start[part + 1] = end;
        j->known = part + 1;
        /* A scheme that declares a part COUNT and no byte total knows
         * its length here and nowhere earlier: the last part has just
         * been measured. Without this the flat walk would run off the
         * end of the map and report the set as missing a part, which
         * is what it says when the host cannot produce one. */
        if (j->total == UNC_SIZE_UNKNOWN && part == j->last)
            j->total = end;
    }
    /* A per-part CRC starts afresh with the part, whether it was opened
     * for the first time or re-opened after a backward seek. One that
     * runs across the set is carried over: a re-open leaves it where it
     * was, and the first read at any other offset drops it. */
    if (j->hk->stored_crc && j->hk->crc_runs != 1) {
        j->crc = 0;
        j->crc_pos = j->start[part];
        j->crc_ok = 1;
    }
    return UNC_OK;
}

/* Open whichever part holds logical offset `at`, extending the map by
 * opening parts in order when `at` lies past everything seen. */
static int seg_locate(SegJoin *j, uint32_t at)
{
    int i;

    /* Already mapped: binary search would be overkill for <= 256. */
    for (i = 1; i < j->known; i++)
        if (at >= j->start[i] && at < j->start[i + 1])
            return seg_open(j, i);

    /* Past the end of the map: walk forward, opening as we go. */
    while (j->known <= j->last) {
        int next = j->known;
        int err;
        if (j->start[next] > at) break;      /* map overshot: gap, give up */
        err = seg_open(j, next);
        if (err == UNC_SEG_ENDS) {          /* the set ends where it is */
            j->total = j->start[j->known];
            j->last = j->known - 1;
            return err;
        }
        if (err != UNC_OK) return err;
        if (at < j->start[j->known]) return UNC_OK;
        if (j->start[j->known] >= j->total) break;        /* set complete */
    }
    return UNC_ERR_SEGMENTED;
}

/* ------------------------------------------------------------------ */
/* ADDRESSED mode: the (part, offset) pairs the archive itself stores  */
/* ------------------------------------------------------------------ */

/* Position at `off` within `part`, rolling into later parts when `off`
 * runs past the end of one. Rolling is what lets a caller skip a
 * variable-length field — a local header's name and extra — without
 * knowing whether the skip crosses a cut.
 *
 * `head_len` is what a part costs before its payload starts: 0 for a
 * spanned zip, whose parts simply concatenate, and 8 for Compact Pro,
 * where every segment repeats the archive header. Rolling into a part
 * therefore lands on head_len, not on 0 — and getting that wrong is
 * invisible until an entry happens to straddle a cut, which is why the
 * first version passed 9 of 11 entries and failed exactly the two that
 * do (2026-08-14). */
static int seg_seek_part(void *ctx, int part, uint32_t off)
{
    SegJoin *j = (SegJoin *)ctx;
    int err;

    for (;;) {
        err = seg_open(j, part);
        if (err != UNC_OK) return err;
        if (off < j->cursize) break;
        if (part >= j->last) { j->off = j->cursize; return UNC_OK; }  /* EOF */
        off -= j->cursize;
        off += j->desc->head_len;
        part++;
    }
    j->off = off;
    return UNC_OK;
}

static int seg_skip_fwd(void *ctx, uint32_t n)
{
    SegJoin *j = (SegJoin *)ctx;
    if (!j->curpart) return UNC_ERR_IO;
    if (j->off + n < j->off) return UNC_ERR_CORRUPT;   /* 32-bit wrap */
    return seg_seek_part(j, j->curpart, j->off + n);
}

static uint32_t seg_part_size(void *ctx, int part)
{
    SegJoin *j = (SegJoin *)ctx;
    if (seg_open(j, part) != UNC_OK) return UNC_SIZE_UNKNOWN;
    return j->cursize;
}

static int32_t seg_read_addressed(SegJoin *j, void *buf, int32_t len)
{
    uint32_t avail;
    int32_t r;

    if (!j->curpart) { j->err = UNC_ERR_IO; return -1; }

    /* At the end of this part: step into the next one. A short read is
     * allowed by the UncIO contract, so this never has to stitch two
     * parts together within one call. */
    while (j->off >= j->cursize) {
        int err;
        if (j->curpart >= j->last) return 0;           /* end of the set */
        err = seg_open(j, j->curpart + 1);
        if (err == UNC_ERR_SEGMENTED) { j->err = err; return 0; }
        if (err != UNC_OK) { j->err = err; return -1; }
        j->off = j->desc->head_len;      /* past that part's own header */
    }

    avail = j->cursize - j->off;
    if ((uint32_t)len > avail) len = (int32_t)avail;
    if (j->cur.seek(j->cur.ctx, j->off) < 0) { j->err = UNC_ERR_IO; return -1; }
    r = j->cur.read(j->cur.ctx, buf, len);
    if (r < 0) { j->err = UNC_ERR_IO; return -1; }
    j->off += (uint32_t)r;
    return r;
}

static int32_t seg_read(void *ctx, void *buf, int32_t len)
{
    SegJoin *j = (SegJoin *)ctx;
    uint32_t avail;
    int32_t r;
    int err;

    if (len <= 0) return 0;
    if (j->addressed) return seg_read_addressed(j, buf, len);
    if (j->pos >= j->total) return 0;                /* logical EOF */

    err = seg_locate(j, j->pos);
    if (err == UNC_SEG_ENDS) return 0;     /* logical EOF, now known */
    if (err == UNC_ERR_SEGMENTED) {
        /* A part the host could not produce. Reported as EOF so the
         * entry fails as truncated (partial output is kept and the
         * sink is told), while unc_extract_segments turns the sticky
         * error into UNC_ERR_SEGMENTED for the caller. */
        j->err = UNC_ERR_SEGMENTED;
        return 0;
    }
    if (err != UNC_OK) { j->err = err; return -1; }

    /* Do not read past this part, nor past the declared payload. */
    avail = j->start[j->curpart + 1] - j->pos;
    if (j->total - j->pos < avail) avail = j->total - j->pos;
    if ((uint32_t)len > avail) len = (int32_t)avail;
    if (len <= 0) return 0;

    if (j->cur.seek(j->cur.ctx,
                    j->curhdr + (j->pos - j->start[j->curpart]) +
                    (j->pos >= j->desc->data_size ? j->curgap : 0)) < 0) {
        j->err = UNC_ERR_IO;
        return -1;
    }
    r = j->cur.read(j->cur.ctx, buf, len);
    if (r < 0) { j->err = UNC_ERR_IO; return -1; }

    /* The stored CRC, checked for free when the stream is read straight
     * through — which is what joining a set does, and the ONLY case
     * this can see. A read that starts anywhere but where the running
     * sum stopped abandons it: what follows is then joined unchecked,
     * exactly as the schemes without one are. Each part is judged as
     * its last payload byte goes past, so a bad part is refused before
     * the next disk is asked for; a part with no payload is never read,
     * so never judged, and loses nothing. The last part's payload ends
     * at `total`, whatever its file holds after that.
     *
     * A sum that runs across parts (crc_runs) is StuffIt's, and StuffIt
     * keeps one per FORK (fmt_sitseg.c): while the sum is still inside
     * the resource fork a part is held to its resource sum, after that
     * to its data sum, and the data sum starts from 0 where the
     * resource fork ends. Where the fork ends inside a part, the
     * resource sum at 96 is judged there, as the fork's last byte goes
     * past (measured on all seven parts of the four real sets cut from
     * a file with a resource fork: 96-97 is the running CRC of the
     * resource bytes of parts 1..n, the fork's whole CRC in every part
     * from the one it ends in). No read straddles that boundary: the only
     * reader of a joined StuffIt stream is unc_sitseg_emit, which reads
     * it fork by fork (unc_copy_fork, never more than the fork has
     * left). A reader that did straddle would be refused as a checksum
     * mismatch, not joined wrong. */
    if (j->hk->stored_crc && r > 0) {
        if (j->crc_ok && j->pos == j->crc_pos) {
            uint32_t end = j->start[j->curpart + 1];
            uint32_t fork1 = !j->hk->crc_runs ? 0 : j->hk->data_first
                             ? j->desc->data_size : j->desc->rsrc_size;
            if (end > j->total) end = j->total;
            j->crc = j->hk->crc_fold(j->crc, buf, r);
            j->crc_pos += (uint32_t)r;
            if (j->crc_pos == end || j->crc_pos == fork1) {
                uint8_t h[SEG_HEAD_MAX];
                if (unc_read_at(&j->cur, 0, h,
                                (int32_t)j->hk->head_len) != UNC_OK ||
                    j->hk->stored_crc(h, j->crc_pos > fork1) != j->crc) {
                    j->err = UNC_ERR_CRC;
                    return -1;
                }
            }
            if (j->crc_pos == fork1) j->crc = 0;
        } else {
            j->crc_ok = 0;
        }
    }

    j->pos += (uint32_t)r;
    return r;
}

static int seg_seek(void *ctx, unc_off_t pos)
{
    SegJoin *j = (SegJoin *)ctx;
    /* Addressed mode has no flat address space to seek within, and a
     * caller that thinks it does would read the wrong bytes silently.
     * Refuse instead: the reader for this mode positions itself through
     * UncSegMap and never comes here. */
    if (j->addressed) return -1;
    /* A joined set is addressed in 32 bits: its parts are files a
     * Macintosh could hold, and their sum has never approached the
     * ceiling. A seek past it is a caller error, not a wider set. */
    if (pos > (unc_off_t)UNC_U32_MAX) return -1;
    j->pos = (uint32_t)pos;     /* lazy: the next read locates the part */
    return 0;
}

static unc_off_t seg_tell(void *ctx)
{
    const SegJoin *j = (const SegJoin *)ctx;
    return j->addressed ? j->off : j->pos;
}

/* total is UNC_SIZE_UNKNOWN when the set does not state one; that
 * value survives the widening as UNC_U32_MAX, which unc_io_size32
 * hands back unchanged. */
static unc_off_t seg_size(void *ctx)  { return ((SegJoin *)ctx)->total; }

/* Total bytes across the set, if the host can say so for nothing.
 * Used only to give the progress callback a denominator: on a machine
 * with one drive the answer is genuinely unknowable until every disk
 * has been seen, and finding out is exactly the pass this mode exists
 * to avoid. UNC_SIZE_UNKNOWN is therefore a normal answer, not a
 * failure. */
static uint32_t seg_total_if_free(SegJoin *j)
{
    uint32_t sum = 0;
    int p;

    if (!j->vs->size) return UNC_SIZE_UNKNOWN;
    for (p = 1; p <= j->last; p++) {
        uint32_t s = j->vs->size(j->vs->ctx, j->desc, p);
        if (s == UNC_SIZE_UNKNOWN || sum + s < sum) return UNC_SIZE_UNKNOWN;
        sum += s;
    }
    return sum;
}

int unc_extract_segments(const UncSegmentDesc *desc, UncVolumeSource *vs,
                         void *scratch, UncSink *sink, UncAlloc *al,
                         UncProgress *prog, const UncOptions *opt)
{
    SegJoin *j = (SegJoin *)scratch;
    const SegScheme *sc;
    UncSegMap map;
    UncCtx c;
    int ret;

    if (!desc || !vs || !vs->need || !scratch || !sink || !al)
        return UNC_ERR_IO;
    sc = seg_scheme(desc->scheme);
    if (!sc) return UNC_ERR_UNSUPPORTED;
    j->hk = &seg_hooks[sc->flags & SEG_HOOKS];
    if (desc->nparts > UNC_SEG_MAX_PARTS) return UNC_ERR_UNSUPPORTED;
    /* Neither a size nor a count is a set nobody can tell the end of. */
    if (desc->nparts == 0 && desc->total == UNC_SIZE_UNKNOWN &&
        !(sc->flags & (SEG_ANONYMOUS | SEG_OPEN_ENDED)))
        return UNC_ERR_CORRUPT;

    j->desc = desc;
    j->vs = vs;
    j->curpart = 0;
    j->cursize = 0;
    j->curhdr = desc->head_len;
    j->addressed = sc->flags & SEG_ADDRESSED;
    j->start[1] = 0;
    j->known = 1;
    j->total = desc->total;
    j->last = desc->nparts ? (int)desc->nparts : UNC_SEG_MAX_PARTS;
    j->off = 0;
    j->pos = 0;
    j->switches = 0;
    j->backward = 0;
    j->crc = 0;
    j->crc_pos = 0;
    j->crc_ok = 1;                 /* nothing read yet: the sum is whole */
    j->err = UNC_OK;
    j->open = sc->flags & SEG_OPEN_ENDED;
    j->ps = NULL;
    j->io.ctx = j;
    j->io.read = seg_read;
    j->io.seek = seg_seek;
    j->io.tell = seg_tell;
    j->io.size = seg_size;

    if (j->addressed && j->total == UNC_SIZE_UNKNOWN)
        j->total = seg_total_if_free(j);

    /* A split declares no length anywhere, so the flat walk has nothing
     * to stop at and the emitted entry has no size to announce. The
     * host's part sizes are the only source, and they are free to ask
     * for (a directory lookup). Measuring instead — opening every part
     * before extracting — is the prepass the addressed mode exists to
     * avoid, and on removable media it is a disk swap each. */
    if (sc->flags & SEG_ANONYMOUS) {
        /* No part count: OPEN-ENDED. The host is asked for each next part
         * as the walk reaches it and says where the set ends
         * (UNC_SEG_ENDS), so neither a count nor a length is needed, and
         * the entry is announced without a size. */
        if (desc->nparts == 0) j->open = 1;
        else if (j->total == UNC_SIZE_UNKNOWN) j->total = seg_total_if_free(j);
        if (!j->open && j->total == UNC_SIZE_UNKNOWN) return UNC_ERR_CORRUPT;
        j->split = *desc;
        j->split.head_len  = 0;      /* a part is payload, all of it */
        j->split.total     = j->total;
        j->split.data_size = j->total;
        j->split.rsrc_size = 0;      /* a split file has one fork */
        j->desc = &j->split;
    }

    map.ctx = j;
    map.seek_part = seg_seek_part;
    map.skip = seg_skip_fwd;
    map.part_size = seg_part_size;
    map.nparts = (uint16_t)j->last;

    c.io = &j->io;
    c.sink = sink;
    c.al = al;
    /* Only in addressed mode, because only there is `nparts` a fact
     * rather than the ceiling the walk happens to have been given. A
     * StuffIt payload is a plain byte stream and nothing reading it
     * asks which part a byte came from. */
    c.segmap = j->addressed ? &map : NULL;
    c.ps.prog = prog;
    c.ps.total = j->total;
    j->ps = &c.ps;
    j->told = j->total;
    seg_progress_estimate(j);
    c.ps.done = 0;
    c.ps.since_tick = 0;
    c.ps.hold = c.ps.part = 0;
    /* The scheme, which names the reader as well as a format would: no
     * reader here serves two of them, and the Macintosh build finds the
     * reader's image by it (mac/ovl_shim.c, gRun). */
    c.fmt = (uint8_t)sc->scheme;
    /* The whole struct, as unc_extract_as does, and the password state
     * with it: the list of four fields was the one unc_extract_as
     * replaced on 2026-08-27, and `long_name` read off the stack here too
     * — Apple Backup's reader, the first in a set to start a path walker,
     * met it as heap corruption under qemu-m68k (DECISIONS.md 2026-11-10,
     * *the backup on floppies*). */
    if (opt) {
        c.opt = *opt;
    } else {
        uint8_t *p = (uint8_t *)&c.opt;
        uint32_t i;
        for (i = 0; i < sizeof c.opt; i++) p[i] = 0;
    }
    c.pwlen = 0;
    c.pwstate = UNC_PW_UNSET;
    c.pwattempt = 0;

    if (sc->flags & SEG_READER)
#ifndef UNC_AT_OVERLAY
        ret = sc->reader(&c);
#else
        ret = unc_run(&c);
#endif
    else
        /* SITSEG, SPLIT (the copy above), DDSEG, ASDGSEG, FRAGSEG and SVSEG
         * all join into one file; only the fork order differs. The joiner's own verdict -
         * a CRC that did not match - reaches the entry through the last
         * argument, since a failed read says only that it failed. */
        ret = unc_sitseg_emit(&c, j->desc, 0, j->hk->data_first, &j->err);
    seg_release(j);

    /* A missing part is the archive's verdict, not the entry's: the
     * entry has already been reported truncated through end_entry.
     * UNC_ERR_IO is overridden too — the joiner turning a refusal into
     * a failed read is how the host's answer reaches the engine, and
     * "I/O error" would describe the mechanism instead of the cause
     * (a user who pressed Cancel, say). */
    if (j->err != UNC_OK && (ret == UNC_OK || ret == UNC_ERR_IO))
        ret = j->err;
    return ret;
}
