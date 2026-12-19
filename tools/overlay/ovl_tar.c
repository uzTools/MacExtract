/* ovl_tar.c — tar's reader as an overlay, with the Mac OS X sidecars it
 * puts on a file (src/unc_sidecar.c; DECISIONS.md 2026-10-17, *the sidecars
 * Mac OS X left beside the file*). It was in `ovl_zipold` beside zip's
 * Shrink, Reduce and Implode until 2026-12-19 (DECISIONS.md, *zip's Shrink,
 * Reduce and Implode, an image of their own*); the sidecars are compiled
 * into `ovl_zip` too, a copy each, so that neither keeps the other's image.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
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
    case OVL_TAR_EXTRACT:
        return (int32_t)unc_tar_extract((UncCtx *)a);
    default:
        return -1;
    }
}
