/*
 * fmt_svseg_probe.c — one piece of a file cut by Keith Turner's SplitsVille
 * (ShadeTree Programming, 1.0.1, 2000): the probe and the set's identity
 * (describe and match), all in the sniffer's image. The pieces join into one
 * file (src/unc_segment.c).
 *
 * Every piece starts with the same 76 bytes, but for its number:
 *
 *     0  1, 0, 1    (1.0.1: the version is a reading, and is not asked for)
 *     3  the original's name, zeros after it: 31 bytes, and a name that
 *        fills them is ended by the count's high byte
 *    34  u16  number of pieces, WRONG for some files: see below
 *    36  u16  this piece's number, from 1; 38 u16 0
 *    40  u32  the size asked for a piece, 64,000 at least
 *    44  u32  data fork length of the original
 *    48  u32  resource fork length
 *    52  modification date, then creation date, as the Macintosh keeps them
 *    60  the original's file attributes, one byte, then three of 0
 *    64  its creator, then its type
 *    72  76, one byte, then three of 0
 *
 * and then the original's bytes, data fork first, running on into the
 * resource fork. No checksum and no Finder flags. The pieces are NAME@1 and
 * so on, type `CHOP`, creator `KDT2`; the first is as a rule an application
 * (`APPL`, `KDT3`) that joins the set, all of it in the resource fork and
 * counted in the size, so that its data fork is shorter by as much.
 *
 * The number of pieces is not believed. The program divides the bytes by
 * the size and adds one, and one more where what is left over is LESS than
 * the headers take, which is the wrong way round: it counts one too many
 * or one too few when the last piece is nearly empty or the one before it
 * nearly full. Where it is one too few its own joiner never ends (measured,
 * made-splitsville-data). The two fork lengths say when a set is whole, and
 * a set that holds more than they say is refused (SegHooks.exact).
 *
 * Source: SplitsVille 1.0.1's own code (Macintosh Garden,
 *   splits-ville-101.hqx), CODE 1: +0x825a fills the header in, +0x8e6c
 *   writes the pieces, +0x7c6e joins; its SV_Reassembler_1.0.1's CODE 1
 *   +0x30f0 joins too; and the pieces it cut from files made here.
 *
 * Harness: tests/harness/run_splitters.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define SV_HEAD    76u
#define SV_NAME     3
#define SV_COUNT   34
#define SV_PART    36
#define SV_SIZE    40
#define SV_DATALEN 44
#define SV_RSRCLEN 48
#define SV_MTIME   52
#define SV_CTIME   56
#define SV_CREATOR 64
#define SV_TYPE    68
#define SV_LEAST   64000u    /* the program takes no smaller size */

/* The name's length, or 0 where these are not a piece's first 76 bytes. */
static uint32_t sv_ok(const uint8_t *h)
{
    uint32_t n = 0, size, data, rsrc, part;

    if (h[0] != 1 || h[1] != 0 || unc_get_u32be(h + 72) != SV_HEAD << 24 ||
        unc_get_u16be(h + 38) != 0 || h[61] || h[62] || h[63])
        return 0;
    size = unc_get_u32be(h + SV_SIZE);
    data = unc_get_u32be(h + SV_DATALEN);
    rsrc = unc_get_u32be(h + SV_RSRCLEN);
    part = unc_get_u16be(h + SV_PART);
    if (size < SV_LEAST || data > UNC_MAC_MAX || rsrc > UNC_MAC_MAX ||
        part < 1 || part > UNC_SEG_MAX_PARTS ||
        (data + rsrc) / (size - SV_HEAD) >= UNC_SEG_MAX_PARTS)
        return 0;
    while (n < SV_COUNT - SV_NAME && h[SV_NAME + n]) n++;
    return n;
}

/* What every piece of one cut repeats: the size, both lengths and both
 * dates, the type, and the count, right or wrong. The name is compared
 * beside it. */
static void sv_print(const uint8_t *h, uint8_t *fp)
{
    int i;
    for (i = 0; i < 20; i++) fp[i] = h[SV_SIZE + i];
    for (i = 0; i < 4; i++) fp[20 + i] = h[SV_TYPE + i];
    fp[24] = h[SV_COUNT];
    fp[25] = h[SV_COUNT + 1];
}

UncFormat unc_svseg_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    (void)io;
    return len >= (int32_t)SV_HEAD && sv_ok(head) ? UNC_FORMAT_SVSEG
                                                  : UNC_FORMAT_UNKNOWN;
}

int unc_svseg_describe(UncIO *io, UncSegmentDesc *desc)
{
    uint8_t h[SV_HEAD];
    uint32_t i, n;

    if (unc_read_at(io, 0, h, (int32_t)sizeof h) != UNC_OK ||
        (n = sv_ok(h)) == 0)
        return UNC_ERR_FORMAT;
    for (i = 0; i < sizeof *desc; i++) ((uint8_t *)desc)[i] = 0;
    for (i = 0; i < n; i++) desc->name[i] = h[SV_NAME + i];
    desc->name_len = (uint16_t)n;
    sv_print(h, desc->fp);
    desc->scheme = UNC_FORMAT_SVSEG;
    desc->part = unc_get_u16be(h + SV_PART);
    desc->head_len = SV_HEAD;
    desc->data_size = unc_get_u32be(h + SV_DATALEN);
    desc->rsrc_size = unc_get_u32be(h + SV_RSRCLEN);
    desc->total = desc->data_size + desc->rsrc_size;
    desc->mod_date = unc_get_u32be(h + SV_MTIME);
    desc->create_date = unc_get_u32be(h + SV_CTIME);
    desc->creator = unc_get_u32be(h + SV_CREATOR);
    desc->type = unc_get_u32be(h + SV_TYPE);
    return UNC_OK;
}

int unc_svseg_match(const UncSegmentDesc *desc, const uint8_t *head,
                    int32_t len)
{
    uint8_t fp[UNC_SEG_FP_LEN];
    uint32_t i;

    if (len < (int32_t)SV_HEAD || sv_ok(head) != desc->name_len) return 0;
    sv_print(head, fp);
    for (i = 0; i < UNC_SEG_FP_LEN; i++)
        if (fp[i] != desc->fp[i]) return 0;
    for (i = 0; i < desc->name_len; i++)
        if (head[SV_NAME + i] != desc->name[i]) return 0;
    return (int)unc_get_u16be(head + SV_PART);
}
