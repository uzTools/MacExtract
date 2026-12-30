/* fmt_rar_probe.c — RAR's probe, in the sniffer's image and the reader's.
 *
 * Three markers: "Rar!" 1A 07 00, RAR 1.5's to 4's; the same with 01 before
 * the zero, RAR 5's and later; and "RE~^", RAR 1.3 and 1.4's. At the file's
 * start or, in a program (a DOS, OS/2 or Windows self-extractor, "MZ"),
 * behind the code.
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

/* RAR 5's archive flags as 1.5's: a volume, solid. */
uint8_t unc_rar5_flags(uint32_t v)
{
    return (uint8_t)((v & 1u ? RAR_VOLUME : 0) | (v & 4u ? RAR_SOLID : 0));
}

/* RAR 5's first block: the archive's, or the one that says all after it is
 * encrypted. Such an archive cannot say whether it is a part of a set, so it
 * is taken for one: a set of one file is read as well. */
static int rar_try5(RarRead rd, void *ctx, uint32_t size, uint32_t at, RarMain *m)
{
    uint8_t b[RAR_LOOK];
    uint32_t v[8], n = 0, i, k = 4, end;

    at += 8;
    if (size - at < 13) return UNC_ERR_FORMAT;
    end = size - at < RAR_LOOK ? size - at : RAR_LOOK;
    if (rd(ctx, at, b, (int32_t)end) != UNC_OK) return UNC_ERR_FORMAT;
    /* Size, type, flags; the lengths they name; the archive's own. */
    for (i = 0; i < 6; i++) {
        uint32_t s = 0;
        v[i] = 0;
        if ((i == 3 && !(v[2] & 1)) || (i == 4 && !(v[2] & 2))) continue;
        do {
            if (k == end || s > 21) return UNC_ERR_FORMAT;
            v[i] |= (uint32_t)(b[k] & 0x7F) << s;
            s += 7;
        } while (b[k++] & 0x80);
        if (i == 0) n = k + v[0];
    }
    if ((v[1] != 1 && v[1] != 4) || n > size - at || v[0] < 3) return UNC_ERR_FORMAT;
    m->five = 1;
    m->next = at;
    if (v[1] == 4) {
        m->sealed = 1;
        m->flags = RAR_VOLUME;
        return UNC_OK;
    }
    m->flags = unc_rar5_flags(v[5]);
    m->next = at + n;
    return UNC_OK;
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
    m->five = m->sealed = 0;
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
    m->old = 0;
    if (rar_is(h, "Rar!\x1a\x07\x01", 8)) return rar_try5(rd, ctx, size, at, m);
    if (!rar_is(h, "Rar!\x1a\x07", 7) || h[9] != 0x73) return UNC_ERR_FORMAT;
    n = unc_get_u16le(h + 12);
    if (n < 13) return UNC_ERR_FORMAT;
    m->flags = h[10];
    m->sealed = (h[10] & 0x80u) != 0;
    at += 7;
    if (n > size - at) return UNC_ERR_FORMAT;
    m->next = at += n;
    if (m->sealed) return UNC_OK;
    /* A few blocks may stand before the first member. */
    for (i = 0; i < 8 && size - at >= 32; i++) {
        uint32_t add = 0;
        if (rd(ctx, at, b, 32) != UNC_OK) return UNC_ERR_FORMAT;
        if (b[2] == 0x74) return b[24] <= 36 ? UNC_OK : UNC_ERR_FORMAT;
        n = unc_get_u16le(b + 5);
        if (b[4] & 0x80u) add = unc_get_u32le(b + 7);
        if (n < 7 || n > size - at || add > size - at - n) break;
        at += n + add;
    }
    return size - m->next < 7 ? UNC_OK : UNC_ERR_FORMAT;
}

/* Where a Windows program ends and what it carries begins: the end of its
 * last section, or 0. RAR 3's own self-extractor and later ones are too long
 * to be looked through (91,648 to 504,832 bytes in seven), and the archive
 * is right there in each.
 * Source: Microsoft's PE format, *COFF File Header* and *Section Table*. */
static uint32_t rar_pe_end(RarRead rd, void *ctx, uint32_t size)
{
    uint8_t b[40];
    uint32_t at, n, end = 0;

    if (size < 512 || rd(ctx, 60, b, 4) != UNC_OK) return 0;
    at = unc_get_u32le(b);
    if (at > size - 64 || rd(ctx, at, b, 24) != UNC_OK || !rar_is(b, "PE\0", 4))
        return 0;
    n = unc_get_u16le(b + 6);
    if (n > 96) return 0;
    for (at += 24u + unc_get_u16le(b + 20); n; n--, at += 40) {
        uint32_t e;
        if (at > size - 40 || rd(ctx, at, b, 40) != UNC_OK) return 0;
        e = unc_get_u32le(b + 16) + unc_get_u32le(b + 20);
        if (e > end) end = e;
    }
    return end;
}

int unc_rar_main(RarRead rd, void *ctx, uint32_t size, RarMain *m)
{
    uint8_t b[256 + RAR_LOOK];
    uint32_t at = 0, i, n;

    if (size < 20 || rd(ctx, 0, b, 20) != UNC_OK) return UNC_ERR_FORMAT;
    if (b[0] == 'R') return rar_try(rd, ctx, size, 0, b, m);
    if (b[0] != 'M' || b[1] != 'Z') return UNC_ERR_FORMAT;
    n = rar_pe_end(rd, ctx, size);
    if (n && size > 20 && n <= size - 20) {
        i = size - n < RAR_LOOK ? size - n : RAR_LOOK;
        if (rd(ctx, n, b, (int32_t)i) == UNC_OK &&
            rar_try(rd, ctx, size, n, b, m) == UNC_OK) return UNC_OK;
    }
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
