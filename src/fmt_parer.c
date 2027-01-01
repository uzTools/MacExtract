/*
 * fmt_parer.c — The Parer 1.5 (Micro Technologies, 1986): a pared file
 * (type 'MTIS') and a library of them ('MTIL'), creator 'MTI1'. All of
 * either is in the data fork.
 *
 * A pared file:
 *   +0    64   the banner, "This file must be converted with ..."
 *   +64   Str63 the original's name
 *   +128  16   its FInfo, of which the program restores the first ten
 *              bytes: type, creator, flags; the position after them
 *              is kept all the same, and stated here
 *   +144  512  256 words, one a byte value: its rank by frequency from 1,
 *              or 0 where the byte does not occur
 *   +656  u32  how many symbols the code stream holds
 *   +660  ...  one code a symbol, that of its rank in a FIXED prefix code;
 *              a code goes out from its high bit, into each byte from the
 *              low bit up
 *
 * The symbols are the two fork lengths (data, resource; u32 each), then
 * the data fork and the resource fork, run-length encoded one after the
 * other: n < 0x80 and n literal bytes, or 0x80 | n and one byte to repeat
 * n times. A run never crosses from one fork into the other: the writer
 * flushes at the end of each.
 *
 * A library is a u32 count and that many entries, each a u32 length and a
 * pared file of that length.
 *
 * Neither holds a checksum. What can be told is told: a code with no
 * symbol, a run past its fork, symbols left over or missing.
 *
 * The version BEFORE 1.5 is not read (OPEN_ITEMS.md, *Out by the brief*).
 * 1.5 still opens its files, which it tells by an 'E' at byte 37, and
 * brings back their data fork alone; tools/synth_parer.py has their layout.
 *
 * Source: The Parer 1.5's own 68000 code, `CODE` 1, fetched and never
 * committed; the offsets are into that resource:
 *   @0x0a0c..0x0aa0  the header's writes, in order
 *   @0x0b1c..0x0bce  a symbol to its code, and the bits into bytes
 *   @0x1214..0x1436  the same undone
 *   @0x3fac, @0x43ac the code's 256 words and lengths (par_runs below)
 *   @0x1ea6, @0x1fe6 the runs, written and read
 *   @0x14e8, @0x1568 the two lengths and the two forks' turns
 *   @0x2dc8, @0x0eac a library's entry, written and read
 * tools/synth_parer.py is a second reading of the same code, and a writer.
 *
 * Harness: tests/harness/run_parer.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_parer_priv.h"

#define PAR_LUTBITS 10          /* the longest code */
#define PAR_OUT     2048u

typedef struct ParWork {
    UncBufIn in;
    uint32_t acc;               /* bits read and not used, the next lowest */
    uint32_t left;              /* symbols the stream still owes */
    int      nbits;             /* how many of them, */
    int      pad;               /* and how many of those are past the end */
    int      nsym;              /* byte values that occur */
    int      err;
    uint16_t lut[1u << PAR_LUTBITS];    /* length << 8 | rank */
    uint8_t  order[256];        /* rank to byte value */
    uint8_t  hdr[PAR_HDR];
    uint8_t  out[PAR_OUT];
    uint8_t  iobuf[UNC_IOBUF];
} ParWork;

/* The fixed code, in rank order: rows of consecutive codes of one length.
 * Source: The Parer 1.5, CODE 1 @0x3fac and @0x43ac. */
static const struct { uint16_t first; uint8_t bits, count; } par_runs[] = {
    { 0x002, 3, 1 },  { 0x006, 4, 2 },  { 0x010, 5, 4 },
    { 0x028, 6, 8 },  { 0x060, 7, 12 }, { 0x0D8, 8, 29 },
    { 0x1EA, 9, 22 }, { 0x000, 9, 78 }, { 0x09C, 10, 100 }
};

/* Every index whose low bits are a code, as the stream presents them. */
static void par_build_lut(ParWork *w)
{
    int r, k, rank = 0;
    for (r = 0; r < (int)(sizeof par_runs / sizeof par_runs[0]); r++) {
        int bits = par_runs[r].bits;
        for (k = 0; k < par_runs[r].count; k++, rank++) {
            uint16_t code = (uint16_t)(par_runs[r].first + k);
            uint16_t at = 0;
            int i;
            for (i = 0; i < bits; i++) {
                at = (uint16_t)(at << 1 | (code & 1));
                code >>= 1;
            }
            for (; at < (1u << PAR_LUTBITS); at = (uint16_t)(at + (1u << bits)))
                w->lut[at] = (uint16_t)(bits << 8 | rank);
        }
    }
}

/* The header's rank table, inverted. 0 if it is not one: the ranks in use
 * are 1 to however many byte values occur, each once. */
static int par_order(ParWork *w)
{
    const uint8_t *t = w->hdr + 144;
    uint16_t top = 0;
    uint8_t seen[32];
    int c;
    w->nsym = 0;
    for (c = 0; c < 32; c++) seen[c] = 0;
    for (c = 0; c < 256; c++, t += 2) {
        uint16_t r = unc_get_u16be(t);
        uint8_t bit;
        if (r == 0) continue;
        if (r > 256) return 0;
        if (r > top) top = r;
        r--;
        bit = (uint8_t)(1u << (r & 7));
        if (seen[r >> 3] & bit) return 0;
        seen[r >> 3] |= bit;
        w->order[r] = (uint8_t)c;
        w->nsym++;
    }
    return top == w->nsym;
}

/* The next symbol, or -1 with w->err set. */
static int par_sym(ParWork *w)
{
    uint16_t e;
    int n;
    if (w->left == 0) { w->err = UNC_ERR_CORRUPT; return -1; }
    while (w->nbits < PAR_LUTBITS) {
        int b = unc_bufin_next(&w->in);
        if (b < 0) {
            /* The last code may end short of ten bits: zeros after it,
             * which are an error only if a code is made of them. */
            if (w->in.err != UNC_ERR_TRUNCATED) {
                w->err = w->in.err;
                return -1;
            }
            w->pad += 8;
        } else {
            w->acc |= (uint32_t)b << w->nbits;
        }
        w->nbits += 8;
    }
    e = w->lut[w->acc & ((1u << PAR_LUTBITS) - 1u)];
    n = e >> 8;
    w->acc >>= n;
    w->nbits -= n;
    if (w->nbits < w->pad) { w->err = UNC_ERR_TRUNCATED; return -1; }
    e &= 0xFF;
    if (e >= w->nsym) { w->err = UNC_ERR_CORRUPT; return -1; }
    w->left--;
    return w->order[e];
}

static int par_u32(ParWork *w, uint32_t *v)
{
    int i;
    *v = 0;
    for (i = 0; i < 4; i++) {
        int b = par_sym(w);
        if (b < 0) return w->err;
        *v = *v << 8 | (uint32_t)b;
    }
    return UNC_OK;
}

static int par_fork(UncCtx *c, ParWork *w, UncFork fork, uint32_t want)
{
    uint32_t have = 0;
    while (want > 0 || have > 0) {
        int ctl, b = 0, n;
        if (want == 0 || have > PAR_OUT - 127u) {
            if (!c->opt.test_only &&
                c->sink->write(c->sink->ctx, fork, w->out, (int32_t)have) < 0)
                return UNC_ERR_SINK;
            have = 0;
            continue;
        }
        ctl = par_sym(w);
        if (ctl < 0) return w->err;
        n = ctl & 0x7F;
        if (n == 0 || (uint32_t)n > want) return UNC_ERR_CORRUPT;
        want -= (uint32_t)n;
        if (ctl & 0x80) {
            b = par_sym(w);
            if (b < 0) return w->err;
            while (n-- > 0) w->out[have++] = (uint8_t)b;
        } else {
            while (n-- > 0) {
                b = par_sym(w);
                if (b < 0) return w->err;
                w->out[have++] = (uint8_t)b;
            }
        }
    }
    return UNC_OK;
}

/* Fork lengths the symbols left could not make: two symbols are 127 bytes
 * at the most. */
static int par_fits(uint32_t dlen, uint32_t rlen, uint32_t left)
{
    uint32_t d = dlen / 127u, r = rlen / 127u;
    return d <= left && r <= left - d && 2u * (d + r) <= left;
}

/* Read the pared file of `len` bytes at `pos` up to its forks. The entry
 * is filled in as far as the file says. */
static int par_open(UncCtx *c, ParWork *w, unc_off_t pos, uint32_t len,
                    UncEntryInfo *e)
{
    const uint8_t *h = w->hdr;
    uint32_t dlen, rlen;
    int err, k, old;

    if (len < PAR_HDR) return UNC_ERR_TRUNCATED;
    err = unc_read_at(c->io, pos, w->hdr, (int32_t)PAR_HDR);
    if (err != UNC_OK) return err;
    err = unc_progress_add(&c->ps, PAR_HDR);
    if (err != UNC_OK) return err;
    /* A library takes a file of the version before as it is: one byte tells
     * it, and the name and FInfo are 12 bytes nearer. It can be named, not
     * read. Source: The Parer 1.5, CODE 1 @0x0f98, @0x2100..0x214e. */
    old = !unc_parer_mark(h);
    if (old) {
        if (h[37] != 'E') return UNC_ERR_CORRUPT;
        h -= 12;
    }
    unc_entry_set_name(e, h + 65, h[64] > 63 ? 63u : h[64]);
    e->type = unc_get_u32be(h + 128);
    e->creator = unc_get_u32be(h + 132);
    e->finder_flags = unc_get_u16be(h + 136);
    for (k = 0; k < 14; k++) e->finder_info[k] = h[128 + k];
    e->meta = UNC_META_FINFO;
    if (old) return UNC_ERR_UNSUPPORTED;

    if (!par_order(w)) return UNC_ERR_CORRUPT;
    w->left = unc_get_u32be(w->hdr + 656);
    unc_bufin_init(&w->in, c->io, &c->ps, w->iobuf, UNC_IOBUF);
    w->in.limit = len - PAR_HDR;
    w->acc = 0;
    w->nbits = w->pad = 0;
    w->err = UNC_OK;
    err = par_u32(w, &dlen);
    if (err == UNC_OK) err = par_u32(w, &rlen);
    if (err != UNC_OK) return err;
    if (!par_fits(dlen, rlen, w->left)) return UNC_ERR_CORRUPT;
    e->data_size = dlen;
    e->rsrc_size = rlen;
    return UNC_OK;
}

int unc_parer_extract(UncCtx *c)
{
    uint32_t count = 1, i, size = unc_io_size32(c->io);
    unc_off_t pos = 0;
    int err = UNC_OK, library;
    ParWork *w = (ParWork *)unc_alloc(c->al, (uint32_t)sizeof *w);

    if (!w) return UNC_ERR_MEM;
    if (unc_read_at(c->io, 0, w->hdr, PAR_MARK) != UNC_OK) {
        err = UNC_ERR_FORMAT;
        goto out;
    }
    library = !unc_parer_mark(w->hdr);
    if (library) {
        if (unc_read_at(c->io, 8, w->hdr + 8, PAR_MARK) != UNC_OK ||
            !unc_parer_mark(w->hdr + 8)) {
            err = UNC_ERR_FORMAT;
            goto out;
        }
        count = unc_get_u32be(w->hdr);
        pos = 4;
    }
    par_build_lut(w);

    for (i = 0; i < count; i++) {
        UncEntryInfo e;
        uint32_t len = size;
        int est, sret;

        if (library) {
            err = unc_read_at(c->io, pos, w->hdr, 4);
            if (err != UNC_OK) break;
            len = unc_get_u32be(w->hdr);
            pos += 4;
            if (len > UNC_MAC_MAX) { err = UNC_ERR_CORRUPT; break; }
        }
        unc_entry_clear(&e);
        est = par_open(c, w, pos, len, &e);
        if (unc_fatal(est)) { err = est; break; }
        sret = c->sink->begin_entry(c->sink->ctx, &e);
        if (sret < 0) { err = UNC_ERR_SINK; break; }
        if (sret == 0) {
            if (est == UNC_OK && !c->opt.list_only) {
                est = par_fork(c, w, UNC_FORK_DATA, e.data_size);
                if (est == UNC_OK)
                    est = par_fork(c, w, UNC_FORK_RSRC, e.rsrc_size);
                if (est == UNC_OK && w->left != 0) est = UNC_ERR_CORRUPT;
            }
            if (c->sink->end_entry(c->sink->ctx, est) < 0) {
                err = UNC_ERR_SINK;
                break;
            }
            if (unc_fatal(est)) { err = est; break; }
        }
        if (!library) break;
        pos += len;
        /* The entry's whole length counts, read or not. */
        c->ps.done = (uint32_t)pos;
    }

out:
    unc_free(c->al, w);
    return err;
}
