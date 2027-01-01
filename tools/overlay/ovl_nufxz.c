/* ovl_nufxz.c — ShrinkIt's deflate and bzip2 threads as an overlay of their
 * own, with the `.bz2` file's reader since 2027-01-01, called by the NuFX image (ovl_nufxcall.c) and kept only by an archive
 * whose threads name one of them (src/unc_images.h, the NUFXZ group;
 * DECISIONS.md 2026-12-19, *ShrinkIt's deflate and bzip2, an image of their
 * own*).
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_nufxz.h"
#include "ovl_sittrack.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    const NufxZArgs *z = (const NufxZArgs *)a;
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_NUFXZ_INFLATE:
        return (int32_t)unc_nufx_inflate(z->in, z->al, z->h, z->total,
                                         z->emit, z->ctx, z->stage, z->cap);
    case OVL_NUFXZ_BZ2:
        return (int32_t)unc_bz2_decode(z->in, z->al, z->total, z->emit,
                                       z->ctx, z->stage, z->cap);
    case OVL_BZIP2_EXTRACT:
        return trk_extract(host, unc_bzip2_extract, (UncCtx *)a);
    default:
        return -1;
    }
}
