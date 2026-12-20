/* ovl_superdisk.c — Alysis SuperDisk! as an overlay.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The PROBE is not here: it is in the
 * sniffer's image with every other probe (DECISIONS.md 2026-10-21, *the
 * probes that left with the bundle*).
 *
 * Methods 10 and 11 (SlowFastA and SlowFastB) are an image of their own,
 * ovl_sdlz.c, called through ovl_sdlzcall.c (DECISIONS.md 2026-12-20,
 * *SuperDisk!'s SlowFastA and SlowFastB, an image of their own*).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;
/* For SlowFastA's and SlowFastB's image (ovl_sdlzcall.c). */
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
    case OVL_SUPERDISK_EXTRACT:
        return (int32_t)unc_superdisk_extract((UncCtx *)a);
    default:
        return -1;
    }
}
