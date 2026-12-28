/*
 * fmt_fragseg_probe.c — one piece of a file cut by Kirk Hedden's SplitIt!
 * (2.0, 1998): the probe, the set's identity (describe and match) and what
 * the joiner asks of a piece it opens, all in the sniffer's image. The
 * pieces join into one file (src/unc_segment.c).
 *
 *   every piece   0  u16  its number, from 1
 *   piece 1 only  2  u32  data fork length of the original
 *                 6  u32  resource fork length
 *                10  its creator, then its type
 *
 * and then the original's bytes, data fork first. That is all: no
 * signature, no checksum, no dates or Finder flags, no name, no count, and
 * nothing in a later piece to say which set it is of. On the Macintosh the
 * pieces have the type `FRAG`, creator `SPLT`, and the original's name with
 * the piece's number after it.
 *
 * What can be known all the same: every piece but the last is one length,
 * the header's bytes in it, so piece 1 and the two fork lengths say how many
 * pieces there are and how long each has to be. A piece of any other length
 * is refused. One of the right length and number out of another set still
 * joins, and is why a host that looks for pieces by itself also goes by the
 * name (unc_segment_match in include/macextract.h).
 *
 * Source: SplitIt! 2.0's own code (Macintosh Garden, splitit.sit), CODE 1:
 *   +0xa6b6 cuts, +0x995c joins, and the pieces it cut from files made here.
 *
 * Harness: tests/harness/run_splitters.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define FS_HEAD1  18u
#define FS_HEAD    2u
#define FS_LEN    18         /* desc->fp[18..21]: the length of a piece */

/* The number of pieces of `size` bytes that `total` payload bytes make, or
 * 0 where piece 1 is not that long. */
static uint32_t fs_count(uint32_t total, uint32_t size)
{
    uint32_t first = size - FS_HEAD1, each = size - FS_HEAD;
    if (total <= first) return total == first ? 1 : 0;
    return 1 + (total - first + each - 1) / each;
}

/* Four bytes a type or a creator is made of: printable MacRoman. */
static int fs_code(const uint8_t *p)
{
    int i;
    for (i = 0; i < 4; i++)
        if (p[i] < 0x20 || p[i] == 0x7F) return 0;
    return 1;
}

int unc_fragseg_describe(UncIO *io, UncSegmentDesc *desc)
{
    uint8_t h[FS_HEAD1];
    uint32_t data, rsrc, n, i, size = unc_io_size32(io);

    if (size == UNC_SIZE_UNKNOWN || size <= FS_HEAD1 ||
        unc_read_at(io, 0, h, (int32_t)sizeof h) != UNC_OK ||
        h[0] != 0 || h[1] != 1 || !fs_code(h + 10) || !fs_code(h + 14))
        return UNC_ERR_FORMAT;
    data = unc_get_u32be(h + 2);
    rsrc = unc_get_u32be(h + 6);
    if (data > UNC_MAC_MAX || rsrc > UNC_MAC_MAX) return UNC_ERR_FORMAT;
    n = fs_count(data + rsrc, size);
    if (n == 0 || n > UNC_SEG_MAX_PARTS) return UNC_ERR_FORMAT;
    for (i = 0; i < sizeof *desc; i++) ((uint8_t *)desc)[i] = 0;
    for (i = 0; i < FS_HEAD1; i++) desc->fp[i] = h[i];
    unc_put_u32be(desc->fp + FS_LEN, size);
    desc->scheme = UNC_FORMAT_FRAGSEG;
    desc->part = 1;
    desc->nparts = (uint16_t)n;
    desc->head_len = FS_HEAD;
    desc->data_size = data;
    desc->rsrc_size = rsrc;
    desc->total = data + rsrc;
    desc->creator = unc_get_u32be(h + 10);
    desc->type = unc_get_u32be(h + 14);
    return UNC_OK;
}

UncFormat unc_fragseg_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    UncSegmentDesc d;
    /* The two bytes first: this runs on whatever nothing else claimed. */
    if (len < (int32_t)FS_HEAD1 || head[0] != 0 || head[1] != 1)
        return UNC_FORMAT_UNKNOWN;
    return unc_fragseg_describe(io, &d) == UNC_OK ? UNC_FORMAT_FRAGSEG
                                                  : UNC_FORMAT_UNKNOWN;
}

/* `len` is the whole file's length, which is most of what a piece has to
 * show (include/macextract.h). */
int unc_fragseg_match(const UncSegmentDesc *desc, const uint8_t *head,
                      int32_t len)
{
    uint32_t part, size = unc_get_u32be(desc->fp + FS_LEN), want = size;
    int i;

    if (len < (int32_t)FS_HEAD) return 0;
    part = unc_get_u16be(head);
    if (part < 1 || part > desc->nparts) return 0;
    if (part > 1 && part == desc->nparts)
        want = desc->total + FS_HEAD1 - (part - 1) * (size - FS_HEAD);
    if ((uint32_t)len != want) return 0;
    if (part == 1)
        for (i = 2; i < (int)FS_HEAD1; i++)
            if (head[i] != desc->fp[i]) return 0;
    return (int)part;
}

#ifndef UNC_AT_OVERLAY   /* ovl_sniff's on the Macintosh (fmt_sitseg.c) */
/* What the joiner asks of a piece it has opened: that it could be the one
 * wanted, and where its bytes begin. */
int unc_fragseg_head(const UncSegmentDesc *d, UncIO *io, int part,
                     uint32_t size, uint32_t *out)
{
    uint8_t h[FS_HEAD1];

    if (unc_read_at(io, 0, h, part == 1 ? (int32_t)FS_HEAD1 : (int32_t)FS_HEAD)
        != UNC_OK) return UNC_ERR_TRUNCATED;
    if (unc_fragseg_match(d, h, (int32_t)size) != part) return UNC_ERR_CORRUPT;
    out[0] = part == 1 ? FS_HEAD1 : FS_HEAD;
    return UNC_OK;
}
#endif
