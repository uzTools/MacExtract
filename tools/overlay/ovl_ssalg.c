/* ovl_ssalg.c — SpaceSaver's "Alg 3" and "Alg 4" as an overlay of their own,
 * with the 9.7 KB preset dictionary they start their window from: called by
 * the SpaceSaver image (ovl_sscall.c) and kept only by a file whose forks
 * name method 3 or 4 (mac/release_plan.inc.c, KEEP_SSALG; DECISIONS.md
 * 2026-12-19, *SpaceSaver's Alg 3 and Alg 4, an image of their own*).
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_sscall.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    const SsAlgArgs *g = (const SsAlgArgs *)a;
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_SSALG_3:
        return (int32_t)unc_ss_alg3(g->s, g->f, g->iobuf, g->iocap);
    case OVL_SSALG_4:
        return (int32_t)unc_ss_alg4(g->s, g->f, g->iobuf, g->iocap);
    default:
        return -1;
    }
}
