/*
 * fmt_nufx_bz2.c — bzip2, decoded in place of libbz2: a `.bz2` file
 * (src/fmt_bzip2.c), zip's method 12, and the seventh thread format of NuFX
 * (NufxLib's own addition, not the standard's), which it was written for.
 *
 * Source: reference/bzip2/ — bzip2 1.0.8 (Julian Seward, BSD-style):
 *   decompress.c, BZ2_decompress: the "BZh" magic and level, the block
 *       magic 0x314159265359 and the end magic 0x177245385090, the
 *       stored CRCs, the 24-bit origPtr and its bounds, the two-level
 *       symbol map, 2..6 coding tables, the selectors (unary, then
 *       move-to-front), delta-coded code lengths 1..20, groups of 50
 *       symbols, RUNA/RUNB runs, the MTF of the rest, and every check
 *       that returns BZ_DATA_ERROR;
 *   huffman.c, BZ2_hbCreateDecodeTables: the limit, base and perm tables;
 *   bzlib.c, unRLE_obuf_to_output_FAST: the inverse BWT through tt[], and
 *       the first run-length pass (four equal bytes, then a count of
 *       further ones), the block CRC's accumulation, and the combined
 *       CRC, (c << 1 | c >> 31) ^ block;
 *   crctable.c: the CRC is the MSB-first CRC-32 over polynomial
 *       0x04C11DB7, seeded and finished with 0xFFFFFFFF; the table is
 *       made here rather than kept.
 *
 *   randtable.c, BZ2_rNums, and bzlib_private.h, BZ_RAND_UPD_MASK: a block
 *       marked "randomised" (bzip2 0.9.0 and before wrote them) has the low
 *       bit of a symbol turned over at the table's distances.
 *
 * Memory: libbz2 takes 4 bytes for each symbol the level allows, 3.6 MB at
 * level 9, before it reads one. Here the block's own symbols are kept, a byte
 * each, in a buffer that starts at what the output is expected to need and
 * grows; then 3 bytes each for the inverse transform, or, when that much is
 * not to be had, a sampled index of it (bz_index, src/sit_arsenic.c's, for the
 * same transform), which takes what there is and scans the block for the rest:
 * slower the less it gets, and at BZ_SCAN the entry's UNC_ERR_MEM: a level 9
 * block of text needs 1 MB.
 *
 * Harness: tests/harness/run_shrinkit.py
 * Harness: tests/harness/run_bzip2.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define BZ_GROUPS   6
#define BZ_GSIZE    50
#define BZ_ALPHA    258
#define BZ_MAXLEN   23
#define BZ_MAXSEL   (2 + 900000 / BZ_GSIZE)
#define BZ_FIRST    8192u      /* the block buffer's least size           */
/* Samples for one byte value at the first attempt, halved until the index
 * fits. Overridable so that a test can force the other end. */
#ifndef BZ_SAMPLES
#define BZ_SAMPLES  16384u
#endif
#define BZ_SCAN     4096u      /* no more halving of the samples when they are
                                * this far apart, so they may be twice it:
                                * some four hours a megabyte on a Macintosh
                                * Plus (ESTIMATE, from a timed file)     */

/* The transform sampled: of the places byte c stands at, every 1 << shift[c]
 * th, from pos[base[c]], three bytes each. */
typedef struct BzIndex {
    uint32_t base[256];
    uint8_t  shift[256];
    uint8_t  value[256];   /* the byte whose run holds k << vshift       */
    uint32_t vshift;
    uint8_t  pos[1];
} BzIndex;

typedef struct BzState {
    UncBufIn *in;
    uint32_t  bits;
    int       nbits;
    uint32_t  crctab[256];
    uint32_t  unzftab[256];   /* how many of each byte; then where the
                               * next one goes                            */
    uint32_t  cum[257];       /* the bytes below each                     */
    int32_t   limit[BZ_GROUPS][BZ_MAXLEN];
    int32_t   base[BZ_GROUPS][BZ_MAXLEN];
    int32_t   perm[BZ_GROUPS][BZ_ALPHA];
    uint8_t   len[BZ_GROUPS][BZ_ALPHA];
    uint8_t   minlen[BZ_GROUPS];
    uint8_t   selector[BZ_MAXSEL];
    uint8_t   seqtounseq[256];
    uint8_t   mtf[256];
    uint8_t  *block;       /* `cap` symbols and a sentinel                */
    uint32_t  cap, nmax, nblock;
    uint8_t  *table;       /* 3 bytes a symbol, `tcap` of them, or 0      */
    uint32_t  tcap;
    BzIndex  *index;       /* when there is no table                      */
    BzIndex  *ixmem;       /* the same, where it has memory of its own    */
    UncAlloc *al;
    uint8_t  *stage;
    uint32_t  stagecap, n, made, crc;
    int     (*emit)(void *ctx, const uint8_t *p, int32_t n);
    void     *ctx;
} BzState;

static int bz_flush(BzState *s)
{
    int e = s->n && s->emit(s->ctx, s->stage, (int32_t)s->n) != UNC_OK
                ? UNC_ERR_SINK : UNC_OK;
    s->n = 0;
    return e;
}

/* n <= 24 bits, most significant first; -1 at the end of the input. */
static int32_t bz_bits(BzState *s, int n)
{
    while (s->nbits < n) {
        int b = unc_bufin_next(s->in);
        if (b < 0) return -1;
        s->bits = (s->bits << 8) | (uint32_t)b;
        s->nbits += 8;
    }
    s->nbits -= n;
    return (int32_t)((s->bits >> s->nbits) & ((1u << n) - 1u));
}

/* The two walks of a block read no input, and one of 900,000 symbols is the
 * better part of a minute on a 68000: progress is told every 1,024. */
static int bz_tick(BzState *s, uint32_t i)
{
    if ((i & 1023u) || !s->in->ps) return UNC_OK;
    s->in->ps->since_tick = UNC_PROGRESS_STEP;
    return unc_progress_add(s->in->ps, 0);
}

static uint32_t bz_get3(const uint8_t *p)
{
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[2];
}

static void bz_put3(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 16);
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)v;
}

/* The block buffer at `cap` symbols, what it holds kept. */
static int bz_block(BzState *s, uint32_t cap)
{
    uint8_t *nb = (uint8_t *)unc_alloc(s->al, cap + 1u);
    uint32_t i;
    if (!nb) return UNC_ERR_MEM;
    for (i = 0; i < s->nblock; i++) nb[i] = s->block[i];
    unc_free(s->al, s->block);
    s->block = nb;
    s->cap = cap;
    return UNC_OK;
}

/* `n` of byte uc on the end of the block. */
static int bz_add(BzState *s, uint8_t uc, uint32_t n)
{
    uint8_t *p;
    if (n > s->nmax - s->nblock) return UNC_ERR_CORRUPT;
    while (n > s->cap - s->nblock) {
        uint32_t cap = s->cap > s->nmax / 2u ? s->nmax : s->cap * 2u;
        int e = bz_block(s, cap);
        /* Twice as much is not to be had: a little more may be. */
        if (e != UNC_OK && s->cap + s->cap / 8u < cap)
            e = bz_block(s, s->cap + s->cap / 8u);
        if (e != UNC_OK) return e;
    }
    s->unzftab[uc] += n;
    p = s->block + s->nblock;
    s->nblock += n;
    while (n--) *p++ = uc;
    return UNC_OK;
}

/* The sampled index for the block: ars_index_build, one pass fewer since
 * the bytes are counted already. */
static int bz_index(BzState *s)
{
    BzIndex *x = NULL;
    uint8_t shift[256];
    uint32_t want, total, i, c, n = s->nblock, at = (n + 4u) & ~3u;

    for (want = BZ_SAMPLES; ; want >>= 1) {
        total = 0;
        for (c = 0; c < 256; c++) {
            uint32_t k = s->unzftab[c];
            shift[c] = 0;
            while ((k >> shift[c]) > want) shift[c]++;
            if (k) total += ((k - 1u) >> shift[c]) + 1u;
        }
        total = (uint32_t)sizeof *x + total * 3u;
        /* The block's buffer may be far larger than the block, and have
         * left little: then what it does not use is the better place. */
        if (at < s->cap && total <= s->cap - at) {
            x = (BzIndex *)(void *)(s->block + at);
            break;
        }
        s->ixmem = x = (BzIndex *)unc_alloc(s->al, total);
        if (x) break;
        if (want == 1u || n / want >= BZ_SCAN) return UNC_ERR_MEM;
    }
    s->index = x;
    x->vshift = 0;
    while ((n >> x->vshift) >= 256u) x->vshift++;
    for (i = c = 0; i < 256; i++) {
        while (c < 255u && s->cum[c + 1u] <= (i << x->vshift)) c++;
        x->value[i] = (uint8_t)c;
    }
    for (c = total = 0; c < 256; c++) {
        uint32_t k = s->unzftab[c];
        x->shift[c] = shift[c];
        x->base[c] = total;
        if (k) total += ((k - 1u) >> shift[c]) + 1u;
        s->unzftab[c] = 0;
    }
    for (i = 0; i < n; i++) {
        uint32_t k;
        int e = bz_tick(s, i);
        if (e != UNC_OK) return e;
        c = s->block[i];
        k = s->unzftab[c]++;
        if (!(k & ((1u << x->shift[c]) - 1u)))
            bz_put3(x->pos + (x->base[c] + (k >> x->shift[c])) * 3u, i);
    }
    return UNC_OK;
}

/* One step by the index: what the table holds at k. */
static uint32_t bz_scan(BzState *s, uint32_t k)
{
    const BzIndex *x = s->index;
    uint8_t *q = s->block;
    uint32_t c = x->value[k >> x->vshift], i, rem;

    while (c < 255u && s->cum[c + 1u] <= k) c++;
    k -= s->cum[c];
    i = bz_get3(x->pos + (x->base[c] + (k >> x->shift[c])) * 3u);
    rem = k & ((1u << x->shift[c]) - 1u);
    if (rem) {
        q[s->nblock] = (uint8_t)c;         /* the scan's end */
        do {
            do i++; while (q[i] != (uint8_t)c);
        } while (i < s->nblock && --rem);
    }
    return i < s->nblock ? i : 0;
}

/* The inverse transform of the block, as a table or as an index. */
static int bz_inverse(BzState *s)
{
    uint32_t i, n = s->nblock;

    s->cum[0] = 0;
    for (i = 0; i < 256; i++) s->cum[i + 1] = s->cum[i] + s->unzftab[i];
    unc_free(s->al, s->ixmem);
    s->index = s->ixmem = NULL;
    if (n > s->tcap) {
        unc_free(s->al, s->table);
        s->tcap = 0;
        s->table = (uint8_t *)unc_alloc(s->al, n * 3u);
        if (!s->table && s->cap - n > n / 4u && bz_block(s, n) == UNC_OK)
            s->table = (uint8_t *)unc_alloc(s->al, n * 3u);
        if (!s->table) return bz_index(s);
        s->tcap = n;
    }
    for (i = 0; i < 256; i++) s->unzftab[i] = s->cum[i];
    for (i = 0; i < n; i++) {
        int e = bz_tick(s, i);
        if (e != UNC_OK) return e;
        bz_put3(s->table + s->unzftab[s->block[i]]++ * 3u, i);
    }
    return UNC_OK;
}

static uint32_t bz_crc(const BzState *s, uint32_t crc, uint8_t b)
{
    return (crc << 8) ^ s->crctab[(crc >> 24) ^ b];
}

/* BZ2_hbCreateDecodeTables, for table `t`. */
static void bz_tables(BzState *s, int t, int alpha)
{
    int32_t *limit = s->limit[t], *base = s->base[t], *perm = s->perm[t];
    const uint8_t *length = s->len[t];
    int minl = 32, maxl = 0, pp = 0, i, j, vec;

    for (i = 0; i < alpha; i++) {
        if (length[i] > maxl) maxl = length[i];
        if (length[i] < minl) minl = length[i];
    }
    s->minlen[t] = (uint8_t)minl;
    for (i = minl; i <= maxl; i++)
        for (j = 0; j < alpha; j++)
            if (length[j] == i) perm[pp++] = j;
    for (i = 0; i < BZ_MAXLEN; i++) base[i] = 0;
    for (i = 0; i < alpha; i++) base[length[i] + 1]++;
    for (i = 1; i < BZ_MAXLEN; i++) base[i] += base[i - 1];
    for (i = 0; i < BZ_MAXLEN; i++) limit[i] = 0;
    vec = 0;
    for (i = minl; i <= maxl; i++) {
        vec += base[i + 1] - base[i];
        limit[i] = vec - 1;
        vec <<= 1;
    }
    for (i = minl + 1; i <= maxl; i++)
        base[i] = ((limit[i - 1] + 1) << 1) - base[i];
}

/* GET_MTF_VAL: the next symbol of group `t`, or -1. */
static int bz_sym(BzState *s, int t)
{
    int zn = s->minlen[t];
    int32_t zvec = bz_bits(s, zn), k;

    if (zvec < 0) return -1;
    for (;;) {
        int32_t b;
        if (zn > 20) return -1;
        if (zvec <= s->limit[t][zn]) break;
        zn++;
        b = bz_bits(s, 1);
        if (b < 0) return -1;
        zvec = (zvec << 1) | b;
    }
    k = zvec - s->base[t][zn];
    if (k < 0 || k >= BZ_ALPHA) return -1;
    return s->perm[t][k];
}

/* randtable.c, BZ2_rNums */
static const uint16_t bz_rnums[512] = {
    619, 720, 127, 481, 931, 816, 813, 233, 566, 247, 985, 724, 205,
    454, 863, 491, 741, 242, 949, 214, 733, 859, 335, 708, 621, 574,
    73, 654, 730, 472, 419, 436, 278, 496, 867, 210, 399, 680, 480,
    51, 878, 465, 811, 169, 869, 675, 611, 697, 867, 561, 862, 687,
    507, 283, 482, 129, 807, 591, 733, 623, 150, 238, 59, 379, 684,
    877, 625, 169, 643, 105, 170, 607, 520, 932, 727, 476, 693, 425,
    174, 647, 73, 122, 335, 530, 442, 853, 695, 249, 445, 515, 909,
    545, 703, 919, 874, 474, 882, 500, 594, 612, 641, 801, 220, 162,
    819, 984, 589, 513, 495, 799, 161, 604, 958, 533, 221, 400, 386,
    867, 600, 782, 382, 596, 414, 171, 516, 375, 682, 485, 911, 276,
    98, 553, 163, 354, 666, 933, 424, 341, 533, 870, 227, 730, 475,
    186, 263, 647, 537, 686, 600, 224, 469, 68, 770, 919, 190, 373,
    294, 822, 808, 206, 184, 943, 795, 384, 383, 461, 404, 758, 839,
    887, 715, 67, 618, 276, 204, 918, 873, 777, 604, 560, 951, 160,
    578, 722, 79, 804, 96, 409, 713, 940, 652, 934, 970, 447, 318,
    353, 859, 672, 112, 785, 645, 863, 803, 350, 139, 93, 354, 99,
    820, 908, 609, 772, 154, 274, 580, 184, 79, 626, 630, 742, 653,
    282, 762, 623, 680, 81, 927, 626, 789, 125, 411, 521, 938, 300,
    821, 78, 343, 175, 128, 250, 170, 774, 972, 275, 999, 639, 495,
    78, 352, 126, 857, 956, 358, 619, 580, 124, 737, 594, 701, 612,
    669, 112, 134, 694, 363, 992, 809, 743, 168, 974, 944, 375, 748,
    52, 600, 747, 642, 182, 862, 81, 344, 805, 988, 739, 511, 655,
    814, 334, 249, 515, 897, 955, 664, 981, 649, 113, 974, 459, 893,
    228, 433, 837, 553, 268, 926, 240, 102, 654, 459, 51, 686, 754,
    806, 760, 493, 403, 415, 394, 687, 700, 946, 670, 656, 610, 738,
    392, 760, 799, 887, 653, 978, 321, 576, 617, 626, 502, 894, 679,
    243, 440, 680, 879, 194, 572, 640, 724, 926, 56, 204, 700, 707,
    151, 457, 449, 797, 195, 791, 558, 945, 679, 297, 59, 87, 824,
    713, 663, 412, 693, 342, 606, 134, 108, 571, 364, 631, 212, 174,
    643, 304, 329, 343, 97, 430, 751, 497, 314, 983, 374, 822, 928,
    140, 206, 73, 263, 980, 736, 876, 478, 430, 305, 170, 514, 364,
    692, 829, 82, 855, 953, 676, 246, 369, 970, 294, 750, 807, 827,
    150, 790, 288, 923, 804, 378, 215, 828, 592, 281, 565, 555, 710,
    82, 896, 831, 547, 261, 524, 462, 293, 465, 502, 56, 661, 821,
    976, 991, 658, 869, 905, 758, 745, 193, 768, 550, 608, 933, 378,
    286, 215, 979, 792, 961, 61, 688, 793, 644, 986, 403, 106, 366,
    905, 644, 372, 567, 466, 434, 645, 210, 389, 550, 919, 135, 780,
    773, 635, 389, 707, 100, 626, 958, 165, 504, 920, 176, 193, 713,
    857, 265, 203, 50, 668, 108, 645, 990, 626, 197, 510, 357, 358,
    850, 858, 364, 936, 638
};

/* One bzip2 stream from `in`, to the byte its last one ends in, through
 * `emit`: `total` bytes of output, or UNC_SIZE_UNKNOWN, and then `hint` is
 * what the first block buffer is sized for. Returns UNC_OK, or the entry's
 * error: UNC_ERR_FORMAT where no stream starts. */
int unc_bz2_stream(UncBufIn *in, UncAlloc *al, uint32_t total, uint32_t hint,
                   int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                   void *ctx, uint8_t *stage, uint32_t stagecap)
{
    BzState *s;
    uint32_t combined = 0;
    int32_t v;
    int err = UNC_OK, level, i;

    s = (BzState *)unc_alloc(al, (uint32_t)sizeof *s);
    if (!s) return UNC_ERR_MEM;
    s->in = in;
    s->stage = stage;
    s->stagecap = stagecap;
    s->n = s->made = 0;
    s->emit = emit;
    s->ctx = ctx;
    s->bits = 0;
    s->nbits = 0;
    s->al = al;
    s->block = s->table = NULL;
    s->index = s->ixmem = NULL;
    s->tcap = s->nblock = 0;
    for (i = 0; i < 256; i++) {
        uint32_t c = (uint32_t)i << 24;
        int k;
        for (k = 0; k < 8; k++) c = (c & 0x80000000u) ? (c << 1) ^ 0x04c11db7u : c << 1;
        s->crctab[i] = c;
    }
    if (bz_bits(s, 8) != 'B' || bz_bits(s, 8) != 'Z' || bz_bits(s, 8) != 'h') {
        err = UNC_ERR_FORMAT;
        goto out;
    }
    level = bz_bits(s, 8) - '0';
    if (level < 1 || level > 9) { err = UNC_ERR_FORMAT; goto out; }
    s->nmax = 100000u * (uint32_t)level;
    /* A block holds at most five symbols for four bytes out (the first
     * run-length pass: four equal bytes and a count of none). */
    if (total != UNC_SIZE_UNKNOWN) hint = total;
    if (hint < 720000u && hint + hint / 4u + 16u < s->nmax) {
        hint += hint / 4u + 16u;
        if (total != UNC_SIZE_UNKNOWN) s->nmax = hint;
    } else hint = s->nmax;
    if (hint < BZ_FIRST && hint < s->nmax) hint = BZ_FIRST;
    /* What is expected may be more than there is: then the most there is,
     * less an eighth for the index. */
    err = bz_block(s, hint);
    if (err != UNC_OK) {
        do hint -= hint / 8u;
        while ((err = bz_block(s, hint)) != UNC_OK && hint > BZ_FIRST);
        if (err == UNC_OK) {
            unc_free(al, s->block);
            s->block = NULL;
            err = bz_block(s, hint - hint / 8u);
        }
    }
    if (err != UNC_OK) goto out;

    for (;;) {
        uint32_t blkcrc, calc;
        int32_t orig, ngroups, nsel, alpha, nuse = 0, eob, a, b;
        int j, t, groupno = -1, grouppos = 0, gsel = 0, run = 0, runN = 1, rnd;
        uint32_t tpos;

        /* The 48-bit magic, as six bytes. */
        {
            uint8_t m[6];
            for (i = 0; i < 6; i++) {
                v = bz_bits(s, 8);
                if (v < 0) { err = UNC_ERR_TRUNCATED; goto out; }
                m[i] = (uint8_t)v;
            }
            if (m[0] == 0x17 && m[1] == 0x72 && m[2] == 0x45 && m[3] == 0x38 &&
                m[4] == 0x50 && m[5] == 0x90) {
                uint32_t stored = 0;
                for (i = 0; i < 4; i++) {
                    v = bz_bits(s, 8);
                    if (v < 0) { err = UNC_ERR_TRUNCATED; goto out; }
                    stored = (stored << 8) | (uint32_t)v;
                }
                if (stored != combined || (total != UNC_SIZE_UNKNOWN &&
                                           s->made != total)) err = UNC_ERR_CRC;
                goto out;
            }
            if (m[0] != 0x31 || m[1] != 0x41 || m[2] != 0x59 || m[3] != 0x26 ||
                m[4] != 0x53 || m[5] != 0x59) {
                err = UNC_ERR_CORRUPT;
                goto out;
            }
        }
        blkcrc = 0;
        for (i = 0; i < 4; i++) {
            v = bz_bits(s, 8);
            if (v < 0) { err = UNC_ERR_TRUNCATED; goto out; }
            blkcrc = (blkcrc << 8) | (uint32_t)v;
        }
        rnd = (int)bz_bits(s, 1);
        if (rnd < 0) { err = UNC_ERR_TRUNCATED; goto out; }
        orig = bz_bits(s, 24);
        if (orig < 0 || (uint32_t)orig > 10u + s->nmax) { err = UNC_ERR_CORRUPT; goto out; }

        /* The symbols in use: 16 flags, then 16 more for each set. */
        a = bz_bits(s, 16);
        if (a < 0) { err = UNC_ERR_TRUNCATED; goto out; }
        for (i = 0; i < 16; i++) {
            if (!(a & (0x8000 >> i))) continue;
            b = bz_bits(s, 16);
            if (b < 0) { err = UNC_ERR_TRUNCATED; goto out; }
            for (j = 0; j < 16; j++)
                if (b & (0x8000 >> j)) s->seqtounseq[nuse++] = (uint8_t)(i * 16 + j);
        }
        if (nuse == 0) { err = UNC_ERR_CORRUPT; goto out; }
        alpha = nuse + 2;

        ngroups = bz_bits(s, 3);
        if (ngroups < 2 || ngroups > BZ_GROUPS) { err = UNC_ERR_CORRUPT; goto out; }
        nsel = bz_bits(s, 15);
        if (nsel < 1) { err = UNC_ERR_CORRUPT; goto out; }
        for (i = 0; i < nsel; i++) {
            j = 0;
            for (;;) {
                v = bz_bits(s, 1);
                if (v < 0) { err = UNC_ERR_TRUNCATED; goto out; }
                if (!v) break;
                if (++j >= ngroups) { err = UNC_ERR_CORRUPT; goto out; }
            }
            if (i < BZ_MAXSEL) s->selector[i] = (uint8_t)j;
        }
        if (nsel > BZ_MAXSEL) nsel = BZ_MAXSEL;
        {   /* undo the selectors' move-to-front, in place */
            uint8_t pos[BZ_GROUPS];
            for (j = 0; j < ngroups; j++) pos[j] = (uint8_t)j;
            for (i = 0; i < nsel; i++) {
                int vv = s->selector[i];
                uint8_t tmp = pos[vv];
                while (vv > 0) { pos[vv] = pos[vv - 1]; vv--; }
                pos[0] = tmp;
                s->selector[i] = tmp;
            }
        }
        for (t = 0; t < ngroups; t++) {
            int curr = bz_bits(s, 5);
            if (curr < 0) { err = UNC_ERR_TRUNCATED; goto out; }
            for (i = 0; i < alpha; i++) {
                for (;;) {
                    if (curr < 1 || curr > 20) { err = UNC_ERR_CORRUPT; goto out; }
                    v = bz_bits(s, 1);
                    if (v < 0) { err = UNC_ERR_TRUNCATED; goto out; }
                    if (!v) break;
                    v = bz_bits(s, 1);
                    if (v < 0) { err = UNC_ERR_TRUNCATED; goto out; }
                    curr += v ? -1 : 1;
                }
                s->len[t][i] = (uint8_t)curr;
            }
            bz_tables(s, t, alpha);
        }

        /* The symbols: runs of the front byte, and the rest by MTF. */
        eob = nuse + 1;
        s->nblock = 0;
        for (i = 0; i < 256; i++) { s->unzftab[i] = 0; s->mtf[i] = (uint8_t)i; }
        for (;;) {
            int sym;
            if (grouppos == 0) {
                if (++groupno >= nsel) { err = UNC_ERR_CORRUPT; goto out; }
                grouppos = BZ_GSIZE;
                gsel = s->selector[groupno];
            }
            grouppos--;
            sym = bz_sym(s, gsel);
            if (sym < 0) { err = UNC_ERR_CORRUPT; goto out; }
            if (sym == eob) break;
            if (sym <= 1) {                     /* RUNA, RUNB */
                if (runN >= 2 * 1024 * 1024) { err = UNC_ERR_CORRUPT; goto out; }
                run += (sym + 1) * runN;
                runN <<= 1;
                continue;
            }
            if (run > 0) {
                err = bz_add(s, s->seqtounseq[s->mtf[0]], (uint32_t)run);
                if (err != UNC_OK) goto out;
                run = 0;
                runN = 1;
            }
            {
                int n = sym - 1;
                uint8_t uc = s->mtf[n];
                while (n > 0) { s->mtf[n] = s->mtf[n - 1]; n--; }
                s->mtf[0] = uc;
                err = bz_add(s, s->seqtounseq[uc], 1u);
                if (err != UNC_OK) goto out;
            }
        }
        if (run > 0) {                          /* a run just before EOB */
            err = bz_add(s, s->seqtounseq[s->mtf[0]], (uint32_t)run);
            if (err != UNC_OK) goto out;
        }
        if ((uint32_t)orig >= s->nblock) { err = UNC_ERR_CORRUPT; goto out; }
        err = bz_inverse(s);
        if (err != UNC_OK) goto out;

        /* Output: the vector walked, the first run-length pass undone
         * (bzlib.c, unRLE_obuf_to_output_FAST): after four equal bytes
         * the next byte is how many more there are. */
        tpos = s->table ? bz_get3(s->table + (uint32_t)orig * 3u)
                        : bz_scan(s, (uint32_t)orig);
        s->crc = 0xffffffffu;
        {
            int cnt = 0, last = -1, rpos = 0, togo = 0;
            uint32_t left = s->nblock;
            uint32_t often = s->table ? 1u : 16u;      /* a slow walk */

            while (left > 0) {
                uint32_t b8;
                uint32_t reps = 1;
                if ((err = bz_tick(s, left * often)) != UNC_OK) goto out;
                b8 = s->block[tpos];
                tpos = s->table ? bz_get3(s->table + tpos * 3u)
                                : bz_scan(s, tpos);
                left--;
                if (rnd) {                      /* BZ_RAND_UPD_MASK */
                    if (!togo) {
                        togo = bz_rnums[rpos];
                        rpos = (rpos + 1) & 511;
                    }
                    if (--togo == 1) b8 ^= 1u;
                }
                if (cnt == 4) {
                    reps = b8;
                    b8 = (uint32_t)last;
                    cnt = 0;
                    last = -1;
                } else if ((int)b8 == last) {
                    cnt++;
                } else {
                    last = (int)b8;
                    cnt = 1;
                }
                while (reps-- > 0) {
                    if (s->made >= total) { err = UNC_ERR_CORRUPT; goto out; }
                    s->stage[s->n++] = (uint8_t)b8;
                    s->crc = bz_crc(s, s->crc, (uint8_t)b8);
                    s->made++;
                    if (s->n == s->stagecap) {
                        err = bz_flush(s);
                        if (err != UNC_OK) goto out;
                    }
                }
            }
            err = bz_flush(s);
            if (err != UNC_OK) goto out;
        }
        calc = s->crc;
        calc = ~calc;
        if (calc != blkcrc) { err = UNC_ERR_CRC; goto out; }
        combined = ((combined << 1) | (combined >> 31)) ^ calc;
    }
out:
    unc_free(al, s->ixmem);
    unc_free(al, s->table);
    unc_free(al, s->block);
    unc_free(al, s);
    return err;
}

/* The same of an entry that states its size, where no stream is damage. */
int unc_bz2_decode(UncBufIn *in, UncAlloc *al, uint32_t total,
                   int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                   void *ctx, uint8_t *stage, uint32_t stagecap)
{
    int err = unc_bz2_stream(in, al, total, 0, emit, ctx, stage, stagecap);
    return err == UNC_ERR_FORMAT ? UNC_ERR_CORRUPT : err;
}
