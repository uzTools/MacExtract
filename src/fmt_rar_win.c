/* fmt_rar_win.c — the window RAR's methods share, and the filters between it
 * and the file. In the image of each method.
 *
 * A filter (3.0's and 5.0's methods) changes a stretch of the output and
 * never the window, so matches go on seeing the bytes as they were decoded.
 * Those here read the stretch from the window and write as they go: no
 * memory for them but the window, which has to hold the stretch.
 *
 * Written from docs/formats/rar.md, *Filters*.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

UNC_NOINLINE int unc_rar_flush(RarLz *z)
{
    while (z->flushed != z->pos) {
        uint32_t at = z->flushed & z->mask, n = z->pos - z->flushed;
        int err;
        if (z->nf) {
            uint32_t to = z->f[0].at - z->flushed;
            if (to == 0) return z->f[0].len <= n ? RAR_FILTER : UNC_OK;
            if (n > to) n = to;
        }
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

/* ------------------------------------------------------------------ */
/* Filters                                                             */
/* ------------------------------------------------------------------ */

/* One more, behind those waiting. Its stretch lies in this member and does
 * not reach back past the one before it. */
int unc_rar_defer(RarLz *z, const RarFilter *f)
{
    const RarFilter *last = z->nf ? &z->f[z->nf - 1] : NULL;
    if (f->len == 0) return UNC_OK;
    if (f->at - z->begin > z->end - z->begin || f->len > z->end - f->at)
        return UNC_ERR_CORRUPT;
    if (f->len > z->cap || z->nf == RAR_FILTERS) return UNC_ERR_UNSUPPORTED;
    /* The same stretch again is a second filter over the first's output. */
    if (last && f->at - z->flushed < last->at + last->len - z->flushed &&
        (f->at != last->at || f->len != last->len))
        return UNC_ERR_CORRUPT;
    z->f[z->nf++] = *f;
    return UNC_OK;
}

/* The first filter's stretch is written. */
void unc_rar_done(RarLz *z)
{
    int i;
    z->flushed += z->f[0].len;
    z->nf--;
    for (i = 0; i < z->nf; i++) z->f[i] = z->f[i + 1];
}

/* A byte of each channel in turn, stored channel after channel, each as the
 * one before it in its channel less what is stored. */
static int rar_delta(RarLz *z, const RarFilter *f)
{
    uint32_t at[RAR_CHANNELS], n = f->len, p = f->at, i;
    uint8_t last[RAR_CHANNELS];
    uint32_t ch = f->a, c;
    int err;

    if (ch == 0 || ch > RAR_CHANNELS) return UNC_ERR_UNSUPPORTED;
    for (c = 0; c < ch; c++) {
        at[c] = p;
        last[c] = 0;
        if (c < n) p += (n - c + ch - 1) / ch;
    }
    for (i = c = 0; i < n; i++) {
        last[c] = (uint8_t)(last[c] - z->win[at[c]++ & z->mask]);
        if ((err = unc_fork_put(z->out, last[c])) != UNC_OK) return err;
        if (++c == ch) c = 0;
    }
    return UNC_OK;
}

/* x86: the four bytes behind an E8 (or E9) were made an address in 16 MB, so
 * that calls of one place look alike; they become a distance again. In 5.0
 * the place itself counts modulo 16 MB. */
static int rar_x86(RarLz *z, const RarFilter *f)
{
    uint32_t p = f->at, n = f->len, place = p - z->begin;
    int err, k;

    while (n) {
        uint8_t b = z->win[p++ & z->mask];
        n--;
        place++;
        if ((err = unc_fork_put(z->out, b)) != UNC_OK) return err;
        if ((b == 0xE8 || (b == 0xE9 && f->kind == RARF_E8E9)) && n >= 4) {
            uint32_t v = 0, here = z->m5 ? place & 0xFFFFFFu : place;
            for (k = 0; k < 4; k++) v |= (uint32_t)z->win[p++ & z->mask] << (8 * k);
            if (v & 0x80000000u) {
                if (!((v + here) & 0x80000000u)) v += 0x1000000u;
            } else if (v < 0x1000000u) {
                v -= here;
            }
            for (k = 0; k < 4; k++, v >>= 8)
                if ((err = unc_fork_put(z->out, (uint8_t)v)) != UNC_OK) return err;
            n -= 4;
            place += 4;
        }
    }
    return UNC_OK;
}

/* The first filter waiting, its stretch being in the window. */
int unc_rar_filter(RarLz *z)
{
    const RarFilter *f = &z->f[0];
    int err = f->kind == RARF_DELTA ? rar_delta(z, f)
            : f->kind == RARF_E8 || f->kind == RARF_E8E9 ? rar_x86(z, f)
            : UNC_ERR_UNSUPPORTED;
    if (err == UNC_OK) unc_rar_done(z);
    return err;
}
