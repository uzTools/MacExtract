/* ovl_sdlz.c — SuperDisk!'s SlowFastA and SlowFastB (methods 10 and 11, the
 * two LZSS coders) as an overlay of their own, called by the SuperDisk!
 * image (ovl_sdlzcall.c) and kept only by an archive whose headers name a
 * method of 10 or more (mac/release_plan.inc.c, KEEP_SDLZ; DECISIONS.md
 * 2026-12-20, *SuperDisk!'s SlowFastA and SlowFastB, an image of their
 * own*).
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_sdlz.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    const SdLzArgs *g = (const SdLzArgs *)a;
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_SDLZ_B:
        return (int32_t)sd_slowfastb(g->s, g->src, g->len, g->ulen);
    case OVL_SDLZ_A:
        return (int32_t)sd_slowfasta(g->s, g->src, g->len, g->ulen);
    default:
        return -1;
    }
}
