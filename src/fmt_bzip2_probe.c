/* fmt_bzip2_probe.c — bzip2's probe, in the sniffer's image.
 *
 * Source: reference/bzip2/decompress.c, BZ2_decompress: "BZh", the level's
 * digit, and a block's magic or, where there is no block, the end's.
 * A Mac OS X disk image compressed with bzip2 begins with such a stream too,
 * one of its chunks; it ends with a 512-byte 'koly' block
 * (reference/notes/dmg_udif_levin.txt) and is not a .bz2.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

UncFormat unc_bzip2_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    uint8_t end[4];
    uint32_t size;

    if (len < 10 || head[0] != 'B' || head[1] != 'Z' || head[2] != 'h' ||
        head[3] < '1' || head[3] > '9')
        return UNC_FORMAT_UNKNOWN;
    if (!((unc_get_u32be(head + 4) == 0x31415926u && head[8] == 0x53 &&
           head[9] == 0x59) ||
          (unc_get_u32be(head + 4) == 0x17724538u && head[8] == 0x50 &&
           head[9] == 0x90)))
        return UNC_FORMAT_UNKNOWN;
    size = unc_io_size32(io);
    if (size != UNC_SIZE_UNKNOWN && size >= 512 &&
        unc_read_at(io, size - 512, end, 4) == UNC_OK &&
        unc_get_u32be(end) == 0x6B6F6C79u)
        return UNC_FORMAT_UNKNOWN;
    return UNC_FORMAT_BZIP2;
}
