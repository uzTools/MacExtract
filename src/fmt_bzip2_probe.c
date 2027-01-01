/* fmt_bzip2_probe.c — bzip2's probe, in the sniffer's image.
 *
 * Source: reference/bzip2/decompress.c, BZ2_decompress: "BZh", the level's
 * digit, and a block's magic or, where there is no block, the end's.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

UncFormat unc_bzip2_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    (void)io;
    if (len < 10 || head[0] != 'B' || head[1] != 'Z' || head[2] != 'h' ||
        head[3] < '1' || head[3] > '9')
        return UNC_FORMAT_UNKNOWN;
    return (unc_get_u32be(head + 4) == 0x31415926u && head[8] == 0x53 &&
            head[9] == 0x59) ||
           (unc_get_u32be(head + 4) == 0x17724538u && head[8] == 0x50 &&
            head[9] == 0x90) ? UNC_FORMAT_BZIP2 : UNC_FORMAT_UNKNOWN;
}
