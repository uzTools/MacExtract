/* ovl_stuffit.c — StuffIt classic's container as an overlay. StuffIt 5's
 * is `ovl_sit5` and the fork decoders both call are `ovl_sitdec` since
 * 2026-12-22, reached through the host's `call` (the generated
 * ovl_sitdeccall.c). (Private File's reader, which was here, is in the
 * sniffer's image since 2026-12-15: it keeps the whole bundle, so nothing
 * is lost by the move, and a StuffIt archive stopped keeping 1.3 KB of it.)
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The PROBE is not here: it is in the
 * sniffer's image with every other probe (DECISIONS.md 2026-10-21, *the
 * probes that left with the bundle*).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;
/* For the fork decoders' image (ovl_sitdeccall.c). */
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
    case OVL_SIT_EXTRACT:
        return (int32_t)unc_sit_extract((UncCtx *)a);
    default:
        return -1;
    }
}
