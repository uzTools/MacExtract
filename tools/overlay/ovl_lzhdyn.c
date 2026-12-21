/* ovl_lzhdyn.c — LHarc's -lh2- (adaptive) and -lh3- (static, per block) as an
 * overlay of their own, called by the LZH image (ovl_lzhcall.c) and kept
 * only by an archive with an entry of either (mac/release_plan.inc.c,
 * the LZHDYN group; DECISIONS.md 2026-12-19, *LZH's -lh2- and -lh3-, an image of
 * their own*).
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_lzhdyn.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    const LzhDynArgs *g = (const LzhDynArgs *)a;
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_LZHDYN_2:
        return (int32_t)unc_lzdyn_decode(g->al, g->bi, g->outlen, g->put,
                                         g->pctx);
    case OVL_LZHDYN_3:
        return (int32_t)unc_lzst0_decode(g->al, g->bi, g->outlen, g->put,
                                         g->pctx);
    default:
        return -1;
    }
}
