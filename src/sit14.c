/*
 * sit14.c — StuffIt method 14: LZSS over a 256 KB window, its literals,
 * lengths and distances in canonical codes sent afresh in every block.
 *
 * Source: docs/formats/stuffit-method-14.md, this project's description,
 * read on 2026-12-13 in the 68000 code of Aladdin Expander 5.5
 * Installer's own decoder, out of a RAM image of the installer running
 * (the code is stored ADCR-packed and exists unpacked only in memory).
 * Where this file departs from that reader, the description says so.
 *
 * MEMORY PER FORK: the window — the fork's length rounded up to a power
 * of two, at least 256 B and at most 256 KB, not cleared (no match may
 * reach before the fork's first byte) — plus 4.6 KB of tables.
 *
 * Harness: tests/harness/run_sit14wrap.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define SIT14_WINDOW   0x40000u      /* the history the format allows  */
#define SIT14_WINMIN   256u
/* Ranges the sort may hold pending. Each pending range is the larger
 * side of a split, so the live range at least halves every time: 9 for
 * 308 symbols, and 16 is plenty. Overridable, so that a build can show
 * a full stack is refused rather than overrun (TESTING.md, *StuffIt
 * method 14*). */
#ifndef SIT14_SORTSTACK
#define SIT14_SORTSTACK 16
#endif
#define SIT14_LITSYMS  308           /* 256 bytes + 52 length codes    */
#define SIT14_DISTSYMS 75
#define SIT14_LENCODES 52
#define SIT14_MINMATCH 4
#define SIT14_MAXBITS  32            /* a code is kept in 32 bits      */
#define SIT14_SUBMAX   32            /* a coded tree's own tree: 2^w   */

typedef struct Sit14 {
    UncBitIn *bi;
    uint8_t  len[SIT14_LITSYMS];       /* lengths, by symbol            */
    uint8_t  key[SIT14_LITSYMS];       /* the same, being sorted        */
    uint16_t sym[SIT14_LITSYMS];       /* the symbol at each sorted slot */
    uint32_t code[SIT14_LITSYMS];      /* each symbol's code, reversed  */
    uint16_t littab[SIT14_LITSYMS * 2];
    uint16_t disttab[SIT14_DISTSYMS * 2];
    uint16_t subtab[SIT14_SUBMAX * 2];
    uint16_t lenbase[SIT14_LENCODES];
    uint8_t  lenextra[SIT14_LENCODES];
    uint32_t distbase[SIT14_DISTSYMS];
    uint8_t  distextra[SIT14_DISTSYMS];
} Sit14;

/* Extra bits 0 for the first few codes and one more every four after;
 * each base the sum of 2^extra over the codes before it. Lengths count
 * from 0 (the match adds 4), distances from 1. */
static void sit14_ladders(Sit14 *s)
{
    uint32_t c, sum;

    for (c = 0, sum = 0; c < SIT14_LENCODES; c++) {
        s->lenextra[c] = (uint8_t)(c < 4 ? 0 : (c - 4) >> 2);
        s->lenbase[c] = (uint16_t)sum;
        sum += 1u << s->lenextra[c];
    }
    for (c = 0, sum = 1; c < SIT14_DISTSYMS; c++) {
        s->distextra[c] = (uint8_t)(c < 3 ? 0 : (c - 3) >> 2);
        s->distbase[c] = sum;
        sum += 1u << s->distextra[c];
    }
}

/* ------------------------------------------------------------------ */
/* Codes from lengths                                                 */
/* ------------------------------------------------------------------ */

static void sit14_swap(Sit14 *s, int32_t a, int32_t b)
{
    uint8_t k = s->key[a];
    uint16_t v = s->sym[a];
    s->key[a] = s->key[b]; s->key[b] = k;
    s->sym[a] = s->sym[b]; s->sym[b] = v;
}

/* The Installer's quicksort, which is not stable: equal lengths come out
 * in the order its partition leaves them, and that order is every code
 * that follows. It recurses on the smaller side; this keeps the larger
 * one pending instead, which leaves the same array — the two sides are
 * disjoint and each is sorted on its own. */
static int sit14_sort(Sit14 *s, int32_t n)
{
    int32_t pend[SIT14_SORTSTACK][2];
    int32_t depth = 0, lo = 0, hi = n;

    for (;;) {
        while (hi - lo > 1) {
            int32_t i = lo, j = hi;
            uint8_t pivot = s->key[lo];
            for (;;) {
                while (++i < hi && s->key[i] < pivot) ;
                while (--j > lo && s->key[j] > pivot) ;
                if (i >= j) break;
                sit14_swap(s, i, j);
            }
            if (j == lo) { lo++; continue; }
            sit14_swap(s, lo, j);
            if (depth == SIT14_SORTSTACK) return UNC_ERR_CORRUPT;
            if (j - lo < hi - (j + 1)) {
                pend[depth][0] = j + 1; pend[depth][1] = hi; depth++;
                hi = j;
            } else {
                pend[depth][0] = lo; pend[depth][1] = j; depth++;
                lo = j + 1;
            }
        }
        if (depth == 0) return UNC_OK;
        depth--;
        lo = pend[depth][0];
        hi = pend[depth][1];
    }
}

/* The decode table for n symbols whose lengths are s->len: 2n entries,
 * a symbol's entry 2n + symbol. */
static int sit14_table(Sit14 *s, int32_t n, uint16_t *tab)
{
    int32_t i, at, next;
    uint32_t count;

    for (i = 0; i < n; i++) {
        if (s->len[i] > SIT14_MAXBITS) return UNC_ERR_CORRUPT;
        s->key[i] = s->len[i];
        s->sym[i] = (uint16_t)i;
        s->code[i] = 0;
    }
    if (sit14_sort(s, n) != UNC_OK) return UNC_ERR_CORRUPT;

    /* A counter, shifted up by each rise in length, read backwards. The
     * shift is skipped while the counter is 0, which changes nothing
     * and keeps a rise from 0 to 32 from shifting by the whole word. The
     * counter is unsigned: a corrupt set of lengths can run it past 32
     * bits, and the table below then refuses the colliding codes. */
    for (i = 0; i < n && s->key[i] == 0; i++) ;
    for (count = 0; i < n; i++, count++) {
        uint32_t c, rev = 0;
        int32_t b;
        if (count) count <<= s->key[i] - s->key[i - 1];
        for (c = count, b = s->key[i]; b > 0; b--, c >>= 1)
            rev = (rev << 1) | (c & 1u);
        s->code[s->sym[i]] = rev;
    }

    for (i = 0; i < 2 * n; i++) tab[i] = 0;
    for (i = 0, next = 2; i < n; i++) {
        uint32_t c = s->code[i];
        int32_t b;
        for (at = 0, b = s->len[i]; b > 0; b--, c >>= 1) {
            at += (int32_t)(c & 1u);
            if (b == 1) {
                tab[at] = (uint16_t)(2 * n + i);
            } else {
                if (tab[at] == 0) {
                    if (next + 1 >= 2 * n) return UNC_ERR_CORRUPT;
                    tab[at] = (uint16_t)next;
                    next += 2;
                }
                at = tab[at];
                if (at >= 2 * n) return UNC_ERR_CORRUPT;  /* a symbol midway */
            }
        }
    }
    return UNC_OK;
}

/* One symbol: -1 at the end of input, -2 for a walk that finds none. */
static int32_t sit14_symbol(Sit14 *s, const uint16_t *tab, int32_t n)
{
    int32_t at = 0, b;

    for (b = 0; b <= SIT14_MAXBITS; b++) {
        int bit = unc_bitin_bit(s->bi);
        if (bit < 0) return -1;
        at = tab[at + bit];
        if (at >= 2 * n) return at - 2 * n;
    }
    return -2;
}

/* ------------------------------------------------------------------ */
/* A tree                                                             */
/* ------------------------------------------------------------------ */

/* The lengths of n symbols, each field `w` bits or, with `coded`, a
 * symbol of s->subtab. */
static int sit14_lengths(Sit14 *s, int32_t h, int32_t n, int coded)
{
    int32_t w = ((h >> 1) & 3) + 2, bias = ((h >> 3) & 7) + 1;
    int32_t rep = (1 << w) - 1, zero = (h & 1) ? rep - 1 : -1;
    int32_t i = 0, v, count;

    while (i < n) {
        v = coded ? sit14_symbol(s, s->subtab, 1 << w)
                  : unc_bitin_bits_le(s->bi, (int)w);
        if (v < 0) return v == -2 ? UNC_ERR_CORRUPT : s->bi->err;
        if (v == zero) {
            s->len[i++] = 0;
        } else if (v == rep) {
            count = coded ? sit14_symbol(s, s->subtab, 1 << w)
                          : unc_bitin_bits_le(s->bi, (int)w);
            if (count < 0) return count == -2 ? UNC_ERR_CORRUPT : s->bi->err;
            if (i == 0 || i + count + 3 > n) return UNC_ERR_CORRUPT;
            for (count += 3; count > 0; count--, i++) s->len[i] = s->len[i - 1];
        } else {
            s->len[i++] = (uint8_t)(v + bias);
        }
    }
    return UNC_OK;
}

/* One table, from its header byte on; ends on a byte. */
static int sit14_tree(Sit14 *s, int32_t n, uint16_t *tab)
{
    int32_t h = unc_bitin_bits_le(s->bi, 8);
    int err;

    if (h < 0) return s->bi->err;
    if (h & 0x40) {
        /* The fields are symbols of a tree of 2^w, sent first, whole. */
        int32_t sub = 1 << (((h >> 1) & 3) + 2);
        int32_t hs = unc_bitin_bits_le(s->bi, 8);
        if (hs < 0) return s->bi->err;
        if (hs & 0x40) return UNC_ERR_UNSUPPORTED;   /* coded again */
        if ((err = sit14_lengths(s, hs, sub, 0)) != UNC_OK) return err;
        if ((err = sit14_table(s, sub, s->subtab)) != UNC_OK) return err;
        unc_bitin_align(s->bi);
        err = sit14_lengths(s, h, n, 1);
    } else {
        err = sit14_lengths(s, h, n, 0);
    }
    if (err == UNC_OK) err = sit14_table(s, n, tab);
    unc_bitin_align(s->bi);
    return err;
}

/* ------------------------------------------------------------------ */
/* The fork                                                           */
/* ------------------------------------------------------------------ */

static uint32_t sit14_winsize(uint32_t outlen)
{
    uint32_t w = SIT14_WINMIN;
    while (w < outlen && w < SIT14_WINDOW) w <<= 1;
    return w;
}

/* 32 bits, little-endian, from a byte boundary. */
static int sit14_u32(UncBitIn *bi, uint32_t *v)
{
    int32_t lo = unc_bitin_bits_le(bi, 16), hi = unc_bitin_bits_le(bi, 16);
    if (lo < 0 || hi < 0) return bi->err;
    *v = (uint32_t)lo | ((uint32_t)hi << 16);
    return UNC_OK;
}

/* A length or distance: its base, plus its extra bits. */
static int sit14_extra(UncBitIn *bi, uint32_t base, int bits, uint32_t *v)
{
    *v = base;
    if (bits) {
        int32_t x = unc_bitin_bits_le(bi, bits);
        if (x < 0) return bi->err;
        *v += (uint32_t)x;
    }
    return UNC_OK;
}

int unc_sit14_decode(UncBufIn *in, UncAlloc *al, uint32_t outlen,
                     UncForkOut *f)
{
    Sit14 *s;
    uint8_t *window;
    UncBitIn bi;
    uint32_t win = sit14_winsize(outlen), mask = win - 1, thresh = win >> 2;
    uint32_t pos = 0, flushed = 0;
    int32_t blocks;
    int err = UNC_OK;

    if (outlen == 0) return UNC_OK;
    s = (Sit14 *)unc_alloc(al, (uint32_t)sizeof *s);
    if (!s) return UNC_ERR_MEM;
    window = (uint8_t *)unc_alloc(al, win);
    if (!window) { unc_free(al, s); return UNC_ERR_MEM; }

    unc_bitin_init_le(&bi, in);
    s->bi = &bi;
    sit14_ladders(s);

    blocks = unc_bitin_bits_le(&bi, 16);
    if (blocks < 0) { err = bi.err; goto out; }

    for (; blocks > 0 && pos < outlen; blocks--) {
        uint32_t start = unc_bitin_bytepos(&bi), packed = 0, unpacked = 0, end, used;

        if ((err = sit14_u32(&bi, &packed)) != UNC_OK ||
            (err = sit14_u32(&bi, &unpacked)) != UNC_OK) goto out;
        if (packed < 8 || unpacked > outlen - pos) {
            err = UNC_ERR_CORRUPT;
            goto out;
        }
        end = pos + unpacked;
        if ((err = sit14_tree(s, SIT14_LITSYMS, s->littab)) != UNC_OK ||
            (err = sit14_tree(s, SIT14_DISTSYMS, s->disttab)) != UNC_OK)
            goto out;

        while (pos < end) {
            int32_t c;
            uint32_t mlen, dist;

            if (pos - flushed >= thresh) {
                if ((err = unc_sit_flush(f, window, win, flushed, pos)) != UNC_OK)
                    goto out;
                flushed = pos;
            }
            c = sit14_symbol(s, s->littab, SIT14_LITSYMS);
            if (c < 0) { err = c == -1 ? bi.err : UNC_ERR_CORRUPT; goto out; }
            if (c < 256) {
                window[pos++ & mask] = (uint8_t)c;
                continue;
            }
            c -= 256;
            if ((err = sit14_extra(&bi, s->lenbase[c], s->lenextra[c], &mlen)) != UNC_OK)
                goto out;
            mlen += SIT14_MINMATCH;
            c = sit14_symbol(s, s->disttab, SIT14_DISTSYMS);
            if (c < 0) { err = c == -1 ? bi.err : UNC_ERR_CORRUPT; goto out; }
            if ((err = sit14_extra(&bi, s->distbase[c], s->distextra[c], &dist)) != UNC_OK)
                goto out;
            /* The Installer refuses a match past the block's end; one
             * reaching before the fork or past the window has nothing
             * the format put there. */
            if (mlen > end - pos || dist > pos || dist > win) {
                err = UNC_ERR_CORRUPT;
                goto out;
            }
            unc_sit_match(window, mask, pos, pos - dist, mlen);
            pos += mlen;
        }

        /* The next block is `packed` bytes after this one's start. */
        unc_bitin_align(&bi);
        used = unc_bitin_bytepos(&bi) - start;
        if (used > packed) { err = UNC_ERR_CORRUPT; goto out; }
        for (; used < packed; used++)
            if (unc_bitin_bits_le(&bi, 8) < 0) { err = bi.err; goto out; }
    }

    if ((err = unc_sit_flush(f, window, win, flushed, pos)) != UNC_OK) goto out;
    if (pos < outlen) err = UNC_ERR_TRUNCATED;

out:
    unc_free(al, window);
    unc_free(al, s);
    return err;
}
