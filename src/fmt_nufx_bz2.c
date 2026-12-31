/*
 * fmt_nufx_bz2.c — bzip2, the seventh thread format of NuFX (NufxLib's
 * own addition, not the standard's), decoded in place of libbz2.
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
 * Departures: a block marked "randomised" (bzip2 0.9.0 and before wrote
 * them; nothing since does, and rNums is a table of 512 numbers) is
 * UNC_ERR_UNSUPPORTED; the whole inverse-BWT vector is held (4 bytes a
 * symbol, up to 3,600,000 B at level 9), where libbz2's "small" mode
 * needs less, but never more than the entry's own bytes can fill, and an
 * allocation that fails is the entry's UNC_ERR_MEM.
 *
 * Harness: tests/harness/run_shrinkit.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define BZ_GROUPS   6
#define BZ_GSIZE    50
#define BZ_ALPHA    258
#define BZ_MAXLEN   23
#define BZ_MAXSEL   (2 + 900000 / BZ_GSIZE)

typedef struct BzState {
    UncBufIn *in;
    uint32_t  bits;
    int       nbits;
    uint32_t  crctab[256];
    int32_t   unzftab[256];
    int32_t   cftab[257];
    int32_t   limit[BZ_GROUPS][BZ_MAXLEN];
    int32_t   base[BZ_GROUPS][BZ_MAXLEN];
    int32_t   perm[BZ_GROUPS][BZ_ALPHA];
    uint8_t   len[BZ_GROUPS][BZ_ALPHA];
    uint8_t   minlen[BZ_GROUPS];
    uint8_t   selector[BZ_MAXSEL];
    uint8_t   seqtounseq[256];
    uint8_t   mtf[256];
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

/* One bzip2 stream from `in`, `total` bytes of output through `emit`.
 * Returns UNC_OK, or the entry's error. */
int unc_bz2_decode(UncBufIn *in, UncAlloc *al, uint32_t total,
                   int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                   void *ctx, uint8_t *stage, uint32_t stagecap)
{
    BzState *s;
    uint32_t *tt = NULL, nmax, combined = 0;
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
    for (i = 0; i < 256; i++) {
        uint32_t c = (uint32_t)i << 24;
        int k;
        for (k = 0; k < 8; k++) c = (c & 0x80000000u) ? (c << 1) ^ 0x04c11db7u : c << 1;
        s->crctab[i] = c;
    }
    if (bz_bits(s, 8) != 'B' || bz_bits(s, 8) != 'Z' || bz_bits(s, 8) != 'h') {
        err = UNC_ERR_CORRUPT;
        goto out;
    }
    level = bz_bits(s, 8) - '0';
    if (level < 1 || level > 9) { err = UNC_ERR_CORRUPT; goto out; }
    nmax = 100000u * (uint32_t)level;
    /* A block holds at most five symbols for four bytes out (the first
     * run-length pass: four equal bytes and a count of none). */
    if (total < 720000u && total + total / 4u + 16u < nmax)
        nmax = total + total / 4u + 16u;
    tt = (uint32_t *)unc_alloc(al, nmax * 4u);
    if (!tt) { err = UNC_ERR_MEM; goto out; }

    for (;;) {
        uint32_t blkcrc, calc, nblock = 0;
        int32_t orig, ngroups, nsel, alpha, nuse = 0, eob, a, b;
        int j, t, groupno = -1, grouppos = 0, gsel = 0, run = 0, runN = 1;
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
                if (stored != combined || s->made != total) err = UNC_ERR_CRC;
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
        v = bz_bits(s, 1);
        if (v < 0) { err = UNC_ERR_TRUNCATED; goto out; }
        if (v) { err = UNC_ERR_UNSUPPORTED; goto out; }      /* randomised */
        orig = bz_bits(s, 24);
        if (orig < 0 || (uint32_t)orig > 10u + nmax) { err = UNC_ERR_CORRUPT; goto out; }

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
                uint8_t uc = s->seqtounseq[s->mtf[0]];
                if ((uint32_t)run > nmax - nblock) { err = UNC_ERR_CORRUPT; goto out; }
                s->unzftab[uc] += run;
                while (run > 0) { tt[nblock++] = uc; run--; }
                runN = 1;
            }
            if (nblock >= nmax) { err = UNC_ERR_CORRUPT; goto out; }
            {
                int n = sym - 1;
                uint8_t uc = s->mtf[n];
                while (n > 0) { s->mtf[n] = s->mtf[n - 1]; n--; }
                s->mtf[0] = uc;
                uc = s->seqtounseq[uc];
                s->unzftab[uc]++;
                tt[nblock++] = uc;
            }
        }
        if (run > 0) {                          /* a run just before EOB */
            uint8_t uc = s->seqtounseq[s->mtf[0]];
            if ((uint32_t)run > nmax - nblock) { err = UNC_ERR_CORRUPT; goto out; }
            s->unzftab[uc] += run;
            while (run > 0) { tt[nblock++] = uc; run--; }
        }
        if ((uint32_t)orig >= nblock) { err = UNC_ERR_CORRUPT; goto out; }
        s->cftab[0] = 0;
        for (i = 1; i <= 256; i++) s->cftab[i] = s->unzftab[i - 1];
        for (i = 1; i <= 256; i++) s->cftab[i] += s->cftab[i - 1];
        for (i = 0; i < (int)nblock; i++) {
            uint8_t uc = (uint8_t)(tt[i] & 0xff);
            if ((err = bz_tick(s, (uint32_t)i)) != UNC_OK) goto out;
            tt[s->cftab[uc]] |= (uint32_t)i << 8;
            s->cftab[uc]++;
        }

        /* Output: the vector walked, the first run-length pass undone
         * (bzlib.c, unRLE_obuf_to_output_FAST): after four equal bytes
         * the next byte is how many more there are. */
        tpos = tt[orig] >> 8;
        s->crc = 0xffffffffu;
        {
            int cnt = 0, last = -1;
            uint32_t left = nblock;

            while (left > 0) {
                uint32_t b8;
                uint32_t reps = 1;
                if ((err = bz_tick(s, left)) != UNC_OK) goto out;
                if (tpos >= nmax) { err = UNC_ERR_CORRUPT; goto out; }
                tpos = tt[tpos];
                b8 = tpos & 0xff;
                tpos >>= 8;
                left--;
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
    unc_free(al, tt);
    unc_free(al, s);
    return err;
}
