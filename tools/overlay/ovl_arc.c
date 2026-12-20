/* ovl_arc.c — ARC as an overlay.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The PROBE is not here: it is in the
 * sniffer's image with every other probe (DECISIONS.md 2026-10-21, *the
 * probes that left with the bundle*).
 *
 * Crushed and Distilled (methods 0x0a and 0x0b, PAK's) are an image of their
 * own, ovl_arcpak.c, called through ovl_arcpakcall.c.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;
/* For Crushed's and Distilled's image (ovl_arcpakcall.c). */
const OverlayHost *g_ovl_host = (const OverlayHost *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    g_ovl_host = host;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_ARC_EXTRACT:
        return (int32_t)unc_arc_extract((UncCtx *)a);
    default:
        return -1;
    }
}
