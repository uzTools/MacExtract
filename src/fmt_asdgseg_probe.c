/*
 * fmt_asdgseg_probe.c — one piece of a file cut by ASDG's Split & Join
 * (1992; "File format by Joe Porkka", shipped with ADPro): the probe, the
 * set's identity (describe) and what the joiner asks of a piece it opens,
 * all in the sniffer's image. The pieces join into one file
 * (src/unc_segment.c).
 *
 * A piece is an IFF file. Every number is big-endian; the Macintosh program
 * writes these chunks, in this order, whatever the file cut:
 *
 *     0  'FORM', the file's length less 12, 'SPLT'
 *    12  'INFO', 28:  20  data fork length of the original
 *                     24  0
 *                     28  where in the data fork this piece starts
 *                     32  piece number, from 0
 *                     36  modification date
 *                     40  0, 0
 *    48  'EOF ', 4:   56  1 in the last piece, else 0
 *    60  'CHKS', 4:   68  sum of this piece's data fork bytes
 *    72  'TYPE', 30:  80  type, creator, Finder flags (2)
 *                     90  creation date
 *                     94  resource fork length of the original
 *                     98  where in the resource fork this piece starts
 *                    102  sum of this piece's resource fork bytes
 *                    106  when the file was cut: one value for the set
 *   110  'NAME', the original's name
 *        'BODY', this piece's data fork bytes; 'RSRC', its resource fork
 *                bytes. Both are always there, one of them empty but in the
 *                piece the data fork ends in.
 *
 * A name of odd length is followed by one byte that is not in it. A BODY of
 * odd length is not, though the program's reader skips one there, as IFF
 * would have it, and makes no file of such a set. The byte left
 * over is at the end of the file. Both places are looked in here. The dates
 * are seconds from 1 January 1970, six hours behind the Macintosh's clock
 * (AS_EPOCH), and 0 for one earlier. The program compares both dates and
 * the cutting time to tell one set's pieces from another's, and any order of
 * chunks is good enough for it; what no Macintosh wrote is not claimed here.
 *
 * Source: Split & Join 1.2.1's own code (Macintosh Garden,
 *   asdg-split-join.sit): CODE 10 writes a piece (+0x450 the header, +0x2e8
 *   a fork's chunk, +0x56c the numbers known last), CODE 11 reads one
 *   (+0x120; +0x3be steps over a chunk) and joins (+0x496), CODE 22 +0x1ee
 *   is the sum and +0x80e the dates; and the pieces it cut from files made here.
 *
 * Harness: tests/harness/run_splitters.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define AS_DATALEN  20
#define AS_PART     32
#define AS_MTIME    36
#define AS_LAST     56
#define AS_TYPE     80
#define AS_CREATOR  84
#define AS_FFLAGS   88
#define AS_CTIME    90
#define AS_RSRCLEN  94
#define AS_CUTTIME 106
#define AS_NAME    118
#define AS_FIXED   118u      /* everything before the name's own bytes */
#define AS_EPOCH   0x7C255C20u

/* The chunks' names and lengths where the program puts them. */
static const uint8_t as_marks[] = {
      0, 'F', 'O', 'R', 'M',      8, 'S', 'P', 'L', 'T',
     12, 'I', 'N', 'F', 'O',     16,  0,   0,   0,  28,
     48, 'E', 'O', 'F', ' ',     60, 'C', 'H', 'K', 'S',
     72, 'T', 'Y', 'P', 'E',     76,  0,   0,   0,  30,
    110, 'N', 'A', 'M', 'E'
};

static int as_ok(const uint8_t *h)
{
    uint32_t i, k;

    for (i = 0; i < sizeof as_marks; i += 5)
        for (k = 0; k < 4; k++)
            if (h[as_marks[i] + k] != as_marks[i + 1 + k]) return 0;
    k = unc_get_u32be(h + 114);
    return k >= 1 && k <= 63 && h[AS_PART] == 0 && h[AS_PART + 1] == 0 &&
           h[AS_PART + 2] == 0 &&
           unc_get_u32be(h + AS_DATALEN) <= UNC_MAC_MAX &&
           unc_get_u32be(h + AS_RSRCLEN) <= UNC_MAC_MAX;
}

UncFormat unc_asdgseg_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    (void)io;
    return len >= (int32_t)AS_FIXED && as_ok(head) ? UNC_FORMAT_ASDGSEG
                                                   : UNC_FORMAT_UNKNOWN;
}

static uint32_t as_date(const uint8_t *p)
{
    uint32_t t = unc_get_u32be(p);
    return t ? t + AS_EPOCH : 0;
}

int unc_asdgseg_describe(UncIO *io, UncSegmentDesc *desc)
{
    uint8_t h[AS_FIXED];
    uint32_t i, n;

    if (unc_read_at(io, 0, h, (int32_t)sizeof h) != UNC_OK || !as_ok(h))
        return UNC_ERR_FORMAT;
    for (i = 0; i < sizeof *desc; i++) ((uint8_t *)desc)[i] = 0;
    n = unc_get_u32be(h + 114);
    if (unc_read_at(io, AS_NAME, desc->name, (int32_t)n) != UNC_OK)
        return UNC_ERR_FORMAT;
    desc->name_len = (uint16_t)n;
    desc->scheme = UNC_FORMAT_ASDGSEG;
    desc->part = (uint16_t)(h[AS_PART + 3] + 1u);
    if (h[AS_LAST + 3]) desc->nparts = desc->part;
    /* The set: type, creator, flags, creation date and resource fork length
     * as they lie, the modification date, and when the file was cut, which
     * is what tells two cuts of one file apart. */
    for (i = 0; i < 18; i++) desc->fp[i] = h[AS_TYPE + i];
    for (i = 0; i < 4; i++) {
        desc->fp[18 + i] = h[AS_MTIME + i];
        desc->fp[22 + i] = h[AS_CUTTIME + i];
    }
    desc->type = unc_get_u32be(h + AS_TYPE);
    desc->creator = unc_get_u32be(h + AS_CREATOR);
    desc->finder_flags = unc_get_u16be(h + AS_FFLAGS);
    desc->create_date = as_date(h + AS_CTIME);
    desc->mod_date = as_date(h + AS_MTIME);
    desc->data_size = unc_get_u32be(h + AS_DATALEN);
    desc->rsrc_size = unc_get_u32be(h + AS_RSRCLEN);
    desc->total = desc->data_size + desc->rsrc_size;
    return UNC_OK;
}

#ifndef UNC_AT_OVERLAY   /* ovl_sniff's on the Macintosh (fmt_sitseg.c) */
/* What the joiner asks of a piece it has opened: that it is the one wanted,
 * and where its bytes are: `out` is where the data fork's begin, how many
 * there are of both forks, and how much further on the resource fork's
 * lie. */
int unc_asdgseg_head(const UncSegmentDesc *d, UncIO *io, int part,
                     uint32_t size, uint32_t *out)
{
    UncSegmentDesc cand;
    uint8_t h[8];
    uint32_t at, n, r, i;

    if (unc_asdgseg_describe(io, &cand) != UNC_OK || cand.part != part)
        return UNC_ERR_CORRUPT;
    for (i = 0; i < UNC_SEG_FP_LEN; i++)
        if (cand.fp[i] != d->fp[i]) return UNC_ERR_CORRUPT;
    at = AS_NAME + ((cand.name_len + 1u) & ~1u);
    if (unc_read_at(io, at, h, 8) != UNC_OK) return UNC_ERR_TRUNCATED;
    if (unc_get_u32be(h) != 0x424F4459u) return UNC_ERR_CORRUPT;  /* BODY */
    n = unc_get_u32be(h + 4);
    at += 8;
    if (n > size - at) return UNC_ERR_TRUNCATED;
    out[0] = at;
    out[2] = 8;
    at += n;
    if (unc_read_at(io, at, h, 8) != UNC_OK) return UNC_ERR_TRUNCATED;
    if ((n & 1u) && unc_get_u32be(h) != 0x52535243u) {
        out[2]++;
        if (unc_read_at(io, ++at, h, 8) != UNC_OK) return UNC_ERR_TRUNCATED;
    }
    if (unc_get_u32be(h) != 0x52535243u) return UNC_ERR_CORRUPT;  /* RSRC */
    r = unc_get_u32be(h + 4);
    if (r > size - at - 8) return UNC_ERR_TRUNCATED;
    out[1] = n + r;
    return UNC_OK;
}
#endif
