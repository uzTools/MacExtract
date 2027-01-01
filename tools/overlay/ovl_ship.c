/* ovl_ship.c — ship as an overlay.
 *
 * The decoder source is compiled in UNMODIFIED: every engine helper it
 * calls is defined by ovl_forwards_gen.c as a forward through the host
 * vector (tools/overlay/mkforwards.py).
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
    case OVL_SHIP_EXTRACT:
        return trk_extract(host, unc_ship_extract, (UncCtx *)a);
    default:
        return -1;
    }
}
