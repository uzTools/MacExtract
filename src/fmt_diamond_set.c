/* fmt_diamond_set.c — which disk of a Diamond set a file is.
 *
 * Apart from the reader for fmt_abkset.c's reason: the Macintosh build
 * carries it in the sniffer's image and in the reader's own, which a set
 * keeps while its disks are looked for.
 *
 * The first disk's file is known by its shape (fmt_diamond_probe.c). A later
 * one has two bytes: the first one's flags less DIA_FIRST, and its number,
 * 0 for the second disk. Nothing in it says which set it is of, how many
 * there are, or that it is Diamond's at all, and what follows may be the
 * middle of a block. So a match says no more than "it could be": a host that
 * looks through a folder has to ask for more than this (the Macintosh, the
 * file's type; the CLI, that nothing else claims it), and a wrong disk shows
 * as a damaged file. The first disk is matched by its opening bytes.
 *
 * Source: fmt_diamond.c's; the two bytes on the second disk of a set
 * Diamond 5.6 wrote (made-diamond-disk2.dia).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_diamond_priv.h"

int unc_diamond_describe(UncIO *io, UncSegmentDesc *desc)
{
    uint8_t h[UNC_SEG_HEAD];
    uint32_t i;
    int32_t n = UNC_SEG_HEAD;

    if (unc_io_size32(io) < UNC_SEG_HEAD) n = (int32_t)unc_io_size32(io);
    if (n < UNC_SEG_FP_LEN || unc_read_at(io, 0, h, n) != UNC_OK ||
        unc_diamond_probe(h, n, io) != UNC_FORMAT_DIASEG)
        return UNC_ERR_FORMAT;
    for (i = 0; i < sizeof *desc; i++) ((uint8_t *)desc)[i] = 0;
    for (i = 0; i < UNC_SEG_FP_LEN; i++) desc->fp[i] = h[i];
    desc->scheme   = UNC_FORMAT_DIASEG;
    desc->part     = 1;
    desc->head_len = DIA_SET_HEAD;
    desc->total    = UNC_SIZE_UNKNOWN;      /* and nparts 0: neither is said */
    return UNC_OK;
}

int unc_diamond_match(const UncSegmentDesc *desc, const uint8_t *head,
                      int32_t len)
{
    int i;

    if (len < (int32_t)DIA_SET_HEAD) return 0;
    if (head[0] == (desc->fp[0] & (uint8_t)~DIA_FIRST)) return head[1] + 2;
    if (len < UNC_SEG_FP_LEN) return 0;
    for (i = 0; i < UNC_SEG_FP_LEN; i++)
        if (head[i] != desc->fp[i]) return 0;
    return 1;
}
