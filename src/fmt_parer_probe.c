/* fmt_parer_probe.c — The Parer's probe, in the sniffer's image.
 *
 * Source: at the probe itself. The rest of the format's provenance is
 * fmt_parer.c's.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_parer_priv.h"

int unc_parer_mark(const uint8_t *p)
{
    static const char mark[PAR_MARK + 1] =
        "This file must be converted with The Parer Version 1.5";
    int i;
    for (i = 0; i < PAR_MARK; i++)
        if (p[i] != (uint8_t)mark[i]) return 0;
    return 1;
}

UncFormat unc_parer_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    (void)io;
    /* A pared file opens with the banner; a library with how many entries
     * it holds and how long the first one is, then that entry's banner.
     * Source: The Parer 1.5, CODE 1 @0x0eac..0x0f42, its own reader. */
    if (len >= PAR_MARK && unc_parer_mark(head)) return UNC_FORMAT_PARER;
    if (len >= 8 + PAR_MARK && unc_get_u32be(head) != 0 &&
        unc_get_u32be(head + 4) >= PAR_HDR && unc_parer_mark(head + 8))
        return UNC_FORMAT_PARER;
    return UNC_FORMAT_UNKNOWN;
}
