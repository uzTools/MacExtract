/* fz_walk.c — libFuzzer harness for the container WALKS (tools/fuzz/).
 *
 * The decoder harnesses (fz_decoders.c) feed one decoder its raw stream;
 * every memory or hang bug the 2026-12-23 review found was in a walk
 * instead (Now Compress folders, ARC and NuFX offsets, a DiskDoubler
 * level field, sidecar pairing). This feeds a WHOLE FILE to unc_extract,
 * which sniffs it and walks whatever it names, with:
 *
 *   -DFZ_WALK_LIST   opt.list_only = 1  (no decode: fast; the headers)
 *   -DFZ_WALK_TEST   an extraction (decode and verify, output dropped); a
 *                    write past FZ_WRITE_FACTOR * n + FZ_SLACK_WRITE bytes
 *                    is refused, as the Mac shell refuses one after Cancel.
 *                    So output that reads nothing is not a find here: it
 *                    ends at a write (DECISIONS.md 2026-12-26)
 *
 * An input is fz_common.h's six bytes, then the file:
 *   [outlen: ignored] [param: bit 0 = long_name is a 64 KB buffer (the
 *   CLI's), clear = NULL (the Mac shell's)] [budget: the allocator's cap
 *   in 4 KB steps, 0 = 16 MB] [file bytes]
 *
 * More of `param`, each taking its bytes off the front of the file, in
 * this order: bit 1, a password (a length byte, at most UNC_PASSWORD_MAX,
 * then the bytes); bit 2, StuffIt's eight 'MKey' bytes. Bit 3 takes none:
 * SpaceSaver's preset is 9,679 zeros (the real one is Aladdin's and not in
 * this repository), so its window code runs and its output is wrong.
 *
 *   -DFZ_WALK_SET    a SET of files to unc_extract_segments. After the
 *                    password (bit 1) come a count byte (its low four bits
 *                    are the files less one), a byte naming the file opened
 *                    first, three bytes of size a file, then the files on
 *                    end, the last taking what is left. The host is the
 *                    CLI's: it describes the file opened, or the first after
 *                    it that states the set, and finds each part by what the
 *                    file says it is. The other bits: 0 lists; 2 a NAME.NNN
 *                    split of that many parts, 3 an open-ended one; 4 no
 *                    size callback, a one-drive Macintosh's; 5 part i is
 *                    file i whatever it says, what a wrong disk is; 6 the
 *                    last file is part 1's resource fork.
 *                    A part opened again is a floppy swap, so opens are
 *                    bounded as the callbacks are: FZ_OPEN_PART a file and
 *                    FZ_OPEN_ENTRY an entry, + FZ_SLACK_OPEN.
 *
 * A hang is counted, not waited for: the walk is stopped (tick / begin /
 * read returning failure) and the input reported when it makes more than
 *   n / FZ_TICK_DIV + FZ_SLACK    progress callbacks,
 *   n / FZ_ENTRY_DIV + FZ_SLACK   entries,  or
 *   FZ_READ_FACTOR * n + FZ_SLACK_READ bytes read through UncIO
 * for the n bytes it was given. A callback past the bound answers Cancel;
 * it is a hang only if the sizes the entries declare do not account for it
 * (one per FZ_OUT_STEP bytes: some decoders tick as they write), or if
 * FZ_SLACK more come after the Cancel. The bounds are in the macros below,
 * set from what the seeds do (TESTING.md, *Fuzzing the walks*). libFuzzer's
 * own -timeout still catches a loop that calls nothing.
 *
 * FZ_WALK_STATS=1 in the environment prints, per input, the counters:
 * how the bounds were chosen.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fz_common.h"
#include <stdio.h>

/* Measured on the 104 seeds (FZ_WALK_STATS, 2026-12-25): at most 1 callback
 * per 65 input bytes, 1 entry per 81, 7.5 bytes read per input byte. The
 * bounds leave 8x, 5x and 8x over that; a real entry is never under ~24
 * bytes (ARC's header), so entries above n/16 are not a file's. */
#ifndef FZ_TICK_DIV
#define FZ_TICK_DIV    8u       /* callbacks: n / 8 + slack */
#endif
#ifndef FZ_ENTRY_DIV
#define FZ_ENTRY_DIV   16u      /* entries:   n / 16 + slack */
#endif
#ifndef FZ_READ_FACTOR
#define FZ_READ_FACTOR 64u      /* bytes read: 64 n + slack */
#endif
#define FZ_SLACK       64u
#define FZ_OUT_STEP    1024u    /* declared output a callback may stand for */
#define FZ_SLACK_READ  (256u << 10)
/* A Now Compress member whose table does not check is searched for a constant
 * offset, up to 64 KB of the file a member (now_find_delta) and the table read
 * twice more: allowed for that format alone (DECISIONS.md 2026-12-27). */
#define FZ_NOW_ENTRY   (192u << 10)
/* the 285 set seeds: at most 1.6 opens a file or entry, 12 in all (2026-12-27) */
#define FZ_OPEN_PART   4u
#define FZ_OPEN_ENTRY  4u
#define FZ_SLACK_OPEN  16u
#define FZ_WRITE_FACTOR 64u     /* bytes written before the sink refuses */
#define FZ_SLACK_WRITE (4u << 20)

typedef struct Walk {
    Fz       z;
    UncIO    real;           /* the counted reader wraps this */
    UncIO    io;
    UncProgress prog;
    UncOptions opt;
    uint32_t ticks, entries, nread, outsteps, cancelled, nwritten, now;
    const char *hang;
} Walk;

static int32_t w_read(void *ctx, void *buf, int32_t len)
{
    Walk *w = (Walk *)ctx;
    int32_t r;
    if (w->hang) return -1;
    r = w->real.read(w->real.ctx, buf, len);
    if (r > 0) {
        w->nread += (uint32_t)r;
        if (w->nread > FZ_READ_FACTOR * w->z.n + FZ_SLACK_READ
                       + (w->now ? w->entries * FZ_NOW_ENTRY : 0u)) {
            w->hang = "bytes read";
            return -1;
        }
    }
    return r;
}
static int w_seek(void *ctx, unc_off_t p)
{
    Walk *w = (Walk *)ctx;
    return w->hang ? -1 : w->real.seek(w->real.ctx, p);
}
static unc_off_t w_tell(void *ctx)
{
    Walk *w = (Walk *)ctx;
    return w->real.tell(w->real.ctx);
}
static unc_off_t w_size(void *ctx)
{
    Walk *w = (Walk *)ctx;
    return w->real.size(w->real.ctx);
}

static int w_tick(void *ctx, uint32_t done, uint32_t total)
{
    Walk *w = (Walk *)ctx;
    (void)done; (void)total;
    if (++w->ticks > w->z.n / FZ_TICK_DIV + FZ_SLACK) {
        if (w->ticks - w->z.n / FZ_TICK_DIV - FZ_SLACK > w->outsteps)
            w->hang = "progress callbacks";
        else if (++w->cancelled > FZ_SLACK)
            w->hang = "callbacks after Cancel";
        return 0;
    }
    return 1;
}

static int w_begin(void *ctx, const UncEntryInfo *i)
{
    Walk *w = (Walk *)ctx;
    w->outsteps += i->data_size / FZ_OUT_STEP + i->rsrc_size / FZ_OUT_STEP;
    if (++w->entries > w->z.n / FZ_ENTRY_DIV + FZ_SLACK) {
        w->hang = "entries";
        return -1;
    }
    return 0;
}

#if defined(FZ_WALK_TEST) || defined(FZ_WALK_SET)
static int w_write(void *ctx, UncFork f, const void *b, int32_t n)
{
    Walk *w = (Walk *)ctx;
    (void)f; (void)b;
    if (n > 0) w->nwritten += (uint32_t)n;
    return w->nwritten / FZ_WRITE_FACTOR > w->z.n + FZ_SLACK_WRITE / FZ_WRITE_FACTOR
         ? -1 : 0;
}
#endif

static uint8_t g_long[65536];
static const uint8_t g_preset[9679];

/* `n` bytes off the front of the file; NULL if it has not that many. */
static const uint8_t *w_take(Walk *w, uint32_t n)
{
    const uint8_t *p = w->z.stream;
    if (n > w->z.n) return NULL;
    w->z.stream += n;
    w->z.n -= n;
    w->z.mem.d += n;
    w->z.mem.n -= n;
    return p;
}

#ifdef FZ_WALK_SET
#define SET_MAX 16
typedef struct SetFile { Walk *w; FzMem m; uint32_t len; } SetFile;
typedef struct Set {
    SetFile  f[SET_MAX];
    int      k, order;      /* files; 1: part i is file i */
    uint32_t opens;
    UncSegmentDesc desc;
} Set;

static int32_t s_read(void *ctx, void *buf, int32_t len)
{
    SetFile *f = (SetFile *)ctx;
    int32_t r;
    if (f->w->hang) return -1;
    r = fz_read(&f->m, buf, len);
    if (r > 0) {
        f->w->nread += (uint32_t)r;
        if (f->w->nread > FZ_READ_FACTOR * f->w->z.n + FZ_SLACK_READ) {
            f->w->hang = "bytes read";
            return -1;
        }
    }
    return r;
}
static int s_seek(void *ctx, unc_off_t p) { return fz_seek(&((SetFile *)ctx)->m, p); }
static unc_off_t s_tell(void *ctx) { return ((SetFile *)ctx)->m.pos; }
static unc_off_t s_size(void *ctx) { return ((SetFile *)ctx)->m.n; }

static void s_io(UncIO *io, SetFile *f)
{
    f->m.pos = 0;
    io->ctx = f;
    io->read = s_read;
    io->seek = s_seek;
    io->tell = s_tell;
    io->size = s_size;
}

/* The CLI's seg_part_of: which part of the set a file says it is, or 0.
 * Its own reads are the host's and are not counted. */
static int s_part_of(Set *t, SetFile *f)
{
    uint32_t was = f->w->nread;
    int part = 0;
    if (t->desc.scheme == UNC_FORMAT_MIMESEG ||
        t->desc.scheme == UNC_FORMAT_YENCSEG ||
        t->desc.scheme == UNC_FORMAT_ASDGSEG) {
        UncSegmentDesc cand;
        UncIO io;
        s_io(&io, f);
        if (unc_segment_describe_as(&io, t->desc.scheme, &cand) == UNC_OK &&
            memcmp(cand.fp, t->desc.fp, UNC_SEG_FP_LEN) == 0)
            part = cand.part;
    } else {
        uint32_t n = f->len < UNC_SEG_HEAD ? f->len : UNC_SEG_HEAD;
        uint8_t *head = (uint8_t *)malloc(n ? n : 1);   /* exact, for ASan */
        memcpy(head, f->m.d, n);
        if (t->desc.scheme == UNC_FORMAT_FRAGSEG && n >= 18) n = f->len;
        part = unc_segment_match(&t->desc, head, (int32_t)n);
        free(head);
    }
    f->w->nread = was;
    return part;
}

static SetFile *s_find(Set *t, int part)
{
    int i;
    if (t->order)                       /* no name to go by past the files */
        return part >= 1 && part <= t->k ? &t->f[part - 1] : NULL;
    for (i = 0; i < t->k; i++)
        if (s_part_of(t, &t->f[i]) == part) return &t->f[i];
    return NULL;
}

static int s_need(void *ctx, const UncSegmentDesc *d, int part, UncIO *io)
{
    Set *t = (Set *)ctx;
    Walk *w = t->f[0].w;
    SetFile *f;
    if (w->hang) return UNC_ERR_SEGMENTED;
    if (++t->opens > FZ_OPEN_PART * (uint32_t)t->k
                     + FZ_OPEN_ENTRY * w->entries + FZ_SLACK_OPEN
                     /* Apple Backup goes on past missing disks, and so asks
                      * once for each its header counts. */
                     + (d->scheme == UNC_FORMAT_ABK ? d->nparts : 0u)) {
        w->hang = "parts opened";
        return UNC_ERR_SEGMENTED;
    }
    f = s_find(t, part);
    if (!f)
        return d->scheme == UNC_FORMAT_SPLIT && d->nparts == 0
             ? UNC_SEG_ENDS : UNC_ERR_SEGMENTED;
    s_io(io, f);
    return UNC_OK;
}

static uint32_t s_sizeof(void *ctx, const UncSegmentDesc *d, int part)
{
    SetFile *f = s_find((Set *)ctx, part);
    (void)d;
    return f ? f->m.n : UNC_SIZE_UNKNOWN;
}

/* w's file cut into a set and handed over; what unc_extract_segments said. */
static int w_set(Walk *w)
{
    static Set t;
    const uint8_t *h, *sz;
    UncVolumeSource vs;
    uint8_t param = w->z.param;
    void *scratch;
    int i, rc, pick;

    memset(&t, 0, sizeof t);
    if (!(h = w_take(w, 2))) return UNC_ERR_FORMAT;
    t.k = (h[0] & 15) + 1;
    if (!(sz = w_take(w, 3u * (uint32_t)t.k))) return UNC_ERR_FORMAT;
    for (i = 0; i < t.k; i++) {
        uint32_t n = (uint32_t)sz[3 * i] << 16 | (uint32_t)sz[3 * i + 1] << 8
                   | sz[3 * i + 2];
        if (n > w->z.mem.n || i == t.k - 1) n = w->z.mem.n;
        t.f[i].w = w;
        t.f[i].m.d = w->z.mem.d;
        t.f[i].m.n = t.f[i].len = n;
        w->z.mem.d += n;
        w->z.mem.n -= n;
    }
    t.order = param >> 5 & 1;
    pick = h[1] % t.k;
    if (param & 12u) {
        t.desc.scheme = UNC_FORMAT_SPLIT;
        t.desc.part = 1;
        t.desc.nparts = (param & 8u) ? 0 : (uint16_t)t.k;
        t.desc.total = UNC_SIZE_UNKNOWN;
        memcpy(t.desc.name, "split", 6);
        t.desc.name_len = 5;
        t.order = 1;
    } else {
        for (i = 0; i < t.k; i++) {
            UncIO io;
            s_io(&io, &t.f[(pick + i) % t.k]);
            if (unc_segment_describe(&io, &t.desc) == UNC_OK &&
                (t.desc.nparts || t.desc.total != UNC_SIZE_UNKNOWN ||
                 t.desc.scheme == UNC_FORMAT_DIASEG))      /* open-ended */
                break;
        }
        if (i == t.k) return UNC_ERR_FORMAT;
        if (t.desc.scheme == UNC_FORMAT_ZIPSEG) t.order = 1;    /* by name */
    }
    if ((param & 64u) && t.k > 1 && t.desc.scheme == UNC_FORMAT_SITSEG) {
        SetFile *one = s_find(&t, 1), *rf = &t.f[t.k - 1];
        if (one && one != rf) {
            UncIO io;
            uint32_t end;
            s_io(&io, rf);
            end = unc_segment_first_end(&t.desc, &io, one->len);
            if (end > one->len) abort();
            one->m.n = end;
        }
        t.k--;
    }
    w->nread = 0;                       /* the host's part ends here */

    memset(&vs, 0, sizeof vs);
    vs.ctx = &t;
    vs.need = s_need;
    if (!(param & 16u)) vs.size = s_sizeof;
    scratch = malloc(unc_segment_scratch_size());
    memset(scratch, 0xA5, unc_segment_scratch_size());  /* as a heap's is */
    rc = unc_extract_segments(&t.desc, &vs, scratch, &w->z.sink, &w->z.al,
                              &w->prog, &w->opt);
    if (getenv("FZ_WALK_STATS"))
        fprintf(stderr, "set: scheme=%d files=%d nparts=%u opens=%u\n",
                (int)t.desc.scheme, t.k, t.desc.nparts, t.opens);
    free(scratch);
    return rc;
}
#endif

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static Walk w;      /* the 64 KB-free parts are small; static keeps the stack flat */
    int rc;
    memset(&w, 0, sizeof w);
    if (!fz_init(&w.z, data, size)) return 0;
    w.real = w.z.io;
    w.io.ctx = &w;
    w.io.read = w_read;
    w.io.seek = w_seek;
    w.io.tell = w_tell;
    w.io.size = w_size;
    w.prog.ctx = &w;
    w.prog.tick = w_tick;
    w.z.sink.ctx = &w;
    w.z.sink.begin_entry = w_begin;
#if defined(FZ_WALK_TEST) || defined(FZ_WALK_SET)
    w.z.sink.write = w_write;
#else
    w.opt.list_only = 1;
#endif
#ifdef FZ_WALK_SET
    w.opt.list_only = w.z.param & 1u;
#else
    if (w.z.param & 1u)
#endif
    {
        memset(g_long, 0, sizeof g_long);
        w.opt.long_name = g_long;
        w.opt.long_name_cap = sizeof g_long;
    }
    if (w.z.param & 2u) {
        const uint8_t *k = w_take(&w, 1);
        if (!k || k[0] > UNC_PASSWORD_MAX) return 0;
        w.opt.password_len = k[0];
        w.opt.password = w_take(&w, k[0]);
        if (!w.opt.password) return 0;
    }
#ifdef FZ_WALK_SET
    rc = w_set(&w);
#else
    if (w.z.param & 4u) {
        w.opt.mkey = w_take(&w, 8);
        if (!w.opt.mkey) return 0;
    }
    if (w.z.param & 8u) {
        w.opt.preset = g_preset;
        w.opt.preset_len = sizeof g_preset;
    }
    w.now = unc_sniff(&w.z.io) == UNC_FORMAT_NOWCOMPRESS;
    (void)w.z.io.seek(w.z.io.ctx, 0);
    rc = unc_extract(&w.io, &w.z.sink, &w.z.al, &w.prog, &w.opt);
#endif
    if (getenv("FZ_WALK_STATS"))
        fprintf(stderr, "walk: n=%u ticks=%u entries=%u read=%u rc=%d\n",
                w.z.n, w.ticks, w.entries, w.nread, rc);
    if (w.hang) {
        fprintf(stderr, "hang: %u callbacks, %u entries, %u bytes read for "
                "%u input bytes (%s)\n", w.ticks, w.entries, w.nread,
                w.z.n, w.hang);
        abort();
    }
    fz_done(&w.z);
    return 0;
}
