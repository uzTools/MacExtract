/*
 * ss_alg.c — StuffIt SpaceSaver's methods 3 and 4, "Alg 3" and "Alg 4": the
 * two that start their window loaded with a preset dictionary (ss_dict.h,
 * 9.7 KB), moved out of fmt_spacesaver.c on 2026-12-19 into an image of
 * their own, so that a file of the "Original" compressors or a stored one
 * keeps neither (DECISIONS.md, *SpaceSaver's Alg 3 and Alg 4, an image of
 * their own*). The code is unchanged; its sources and its layout notes are
 * fmt_spacesaver.c's.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ss_state.h"
#include "ss_dict.h"

/* fmt_spacesaver.c includes this file, with the linkage `static`, wherever
 * it is not an image's: the resident control and the host stay one
 * translation unit, as they were before the split. */
#ifndef SS_ALG_LINKAGE
#define SS_ALG_LINKAGE
#endif

/* The window starts loaded with a preset dictionary, and that is not
 * optional: @0x280 copies the engine's 'PrAm' resource into the bytes
 * immediately BEFORE the first output byte, so a match at a short
 * distance reads Aladdin's table rather than anything in the file. The
 * encoder places it identically (`CMod 20` @0x93e), which is where that
 * reading was confirmed.
 *
 * Both tables are carried in ss_dict.h — they are Aladdin's, and NOTICE
 * says so — because without the exact bytes a file decodes to something
 * wrong rather than to nothing. The record's byte at +12 chooses; a
 * caller may override the choice with UncOptions.preset, which is how a
 * table this build does not have could still be used. */
static void ss_preset(SsState *s, const uint8_t *p, uint32_t len)
{
    uint32_t k;
    if (len > s->wsize) {
        p += len - s->wsize;
        len = s->wsize;
    }
    for (k = 0; k < len; k++)
        s->win[(s->wsize - len + k) & s->wmask] = p[k];
    s->wpos = 0;
    s->history = len;
}

/* ------------------------------------------------------------------ */
/* Method 4 — "Alg 4", `CMod 21` @0x15a                                */
/*                                                                     */
/* Three bytes of stream header, then that many blocks; each block is a */
/* 6-byte header and a bit stream, LSB first within each byte:          */
/*                                                                      */
/*   1        a literal follows in the next 8 bits              @0x47a  */
/*   0        a 5-bit length and a wbits-bit distance follow;   @0x48e  */
/*            the copy is 4 + length bytes long                 @0x4ae  */
/*                                                                      */
/* The window slides across the whole fork rather than resetting per    */
/* block: the reference compacts it at @0x438 and keeps decoding.       */
/* ------------------------------------------------------------------ */

SS_ALG_LINKAGE int unc_ss_alg4(SsState *s, const SsFork *f, uint8_t *iobuf,
                   uint32_t iocap)
{
    UncCtx *c = s->out.c;
    UncBufIn in;
    uint32_t nblocks, produced = 0, consumed = 3;
    int wbits, b, i;

    if (c->io->seek(c->io->ctx, f->off) < 0) return UNC_ERR_IO;
    unc_bufin_init(&in, c->io, &c->ps, iobuf, iocap);
    in.limit = f->clen;

    if (f->clen < 3) return UNC_ERR_TRUNCATED;
    nblocks = 0;
    for (i = 0; i < 2; i++) {                     /* u16, low byte first */
        if ((b = unc_bufin_next(&in)) < 0) return in.err;
        nblocks |= (uint32_t)b << (8 * i);
    }
    if ((b = unc_bufin_next(&in)) < 0) return in.err;
    wbits = b;
    if (wbits < 1 || wbits > SS_MAXWBITS) return UNC_ERR_UNSUPPORTED;

    s->wsize = 1u << wbits;
    s->wmask = s->wsize - 1u;
    s->win = (uint8_t *)unc_alloc(c->al, s->wsize);
    if (!s->win) return UNC_ERR_MEM;
    s->wpos = 0;
    s->history = 0;
    if (c->opt.preset && c->opt.preset_len)
        ss_preset(s, c->opt.preset, c->opt.preset_len);
    else if (f->pset == 0)
        ss_preset(s, ss_dict0, SS_DICT0_LEN);
    else if (f->pset == 1)
        ss_preset(s, ss_dict1, SS_DICT1_LEN);
    else
        /* A table this build does not have. Refusing is the only honest
         * answer: decoding with the wrong dictionary produces bytes
         * that look like a file and are not one. */
        return UNC_ERR_UNSUPPORTED;

    while (nblocks-- > 0) {
        uint32_t clen = 0, ulen = 0, endpos;
        UncBitIn bi;

        for (i = 0; i < 3; i++) {
            if ((b = unc_bufin_next(&in)) < 0) goto ioerr;
            clen |= (uint32_t)b << (8 * i);
        }
        for (i = 0; i < 3; i++) {
            if ((b = unc_bufin_next(&in)) < 0) goto ioerr;
            ulen |= (uint32_t)b << (8 * i);
        }
        consumed += 6;
        /* @0x4e8 subtracts clen from the byte count it holds STARTING
         * at the block header, so the six bytes above are part of it. */
        if (clen < 6u) return UNC_ERR_CORRUPT;
        if (clen - 6u > f->clen - consumed) return UNC_ERR_CORRUPT;
        if (ulen > f->ulen - produced) return UNC_ERR_CORRUPT;
        endpos = produced + ulen;

        unc_bitin_init_le(&bi, &in);
        while (produced < endpos) {
            int32_t v;
            uint32_t dist, n;

            if ((v = unc_bitin_bit(&bi)) < 0) { in.err = bi.err; goto ioerr; }
            if (v) {
                if ((v = unc_bitin_bits_le(&bi, 8)) < 0) { in.err = bi.err; goto ioerr; }
                if ((v = ss_emit(s, (uint8_t)v)) != UNC_OK) return v;
                produced++;
                continue;
            }
            if ((v = unc_bitin_bits_le(&bi, 5)) < 0) { in.err = bi.err; goto ioerr; }
            n = (uint32_t)v + 4u;                 /* @0x4ae: four, then L */
            if ((v = unc_bitin_bits_le(&bi, wbits)) < 0) { in.err = bi.err; goto ioerr; }
            dist = (uint32_t)v;
            if (dist == 0 || dist > s->history) return UNC_ERR_CORRUPT;
            if (n > endpos - produced) return UNC_ERR_CORRUPT;
            while (n-- > 0) {
                uint8_t byte = s->win[(s->wpos + s->wsize - dist) & s->wmask];
                int e = ss_emit(s, byte);
                if (e != UNC_OK) return e;
                produced++;
            }
        }
        /* Whatever bits are left over belong to the block's padding;
         * the next block starts at a byte boundary clen bytes on. */
        consumed += clen - 6u;
        if (c->io->seek(c->io->ctx, f->off + consumed) < 0) return UNC_ERR_IO;
        unc_bufin_init(&in, c->io, &c->ps, iobuf, iocap);
        in.limit = f->clen - consumed;
    }
    if (produced != f->ulen) return UNC_ERR_CORRUPT;
    return unc_fork_flush(&s->out);

ioerr:
    return in.err != UNC_OK ? in.err : UNC_ERR_TRUNCATED;
}

/* ------------------------------------------------------------------ */
/* Method 3 — "Alg 3", `CMod 11` @0x1134                               */
/*                                                                     */
/* The framing is method 4's: a 16-bit block count and a width byte,   */
/* then blocks of a 6-byte header (compressed and uncompressed length, */
/* both 24-bit little-endian). The codec is not: it is an LZ77 whose   */
/* literals and lengths share a 308-symbol Huffman alphabet and whose  */
/* distances use a second of `4 * wbits + 3`, both read LSB-first. A   */
/* symbol below 256 is a literal; above it selects a length from a base*/
/* table plus extra bits (@0x15d4), a distance symbol follows the same */
/* way, and the copy is `4 + length` bytes (@0x16fc copies four before */
/* it counts).                                                         */
/*                                                                     */
/* Both base tables are rules rather than data, built by the module's  */
/* own init (@0x1a04 and @0x1aa0):                                     */
/*                                                                     */
/*     length   extra[i] = i < 4 ? 0 : (i - 4) >> 2, base from 0       */
/*     distance extra[i] = i < 3 ? 0 : (i - 3) >> 2, base from 1       */
/* ------------------------------------------------------------------ */

#define SS_A3_LITS   308u
#define SS_A3_LENS   52u               /* 308 - 256                    */
#define SS_A3_MAXD   67u               /* 4 * 16 + 3, the widest       */
#define SS_A3_MAXLEN 24                /* code lengths past this: refused */
#define SS_A3_META   32u               /* the biggest meta alphabet    */
#define SS_A3_DEPTH  4                 /* meta levels this will follow */
#define SS_A3_QSTACK 32

typedef struct SsHuff {
    uint16_t *sym;                     /* symbols in assignment order  */
    uint16_t  count[SS_A3_MAXLEN + 2];
    uint32_t  first[SS_A3_MAXLEN + 2];
    uint16_t  index[SS_A3_MAXLEN + 2];
    int       maxlen;
} SsHuff;

/* The sort that decides the code assignment, and it has to be THIS
 * sort: @0x15a is a Hoare partition on the code lengths, pivoting on
 * the first element and recursing into the smaller half, and it is not
 * stable — so which symbol gets which code among equal lengths is
 * whatever this partitioning leaves behind. Both sides of the format
 * run the same routine, so it is self-consistent; a decoder that sorts
 * differently decodes a different file. Recursion is not allowed here
 * (CLAUDE.md), so the smaller half goes on an explicit stack. */
static int ss_a3_sort(uint8_t *len, uint16_t *idx, uint32_t n)
{
    uint32_t stack[SS_A3_QSTACK][2];
    int sp = 0;
    uint32_t lo = 0, hi = n;
    for (;;) {
        while (hi - lo - 1u > 0u && hi > lo) {
            uint32_t i = lo, j = hi, k;
            for (;;) {
                uint8_t pivot = len[lo];
                do { i++; } while (i < hi && pivot > len[i]);
                do { j--; } while (j > lo && len[j] > len[lo]);
                if (j <= i) break;
                { uint8_t t = len[i]; len[i] = len[j]; len[j] = t; }
                { uint16_t t = idx[i]; idx[i] = idx[j]; idx[j] = t; }
            }
            if (lo == j) { lo++; continue; }
            { uint8_t t = len[lo]; len[lo] = len[j]; len[j] = t; }
            { uint16_t t = idx[lo]; idx[lo] = idx[j]; idx[j] = t; }
            k = j + 1u;
            if (sp >= SS_A3_QSTACK) return UNC_ERR_UNSUPPORTED;
            if ((hi - k) < (j - lo)) {          /* @0x236 */
                stack[sp][0] = lo; stack[sp][1] = j; sp++;
                lo = k;
            } else {
                stack[sp][0] = k; stack[sp][1] = hi; sp++;
                hi = j;
            }
        }
        if (sp == 0) return UNC_OK;
        sp--;
        lo = stack[sp][0];
        hi = stack[sp][1];
    }
}

/* Lengths -> a canonical decoder. @0x27c assigns codes in the sorted
 * order above, skipping zero lengths, and bit-REVERSES each one
 * (@0x324) because the stream is read LSB first; reading a bit at a
 * time into the low end of an accumulator undoes exactly that, so what
 * is kept here is the ordinary count/first-code pair per length. */
static int ss_a3_build(SsHuff *h, uint8_t *len, uint16_t *idx,
                       const uint8_t *lengths, uint32_t n)
{
    uint32_t i, code, at;
    int L, e;
    for (i = 0; i < n; i++) { len[i] = lengths[i]; idx[i] = (uint16_t)i; }
    if ((e = ss_a3_sort(len, idx, n)) != UNC_OK) return e;
    for (L = 0; L <= SS_A3_MAXLEN + 1; L++) h->count[L] = 0;
    h->maxlen = 0;
    for (i = 0; i < n; i++) {
        if (len[i] == 0) continue;
        if (len[i] > SS_A3_MAXLEN) return UNC_ERR_UNSUPPORTED;
        h->count[len[i]]++;
        if (len[i] > h->maxlen) h->maxlen = len[i];
    }
    at = 0;
    for (i = 0; i < n; i++)
        if (len[i] != 0) h->sym[at++] = idx[i];
    code = 0; at = 0;
    for (L = 1; L <= h->maxlen; L++) {
        h->first[L] = code;
        h->index[L] = (uint16_t)at;
        at += h->count[L];
        code = (code + h->count[L]) << 1;
        /* A code that would not fit its own length is a corrupt table,
         * not something to keep decoding with.
         *
         * This IS unc_canon_build_ext's Kraft check, spelled in terms of
         * the `code` this loop already carries: code is exactly twice
         * that function's `space` at every length, so `code > 1<<(L+1)`
         * and `space > 1<<L` are one predicate. Written down because the
         * two spellings were read as two tests once, and filed as a gap
         * that did not exist (BLOCKERS.md, withdrawn claims). */
        if (code > (1u << (L + 1))) return UNC_ERR_CORRUPT;
    }
    return UNC_OK;
}

static int32_t ss_a3_sym(UncBitIn *bi, const SsHuff *h)
{
    uint32_t code = 0;
    int L;
    for (L = 1; L <= h->maxlen; L++) {
        int bit = unc_bitin_bit(bi);
        if (bit < 0) return -1;
        code = (code << 1) | (uint32_t)bit;
        if (h->count[L] != 0 && code >= h->first[L] &&
            code - h->first[L] < h->count[L])
            return (int32_t)h->sym[h->index[L] + (code - h->first[L])];
    }
    return -2;
}

/* The code lengths themselves, @0xe26 — a control byte, then symbols.
 *
 *   bit 6      the symbols are Huffman-coded, by this same routine
 *              called on an alphabet of its own
 *   bits 1..2  the raw symbol's width, 2..5 bits
 *   bits 3..5  what to add to a plain symbol, 1..8
 *   bit 0      the top-but-one symbol means "length 0"
 *
 * and the top symbol means "repeat the previous length, 3 + the next
 * symbol times". Each level ends on a byte boundary, and a level's
 * child sits between its control byte and its symbols — so the whole
 * thing reads forwards, which is what lets the recursion the module
 * uses become a descent and an unwind here. */
typedef struct SsA3Meta {
    uint8_t  lengths[SS_A3_META];
    uint16_t symbuf[SS_A3_META];
    uint8_t  sortlen[SS_A3_META];
    uint16_t sortidx[SS_A3_META];
    SsHuff   huff;
    uint32_t nsyms;
    unsigned width, add, mask;
    int      escape, meta;
} SsA3Meta;

typedef struct SsA3 {
    SsA3Meta meta[SS_A3_DEPTH + 1];
    SsHuff   lit, dist;
    uint16_t symbuf[SS_A3_LITS], sortidx[SS_A3_LITS];
    uint16_t dsym[SS_A3_MAXD], dsortidx[SS_A3_MAXD];
    uint16_t lbase[SS_A3_LENS], dbase[SS_A3_MAXD];
    uint8_t  litlen[SS_A3_LITS], sortlen[SS_A3_LITS];
    uint8_t  distlen[SS_A3_MAXD], dsortlen[SS_A3_MAXD];
    uint8_t  lext[SS_A3_LENS], dext[SS_A3_MAXD];
} SsA3;

static int ss_a3_lengths(SsState *s, UncBitIn *bi, uint8_t *out, uint32_t n)
{
    SsA3Meta *lv = s->a3->meta;
    int d = 0, e;
    uint32_t k;

    for (;;) {                                    /* the descent */
        int32_t c = unc_bitin_bits_le(bi, 8);
        if (c < 0) return bi->err ? bi->err : UNC_ERR_TRUNCATED;
        lv[d].add    = (unsigned)(((c >> 3) & 7) + 1);
        lv[d].width  = (unsigned)(((c >> 1) & 3) + 2);
        lv[d].mask   = (1u << lv[d].width) - 1u;
        lv[d].meta   = (c & 0x40) != 0;
        lv[d].escape = (c & 1) ? (int)lv[d].mask - 1 : -1;
        lv[d].nsyms  = d == 0 ? n : lv[d - 1].mask + 1u;
        if (!lv[d].meta) break;
        if (++d >= SS_A3_DEPTH) return UNC_ERR_UNSUPPORTED;
    }

    for (; d >= 0; d--) {                         /* and the unwind */
        uint8_t *dst = d == 0 ? out : lv[d].lengths;
        uint32_t want = lv[d].nsyms, at = 0;
        if (d != 0 && want > SS_A3_META) return UNC_ERR_CORRUPT;
        while (at < want) {
            int32_t sym;
            if (lv[d].meta) {
                sym = ss_a3_sym(bi, &lv[d + 1].huff);
                if (sym == -1) return bi->err ? bi->err : UNC_ERR_TRUNCATED;
                if (sym < 0) return UNC_ERR_CORRUPT;
            } else {
                sym = unc_bitin_bits_le(bi, (int)lv[d].width);
                if (sym < 0) return bi->err ? bi->err : UNC_ERR_TRUNCATED;
            }
            if (sym == lv[d].escape) {
                dst[at++] = 0;
            } else if ((unsigned)sym == lv[d].mask) {
                int32_t rep;
                if (lv[d].meta) {
                    rep = ss_a3_sym(bi, &lv[d + 1].huff);
                    if (rep == -1) return bi->err ? bi->err : UNC_ERR_TRUNCATED;
                    if (rep < 0) return UNC_ERR_CORRUPT;
                } else {
                    rep = unc_bitin_bits_le(bi, (int)lv[d].width);
                    if (rep < 0) return bi->err ? bi->err : UNC_ERR_TRUNCATED;
                }
                if (at == 0) return UNC_ERR_CORRUPT;
                for (k = 0; k < (uint32_t)rep + 3u; k++) {
                    if (at >= want) return UNC_ERR_CORRUPT;
                    dst[at] = dst[at - 1];
                    at++;
                }
            } else {
                dst[at++] = (uint8_t)((unsigned)sym + lv[d].add);
            }
        }
        unc_bitin_align(bi);                      /* @0x1126 rounds up */
        if (d != 0) {
            lv[d].huff.sym = lv[d].symbuf;
            if ((e = ss_a3_build(&lv[d].huff, lv[d].sortlen, lv[d].sortidx,
                                 lv[d].lengths, want)) != UNC_OK)
                return e;
        }
    }
    return UNC_OK;
}

SS_ALG_LINKAGE int unc_ss_alg3(SsState *s, const SsFork *f, uint8_t *iobuf,
                   uint32_t iocap)
{
    UncCtx *c = s->out.c;
    UncBufIn in;
    UncBitIn bi;
    uint32_t nblocks, produced = 0, consumed = 3;
    SsA3 *w;
    uint32_t ndist, i, v;
    int wbits, b, e;

    if (c->io->seek(c->io->ctx, f->off) < 0) return UNC_ERR_IO;
    unc_bufin_init(&in, c->io, &c->ps, iobuf, iocap);
    in.limit = f->clen;

    if (f->clen < 3) return UNC_ERR_TRUNCATED;
    nblocks = 0;
    for (i = 0; i < 2; i++) {
        if ((b = unc_bufin_next(&in)) < 0) return in.err;
        nblocks |= (uint32_t)b << (8 * i);
    }
    if ((b = unc_bufin_next(&in)) < 0) return in.err;
    wbits = b;
    if (wbits < 1 || wbits > SS_MAXWBITS) return UNC_ERR_UNSUPPORTED;
    ndist = 4u * (uint32_t)wbits + 3u;
    if (ndist > SS_A3_MAXD) return UNC_ERR_UNSUPPORTED;

    /* Everything this codec needs is one allocation: a 68000 has 4 KB of
     * call depth to spend for the whole engine (CLAUDE.md), and the
     * tables here would eat a quarter of it on the stack. */
    s->a3 = (SsA3 *)unc_alloc(c->al, (uint32_t)sizeof(SsA3));
    if (!s->a3) return UNC_ERR_MEM;
    w = s->a3;

    /* The two base tables, as the module's init computes them. */
    v = 0;
    for (i = 0; i < SS_A3_LENS; i++) {
        w->lext[i] = (uint8_t)(i < 4 ? 0 : (i - 4) >> 2);
        w->lbase[i] = (uint16_t)v;
        v += 1u << w->lext[i];
    }
    v = 1;
    for (i = 0; i < ndist; i++) {
        w->dext[i] = (uint8_t)(i < 3 ? 0 : (i - 3) >> 2);
        w->dbase[i] = (uint16_t)(v > 0xFFFFu ? 0xFFFFu : v);
        v += 1u << w->dext[i];
    }

    s->wsize = 1u << wbits;
    s->wmask = s->wsize - 1u;
    s->win = (uint8_t *)unc_alloc(c->al, s->wsize);
    if (!s->win) return UNC_ERR_MEM;
    s->wpos = 0;
    s->history = 0;
    if (c->opt.preset && c->opt.preset_len)
        ss_preset(s, c->opt.preset, c->opt.preset_len);
    else if (f->pset == 0)
        ss_preset(s, ss_dict0, SS_DICT0_LEN);
    else if (f->pset == 1)
        ss_preset(s, ss_dict1, SS_DICT1_LEN);
    else
        return UNC_ERR_UNSUPPORTED;

    while (nblocks-- > 0) {
        uint32_t clen = 0, ulen = 0, endpos;

        for (i = 0; i < 3; i++) {
            if ((b = unc_bufin_next(&in)) < 0) goto ioerr;
            clen |= (uint32_t)b << (8 * i);
        }
        for (i = 0; i < 3; i++) {
            if ((b = unc_bufin_next(&in)) < 0) goto ioerr;
            ulen |= (uint32_t)b << (8 * i);
        }
        consumed += 6;
        if (clen < 6u) return UNC_ERR_CORRUPT;
        if (clen - 6u > f->clen - consumed) return UNC_ERR_CORRUPT;
        if (ulen > f->ulen - produced) return UNC_ERR_CORRUPT;
        endpos = produced + ulen;

        unc_bitin_init_le(&bi, &in);
        if ((e = ss_a3_lengths(s, &bi, w->litlen, SS_A3_LITS)) != UNC_OK)
            return e;
        w->lit.sym = w->symbuf;
        if ((e = ss_a3_build(&w->lit, w->sortlen, w->sortidx, w->litlen,
                             SS_A3_LITS)) != UNC_OK)
            return e;
        if ((e = ss_a3_lengths(s, &bi, w->distlen, ndist)) != UNC_OK)
            return e;
        w->dist.sym = w->dsym;
        if ((e = ss_a3_build(&w->dist, w->dsortlen, w->dsortidx, w->distlen,
                             ndist)) != UNC_OK)
            return e;

        while (produced < endpos) {
            int32_t sym = ss_a3_sym(&bi, &w->lit);
            uint32_t n, d;
            int32_t k;

            if (sym == -1) { in.err = bi.err; goto ioerr; }
            if (sym < 0) return UNC_ERR_CORRUPT;
            if (sym < 256) {
                if ((e = ss_emit(s, (uint8_t)sym)) != UNC_OK) return e;
                produced++;
                continue;
            }
            sym -= 256;
            n = w->lbase[sym];
            if (w->lext[sym]) {
                if ((k = unc_bitin_bits_le(&bi, w->lext[sym])) < 0)
                    { in.err = bi.err; goto ioerr; }
                n += (uint32_t)k;
            }
            n += 4u;                                  /* @0x16fc */
            if ((sym = ss_a3_sym(&bi, &w->dist)) == -1) { in.err = bi.err; goto ioerr; }
            if (sym < 0 || (uint32_t)sym >= ndist) return UNC_ERR_CORRUPT;
            d = w->dbase[sym];
            if (w->dext[sym]) {
                if ((k = unc_bitin_bits_le(&bi, w->dext[sym])) < 0)
                    { in.err = bi.err; goto ioerr; }
                d += (uint32_t)k;
            }
            if (d == 0 || d > s->history) return UNC_ERR_CORRUPT;
            if (n > endpos - produced) return UNC_ERR_CORRUPT;
            while (n-- > 0) {
                uint8_t byte = s->win[(s->wpos + s->wsize - d) & s->wmask];
                if ((e = ss_emit(s, byte)) != UNC_OK) return e;
                produced++;
            }
        }
        consumed += clen - 6u;
        if (c->io->seek(c->io->ctx, f->off + consumed) < 0) return UNC_ERR_IO;
        unc_bufin_init(&in, c->io, &c->ps, iobuf, iocap);
        in.limit = f->clen - consumed;
    }
    if (produced != f->ulen) return UNC_ERR_CORRUPT;
    return unc_fork_flush(&s->out);

ioerr:
    return in.err != UNC_OK ? in.err : UNC_ERR_TRUNCATED;
}
