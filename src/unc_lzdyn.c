/*
 * unc_lzdyn.c — LHarc's two old coders, -lh2- and -lh3-.
 *
 * Source: docs/formats/lzh-lh2-lh3.md, this project's description of
 * them, read on 2026-12-13 in LHa for UNIX 1.14i-ac's own reader
 * (reference/lha-lh2-<rev>.tar.gz, the copy run_lzh.py grades against):
 * dhuf.c, Yoshizaki's dynamic Huffman routine, for -lh2-; shuf.c and
 * maketbl.c for -lh3-; slide.c's decode() for the window both share.
 * Where this file departs from that reader, the description says so.
 *
 * -lh2-: an 8 KB-window LZSS whose literal/length code and position
 * code are both ADAPTIVE trees, the second GROWING a leaf for every 64
 * bytes of output, so that an offset can only be sent once the output
 * is long enough to hold it.
 *
 * -lh3-: the same window and alphabet, with STATIC canonical codes sent
 * per block.
 *
 * Nothing in the corpus uses either. tests/harness/run_lzh.py grades
 * -lh2- against LHa for UNIX itself, patched to write it, and -lh3-
 * against streams its own encoder writes, which LHa reads back
 * (TESTING.md, "LZH's old methods").
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define LZD_THRESHOLD  3
#define LZD_DICBIT     13
#define LZD_DICSIZ     (1u << LZD_DICBIT)

/* Fill a window with spaces a long at a time: a byte at a time it was
 * ~28 cycles a byte on the 68000. Both structs' `window` sits at an
 * even offset, after fields of even total size. */
static void lzd_spaces(uint8_t *w)
{
    uint32_t *p = (uint32_t *)(void *)w, n;
    for (n = LZD_DICSIZ >> 2; n; n--) *p++ = 0x20202020u;
}

/* Output leaves through the window, a run at a time, for both coders
 * in this file: `done` counts every byte written and `loc` is that
 * count masked, so [flushed, done) is what has not been handed over
 * yet. Flushing every LZD_FLUSH bytes keeps that span, plus the longest
 * match that can land on top of it (287 bytes), inside the 8 KB
 * window. Same arrangement, and the same one-call-site shape, as
 * unc_lzah.c. */
#define LZD_FLUSH 4096u

static int lzd_flush(const uint8_t *window, uint32_t *flushed, uint32_t done,
                     UncPutRun put, void *pctx)
{
    while (*flushed < done) {
        uint32_t at = *flushed & (LZD_DICSIZ - 1);
        uint32_t n = done - *flushed;
        int err;
        if (n > LZD_DICSIZ - at) n = LZD_DICSIZ - at;
        *flushed += n;
        err = put(pctx, window + at, n);
        if (err != UNC_OK) return err;
    }
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* -lh2-: two adaptive trees                                          */
/*                                                                    */
/* One node array holds both trees, the literal/length tree from 0    */
/* and the position tree after it. In each, counts never increase     */
/* with the index and the root comes first; an internal node's child  */
/* value k names the pair (k, k - 1), bit 0 taking k; a leaf's is the */
/* complement of its symbol, position symbols numbered after the 286  */
/* literal/length ones. docs/formats/lzh-lh2-lh3.md, *-lh2-*.         */
/* ------------------------------------------------------------------ */

#define LZD_NC     286                    /* literal/length symbols      */
#define LZD_NP     128                    /* position symbols, 8 KB / 64 */
#define LZD_ROOT_P (2 * LZD_NC - 1)       /* 571: the position tree's root */
#define LZD_NODES  (LZD_ROOT_P + 2 * LZD_NP - 1)
#define LZD_PINNED 0xffffu                /* the grown position root's count */

typedef struct Lzdyn {
    uint16_t freq[LZD_NODES];
    int16_t  child[LZD_NODES];
    int16_t  up[LZD_NODES];               /* each node's parent           */
    int16_t  leaf[LZD_NC + LZD_NP];       /* each symbol's node           */
    int32_t  plast;                       /* the position tree's last node */
    uint32_t pcount;                      /* positions since its rebuild  */
    uint32_t count, grow;                 /* bytes out; the next leaf's   */
    uint8_t  window[LZD_DICSIZ];
} Lzdyn;

/* Put a child value at node n and point what it names back at n. */
static void lzd_hold(Lzdyn *h, int32_t n, int32_t v)
{
    h->child[n] = (int16_t)v;
    if (v < 0) {
        h->leaf[~v] = (int16_t)n;
    } else {
        h->up[v] = (int16_t)n;
        h->up[v - 1] = (int16_t)n;
    }
}

/* Count one more at node p of the tree rooted at `root`: the first node
 * of the same count takes p's place and the count; that node's parent
 * is next. The root itself is never reached here. */
static int32_t lzd_bump(Lzdyn *h, int32_t p, int32_t root)
{
    int32_t q = p;
    uint16_t f = h->freq[p];

    while (q - 1 > root && h->freq[q - 1] == f) q--;
    if (q != p) {
        int32_t v = h->child[p];
        lzd_hold(h, p, h->child[q]);
        lzd_hold(h, q, v);
    }
    h->freq[q]++;
    return h->up[q];
}

/* Halve every leaf of [start, end), keeping their order, and rebuild
 * the tree over them from its far end: each parent goes after every
 * remaining leaf of greater count, before the rest. */
static void lzd_rebuild(Lzdyn *h, int32_t start, int32_t end)
{
    int32_t i, j, k, l;
    uint32_t f;

    for (i = j = start; i < end; i++) {
        if (h->child[i] < 0) {
            h->freq[j] = (uint16_t)((h->freq[i] + 1u) >> 1);
            h->child[j] = h->child[i];
            j++;
        }
    }
    j--;
    for (i = end - 1, l = end - 2; i >= start; l -= 2) {
        for (; i >= l; i--, j--) {
            h->freq[i] = h->freq[j];
            h->child[i] = h->child[j];
        }
        f = (uint32_t)h->freq[l] + h->freq[l + 1];
        for (k = start; k <= j && f < h->freq[k]; k++) ;
        for (; j >= k; i--, j--) {
            h->freq[i] = h->freq[j];
            h->child[i] = h->child[j];
        }
        h->freq[i] = (uint16_t)f;
        h->child[i] = (int16_t)(l + 1);
        i--;
    }
    for (i = start; i < end; i++) lzd_hold(h, i, h->child[i]);
}

static void lzd_start(Lzdyn *h)
{
    int32_t i, j;

    /* 286 leaves counted 1, symbol s at 570 - s; each internal node from
     * 284 down takes the next two nodes from the end. */
    for (i = 0; i < LZD_NC; i++) {
        h->freq[2 * LZD_NC - 2 - i] = 1;
        lzd_hold(h, 2 * LZD_NC - 2 - i, ~i);
    }
    for (i = LZD_NC - 2, j = 2 * LZD_NC - 2; i >= 0; i--, j -= 2) {
        h->freq[i] = (uint16_t)(h->freq[j] + h->freq[j - 1]);
        lzd_hold(h, i, j);
    }
    /* One leaf, position 0, counted 1, which is also the root. */
    h->freq[LZD_ROOT_P] = 1;
    lzd_hold(h, LZD_ROOT_P, ~LZD_NC);
    h->plast = LZD_ROOT_P;
    h->pcount = 0;
    h->count = 0;
    h->grow = 64;
}

/* Walk from a root to a leaf: its symbol, or an error. */
static int lzd_walk(const Lzdyn *h, UncBitIn *bi, int32_t root, int32_t *out)
{
    int32_t c = h->child[root];
    int steps = 0;

    while (c >= 0) {
        int bit = unc_bitin_bit(bi);
        if (bit < 0) return bi->err;
        c = h->child[c - bit];
        if (++steps > LZD_NODES) return UNC_ERR_CORRUPT;
    }
    *out = ~c;
    return UNC_OK;
}

static int lzd_decode_c(Lzdyn *h, UncBitIn *bi, int32_t *out)
{
    int32_t c = 0, q;
    int e = lzd_walk(h, bi, 0, &c);

    if (e != UNC_OK) return e;
    if (c >= LZD_NC) return UNC_ERR_CORRUPT;
    if (h->freq[0] == 0x8000u) lzd_rebuild(h, 0, LZD_ROOT_P);
    h->freq[0]++;
    q = h->leaf[c];
    do q = lzd_bump(h, q, 0); while (q != 0);
    if (c == LZD_NC - 1) {              /* 8 more bits: 32..287 bytes */
        int32_t extra = unc_bitin_bits(bi, 8);
        if (extra < 0) return bi->err;
        c += extra;
    }
    *out = c;
    return UNC_OK;
}

static void lzd_count_p(Lzdyn *h, int32_t s)
{
    int32_t q;

    if (h->pcount == 0x8000u && h->plast > LZD_ROOT_P) {
        lzd_rebuild(h, LZD_ROOT_P, h->plast + 1);
        h->pcount = h->freq[LZD_ROOT_P];
        h->freq[LZD_ROOT_P] = LZD_PINNED;
    }
    for (q = h->leaf[LZD_NC + s]; q != LZD_ROOT_P; )
        q = lzd_bump(h, q, LZD_ROOT_P);
    h->pcount++;
}

static int lzd_decode_p(Lzdyn *h, UncBitIn *bi, int32_t *out)
{
    int32_t c = 0, low;
    int e;

    /* A leaf for every 64 bytes written, up to the window's 128: the
     * last node, always a leaf, splits into itself and the new one. */
    while (h->count > h->grow && h->grow < LZD_DICSIZ) {
        int32_t m = h->plast;
        h->freq[m + 1] = h->freq[m];
        lzd_hold(h, m + 1, h->child[m]);
        h->freq[m + 2] = 0;
        lzd_hold(h, m + 2, ~(int32_t)(LZD_NC + h->grow / 64));
        lzd_hold(h, m, m + 2);
        if (m == LZD_ROOT_P) h->freq[m] = LZD_PINNED;
        h->plast = m + 2;
        lzd_count_p(h, (int32_t)(h->grow / 64));
        h->grow += 64;
    }
    if ((e = lzd_walk(h, bi, LZD_ROOT_P, &c)) != UNC_OK) return e;
    c -= LZD_NC;
    if (c < 0 || c >= LZD_NP) return UNC_ERR_CORRUPT;
    lzd_count_p(h, c);
    low = unc_bitin_bits(bi, 6);
    if (low < 0) return bi->err;
    *out = (c << 6) + low;
    return UNC_OK;
}

int unc_lzdyn_decode(UncAlloc *al, UncBitIn *bi, uint32_t outlen,
                     UncPutRun put, void *pctx)
{
    Lzdyn *h;
    uint32_t loc = 0, done = 0, flushed = 0;
    int err = UNC_OK;

    h = (Lzdyn *)unc_alloc(al, (uint32_t)sizeof *h);
    if (!h) return UNC_ERR_MEM;
    /* Only what lzd_start does not write is read before it is written:
     * nothing. The window starts full of spaces, as slide.c's does. */
    lzd_spaces(h->window);
    lzd_start(h);

    for (;;) {
        int32_t c = 0;
        if (done >= outlen || done - flushed >= LZD_FLUSH) {
            err = lzd_flush(h->window, &flushed, done, put, pctx);
            if (err != UNC_OK || done >= outlen) goto out;
        }
        if ((err = lzd_decode_c(h, bi, &c)) != UNC_OK) goto out;
        if (c <= 255) {
            h->window[loc++ & (LZD_DICSIZ - 1)] = (uint8_t)c;
            loc &= LZD_DICSIZ - 1;
            h->count++;
            done++;
        } else {
            int32_t len = c - (0x100 - LZD_THRESHOLD);
            int32_t pos = 0;
            uint32_t from;
            if ((err = lzd_decode_p(h, bi, &pos)) != UNC_OK) goto out;
            from = (loc - (uint32_t)pos - 1) & (LZD_DICSIZ - 1);
            h->count += (uint32_t)len;
            while (len-- > 0 && done < outlen) {
                uint8_t b = h->window[from++ & (LZD_DICSIZ - 1)];
                h->window[loc++ & (LZD_DICSIZ - 1)] = b;
                loc &= LZD_DICSIZ - 1;
                done++;
            }
        }
    }

out:
    unc_free(al, h);
    return err;
}

/* ------------------------------------------------------------------ */
/* -lh3-: a static code, rebuilt per block                            */
/* ------------------------------------------------------------------ */

#define LZS_N1        286      /* the literal/length alphabet          */
#define LZS_NP        128      /* 8 KB window / 64                     */
#define LZS_CBIT      9        /* the "one symbol only" escape's width */
#define LZS_LENFIELD  4        /* a code length, as sent               */
#define LZS_EXTRABITS 8        /* the long-match escape                */
#define LZS_BUFBITS   16       /* the block's symbol count             */

typedef struct Lzst0 {
    uint8_t  c_len[LZS_N1];
    uint8_t  pt_len[LZS_NP];
    UncCanon c_canon, p_canon;
    int32_t  c_single, p_single;   /* -1, or the block's ONLY symbol */
    int32_t  blocksize;            /* symbols left in this block     */
    uint8_t  window[LZD_DICSIZ];
} Lzst0;

/* The position code the format keeps for blocks that send none.
 * shuf.c ready_made(1), the "8K buf" table. */
static void lzs_ready_made(Lzst0 *h)
{
    static const int tbl[] = { 0x01, 0x01, 0x03, 0x06, 0x0D, 0x1F, 0x4E, -1 };
    int32_t i, j = 2, k = 0;

    for (i = 0; i < LZS_NP; i++) {
        while (tbl[k] >= 0 && tbl[k] == i) { j++; k++; }
        h->pt_len[i] = (uint8_t)j;
    }
}

/* One 4-bit length per symbol, with a bit ahead of each saying whether
 * the symbol occurs at all. Three lengths of 1 in a row is not a code:
 * it means the block holds ONE symbol, named next. shuf.c read_tree_c. */
static int lzs_read_tree_c(Lzst0 *h, UncBitIn *bi)
{
    int32_t i = 0, v;

    h->c_single = -1;
    while (i < LZS_N1) {
        int bit = unc_bitin_bit(bi);
        if (bit < 0) return bi->err;
        if (bit) {
            v = unc_bitin_bits(bi, LZS_LENFIELD);
            if (v < 0) return bi->err;
            h->c_len[i] = (uint8_t)(v + 1);
        } else {
            h->c_len[i] = 0;
        }
        if (++i == 3 && h->c_len[0] == 1 && h->c_len[1] == 1
                     && h->c_len[2] == 1) {
            v = unc_bitin_bits(bi, LZS_CBIT);
            if (v < 0) return bi->err;
            h->c_single = v;
            return UNC_OK;
        }
    }
    return unc_canon_build(&h->c_canon, h->c_len, LZS_N1);
}

/* The same shape for positions, minus the presence bit and the +1.
 * shuf.c read_tree_p, which writes a single symbol into the wrong
 * table; here it is the block's one position symbol, in 7 bits, the
 * width of one (docs/formats/lzh-lh2-lh3.md, *Where ... departs*). */
static int lzs_read_tree_p(Lzst0 *h, UncBitIn *bi)
{
    int32_t i = 0, v;

    h->p_single = -1;
    while (i < LZS_NP) {
        v = unc_bitin_bits(bi, LZS_LENFIELD);
        if (v < 0) return bi->err;
        h->pt_len[i] = (uint8_t)v;
        if (++i == 3 && h->pt_len[0] == 1 && h->pt_len[1] == 1
                     && h->pt_len[2] == 1) {
            v = unc_bitin_bits(bi, LZD_DICBIT - 6);
            if (v < 0) return bi->err;
            h->p_single = v;
            return UNC_OK;
        }
    }
    return UNC_OK;
}

static int lzs_block_head(Lzst0 *h, UncBitIn *bi)
{
    int32_t n = unc_bitin_bits(bi, LZS_BUFBITS);
    int bit, e;

    if (n < 0) return bi->err;
    h->blocksize = n;
    if ((e = lzs_read_tree_c(h, bi)) != UNC_OK) return e;
    if ((bit = unc_bitin_bit(bi)) < 0) return bi->err;
    if (bit) {
        if ((e = lzs_read_tree_p(h, bi)) != UNC_OK) return e;
    } else {
        h->p_single = -1;
        lzs_ready_made(h);
    }
    if (h->p_single < 0)
        return unc_canon_build(&h->p_canon, h->pt_len, LZS_NP);
    return UNC_OK;
}

static int lzs_decode_c(Lzst0 *h, UncBitIn *bi, int32_t *out)
{
    int32_t j;
    int e;

    if (h->blocksize == 0) {
        if ((e = lzs_block_head(h, bi)) != UNC_OK) return e;
        /* A block of zero symbols would spin forever rather than end. */
        if (h->blocksize == 0) return UNC_ERR_CORRUPT;
    }
    h->blocksize--;
    if (h->c_single >= 0) {
        j = h->c_single;               /* no bits: the block is one symbol */
    } else {
        j = unc_canon_decode(&h->c_canon, bi);
        if (j < 0) return bi->err != UNC_OK ? bi->err : UNC_ERR_CORRUPT;
    }
    if (j == LZS_N1 - 1) {
        int32_t extra = unc_bitin_bits(bi, LZS_EXTRABITS);
        if (extra < 0) return bi->err;
        j += extra;
    }
    *out = j;
    return UNC_OK;
}

static int lzs_decode_p(Lzst0 *h, UncBitIn *bi, int32_t *out)
{
    int32_t j, low;

    if (h->p_single >= 0) {
        j = h->p_single;
    } else {
        j = unc_canon_decode(&h->p_canon, bi);
        if (j < 0) return bi->err != UNC_OK ? bi->err : UNC_ERR_CORRUPT;
    }
    low = unc_bitin_bits(bi, 6);
    if (low < 0) return bi->err;
    *out = (j << 6) + low;
    return UNC_OK;
}

int unc_lzst0_decode(UncAlloc *al, UncBitIn *bi, uint32_t outlen,
                     UncPutRun put, void *pctx)
{
    Lzst0 *h;
    uint32_t loc = 0, done = 0, flushed = 0;
    uint32_t i;
    int err = UNC_OK;

    h = (Lzst0 *)unc_alloc(al, (uint32_t)sizeof *h);
    if (!h) return UNC_ERR_MEM;
    for (i = 0; i < LZS_N1; i++) h->c_len[i] = 0;
    for (i = 0; i < LZS_NP; i++) h->pt_len[i] = 0;
    lzd_spaces(h->window);
    h->c_single = h->p_single = -1;
    h->blocksize = 0;

    for (;;) {
        int32_t c = 0;
        if (done >= outlen || done - flushed >= LZD_FLUSH) {
            err = lzd_flush(h->window, &flushed, done, put, pctx);
            if (err != UNC_OK || done >= outlen) goto out;
        }
        if ((err = lzs_decode_c(h, bi, &c)) != UNC_OK) goto out;
        if (c <= 255) {
            h->window[loc++ & (LZD_DICSIZ - 1)] = (uint8_t)c;
            loc &= LZD_DICSIZ - 1;
            done++;
        } else {
            int32_t len = c - (0x100 - LZD_THRESHOLD);
            int32_t pos = 0;
            uint32_t from;
            if (len <= 0) { err = UNC_ERR_CORRUPT; goto out; }
            if ((err = lzs_decode_p(h, bi, &pos)) != UNC_OK) goto out;
            from = (loc - (uint32_t)pos - 1) & (LZD_DICSIZ - 1);
            while (len-- > 0 && done < outlen) {
                uint8_t b = h->window[from++ & (LZD_DICSIZ - 1)];
                h->window[loc++ & (LZD_DICSIZ - 1)] = b;
                loc &= LZD_DICSIZ - 1;
                done++;
            }
        }
    }

out:
    unc_free(al, h);
    return err;
}
