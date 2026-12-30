/* fmt_rar3.c — RAR 3 and 4's method (version 29): an LZ over up to 4 MB,
 * blocks of PPMd between (fmt_rar_ppm.c), and filters over the output.
 *
 * A filter comes as a program for a virtual machine RAR has inside. RAR has
 * six of them, so what is here is those six, known by their length and
 * CRC-32, and a program that is none of them is refused with its member.
 *
 * Written from docs/formats/rar.md, *Method 3.0*, which says where each fact
 * was read.
 *
 * Harness: tests/harness/run_rar3.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

#define R3_CODES (R3_MAIN + R3_DIST + R3_LOW + R3_LEN)

static const uint8_t r3_lenbase[R3_LEN] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14, 16, 20, 24, 28, 32, 40, 48, 56,
    64, 80, 96, 112, 128, 160, 192, 224
};
static const uint8_t r3_nearbase[8] = { 0, 4, 8, 16, 32, 64, 128, 192 };
static const uint8_t r3_nearbits[8] = { 2, 2, 3, 4, 5, 6, 6, 6 };
static UNC_INLINE int r3_lenbits(int s) { return s < 8 ? 0 : (s >> 2) - 1; }

/* ------------------------------------------------------------------ */
/* A block's codes                                                     */
/* ------------------------------------------------------------------ */

int unc_rar3_tables(RarLz *z)
{
    Rar3 *s = z->m3;
    UncBitIn *bi = &z->bi;
    UncCanon *pre = &s->code[3];
    uint8_t pl[20];
    int32_t v, n, i, order;
    int err;

    z->tables = 0;
    unc_bitin_align(bi);
    if ((v = unc_bitin_bits(bi, 1)) < 0) return bi->err;
    s->ppm = (uint8_t)v;
    if (v) {
        uint32_t mb = 0;
        if ((v = unc_bitin_bits(bi, 7)) < 0) return bi->err;
        order = 0;
        if (v & 0x20) {
            if ((n = unc_bitin_bits(bi, 8)) < 0) return bi->err;
            mb = (uint32_t)n + 1u;
            order = (v & 0x1F) + 1;
            if (order > 16) order = 16 + (order - 16) * 3;
            if (order == 1) return UNC_ERR_CORRUPT;
        }
        if (v & 0x40) {
            if ((n = unc_bitin_bits(bi, 8)) < 0) return bi->err;
            s->escape = (uint8_t)n;
        }
        /* Not one a chain before this left, whole or not. */
        if (!order && !s->begun) return UNC_ERR_CORRUPT;
        if ((err = unc_rar_ppm_open(z, (int)order, mb)) != UNC_OK) return err;
        s->begun = 1;
        z->tables = 1;
        return UNC_OK;
    }
    s->low = s->lows = 0;
    if ((v = unc_bitin_bits(bi, 1)) < 0) return bi->err;
    if (!v) for (i = 0; i < R3_CODES; i++) s->len[i] = 0;
    for (i = 0; i < 20; ) {
        if ((v = unc_bitin_bits(bi, 4)) < 0) return bi->err;
        n = 0;
        if (v == 15) {
            if ((n = unc_bitin_bits(bi, 4)) < 0) return bi->err;
            if (n) { n += 2; v = 0; }
        }
        if (n == 0) n = 1;
        while (n-- && i < 20) pl[i++] = (uint8_t)v;
    }
    if ((err = unc_canon_build(pre, pl, 20)) != UNC_OK) return err;
    for (i = 0; i < R3_CODES; ) {
        uint8_t fill = 0;
        v = unc_canon_decode(pre, bi);
        if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
        if (v < 16) {
            s->len[i] = (uint8_t)((s->len[i] + v) & 15);
            i++;
            continue;
        }
        if (v < 18) {
            if (i == 0) return UNC_ERR_CORRUPT;
            fill = s->len[i - 1];
        }
        n = unc_bitin_bits(bi, v & 1 ? 7 : 3);
        if (n < 0) return bi->err;
        for (n += v & 1 ? 11 : 3; n && i < R3_CODES; n--) s->len[i++] = fill;
    }
    if ((err = unc_canon_build_ext(&s->code[0], s->len, R3_MAIN, s->syms,
                                   R3_MAIN, 0)) != UNC_OK ||
        (err = unc_canon_build(&s->code[1], s->len + R3_MAIN, R3_DIST)) != UNC_OK ||
        (err = unc_canon_build(&s->code[2], s->len + R3_MAIN + R3_DIST,
                               R3_LOW)) != UNC_OK ||
        (err = unc_canon_build(&s->code[3], s->len + R3_MAIN + R3_DIST + R3_LOW,
                               R3_LEN)) != UNC_OK)
        return err;
    z->tables = 1;
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* Filters                                                             */
/* ------------------------------------------------------------------ */

/* The six programs, by length and CRC-32 (docs/formats/rar.md, *Filters*,
 * where each was read). */
static const struct { uint32_t crc; uint8_t len, kind; } r3_programs[] = {
    { 0x0E06077Du,  29, RARF_DELTA }, { 0xBC85E701u, 216, RARF_AUDIO },
    { 0xAD576887u,  53, RARF_E8 },    { 0x3CD7E57Eu,  57, RARF_E8E9 },
    { 0x1C2C5DC8u, 149, RARF_RGB },   { 0x3769893Fu, 120, RARF_IA64 }
};

/* The description's bits. */
typedef struct R3Bits { const uint8_t *p; uint32_t at, end; } R3Bits;

static uint32_t r3_take(R3Bits *b, int n)
{
    uint32_t v = 0;
    while (n--) {
        v <<= 1;
        if (b->at < b->end) v |= (uint32_t)(b->p[b->at >> 3] >> (7 - (b->at & 7u))) & 1u;
        b->at++;
    }
    return v;
}

/* A number: two bits say how it is written. */
static UNC_NOINLINE uint32_t r3_number(R3Bits *b)
{
    uint32_t v;
    switch (r3_take(b, 2)) {
    case 0: return r3_take(b, 4);
    case 1:
        v = r3_take(b, 8);
        return v >= 16 ? v : 0xFFFFFF00u | v << 4 | r3_take(b, 4);
    case 2: return r3_take(b, 16);
    default: return r3_take(b, 32);
    }
}

static int r3_filter(RarLz *z, uint32_t flags, uint32_t size)
{
    Rar3 *s = z->m3;
    RarFilter f;
    R3Bits b;
    uint32_t n, reg[7];
    int i, fresh = 0;

    b.p = s->text;
    b.at = 0;
    b.end = size * 8;
    if (flags & 0x80) {
        n = r3_number(&b);
        if (n == 0) {                   /* all of them anew */
            s->progs = 0;
            z->nf = 0;
        } else {
            n--;
        }
        if (n > s->progs) return UNC_ERR_CORRUPT;
        if (n == R3_PROGS) return UNC_ERR_UNSUPPORTED;
        if (n == s->progs) {
            fresh = 1;
            s->progs++;
            s->known[n].len = 0;
            s->known[n].kind = RARF_NONE;
        }
        s->prog = (uint8_t)n;
    }
    if (s->prog >= s->progs) return UNC_ERR_CORRUPT;
    f.at = z->pos + r3_number(&b);
    if (flags & 0x40) f.at += 258;
    if (flags & 0x20) s->known[s->prog].len = r3_number(&b);
    f.len = s->known[s->prog].len;
    for (i = 0; i < 7; i++) reg[i] = 0;
    reg[4] = f.len;
    if (flags & 0x10) {
        n = r3_take(&b, 7);
        for (i = 0; i < 7; i++) if (n >> i & 1) reg[i] = r3_number(&b);
    }
    if (fresh) {
        uint32_t crc = UNC_CRC32_INIT;
        n = r3_number(&b);
        for (i = 0; i < (int)(sizeof r3_programs / sizeof *r3_programs); i++)
            if (r3_programs[i].len == n) break;
        if (i == (int)(sizeof r3_programs / sizeof *r3_programs))
            return UNC_ERR_UNSUPPORTED;
        while (n--) {
            uint8_t c = (uint8_t)r3_take(&b, 8);
            crc = unc_crc32(crc, &c, 1);
        }
        if ((crc ^ 0xFFFFFFFFu) != r3_programs[i].crc) return UNC_ERR_UNSUPPORTED;
        s->known[s->prog].kind = r3_programs[i].kind;
    }
    if (b.at > b.end) return UNC_ERR_CORRUPT;
    /* Bytes of its own to work with (8): none of the six reads any. */
    f.kind = s->known[s->prog].kind;
    f.a = reg[0];
    f.b = reg[1];
    if (f.kind == RARF_NONE || reg[4] != f.len) return UNC_ERR_UNSUPPORTED;
    return unc_rar_defer(z, &f);
}

/* A filter's description, whose bytes are the block's: LZ's or PPMd's. */
static UNC_NOINLINE int r3_describe(RarLz *z)
{
    Rar3 *s = z->m3;
    int32_t v[3], n;
    int i, want = 1;

#define R3_BYTE() (s->ppm ? unc_rar_ppm_byte(z) : (int)unc_bitin_bits(&z->bi, 8))
    for (i = 0; i < want; i++) {
        if ((v[i] = R3_BYTE()) < 0)
            return z->bi.err ? z->bi.err : UNC_ERR_CORRUPT;
        if (i == 0) want = (v[0] & 7) == 6 ? 2 : (v[0] & 7) == 7 ? 3 : 1;
    }
    n = want == 1 ? (v[0] & 7) + 1 : want == 2 ? v[1] + 7 : v[1] << 8 | v[2];
    if (n == 0) return UNC_ERR_CORRUPT;
    if (n > R3_CODE) return UNC_ERR_UNSUPPORTED;
    for (i = 0; i < n; i++) {
        int c = R3_BYTE();
        if (c < 0) return z->bi.err ? z->bi.err : UNC_ERR_CORRUPT;
        s->text[i] = (uint8_t)c;
    }
    return r3_filter(z, (uint32_t)v[0], (uint32_t)n);
}

/* ------------------------------------------------------------------ */
/* Sound: 2.0's forecast with three weights                            */
/* ------------------------------------------------------------------ */

typedef struct R3Tone {
    uint32_t err[7], at;
    int16_t  w[3], d[3], last;
    uint8_t  byte;
} R3Tone;

static uint32_t r3_abs(int32_t v) { return (uint32_t)(v < 0 ? -v : v); }

static UNC_NOINLINE uint8_t r3_sample(R3Tone *t, uint8_t diff, uint32_t count)
{
    int32_t sum, e = (int32_t)(int8_t)diff * 8;
    int i, best;
    uint8_t b;

    t->d[2] = t->d[1];
    t->d[1] = (int16_t)(t->last - t->d[0]);
    t->d[0] = t->last;
    sum = 8 * (int32_t)t->byte;
    for (i = 0; i < 3; i++) sum += (int32_t)t->w[i] * t->d[i];
    /* An arithmetic shift, as every compiler this builds under makes it. */
    b = (uint8_t)((sum >> 3) - diff);
    t->err[0] += r3_abs(e);
    for (i = 0; i < 3; i++) {
        t->err[1 + 2 * i] += r3_abs(e - t->d[i]);
        t->err[2 + 2 * i] += r3_abs(e + t->d[i]);
    }
    t->last = (int8_t)(b - t->byte);
    t->byte = b;
    if ((count & 31u) == 0) {
        best = 0;
        for (i = 1; i < 7; i++) if (t->err[i] < t->err[best]) best = i;
        for (i = 0; i < 7; i++) t->err[i] = 0;
        if (best) {
            int16_t *w = &t->w[(best - 1) >> 1];
            if (best & 1) { if (*w >= -16) --*w; }
            else if (*w < 16) ++*w;
        }
    }
    return b;
}

static int r3_audio(RarLz *z, const RarFilter *f)
{
    uint32_t ch = f->a, n = f->len, p = f->at, c, i, k;
    R3Tone *t;
    int err = UNC_OK;

    if (ch == 0 || ch > RAR_CHANNELS) return UNC_ERR_UNSUPPORTED;
    if (!(t = (R3Tone *)unc_alloc(z->al, ch * (uint32_t)sizeof *t)))
        return UNC_ERR_MEM;
    for (i = 0; i < ch * (uint32_t)sizeof *t; i++) ((uint8_t *)t)[i] = 0;
    for (c = 0; c < ch; c++) {
        t[c].at = p;
        if (c < n) p += (n - c + ch - 1) / ch;
    }
    for (i = c = k = 0; i < n && err == UNC_OK; i++) {
        err = unc_fork_put(z->out,
                           r3_sample(&t[c], z->win[t[c].at++ & z->mask], k));
        if (++c == ch) { c = 0; k++; }
    }
    unc_free(z->al, t);
    return err;
}

/* Pictures of three bytes a pixel, stored a colour after the other: each byte
 * less the one of its left, upper and upper left neighbours that is nearest
 * what those three foretell (PNG calls it Paeth's); then green was taken from
 * red and blue. `w` back is the upper left one. */
static void r3_picture(const RarLz *z, const RarFilter *f, uint8_t *to)
{
    uint32_t n = f->len, w = f->a, p = f->at, c, i;
    for (c = 0; c < 3; c++) {
        int left = 0;
        for (i = c; i < n; i += 3) {
            if (i >= w) {
                int up = to[i - w + 3], cat = to[i - w], a, b, d;
                a = up - cat;           /* the forecast less each of them */
                b = left - cat;
                d = a + b;
                if (a < 0) a = -a;
                if (b < 0) b = -b;
                if (d < 0) d = -d;
                if (a > b || a > d) left = b <= d ? up : cat;
            }
            left = (uint8_t)(left - z->win[p++ & z->mask]);
            to[i] = (uint8_t)left;
        }
    }
    for (i = f->b; i + 2 < n; i += 3) {
        to[i] = (uint8_t)(to[i] + to[i + 1]);
        to[i + 2] = (uint8_t)(to[i + 2] + to[i + 1]);
    }
}

/* Itanium: in a bundle of 16 bytes whose first five bits say which of its
 * three instructions may be a branch, one that is (5 in its top four bits)
 * has 20 bits at 13 with its place, in bundles, added. */
static void r3_itanium(const RarLz *z, const RarFilter *f, uint8_t *to)
{
    static const uint8_t slots[16] = { 4, 4, 6, 6, 0, 0, 7, 7,
                                       4, 4, 0, 0, 4, 4, 0, 0 };
    uint32_t place = (f->at - z->begin) >> 4, i;
    int32_t left = (int32_t)f->len - 21;

    for (i = 0; i < f->len; i++) to[i] = z->win[(f->at + i) & z->mask];
    if (left <= 0) return;
    for (; left >= 0; left -= 16, to += 16, place++) {
        int kind = (to[0] & 0x1F) - 0x10, m, at;
        if (kind < 0) continue;
        for (m = slots[kind], at = 42; m; m >>= 1, at += 41) {
            uint8_t *q = to + ((at - 24) >> 3);
            int by = (at - 24) & 7;
            uint32_t v;
            if (!(m & 1) || (unc_get_u16le(to + (at >> 3)) >> (at & 7) & 15) != 5)
                continue;
            v = unc_get_u32le(q);
            v = (v & ~(0xFFFFFu << by)) | (((v >> by) - place) & 0xFFFFFu) << by;
            q[0] = (uint8_t)v; q[1] = (uint8_t)(v >> 8);
            q[2] = (uint8_t)(v >> 16); q[3] = (uint8_t)(v >> 24);
        }
    }
}

/* The two that look back at what they wrote have a buffer for it. */
static int r3_whole(RarLz *z, const RarFilter *f)
{
    uint8_t *to;
    int err;
    if (f->kind == RARF_RGB && (f->a < 3 || f->b > 2)) return UNC_ERR_UNSUPPORTED;
    if (!(to = (uint8_t *)unc_alloc(z->al, f->len))) return UNC_ERR_MEM;
    if (f->kind == RARF_RGB) r3_picture(z, f, to);
    else r3_itanium(z, f, to);
    err = unc_fork_write(z->out, to, f->len);
    unc_free(z->al, to);
    return err;
}

static UNC_NOINLINE int r3_flush(RarLz *z)
{
    int err;
    while ((err = unc_rar_flush(z)) == RAR_FILTER) {
        const RarFilter *f = &z->f[0];
        if (z->nf > 1 && z->f[1].at == f->at) return UNC_ERR_UNSUPPORTED;
        if (f->kind < RARF_AUDIO) {
            err = unc_rar_filter(z);
        } else {
            err = f->kind == RARF_AUDIO ? r3_audio(z, f) : r3_whole(z, f);
            if (err == UNC_OK) unc_rar_done(z);
        }
        if (err != UNC_OK) return err;
    }
    /* A stretch the window cannot hold: what it needs would be written over. */
    if (err == UNC_OK && z->pos - z->flushed > z->cap - 512u &&
        z->cap > 4096u && z->pos != z->end)
        return UNC_ERR_CORRUPT;
    return err;
}

/* ------------------------------------------------------------------ */
/* The member                                                          */
/* ------------------------------------------------------------------ */

/* A match's distance from its symbol. */
static UNC_INLINE int32_t r3_far(RarLz *z, int32_t v)
{
    Rar3 *s = z->m3;
    int32_t back, x;
    int bits;

    if (v < 4) return v + 1;
    if (v < 36) {
        bits = (int)(v >> 1) - 1;
        back = (2 + (v & 1)) << bits;
    } else if (v < 48) {
        bits = 16;
        back = (v - 32) << 16;
    } else {
        bits = 18;
        back = 0x100000 + ((v - 48) << 18);
    }
    if (v < 10) {
        if ((x = unc_bitin_bits(&z->bi, bits)) < 0) return -1;
        return back + x + 1;
    }
    /* The low four bits have a code of their own. */
    if (bits > 4) {
        if ((x = unc_bitin_bits(&z->bi, bits - 4)) < 0) return -1;
        back += x << 4;
    }
    if (s->lows) {
        s->lows--;
    } else {
        x = unc_canon_decode(&s->code[2], &z->bi);
        if (x < 0) return -1;
        if (x == 16) s->lows = 15;      /* sixteen times what it was */
        else s->low = (uint8_t)x;
    }
    return back + s->low + 1;
}

UNC_HOT int unc_rar3_run(RarLz *z)
{
    Rar3 *s = z->m3;
    UncBitIn *bi = &z->bi;
    uint32_t end = z->end;
    int err, i;

    if (z->begin == end && !z->solid) return UNC_OK;
    z->nf = 0;
    if (!z->tables && (err = unc_rar3_tables(z)) != UNC_OK) return err;
    for (;;) {
        uint32_t back, n;
        int32_t v, x;

        if (z->pos == end) {
            if ((err = r3_flush(z)) != UNC_OK) return err;
            if (z->flushed != end) return UNC_ERR_CORRUPT;
            /* What the next member needs known is behind this one's last
             * byte: whether it brings tables, and filters named late. */
            if (!z->solid) return UNC_OK;
        } else if (RAR_FULL(z) && (err = r3_flush(z)) != UNC_OK) {
            return err;
        }
        if (s->ppm) {
            err = unc_rar_ppm_run(z, end, s->escape);
            if (err < 0) return err;
            v = err - RARP_ESCAPE;
            if (err < RARP_ESCAPE) {
                /* At the end with everything written, on to what is behind. */
                if (z->pos != end || z->flushed != end || !z->solid) continue;
                v = unc_rar_ppm_byte(z);
                if (v == s->escape) v = unc_rar_ppm_byte(z);
                else v = 2;
            }
            if (v == 0) {
                if ((err = unc_rar3_tables(z)) != UNC_OK) return err;
            } else if (v == 3) {
                if ((err = r3_describe(z)) != UNC_OK) return err;
            } else {                    /* 2, the end; or no more */
                z->tables = 0;
                return z->pos == end ? UNC_OK
                       : bi->err ? bi->err : UNC_ERR_CORRUPT;
            }
            continue;
        }
        v = unc_canon_decode(&s->code[0], bi);
        if (z->pos == end && (v < 256 || v > 257)) {
            z->tables = 0;
            return UNC_OK;
        }
        if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
        if (v < 256) { RAR_PUT(z, v); continue; }
        if (v == 256) {
            if ((x = unc_bitin_bits(bi, 1)) < 0) return bi->err;
            if (x) {
                if ((err = unc_rar3_tables(z)) != UNC_OK) return err;
                continue;
            }
            if ((x = unc_bitin_bits(bi, 1)) < 0) return bi->err;
            z->tables = (uint8_t)!x;
            return z->pos == end ? UNC_OK : UNC_ERR_CORRUPT;
        }
        if (v == 257) {
            if ((err = r3_describe(z)) != UNC_OK) return err;
            continue;
        }
        if (v == 258) {                 /* the last match again */
            if (z->run == 0) continue;
            if ((err = unc_rar_copy(z, z->back, z->run)) != UNC_OK) return err;
            continue;
        }
        if (v <= 262) {                 /* one of the last four distances */
            i = (int)v - 259;
            back = z->old[i];
            v = unc_canon_decode(&s->code[3], bi);
            if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
            if ((x = unc_bitin_bits(bi, r3_lenbits((int)v))) < 0) return bi->err;
            n = r3_lenbase[v] + 2u + (uint32_t)x;
        } else if (v <= 270) {          /* two bytes from close by */
            v -= 263;
            if ((x = unc_bitin_bits(bi, r3_nearbits[v])) < 0) return bi->err;
            back = r3_nearbase[v] + 1u + (uint32_t)x;
            n = 2;
            i = 3;
        } else {
            v -= 271;
            if ((x = unc_bitin_bits(bi, r3_lenbits((int)v))) < 0) return bi->err;
            n = r3_lenbase[v] + 3u + (uint32_t)x;
            v = unc_canon_decode(&s->code[1], bi);
            if (v < 0 || (x = r3_far(z, v)) < 0)
                return bi->err ? bi->err : UNC_ERR_CORRUPT;
            back = (uint32_t)x;
            if (back >= 0x2000) n++;
            if (back >= 0x40000) n++;
            i = 3;
        }
        for (; i > 0; i--) z->old[i] = z->old[i - 1];
        z->old[0] = z->back = back;
        z->run = n;
        if ((err = unc_rar_copy(z, back, n)) != UNC_OK) return err;
    }
}
