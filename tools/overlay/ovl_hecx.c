/* ovl_hecx.c — BinHex before 4.0 (BinHex 2.0's .hex and .hcx) and SUMacC's
 * .dl, an image of their own since 2026-12-23: ovl_binhex.c's, BinHex 4's,
 * until then, which a BinHex 4 file kept for nothing (DECISIONS.md, *Davis's
 * .hex out of BinHex's image*).
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The probes are the sniffer's image's; what
 * a reader shares with them is resident (fmt_*_probe.c).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"
#include "ovl_sittrack.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_BINHEX_EXTRACT:
        return trk_extract(host, unc_hecx_extract, (UncCtx *)a);
    default:
        return -1;
    }
}
