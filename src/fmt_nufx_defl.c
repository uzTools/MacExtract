/*
 * fmt_nufx_defl.c — deflate, the sixth thread format of NuFX (NufxLib's own
 * addition, not the standard's), an image of its own with bzip2
 * (fmt_nufx_bz2.c) since 2026-12-19: a ShrinkIt archive of LZW threads, which
 * is all but a test's, keeps neither (DECISIONS.md, *ShrinkIt's deflate and
 * bzip2, an image of their own*). Moved from fmt_nufx.c with its tables
 * unchanged; the two bytes of the zlib header are read by the caller, which
 * counts them against the thread's length, and the output goes through the
 * caller's `emit`, as bzip2's does.
 *
 * Zip's method 9, Deflate64, is the same decoder without that header
 * (DECISIONS.md 2026-12-31, *two zip methods ShrinkIt had already paid for*).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

/* Source: Deflate.c, Nu_ExpandDeflate: zlib's inflateInit, so the thread is
 * a zlib stream (RFC 1950: method 8 in the low nibble of the first byte,
 * the pair a multiple of 31, no preset dictionary; its Adler-32 is not read)
 * round a deflate stream (reference/notes/rfc1951.txt, and puff.c, which
 * the engine's canonical-Huffman reader already cites). This is not
 * unc_inflate_raw: that is zlib, 21 KB of an image, and this is the codes
 * the shared bit reader and canonical coder have already, in the 14 KB a 400 KB floppy had left. */
#define NF_WIN 32768u
#define NF_WIN64 65536u

typedef struct NfInfl {
    int (*emit)(void *ctx, const uint8_t *p, int32_t n);
    void *ctx;
    uint8_t *stage;
    uint32_t cap;
    UncCanon lit, dist;
    UncBitIn bi;
    uint32_t pos, total;
    uint32_t n;                    /* staged */
    uint32_t mask;                 /* the window's size less one */
    int      wide;                 /* Deflate64: its two more distances, or 0 */
    uint8_t  win[1];               /* as long as `mask` says */
} NfInfl;

static int nf_ipush(NfInfl *z, uint8_t b)
{
    uint8_t *st = z->stage;
    if (z->pos >= z->total) return UNC_ERR_CORRUPT;
    z->win[z->pos++ & z->mask] = b;
    st[z->n++] = b;
    if (z->n == z->cap) {
        int err = z->emit(z->ctx, st, (int32_t)z->n);
        z->n = 0;
        return err;
    }
    return UNC_OK;
}

/* RFC 1951 3.2.5: the length and distance codes' bases and extra bits. The
 * last two distances are Deflate64's, which also reads the last length as 3
 * and 16 extra bits. Source: reference/deark/src/fmtutil-lzh.c, the
 * `is_deflate64` cases of its two code tables. */
static const uint16_t nf_lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17,
    19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t nf_lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2,
    2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t nf_dbase[32] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49,
    65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
    8193, 12289, 16385, 24577, 32769, 49153 };
static const uint8_t nf_dext[32] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5,
    6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13, 14, 14 };

/* The symbols of one block's codes. */
static int nf_icodes(NfInfl *z)
{
    for (;;) {
        int sym = unc_canon_decode(&z->lit, &z->bi);
        if (sym < 0) return z->bi.err != UNC_OK ? z->bi.err : UNC_ERR_CORRUPT;
        if (sym < 256) {
            int err = nf_ipush(z, (uint8_t)sym);
            if (err != UNC_OK) return err;
        } else if (sym == 256) {
            return UNC_OK;
        } else {
            int32_t x;
            int ds;
            uint32_t len, dist, i;
            sym -= 257;
            if (sym >= 29) return UNC_ERR_CORRUPT;
            len = nf_lbase[sym];
            i = nf_lext[sym];
            if (z->wide && sym == 28) { len = 3; i = 16; }
            x = unc_bitin_bits_le(&z->bi, (int)i);
            if (x < 0) return z->bi.err;
            len += (uint32_t)x;
            ds = unc_canon_decode(&z->dist, &z->bi);
            if (ds < 0 || ds >= 30 + z->wide) return UNC_ERR_CORRUPT;
            x = unc_bitin_bits_le(&z->bi, nf_dext[ds]);
            if (x < 0) return z->bi.err;
            dist = nf_dbase[ds] + (uint32_t)x;
            if (dist > z->pos) return UNC_ERR_CORRUPT;
            for (i = 0; i < len; i++) {
                int err = nf_ipush(z, z->win[(z->pos - dist) & z->mask]);
                if (err != UNC_OK) return err;
            }
        }
    }
}

/* puff.c, dynamic(): the code lengths' own code, then the two. */
static int nf_idynamic(NfInfl *z)
{
    static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4,
                                       12, 3, 13, 2, 14, 1, 15 };
    uint8_t lens[320];
    int32_t nlen, ndist, ncode, i, v;
    int err;

    nlen = unc_bitin_bits_le(&z->bi, 5);
    ndist = unc_bitin_bits_le(&z->bi, 5);
    ncode = unc_bitin_bits_le(&z->bi, 4);
    if (nlen < 0 || ndist < 0 || ncode < 0) return z->bi.err;
    nlen += 257;
    ndist += 1;
    ncode += 4;
    if (nlen > 286 || ndist > 30 + z->wide) return UNC_ERR_CORRUPT;
    for (i = 0; i < 19; i++) lens[i] = 0;
    for (i = 0; i < ncode; i++) {
        v = unc_bitin_bits_le(&z->bi, 3);
        if (v < 0) return z->bi.err;
        lens[order[i]] = (uint8_t)v;
    }
    err = unc_canon_build_le(&z->dist, lens, 19);       /* it, for now */
    if (err != UNC_OK) return err;
    {
        uint8_t all[320];
        int32_t at = 0;
        while (at < nlen + ndist) {
            int sym = unc_canon_decode(&z->dist, &z->bi);
            uint8_t val = 0;
            int32_t rep;
            if (sym < 0) return z->bi.err != UNC_OK ? z->bi.err : UNC_ERR_CORRUPT;
            if (sym < 16) {
                all[at++] = (uint8_t)sym;
                continue;
            }
            if (sym == 16) {
                if (at == 0) return UNC_ERR_CORRUPT;
                val = all[at - 1];
                rep = unc_bitin_bits_le(&z->bi, 2);
                if (rep >= 0) rep += 3;
            } else if (sym == 17) {
                rep = unc_bitin_bits_le(&z->bi, 3);
                if (rep >= 0) rep += 3;
            } else {
                rep = unc_bitin_bits_le(&z->bi, 7);
                if (rep >= 0) rep += 11;
            }
            if (rep < 0) return z->bi.err;
            if (at + rep > nlen + ndist) return UNC_ERR_CORRUPT;
            while (rep-- > 0) all[at++] = val;
        }
        if (all[256] == 0) return UNC_ERR_CORRUPT;     /* no end of block */
        err = unc_canon_build_le(&z->lit, all, nlen);
        if (err != UNC_OK) return err;
        err = unc_canon_build_le(&z->dist, all + nlen, ndist);
        if (err != UNC_OK) return err;
    }
    return UNC_OK;
}

/* The thread's deflate stream, after the two bytes `h` of its zlib header
 * (the caller read them), or with `h` NULL a zip's Deflate64 one, which has
 * none, `total` bytes out through `emit` in pieces of
 * `cap` at most (512, nf_stage's). */
int unc_nufx_inflate(UncBufIn *in, UncAlloc *al, const uint8_t h[2],
                     uint32_t total,
                     int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                     void *ctx, uint8_t *stage, uint32_t cap)
{
    uint8_t lens[288];
    NfInfl *z;
    int err, final;
    uint32_t win;

    if (h && ((h[0] & 0x0f) != 8 || (h[1] & 0x20) ||
        ((uint32_t)h[0] * 256u + h[1]) % 31u))
        return UNC_ERR_CORRUPT;
    /* No distance reaches past what is out, so a short one needs no more. */
    win = h ? NF_WIN : NF_WIN64;
    while (win > 256u && win / 2u >= total) win /= 2u;
    z = (NfInfl *)unc_alloc(al, (uint32_t)sizeof *z + win);
    if (!z) return UNC_ERR_MEM;
    z->pos = z->n = 0;
    z->total = total;
    z->mask = win - 1u;
    z->wide = h ? 0 : 2;
    z->emit = emit; z->ctx = ctx; z->stage = stage; z->cap = cap;
    unc_bitin_init_le(&z->bi, in);
    do {
        int32_t v = unc_bitin_bits_le(&z->bi, 3);
        if (v < 0) { err = z->bi.err; break; }
        final = v & 1;
        v >>= 1;
        if (v == 0) {                                   /* stored */
            int32_t len, nlen, k;
            unc_bitin_align(&z->bi);
            len = unc_bitin_bits_le(&z->bi, 16);
            nlen = unc_bitin_bits_le(&z->bi, 16);
            if (len < 0 || nlen < 0) { err = z->bi.err; break; }
            if ((len ^ nlen) != 0xffff) { err = UNC_ERR_CORRUPT; break; }
            for (k = 0; k < len && err == UNC_OK; k++) {
                int32_t b = unc_bitin_bits_le(&z->bi, 8);
                if (b < 0) { err = z->bi.err; break; }
                err = nf_ipush(z, (uint8_t)b);
            }
        } else if (v == 1) {                            /* fixed */
            int i;
            for (i = 0; i < 144; i++) lens[i] = 8;
            for (; i < 256; i++) lens[i] = 9;
            for (; i < 280; i++) lens[i] = 7;
            for (; i < 288; i++) lens[i] = 8;
            err = unc_canon_build_le(&z->lit, lens, 288);
            for (i = 0; i < 30 + z->wide; i++) lens[i] = 5;
            if (err == UNC_OK) err = unc_canon_build_le(&z->dist, lens, 30 + z->wide);
            if (err == UNC_OK) err = nf_icodes(z);
        } else if (v == 2) {                            /* dynamic */
            err = nf_idynamic(z);
            if (err == UNC_OK) err = nf_icodes(z);
        } else {
            err = UNC_ERR_CORRUPT;
        }
    } while (err == UNC_OK && !final);
    if (err == UNC_OK && z->n) err = emit(ctx, stage, (int32_t)z->n);
    if (err == UNC_OK && z->pos != total) err = UNC_ERR_CORRUPT;
    unc_free(al, z);
    return err;
}

