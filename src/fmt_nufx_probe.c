/* fmt_nufx_probe.c — ShrinkIt / NuFX's probe, in the sniffer's image
 * (DECISIONS.md 2026-10-21, *the probes that left with the bundle*).
 *
 * Source: reference/nulib2/nufxlib/Archive.c, Nu_ReadMasterHeader: the
 * master ID is 4E F5 46 E9 6C E5; a Binary II block (0A 47 4C, its last
 * byte, "files to follow", 0) precedes it by 128 bytes; a GS/OS
 * self-extractor (A2 2E 00) by 0x2EE5, after the Binary II block if there
 * is one. A Binary II archive of several files is not this format.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

static int nufx_id(const uint8_t *p)
{
    return p[0] == 0x4e && p[1] == 0xf5 && p[2] == 0x46 && p[3] == 0xe9 &&
           p[4] == 0x6c && p[5] == 0xe5;
}

UncFormat unc_nufx_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    uint8_t b[6];
    uint32_t at = 0;

    if (len < 6) return UNC_FORMAT_UNKNOWN;
    if (nufx_id(head)) return UNC_FORMAT_NUFX;
    if (head[0] == 0x0a && head[1] == 0x47 && head[2] == 0x4c) {
        if (len < 134 || head[127] != 0) return UNC_FORMAT_UNKNOWN;
        if (nufx_id(head + 128)) return UNC_FORMAT_NUFX;
        at = 128;
        b[0] = head[128]; b[1] = head[129]; b[2] = head[130];
    } else if (head[0] == 0xa2 && head[1] == 0x2e && head[2] == 0x00) {
        b[0] = head[0]; b[1] = head[1]; b[2] = head[2];
    } else {
        return UNC_FORMAT_UNKNOWN;
    }
    if (b[0] != 0xa2 || b[1] != 0x2e || b[2] != 0x00) return UNC_FORMAT_UNKNOWN;
    if (unc_read_at(io, at + 0x2ee5u, b, 6) != UNC_OK) return UNC_FORMAT_UNKNOWN;
    return nufx_id(b) ? UNC_FORMAT_NUFX : UNC_FORMAT_UNKNOWN;
}
