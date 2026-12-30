/* fmt_rar_lz.c — RAR's two methods: 1.5's, which 1.3 and 1.4 share, and
 * 2.0's, with its blocks of sampled sound.
 *
 * Written from docs/formats/rar.md, *Method 1.5* and *Method 2.0*, which
 * says where each fact was read.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

/* ------------------------------------------------------------------ */
/* The window                                                          */
/* ------------------------------------------------------------------ */

UNC_NOINLINE int unc_rar_flush(RarLz *z)
{
    while (z->flushed != z->pos) {
        uint32_t at = z->flushed & z->mask, n = z->pos - z->flushed;
        int err;
        if (n > z->cap - at) n = z->cap - at;
        err = unc_fork_write(z->out, z->win + at, n);
        if (err != UNC_OK) return err;
        z->flushed += n;
    }
    return UNC_OK;
}

/* `n` bytes from `back` before. A match never runs past the member. */
UNC_HOT UNC_NOINLINE int unc_rar_copy(RarLz *z, uint32_t back, uint32_t n)
{
    uint32_t to = z->pos & z->mask, from;
    uint8_t *w = z->win;

    if (back == 0 || back > z->cap || back > z->pos) return UNC_ERR_CORRUPT;
    if (n > z->end - z->pos) n = z->end - z->pos;
    if (n == 0) return UNC_OK;
    from = (z->pos - back) & z->mask;
    z->pos += n;
    if (to + n <= z->cap && from + n <= z->cap) {
        uint8_t *d = w + to;
        const uint8_t *s = w + from;
        uint16_t k = (uint16_t)n;       /* a match is under 64 KB */
        do *d++ = *s++; while (--k);
        return UNC_OK;
    }
    while (n--) {
        w[to] = w[from];
        to = (to + 1) & z->mask;
        from = (from + 1) & z->mask;
    }
    return UNC_OK;
}

#define RAR_PUT(z, b) ((z)->win[(z)->pos++ & (z)->mask] = (uint8_t)(b))
/* Room for the longest match (258 bytes and three more) is left always. */
#define RAR_FULL(z) ((z)->pos - (z)->flushed >= ((z)->cap >> 1))

/* ------------------------------------------------------------------ */
/* Method 2.0                                                          */
/* ------------------------------------------------------------------ */

#define R20_MAIN 298
#define R20_DIST 48
#define R20_LEN  28
#define R20_TONE 257

static const uint8_t r20_lenbase[R20_LEN] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 20, 24, 28, 32, 40, 48, 56,
    64, 80, 96, 112, 128, 160, 192, 224
};
static const uint8_t r20_nearbase[8] = { 0, 4, 8, 16, 32, 64, 128, 192 };
static const uint8_t r20_nearbits[8] = { 2, 2, 3, 4, 5, 6, 6, 6 };

/* Extra bits of a length symbol: none for eight, then four of each. */
static UNC_INLINE int r20_lenbits(int s) { return s < 8 ? 0 : (s >> 2) - 1; }

int unc_rar20_tables(RarLz *z)
{
    Rar20 *s = z->m20;
    UncBitIn *bi = &z->bi;
    UncCanon *pre = &s->code[3];
    uint8_t pl[19];
    int32_t v, n, count, i;
    int err;

    z->tables = 0;
    v = unc_bitin_bits(bi, 2);
    if (v < 0) return bi->err;
    s->sound = (uint8_t)(v >> 1);
    if (!(v & 1))
        for (i = 0; i < (int32_t)sizeof s->len; i++) s->len[i] = 0;
    count = R20_MAIN + R20_DIST + R20_LEN;
    if (s->sound) {
        if ((v = unc_bitin_bits(bi, 2)) < 0) return bi->err;
        s->channels = (uint8_t)(v + 1);
        if (s->ch >= s->channels) s->ch = 0;
        count = s->channels * R20_TONE;
    }
    for (i = 0; i < 19; i++) {
        if ((v = unc_bitin_bits(bi, 4)) < 0) return bi->err;
        pl[i] = (uint8_t)v;
    }
    if ((err = unc_canon_build(pre, pl, 19)) != UNC_OK) return err;
    for (i = 0; i < count; ) {
        uint8_t fill = 0;
        v = unc_canon_decode(pre, bi);
        if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
        if (v < 16) {
            s->len[i] = (uint8_t)((s->len[i] + v) & 15);
            i++;
            continue;
        }
        if (v == 16) {
            if (i == 0) return UNC_ERR_CORRUPT;
            fill = s->len[i - 1];
            n = unc_bitin_bits(bi, 2);
            v = 3;
        } else {
            n = unc_bitin_bits(bi, v == 17 ? 3 : 7);
            v = v == 17 ? 3 : 11;
        }
        if (n < 0) return bi->err;
        for (n += v; n && i < count; n--) s->len[i++] = fill;
    }
    if (s->sound) {
        for (i = 0; i < s->channels; i++)
            if ((err = unc_canon_build(&s->code[i], s->len + i * R20_TONE,
                                       R20_TONE)) != UNC_OK) return err;
    } else if ((err = unc_canon_build(&s->code[0], s->len, R20_MAIN)) != UNC_OK ||
               (err = unc_canon_build(&s->code[1], s->len + R20_MAIN,
                                      R20_DIST)) != UNC_OK ||
               (err = unc_canon_build(&s->code[2], s->len + R20_MAIN + R20_DIST,
                                      R20_LEN)) != UNC_OK) {
        return err;
    }
    z->tables = 1;
    return UNC_OK;
}

static uint32_t r20_abs(int32_t v) { return (uint32_t)(v < 0 ? -v : v); }

/* One sample: what five weighted changes foretell, less what the stream
 * says. Every 32nd moves the one weight that would have erred least. */
static UNC_NOINLINE uint8_t r20_sample(Rar20 *s, int diff)
{
    RarTone *t = &s->tone[s->ch];
    int32_t sum, e;
    int i, best;
    int16_t d[5];
    uint8_t b;

    t->count++;
    t->d[3] = t->d[2];
    t->d[2] = t->d[1];
    t->d[1] = (int16_t)(t->last - t->d[0]);
    t->d[0] = t->last;
    for (i = 0; i < 4; i++) d[i] = t->d[i];
    d[4] = s->delta;
    sum = 8 * (int32_t)t->byte;
    for (i = 0; i < 5; i++) sum += (int32_t)t->w[i] * d[i];
    /* An arithmetic shift, as every compiler this builds under makes it. */
    b = (uint8_t)((sum >> 3) - diff);
    e = (int32_t)(int8_t)diff * 8;
    t->err[0] += r20_abs(e);
    for (i = 0; i < 5; i++) {
        t->err[1 + 2 * i] += r20_abs(e - d[i]);
        t->err[2 + 2 * i] += r20_abs(e + d[i]);
    }
    s->delta = t->last = (int8_t)(b - t->byte);
    t->byte = b;
    if ((t->count & 31u) == 0) {
        best = 0;
        for (i = 1; i < 11; i++) if (t->err[i] < t->err[best]) best = i;
        for (i = 0; i < 11; i++) t->err[i] = 0;
        if (best) {
            int16_t *w = &t->w[(best - 1) >> 1];
            if (best & 1) { if (*w >= -16) --*w; }
            else if (*w < 16) ++*w;
        }
    }
    if (++s->ch == s->channels) s->ch = 0;
    return b;
}

UNC_HOT int unc_rar20_run(RarLz *z, uint32_t goal)
{
    Rar20 *s = z->m20;
    UncBitIn *bi = &z->bi;
    int err;

    if (!z->tables && (err = unc_rar20_tables(z)) != UNC_OK) return err;
    while (z->pos < goal) {
        uint32_t back, n;
        int32_t v, x;

        if (RAR_FULL(z) && (err = unc_rar_flush(z)) != UNC_OK) return err;
        if (s->sound) {
            v = unc_canon_decode(&s->code[s->ch], bi);
            if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
            if (v == 256) {
                if ((err = unc_rar20_tables(z)) != UNC_OK) return err;
                continue;
            }
            RAR_PUT(z, r20_sample(s, (int)v));
            continue;
        }
        v = unc_canon_decode(&s->code[0], bi);
        if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
        if (v < 256) { RAR_PUT(z, v); continue; }
        if (v == 269) {
            if ((err = unc_rar20_tables(z)) != UNC_OK) return err;
            continue;
        }
        if (v == 256) {                 /* the last match again */
            back = z->back;
            n = z->run;
        } else if (v <= 260) {          /* one of the last four distances */
            back = z->old[(z->oi - (uint32_t)(v - 256)) & 3u];
            v = unc_canon_decode(&s->code[2], bi);
            if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
            if ((x = unc_bitin_bits(bi, r20_lenbits(v))) < 0) return bi->err;
            n = r20_lenbase[v] + 2u + (uint32_t)x;
            if (back >= 0x101) n++;
            if (back >= 0x2000) n++;
            if (back >= 0x40000) n++;
        } else if (v <= 268) {          /* two bytes from close by */
            v -= 261;
            if ((x = unc_bitin_bits(bi, r20_nearbits[v])) < 0) return bi->err;
            back = r20_nearbase[v] + 1u + (uint32_t)x;
            n = 2;
        } else {
            v -= 270;
            if ((x = unc_bitin_bits(bi, r20_lenbits(v))) < 0) return bi->err;
            n = r20_lenbase[v] + 3u + (uint32_t)x;
            v = unc_canon_decode(&s->code[1], bi);
            if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
            /* 0 to 3, then two symbols a doubling, then one each 64 KB. */
            if (v < 4) {
                back = (uint32_t)v + 1u;
            } else {
                int bits = v < 34 ? (v >> 1) - 1 : 16;
                back = v < 34 ? (uint32_t)(2 + (v & 1)) << bits
                              : (uint32_t)(v - 32) << 16;
                if ((x = unc_bitin_bits(bi, bits)) < 0) return bi->err;
                back += (uint32_t)x + 1u;
            }
            if (back >= 0x2000) n++;
            if (back >= 0x40000) n++;
        }
        z->back = z->old[z->oi++ & 3u] = back;
        z->run = n;
        if ((err = unc_rar_copy(z, back, n)) != UNC_OK) return err;
    }
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* Method 1.5                                                          */
/* ------------------------------------------------------------------ */

/* The seven fixed codes: how many symbols have each length, from the
 * length that opens the row. A symbol's number is its place. */
static const uint8_t r15_a[] = { 2, 2, 1, 2, 2, 4, 5, 4, 4, 8, 0, 224 };
static const uint8_t r15_b[] = { 3, 5, 2, 2, 4, 5, 4, 4, 8, 2, 220 };
static const uint8_t r15_0[] = { 4, 8, 8, 8, 9, 0, 0, 0, 0, 224 };
static const uint8_t r15_1[] = { 5, 4, 40, 16, 16, 4, 0, 47, 130 };
static const uint8_t r15_2[] = { 5, 2, 5, 46, 64, 116, 24 };
static const uint8_t r15_3[] = { 6, 2, 14, 202, 33, 6 };
static const uint8_t r15_4[] = { 8, 255, 2 };

/* The next 12 bits, zeros past the end. How far past is the caller's to
 * notice: `in->err`, once more has been taken than there was. */
static UNC_INLINE uint32_t r15_peek(RarLz *z)
{
    UncBitIn *bi = &z->bi;
    while (bi->nbits < 12) {
        int c = unc_bufin_next_hot(bi->in);
        if (c < 0) { c = 0; bi->err++; }        /* bytes that are not there */
        bi->bitbuf = bi->bitbuf << 8 | (uint32_t)c;
        bi->nbits += 8;
    }
    return (bi->bitbuf >> (bi->nbits - 12)) & 0xFFFu;
}

static UNC_NOINLINE uint32_t r15_bits(RarLz *z, int n)
{
    uint32_t v = r15_peek(z) >> (12 - n);
    z->bi.nbits -= n;
    return v;
}

/* Codes of one length are consecutive and so are their symbols: each row
 * entry is a stretch of the 4,096 values twelve bits can have. */
static UNC_NOINLINE uint32_t r15_code(RarLz *z, const uint8_t *row)
{
    uint32_t v = r15_peek(z), sym = 0;
    int len = *row++;
    for (;; len++, row++) {
        uint32_t span = (uint32_t)*row << (12 - len);
        if (v < span || len == 12) break;
        v -= span;
        sym += *row;
    }
    z->bi.nbits -= len;
    return sym + (v >> (12 - len));
}

/* The self-ordering tables. An entry is a value above and, below, the count
 * of its uses; `to` says, for each count, which place the next to reach it
 * takes. A count past its limit starts them all again, 32 to a count. */
static void r15_order(uint16_t *t, uint8_t *to)
{
    int i;
    for (i = 0; i < 256; i++) {
        t[i] = (uint16_t)((t[i] & 0xFF00u) | (uint16_t)(7 - (i >> 5)));
        to[i] = (uint8_t)(i < 7 ? (7 - i) << 5 : 0);
    }
}

static UNC_NOINLINE uint32_t r15_use(uint16_t *t, uint8_t *to, uint32_t limit, uint32_t at)
{
    uint16_t v = t[at];
    uint8_t n;
    if ((v & 0xFFu) >= limit) {
        r15_order(t, to);
        v = t[at];
    }
    n = to[v & 0xFFu]++;
    t[at] = t[n];
    t[n] = (uint16_t)(v + 1u);
    return v >> 8;
}

void unc_rar15_reset(Rar15 *s)
{
    uint8_t *p = (uint8_t *)s;
    uint32_t i;
    for (i = 0; i < sizeof *s; i++) p[i] = 0;
    for (i = 0; i < 256; i++) {
        s->flag[i] = (uint16_t)(((0u - i) & 0xFFu) << 8);
        s->lit[i] = s->dist[i] = (uint16_t)(i << 8);
        s->near[i] = (uint8_t)i;
    }
    r15_order(s->dist, s->distto);
    s->avglit = 0x3500;
    s->far = 0x2001;
    s->wlit = s->wmatch = 0x80;
}

void unc_rar15_member(Rar15 *s)
{
    s->left = 0;
    s->plain = 0;
    s->repeats = 0;
}

static int r15_flag(RarLz *z)
{
    Rar15 *s = z->m15;
    if (s->left == 0) {
        uint32_t v = r15_code(z, r15_2);
        if (v > 255) return -1;
        s->bits = (uint8_t)r15_use(s->flag, s->flagto, 0xFF, v);
        s->left = 8;
    }
    return (s->bits >> --s->left) & 1;
}

/* A short match's first symbol. Two sets of prefixes, by how the last ones
 * went, and a bit in the state that swaps one prefix of each and brings in
 * the fifteenth symbol. */
static UNC_NOINLINE uint32_t r15_short(RarLz *z)
{
    static const uint8_t code[2][15] = {
        { 0x00, 0xA0, 0xD0, 0xE0, 0xF0, 0xF8, 0xFC, 0xFE, 0xFF,
          0xC0, 0x80, 0x90, 0x98, 0x9C, 0xB0 },
        { 0x00, 0x40, 0x60, 0xA0, 0xD0, 0xE0, 0xF0, 0xF8, 0xFC,
          0xC0, 0x80, 0x90, 0x98, 0x9C, 0xB0 } };
    static const uint8_t bits[2][15] = {
        { 1, 4, 4, 4, 5, 6, 7, 8, 8, 4, 4, 5, 6, 6, 4 },
        { 2, 3, 3, 4, 4, 4, 5, 6, 6, 4, 4, 5, 6, 6, 4 } };
    Rar15 *s = z->m15;
    int set = s->avgshort >= 37, i, wide = set ? 3 : 1;
    uint32_t v = r15_peek(z) >> 4;
    for (i = 0; i < 14; i++) {
        int n = bits[set][i];
        if (i == wide && !s->alt) n = 3;
        if (((v ^ code[set][i]) >> (8 - n)) == 0) {
            z->bi.nbits -= n;
            return (uint32_t)i;
        }
    }
    z->bi.nbits -= 4;
    return 14;
}

/* A match's length less three, and its distance. */
static UNC_NOINLINE int r15_long(RarLz *z, uint32_t *back, uint32_t *len)
{
    Rar15 *s = z->m15;
    uint32_t n, d, far = s->far;

    s->lits = 0;
    s->wmatch += 16;
    if (s->wmatch > 0xFF) { s->wmatch = 0x90; s->wlit >>= 1; }
    if (s->avglen >= 122) n = r15_code(z, r15_b);
    else if (s->avglen >= 64) n = r15_code(z, r15_a);
    else {
        n = 0;
        while (n < 8 && !r15_bits(z, 1)) n++;
        if (n == 8) n = r15_bits(z, 8);
    }
    d = r15_code(z, s->avgdist < 0x700 ? r15_0
                    : s->avgdist < 0x2900 ? r15_1 : r15_2);
    if (d > 255) return UNC_ERR_CORRUPT;
    *back = r15_use(s->dist, s->distto, 0xFF, d) << 7 | r15_bits(z, 7);
    *len = n + 3 + (*back >= far) + (*back <= 256 ? 8 : 0);
    s->far = s->avgnear > 0xB0 || (s->avglit >= 0x2A00 && s->avglen < 0x40)
             ? 0x7F00 : 0x2001;
    s->avglen += n;
    s->avglen -= s->avglen >> 5;
    s->avgdist += d;
    s->avgdist -= s->avgdist >> 8;
    if (n == 0 && *back <= far) {
        s->avgnear++;
        s->avgnear -= s->avgnear >> 8;
    } else if (n != 1 && n != 4 && s->avgnear) {
        s->avgnear--;
    }
    return UNC_OK;
}

UNC_HOT int unc_rar15_run(RarLz *z, uint32_t goal)
{
    Rar15 *s = z->m15;
    int err;

    while (z->pos < goal) {
        uint32_t back = 0, n = 0, v;
        int kind, f;

        if (RAR_FULL(z) && (err = unc_rar_flush(z)) != UNC_OK) return err;
        /* More taken than two bytes past the end was never written. */
        if (z->bi.err > 3) return UNC_ERR_TRUNCATED;

        kind = 0;                       /* 0 a literal, 1 long, 2 short */
        if (!s->plain) {
            int match = s->wmatch > s->wlit;
            if ((f = r15_flag(z)) < 0) return UNC_ERR_CORRUPT;
            if (f) {
                kind = match;
            } else {
                if ((f = r15_flag(z)) < 0) return UNC_ERR_CORRUPT;
                kind = f ? !match : 2;
            }
        }
        if (kind == 0) {
            v = s->avglit;
            v = r15_code(z, v < 0xE00 ? r15_0 : v < 0x3600 ? r15_1
                            : v < 0x5E00 ? r15_2 : v < 0x7600 ? r15_3 : r15_4);
            if (s->plain) {
                if (v == 0) {
                    if (r15_bits(z, 1)) { s->plain = 0; s->lits = 0; continue; }
                    n = 3 + r15_bits(z, 1);
                    back = r15_code(z, r15_2) << 5;
                    back |= r15_bits(z, 5);
                    if ((err = unc_rar_copy(z, back, n)) != UNC_OK) return err;
                    continue;
                }
                v--;
            } else {
                v &= 0xFFu;
                if (s->lits++ >= 16 && s->left == 0) s->plain = 1;
            }
            s->avglit += v;
            s->avglit -= s->avglit >> 8;
            s->wlit += 16;
            if (s->wlit > 0xFF) { s->wlit = 0x90; s->wmatch >>= 1; }
            RAR_PUT(z, r15_use(s->lit, s->litto, 0xA1, v));
            continue;
        }
        if (kind == 1) {
            if ((err = r15_long(z, &back, &n)) != UNC_OK) return err;
            z->old[z->oi++ & 3u] = back;
        } else {
            s->lits = 0;
            if (s->repeats == 2) {
                if (r15_bits(z, 1)) {
                    if ((err = unc_rar_copy(z, z->back, z->run)) != UNC_OK)
                        return err;
                    continue;
                }
                s->repeats = 0;
            }
            v = r15_short(z);
            if (v == 9) {               /* the last match again */
                s->repeats++;
                if ((err = unc_rar_copy(z, z->back, z->run)) != UNC_OK)
                    return err;
                continue;
            }
            s->repeats = 0;
            if (v < 9) {
                uint32_t p = r15_code(z, r15_2) & 0xFFu;
                s->avgshort += v;
                s->avgshort -= s->avgshort >> 4;
                back = s->near[p];
                if (p) {
                    s->near[p] = s->near[p - 1];
                    s->near[p - 1] = (uint8_t)back;
                }
                back++;
                n = v + 2;
                z->old[z->oi++ & 3u] = back;
            } else if (v < 14) {        /* one of the last four distances */
                back = z->old[(z->oi - (v - 9)) & 3u];
                n = r15_code(z, r15_a) + 2;
                if (n == 0x101 && v == 10) { s->alt ^= 1; continue; }
                if (back > 256) n++;
                if (back >= s->far) n++;
                z->old[z->oi++ & 3u] = back;
            } else {                    /* from the far half */
                n = r15_code(z, r15_b) + 5;
                back = 0x8000u | r15_bits(z, 8) << 7;
                back |= r15_bits(z, 7);
            }
        }
        z->back = back;
        z->run = n;
        if ((err = unc_rar_copy(z, back, n)) != UNC_OK) return err;
    }
    return UNC_OK;
}
