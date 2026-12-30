/* fmt_rar5.c — RAR 5's method: an LZ over a window as large as the archive
 * says, in blocks that give their length, with four filters over the output.
 *
 * Written from docs/formats/rar.md, *Method 5.0*, which says where each fact
 * was read.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

#define R5_CODES (R5_MAIN + R5_DIST + R5_LOW + R5_LEN)

static int r5_tables(RarLz *z)
{
    Rar5 *s = z->m5;
    UncBitIn *bi = &z->bi;
    UncCanon *pre = &s->code[3];
    uint8_t pl[20];
    int32_t v, n, i;
    int err;

    z->tables = 0;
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
    for (i = 0; i < R5_CODES; ) {
        uint8_t fill = 0;
        v = unc_canon_decode(pre, bi);
        if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
        if (v < 16) { s->len[i++] = (uint8_t)v; continue; }
        if (v < 18) {
            if (i == 0) return UNC_ERR_CORRUPT;
            fill = s->len[i - 1];
        }
        n = unc_bitin_bits(bi, v & 1 ? 7 : 3);
        if (n < 0) return bi->err;
        for (n += v & 1 ? 11 : 3; n && i < R5_CODES; n--) s->len[i++] = fill;
    }
    if ((err = unc_canon_build_ext(&s->code[0], s->len, R5_MAIN, s->syms,
                                   R5_MAIN, 0)) != UNC_OK ||
        (err = unc_canon_build(&s->code[1], s->len + R5_MAIN, R5_DIST)) != UNC_OK ||
        (err = unc_canon_build(&s->code[2], s->len + R5_MAIN + R5_DIST,
                               R5_LOW)) != UNC_OK ||
        (err = unc_canon_build(&s->code[3], s->len + R5_MAIN + R5_DIST + R5_LOW,
                               R5_LEN)) != UNC_OK)
        return err;
    z->tables = 1;
    return UNC_OK;
}

/* A block's header: flags, a check, and its length in one to three bytes. */
static UNC_NOINLINE int r5_block(RarLz *z)
{
    Rar5 *s = z->m5;
    UncBitIn *bi = &z->bi;
    int32_t flags, check, v, i, k;

    unc_bitin_align(bi);
    if ((flags = unc_bitin_bits(bi, 8)) < 0 ||
        (check = unc_bitin_bits(bi, 8)) < 0) return bi->err;
    k = ((flags >> 3) & 3) + 1;
    if (k == 4) return UNC_ERR_CORRUPT;
    s->bytes = 0;
    check ^= 0x5A ^ flags;
    for (i = 0; i < k; i++) {
        if ((v = unc_bitin_bits(bi, 8)) < 0) return bi->err;
        s->bytes |= (uint32_t)v << (8 * i);
        check ^= v;
    }
    if (check || s->bytes == 0) return UNC_ERR_CORRUPT;
    s->bits = (uint8_t)((flags & 7) + 1);
    s->last = (uint8_t)(flags & 0x40);
    s->from = unc_bitin_bytepos(bi);
    s->open = 1;
    if (flags & 0x80) return r5_tables(z);
    return z->tables ? UNC_OK : UNC_ERR_CORRUPT;
}

/* Is the block read to its last bit? */
static UNC_INLINE int r5_spent(const RarLz *z)
{
    const Rar5 *s = z->m5;
    const UncBufIn *in = &z->in;
    /* What has left the buffer, the few bytes in `bitbuf` with it. */
    uint32_t took = in->lenfed - in->len + in->pos - s->from;
    if (took < s->bytes) return 0;
    return (took - s->bytes) * 8u + 8u >= (uint32_t)z->bi.nbits + s->bits;
}

static int32_t r5_length(RarLz *z, int32_t v)
{
    int32_t x;
    int bits;
    if (v < 8) return v + 2;
    bits = (int)(v >> 2) - 1;
    if ((x = unc_bitin_bits(&z->bi, bits)) < 0) return -1;
    return ((4 + (v & 3)) << bits) + x + 2;
}

static int r5_number(RarLz *z, uint32_t *out)
{
    int32_t n = unc_bitin_bits(&z->bi, 2), v, i;
    *out = 0;
    for (i = 0; n >= 0 && i <= n; i++) {
        if ((v = unc_bitin_bits(&z->bi, 8)) < 0) return z->bi.err;
        *out |= (uint32_t)v << (8 * i);
    }
    return n < 0 ? z->bi.err : UNC_OK;
}

static UNC_NOINLINE int r5_describe(RarLz *z)
{
    static const uint8_t kinds[4] = { RARF_DELTA, RARF_E8, RARF_E8E9, RARF_ARM };
    RarFilter f;
    int32_t v;
    int err;
    if ((err = r5_number(z, &f.at)) != UNC_OK ||
        (err = r5_number(z, &f.len)) != UNC_OK) return err;
    f.at += z->pos;
    f.a = f.b = 0;
    if ((v = unc_bitin_bits(&z->bi, 3)) < 0) return z->bi.err;
    if (v > 3) return UNC_ERR_UNSUPPORTED;
    f.kind = kinds[v];
    if (v == 0) {
        if ((v = unc_bitin_bits(&z->bi, 5)) < 0) return z->bi.err;
        f.a = (uint32_t)v + 1u;
    }
    return unc_rar_defer(z, &f);
}

/* ARM: a branch with link (EB in the top byte of four) has its place, in
 * fours, added; it is taken off again. */
static int r5_arm(RarLz *z, const RarFilter *f)
{
    uint32_t p = f->at, n = f->len, place = (p - z->begin) >> 2, v;
    int err, k;
    for (; n >= 4; n -= 4, place++) {
        for (v = 0, k = 0; k < 4; k++) v |= (uint32_t)z->win[p++ & z->mask] << (8 * k);
        if (v >> 24 == 0xEB) v = 0xEB000000u | ((v - place) & 0xFFFFFFu);
        for (k = 0; k < 4; k++, v >>= 8)
            if ((err = unc_fork_put(z->out, (uint8_t)v)) != UNC_OK) return err;
    }
    while (n--)
        if ((err = unc_fork_put(z->out, z->win[p++ & z->mask])) != UNC_OK)
            return err;
    return UNC_OK;
}

static UNC_NOINLINE int r5_flush(RarLz *z)
{
    int err;
    while ((err = unc_rar_flush(z)) == RAR_FILTER) {
        if (z->nf > 1 && z->f[1].at == z->f[0].at) return UNC_ERR_UNSUPPORTED;
        if (z->f[0].kind != RARF_ARM) err = unc_rar_filter(z);
        else if ((err = r5_arm(z, &z->f[0])) == UNC_OK) unc_rar_done(z);
        if (err != UNC_OK) return err;
    }
    if (err == UNC_OK && z->pos != z->end && z->nf &&
        z->pos - z->flushed > z->cap - 4352u)
        return UNC_ERR_UNSUPPORTED;     /* a stretch the window cannot hold */
    return err;
}

UNC_HOT int unc_rar5_run(RarLz *z)
{
    Rar5 *s = z->m5;
    UncBitIn *bi = &z->bi;
    int err, i;

    s->open = s->last = 0;
    z->nf = 0;
    while (z->pos != z->end) {
        uint32_t back;
        int32_t v, x, n;

        if (RAR_FULL(z) && (err = r5_flush(z)) != UNC_OK) return err;
        if (!s->open || r5_spent(z)) {
            if (s->open && s->last) return UNC_ERR_CORRUPT;
            if ((err = r5_block(z)) != UNC_OK) return err;
            continue;
        }
        v = unc_canon_decode(&s->code[0], bi);
        if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
        if (v < 256) { RAR_PUT(z, v); continue; }
        if (v == 256) {
            if ((err = r5_describe(z)) != UNC_OK) return err;
            continue;
        }
        if (v == 257) {                 /* the last match again */
            if (z->run && (err = unc_rar_copy(z, z->old[0], z->run)) != UNC_OK)
                return err;
            continue;
        }
        if (v < 262) {                  /* one of the last four distances */
            i = (int)v - 258;
            back = z->old[i];
            v = unc_canon_decode(&s->code[3], bi);
            if (v < 0 || (n = r5_length(z, v)) < 0)
                return bi->err ? bi->err : UNC_ERR_CORRUPT;
        } else {
            if ((n = r5_length(z, v - 262)) < 0) return bi->err;
            v = unc_canon_decode(&s->code[1], bi);
            if (v < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
            if (v < 4) {
                back = (uint32_t)v + 1u;
            } else {
                int bits = (int)(v >> 1) - 1;
                back = (uint32_t)(2 + (v & 1)) << bits;
                if (bits < 4) {
                    if ((x = unc_bitin_bits(bi, bits)) < 0) return bi->err;
                } else {
                    /* Up to 26 above the low four, which have a code. */
                    if (bits > 20) {
                        if ((x = unc_bitin_bits(bi, bits - 20)) < 0) return bi->err;
                        back += (uint32_t)x << 20;
                        bits = 20;
                    }
                    if ((x = unc_bitin_bits(bi, bits - 4)) < 0) return bi->err;
                    back += (uint32_t)x << 4;
                    x = unc_canon_decode(&s->code[2], bi);
                    if (x < 0) return bi->err ? bi->err : UNC_ERR_CORRUPT;
                }
                back += (uint32_t)x + 1u;
            }
            if (back > 0x100) n++;
            if (back > 0x2000) n++;
            if (back > 0x40000) n++;
            i = 3;
        }
        for (; i > 0; i--) z->old[i] = z->old[i - 1];
        z->old[0] = back;
        z->run = (uint32_t)n;
        if ((err = unc_rar_copy(z, back, (uint32_t)n)) != UNC_OK) return err;
    }
    if ((err = r5_flush(z)) != UNC_OK) return err;
    if (z->flushed != z->end) return UNC_ERR_CORRUPT;
    /* The codes the next member goes on with may be behind this one's last
     * byte, and an empty member may be nothing but them. What is wrong there
     * is the next one's to say. */
    while (z->solid && !(s->open && s->last && r5_spent(z))) {
        if (!s->open || r5_spent(z)) {
            if (r5_block(z) != UNC_OK) break;
        } else if (unc_canon_decode(&s->code[0], bi) != 256 ||
                   r5_describe(z) != UNC_OK) {
            break;
        }
    }
    return UNC_OK;
}
