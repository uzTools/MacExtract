/* fmt_rar_probe.c — RAR's probe, in the sniffer's image and the reader's.
 *
 * Two markers: "Rar!" 1A 07 00, RAR 1.5's and every later one's up to 4,
 * and "RE~^", RAR 1.3 and 1.4's. At the file's start or, in a program (a
 * DOS, OS/2 or Windows self-extractor, "MZ"), behind the code. RAR 3 kept
 * the first marker, so what tells its archives is the version its first
 * member asks for; they are not claimed.
 *
 * Source: docs/formats/rar.md, *The containers*.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

#define RAR_LOOK 32             /* bytes at a marker that decide */

static int rar_is(const uint8_t *p, const char *s, int n)
{
    int i;
    for (i = 0; i < n; i++) if (p[i] != (uint8_t)s[i]) return 0;
    return 1;
}

/* The container that would start at `at`, whose first RAR_LOOK bytes (fewer
 * at the end of a file) are `h`. */
static int rar_try(RarRead rd, void *ctx, uint32_t size, uint32_t at,
                   const uint8_t *h, RarMain *m)
{
    uint8_t b[RAR_LOOK];
    uint32_t n;
    int i;

    m->base = at;
    if (rar_is(h, "RE~^", 4)) {
        n = unc_get_u16le(h + 4);
        m->old = 1;
        m->flags = h[6];
        if (n < 7 || n > size - at) return UNC_ERR_FORMAT;
        m->next = at + n;
        /* The marker is four bytes: the first member has to look like one. */
        if (size - m->next < 21 || rd(ctx, m->next, b, 21) != UNC_OK)
            return UNC_ERR_FORMAT;
        return b[19] && 21u + b[19] <= unc_get_u16le(b + 10) && b[20] <= 5 &&
               b[18] <= 13 ? UNC_OK : UNC_ERR_FORMAT;
    }
    if (!rar_is(h, "Rar!\x1a\x07", 7) || h[9] != 0x73) return UNC_ERR_FORMAT;
    n = unc_get_u16le(h + 12);
    if (n < 13 || (h[10] & 0x80u)) return UNC_ERR_FORMAT; /* 3's: encrypted headers */
    m->old = 0;
    m->flags = h[10];
    at += 7;
    if (n > size - at) return UNC_ERR_FORMAT;
    m->next = at += n;
    /* A few blocks may stand before the first member. */
    for (i = 0; i < 8 && size - at >= 32; i++) {
        uint32_t add = 0;
        if (rd(ctx, at, b, 32) != UNC_OK) return UNC_ERR_FORMAT;
        if (b[2] == 0x74) return b[24] <= 26 ? UNC_OK : UNC_ERR_FORMAT;
        n = unc_get_u16le(b + 5);
        if (b[4] & 0x80u) add = unc_get_u32le(b + 7);
        if (n < 7 || n > size - at || add > size - at - n) break;
        at += n + add;
    }
    return size - m->next < 7 ? UNC_OK : UNC_ERR_FORMAT;
}

int unc_rar_main(RarRead rd, void *ctx, uint32_t size, RarMain *m)
{
    uint8_t b[256 + RAR_LOOK];
    uint32_t at = 0, i, n;

    if (size < 20 || rd(ctx, 0, b, 20) != UNC_OK) return UNC_ERR_FORMAT;
    if (b[0] == 'R') return rar_try(rd, ctx, size, 0, b, m);
    if (b[0] != 'M' || b[1] != 'Z') return UNC_ERR_FORMAT;
    if (size > RAR_SFX_SCAN) n = RAR_SFX_SCAN;
    else n = size;
    /* 256 places a read, each with the bytes that decide behind it. */
    for (; at + 20 <= n; at += 256) {
        uint32_t k = size - at;
        if (k > sizeof b) k = sizeof b;
        if (rd(ctx, at, b, (int32_t)k) != UNC_OK) break;
        for (i = 0; i < 256 && i + 20 <= k; i++)
            if (b[i] == 'R' &&
                rar_try(rd, ctx, size, at + i, b + i, m) == UNC_OK)
                return UNC_OK;
    }
    return UNC_ERR_FORMAT;
}

static int rar_probe_read(void *ctx, uint32_t at, void *buf, int32_t len)
{
    return unc_read_at((UncIO *)ctx, at, buf, len);
}

static UncFormat rar_probe(const uint8_t *head, int32_t len, UncIO *io, int c)
{
    RarMain m;
    if (len < 20 || !io || head[0] != c ||
        unc_rar_main(rar_probe_read, io, unc_io_size32(io), &m) != UNC_OK)
        return UNC_FORMAT_UNKNOWN;
    return (m.flags & RAR_VOLUME) ? UNC_FORMAT_RARSEG : UNC_FORMAT_RAR;
}

UncFormat unc_rar_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    return rar_probe(head, len, io, 'R');
}

UncFormat unc_rarsfx_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    return rar_probe(head, len, io, 'M');
}

/* One part of a split archive. Nothing in it says which set it is of, or
 * which part: RAR goes by the names, NAME.rar (or .exe), NAME.r00, NAME.r01,
 * and so does the host (unc_segment_name_part). */
int unc_rar_describe(UncIO *io, UncSegmentDesc *desc)
{
    uint8_t h[20];
    uint32_t i;
    if (unc_read_at(io, 0, h, 20) != UNC_OK ||
        rar_probe(h, 20, io, h[0]) != UNC_FORMAT_RARSEG)
        return UNC_ERR_FORMAT;
    for (i = 0; i < sizeof *desc; i++) ((uint8_t *)desc)[i] = 0;
    desc->scheme = UNC_FORMAT_RARSEG;
    desc->part = 1;
    desc->total = UNC_SIZE_UNKNOWN;
    return UNC_OK;
}
