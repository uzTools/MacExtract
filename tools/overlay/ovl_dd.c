/* ovl_dd.c — DiskDoubler as an overlay, since 2026-12-19 (DECISIONS.md,
 * *DiskDoubler and Compact Pro, an image each*).
 *
 * It was in Compact Pro's image, kept by either; one of its methods reads
 * a fork as Compact Pro's RLE and LZH do (fmt_dd.c calls unc_cpt_rle_* and
 * unc_cpt_lzh_fork), so src/fmt_cpt.c is linked here as well, and
 * --gc-sections keeps of it only what those calls reach. The decoder source
 * is compiled in UNMODIFIED; every engine helper it calls is defined by
 * ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The PROBE is in the sniffer's image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"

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
    case OVL_DD_EXTRACT:
        return (int32_t)unc_dd_extract((UncCtx *)a);
    default:
        return -1;
    }
}
