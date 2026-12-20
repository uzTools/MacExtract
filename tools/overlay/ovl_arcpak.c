/* ovl_arcpak.c — ARC's Crushed and Distilled (methods 0x0a and 0x0b, PAK's)
 * as an overlay of their own, called by the ARC image (ovl_arcpakcall.c)
 * and kept only by an archive whose headers name method 10 or 11
 * (mac/release_plan.inc.c, KEEP_ARCPAK).
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_arcpak.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    const ArcPakArgs *g = (const ArcPakArgs *)a;
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_ARCPAK_INIT:
        return (int32_t)arc_pak_init(g->d, g->c);
    case OVL_ARCPAK_FILL:
        return arc_pak_fill(g->d, g->out, g->cap);
    default:
        return -1;
    }
}
