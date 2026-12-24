/*
 * fmt_yenc.c — yEnc, the 8-bit encoding Usenet took up in 2001.
 *
 * Sources:
 *   reference/notes/yenc_draft_1.3.txt — Jürgen Helbing's yEnc draft 1.3
 *       (2002, public domain): the transform, the critical characters,
 *       the `=ybegin`, `=ypart` and `=yend` lines and their keywords, and
 *       that a decoder compares the header's size with the trailer's and
 *       with what it decoded and discards the file when they differ.
 *   reference/yenctz/ — yEnc TZ 1.13's source (David Phillip Oster, Tony
 *       Nelson, 2004), the decoder a classic Mac had for it, 68K and
 *       PowerPC; its src/ folder holds YEncDecode.c and yydecode.h. Its
 *       YEncDecode.c is GPL (from GNU sharutils' uudecode by
 *       way of yydecode), so what is taken from it is how it reads a
 *       file, cited by routine, and none of its code: read_yenc finds a
 *       marker only at a line's start ("=ybegin ", "=ypart ", "=yend ",
 *       yydecode.h), and a keyword anywhere in its line as a space and
 *       the keyword (" size=", ...); the name is the rest of its line,
 *       trailing CR, LF and spaces cut, surrounding quotes taken off; a
 *       line's CR and LF are not data; any character after '=' is
 *       accepted as an escape; a part goes to `begin` - 1 in the file.
 *
 * Layout (draft 1.3):
 *
 *   =ybegin [part=P [total=T]] line=L size=S name=NAME
 *   [=ypart begin=B end=E]                        with part= only
 *   <lines: each byte + 42 mod 256; NUL LF CR '=' as '=' then + 64 more>
 *   =yend size=N [part=P] [pcrc32=H] [crc32=H]
 *
 * A file posted in parts has one such block a part; the parts may be
 * saved in one file, in any order, and each says where it goes. Here a
 * run of blocks with one name is one entry; parts in order are written as
 * they are read, and one that comes early is remembered and read back at
 * the end of its run.
 *
 * Where this reader departs from yEnc TZ, each on the draft's word:
 *   - a single part with no crc32= is read, its sizes checked, where
 *     read_yenc stops at "No `crc32=' tag found": the draft makes the
 *     CRC optional and its own sample has none;
 *   - a size that disagrees fails the entry ("the resulting decoded
 *     binary must be discarded"), where read_yenc warns and keeps it when
 *     the CRC agrees.
 *
 * Harness: tests/harness/run_yenc.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define YE_KEY_MAX   300   /* a keyword line: its keywords and a name   */
#define YE_PARTS     32    /* parts of one file that may come early     */
#define YE_CHUNK     256   /* decoded bytes gathered before each write  */
#define YE_NONE      0xFFFFFFFFu

typedef struct YePart {
    uint32_t at;           /* the first data line, in the file          */
    uint32_t begin, end;   /* where it goes: begin - 1 .. end - 1       */
} YePart;

typedef struct YeRun {
    UncCtx    *c;
    UncBufIn   in;
    uint32_t   base;       /* where `in` was started, in the file       */
    uint32_t   done0;      /* the progress count when this file began   */
    uint32_t   kat;        /* where the line in `key` starts            */
    uint8_t   *iobuf;
    uint8_t   *key;        /* the last keyword line, YE_KEY_MAX + 1     */
    int32_t    klen;
    int        kcut;       /* the line was longer than `key`            */
    uint8_t   *chunk;      /* YE_CHUNK decoded bytes                    */
    int        over;       /* a number too long for 32 bits was read    */
    UncForkOut out;
} YeRun;

static uint32_t ye_tell(const YeRun *r)
{
    return r->base + unc_bufin_tell(&r->in);
}

static int ye_seek(YeRun *r, uint32_t at)
{
    r->c->ps.done = r->done0 + at;
    if (r->c->io->seek(r->c->io->ctx, at) < 0) return UNC_ERR_IO;
    unc_bufin_init(&r->in, r->c->io, &r->c->ps, r->iobuf, UNC_IOBUF);
    r->base = at;
    return UNC_OK;
}

/* The rest of a line into `key`, its CR/LF dropped: `key` already holds
 * its first `have` bytes, which began at r->kat. Returns UNC_OK, or the
 * input's error. */
static int ye_keyline(YeRun *r, int32_t have)
{
    int b = unc_bufin_next(&r->in);
    r->klen = have;
    r->kcut = 0;
    while (b >= 0 && b != '\r' && b != '\n') {
        if (r->klen < YE_KEY_MAX) r->key[r->klen++] = (uint8_t)b;
        else r->kcut = 1;
        b = unc_bufin_next(&r->in);
    }
    r->key[r->klen] = 0;
    return b < 0 && r->in.err != UNC_ERR_TRUNCATED ? r->in.err : UNC_OK;
}

static int ye_is(const YeRun *r, const char *m)
{
    int32_t i;
    for (i = 0; m[i]; i++)
        if (i >= r->klen || r->key[i] != (uint8_t)m[i]) return 0;
    return 1;
}

/* Where the value of keyword `t` (" size=" and so on) starts in the
 * keyword line, or -1: the first place it occurs, as strstr finds it. */
static int32_t ye_tag(const YeRun *r, const char *t)
{
    int32_t i, j;
    for (i = 0; i < r->klen; i++) {
        for (j = 0; t[j] && i + j < r->klen && r->key[i + j] == (uint8_t)t[j];
             j++) ;
        if (!t[j]) return i + j;
    }
    return -1;
}

/* A keyword's value: decimal, or hex for a CRC. YE_NONE when absent; a
 * value past 32 bits sets r->over, where strtoul in read_yenc saturates
 * and the comparison it feeds fails. */
static uint32_t ye_num(YeRun *r, const char *t, int hex)
{
    int32_t i = ye_tag(r, t);
    uint32_t v = 0;
    if (i < 0) return YE_NONE;
    for (; i < r->klen; i++) {
        uint8_t ch = r->key[i];
        uint32_t d;
        if (ch >= '0' && ch <= '9') d = (uint32_t)(ch - '0');
        else if (hex && (ch | 0x20) >= 'a' && (ch | 0x20) <= 'f')
            d = (uint32_t)((ch | 0x20) - 'a' + 10);
        else break;
        if (hex ? v > 0x0FFFFFFFu : v > 429496729u || (v == 429496729u && d > 5))
            r->over = 1;
        v = hex ? (v << 4) | d : v * 10u + d;
    }
    return v;
}

/* The next line that starts a marker: `key` holds it. Data lines are
 * passed over. Returns 1 when one was found, 0 at the end of the file,
 * or an error. */
static int ye_next_key(YeRun *r)
{
    int b, sol = 1;
    for (;;) {
        b = unc_bufin_next(&r->in);
        if (b < 0) return r->in.err == UNC_ERR_TRUNCATED ? 0 : r->in.err;
        if (b == '\r' || b == '\n') { sol = 1; continue; }
        if (sol && b == '=') {
            int err;
            r->kat = ye_tell(r) - 1;
            r->key[0] = '=';
            err = ye_keyline(r, 1);
            if (err != UNC_OK) return err;
            if (r->klen > 2 && r->key[1] == 'y') return 1;
        }
        sol = 0;
    }
}

/* A part's data, from the line after its header to its "=yend " line,
 * which is left in `key`: `want` bytes into the fork, and their CRC-32
 * into *crc. A '=' at a line's end, a marker other than "=yend ", more
 * bytes than `want` or the file's end are each an error. */
static int ye_data(YeRun *r, uint32_t want, uint32_t *crc)
{
    uint32_t got = 0, n = 0, pc = 0xFFFFFFFFu;
    int b, sol = 1, esc = 0;
    int err = UNC_OK;

    for (;;) {
        b = unc_bufin_next(&r->in);
        if (b < 0) {
            err = r->in.err == UNC_ERR_TRUNCATED ? UNC_ERR_TRUNCATED
                                                 : r->in.err;
            break;
        }
        if (b == '\r' || b == '\n') {
            if (esc) { err = UNC_ERR_CORRUPT; break; }
            sol = 1;
            continue;
        }
        if (sol && b == '=') {
            int nb = unc_bufin_next(&r->in);
            if (nb == 'y') {
                r->kat = ye_tell(r) - 2;
                r->key[0] = '=';
                r->key[1] = 'y';
                err = ye_keyline(r, 2);
                if (err != UNC_OK) break;
                if (!ye_is(r, "=yend ")) err = UNC_ERR_TRUNCATED;
                break;
            }
            sol = 0;
            if (nb < 0) { err = UNC_ERR_TRUNCATED; break; }
            if (nb == '\r' || nb == '\n') { err = UNC_ERR_CORRUPT; break; }
            b = nb - 64;
        } else {
            sol = 0;
            if (esc) { esc = 0; b -= 64; }
            else if (b == '=') { esc = 1; continue; }
        }
        if (got == want) { err = UNC_ERR_CORRUPT; break; }   /* too long */
        r->chunk[n++] = (uint8_t)(b - 42);
        got++;
        if (n == YE_CHUNK) {
            pc = unc_crc32(pc, r->chunk, (int32_t)n);
            if (unc_fork_write(&r->out, r->chunk, n) != UNC_OK)
                return UNC_ERR_SINK;
            n = 0;
        }
    }
    if (n) {
        pc = unc_crc32(pc, r->chunk, (int32_t)n);
        if (unc_fork_write(&r->out, r->chunk, n) != UNC_OK)
            return UNC_ERR_SINK;
    }
    *crc = ~pc;
    if (err == UNC_OK && got != want) err = UNC_ERR_TRUNCATED;
    return err;
}

/* The trailer just read, against the part: its size, then the part's
 * CRC where the trailer gives one (pcrc32= for a part, crc32= for a
 * whole file in one block). */
static int ye_trailer(YeRun *r, uint32_t want, uint32_t crc, int multi)
{
    uint32_t v = ye_num(r, " size=", 0);
    if (v != want || r->over) return UNC_ERR_CORRUPT;
    v = ye_num(r, multi ? " pcrc32=" : " crc32=", 1);
    if (r->over || (v != YE_NONE && v != crc)) return UNC_ERR_CRC;
    return UNC_OK;
}

/* The name in a header line: the rest of it, trailing spaces cut, and
 * quotes taken off a quoted one (read_yenc). Its length, its start in
 * *at; -1 with no name= at all. */
static int32_t ye_name(const YeRun *r, int32_t *at)
{
    int32_t i = ye_tag(r, " name="), j = r->klen;
    if (i < 0) return -1;
    while (j > i && r->key[j - 1] == ' ') j--;
    if (j - i >= 2 && r->key[i] == '"' && r->key[j - 1] == '"') { i++; j--; }
    *at = i;
    return j - i;
}

int unc_yenc_extract(UncCtx *c)
{
    YeRun r;
    YePart *early;
    uint8_t name[UNC_NAME_MAX];
    int32_t namelen = 0;
    int err = UNC_OK, any = 0, k;

    r.iobuf = (uint8_t *)unc_alloc(c->al, UNC_IOBUF + UNC_IOBUF + YE_KEY_MAX
                                   + 1 + YE_CHUNK
                                   + YE_PARTS * sizeof(YePart));
    if (!r.iobuf) return UNC_ERR_MEM;
    /* The parts first, where the allocation is aligned: after the
     * keyword line they sat at an odd address, which a 68000 faults on
     * and Mini vMac does not (found by fuzzing under UBSan). */
    early = (YePart *)(void *)r.iobuf;
    r.iobuf += YE_PARTS * sizeof(YePart);
    r.key = r.iobuf + UNC_IOBUF + UNC_IOBUF;
    r.chunk = r.key + YE_KEY_MAX + 1;
    r.c = c;
    r.over = 0;
    r.done0 = c->ps.done;
    err = ye_seek(&r, 0);
    k = err == UNC_OK ? ye_next_key(&r) : err;

    /* One entry a pass: `key` holds an "=ybegin " line. */
    while (k == 1) {
        UncEntryInfo e;
        uint32_t size, pos = 0, rescan = YE_NONE, filecrc = YE_NONE;
        int32_t ni, nl;
        int nearly = 0, sret, est = UNC_OK, skip;

        nl = ye_name(&r, &ni);
        if (!ye_is(&r, "=ybegin ") || nl < 0 || ye_tag(&r, " line=") < 0 ||
            (size = ye_num(&r, " size=", 0)) == YE_NONE) {
            k = ye_next_key(&r);          /* talk about yEnc, not yEnc */
            continue;
        }
        unc_entry_clear(&e);
        if (nl > 0) {
            unc_entry_set_name(&e, r.key + ni, (uint32_t)nl);
            if (r.kcut) e.name_truncated = 1;
        } else if (c->opt.name_hint && c->opt.name_hint_len) {
            unc_entry_set_name(&e, c->opt.name_hint, c->opt.name_hint_len);
        }
        /* The name as the header has it, to know this file's next part. */
        namelen = nl > UNC_NAME_MAX ? UNC_NAME_MAX : nl;
        for (nl = 0; nl < namelen; nl++) name[nl] = r.key[ni + nl];
        e.data_size = size;
        e.rsrc_size = 0;
        any = 1;

        sret = c->sink->begin_entry(c->sink->ctx, &e);
        if (sret < 0) { err = UNC_ERR_SINK; break; }
        skip = sret != 0 || c->opt.list_only;
        unc_fork_out(&r.out, c, UNC_FORK_DATA, !skip && !c->opt.test_only,
                     UNC_CK_CRC32, r.iobuf + UNC_IOBUF, UNC_IOBUF);
        r.out.crc32 = 0xFFFFFFFFu;

        /* Every block of this name, as they come. */
        for (;;) {
            uint32_t begin = 1, end = size, crc, at;
            int multi = ye_tag(&r, " part=") >= 0;
            if (multi) {
                k = ye_next_key(&r);
                if (k != 1 || !ye_is(&r, "=ypart ")) {
                    est = k < 0 ? k : UNC_ERR_CORRUPT;
                    break;
                }
                begin = ye_num(&r, " begin=", 0);
                end = ye_num(&r, " end=", 0);
                if (begin == YE_NONE || end == YE_NONE || begin == 0 ||
                    end < begin || end > size) {
                    est = UNC_ERR_CORRUPT;
                    break;
                }
            }
            at = ye_tell(&r);
            if (skip) {
                /* A listing reads nothing: the declared size is its. */
            } else if (begin - 1 == pos) {
                est = ye_data(&r, end - begin + 1, &crc);
                if (est == UNC_OK)
                    est = ye_trailer(&r, end - begin + 1, crc, multi);
                if (est != UNC_OK) break;
                if (!multi || filecrc == YE_NONE)
                    filecrc = ye_num(&r, " crc32=", 1);
                pos = end;
            } else if (begin - 1 > pos && nearly < YE_PARTS) {
                early[nearly].at = at;          /* read back below */
                early[nearly].begin = begin;
                early[nearly].end = end;
                nearly++;
            }   /* else a part already written, or one too many early */
            /* The next block: of this name, another name, or none. */
            do k = ye_next_key(&r); while (k == 1 && !ye_is(&r, "=ybegin "));
            if (k != 1) break;
            nl = ye_name(&r, &ni);
            if (nl > UNC_NAME_MAX) nl = UNC_NAME_MAX;
            if (nl == namelen && ye_num(&r, " size=", 0) == size) {
                int32_t j;
                for (j = 0; j < nl && r.key[ni + j] == name[j]; j++) ;
                if (j == nl) continue;
            }
            rescan = r.kat;
            break;
        }

        /* The parts that came early, in the order they fit. */
        while (est == UNC_OK && pos < size && !skip) {
            int i, found = -1;
            uint32_t crc, want;
            for (i = 0; i < nearly; i++)
                if (early[i].begin - 1 == pos) { found = i; break; }
            if (found < 0) { est = UNC_ERR_TRUNCATED; break; }  /* missing */
            want = early[found].end - early[found].begin + 1;
            est = ye_seek(&r, early[found].at);
            if (est == UNC_OK) est = ye_data(&r, want, &crc);
            if (est == UNC_OK) est = ye_trailer(&r, want, crc, 1);
            if (est == UNC_OK && filecrc == YE_NONE)
                filecrc = ye_num(&r, " crc32=", 1);
            pos = early[found].end;
            early[found].begin = 0;            /* used */
        }
        if (!skip) {
            if (unc_fork_flush(&r.out) != UNC_OK) est = UNC_ERR_SINK;
            else if (est == UNC_OK && pos != size) est = UNC_ERR_TRUNCATED;
            else if (est == UNC_OK && (r.over || (filecrc != YE_NONE &&
                     filecrc != ~r.out.crc32)))
                est = UNC_ERR_CRC;
        }
        if (sret == 0 && c->sink->end_entry(c->sink->ctx, est) < 0) {
            err = UNC_ERR_SINK;
            break;
        }
        if (unc_fatal(est)) { err = est; break; }
        if (k < 0) { err = k; break; }
        if (est != UNC_OK || rescan == YE_NONE) break;  /* end, or damage */
        err = ye_seek(&r, rescan);           /* the next name's header */
        k = err == UNC_OK ? ye_next_key(&r) : err;
    }
    if (k < 0 && err == UNC_OK && (!any || unc_fatal(k))) err = k;
    unc_free(c->al, early);
    if (!any && err == UNC_OK) return UNC_ERR_FORMAT;
    return err;
}
