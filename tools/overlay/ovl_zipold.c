/* ovl_zipold.c — zip's Shrink, Reduce and Implode (PKZIP 0.9x's methods) as
 * an overlay of their own, called by the zip image (ovl_zipoldcall.c) and
 * kept only by a zip whose directory names method 1 to 6
 * (mac/release_plan.inc.c, KEEP_ZIPOLD; DECISIONS.md 2026-12-19, *zip's
 * Shrink, Reduce and Implode, an image of their own*).
 *
 * Until then this image also held tar's reader and the Mac OS X sidecars,
 * and patched itself into the host vector as the codecs image does: tar's
 * reader is `ovl_tar` now, and the sidecars are compiled into it and into
 * `ovl_zip`, a copy each.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_zipold.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    const ZipOldArgs *z = (const ZipOldArgs *)a;
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_ZIPOLD_SHRINK:
        return (int32_t)unc_shrink_decode(z->al, z->in, z->usize, z->crc,
                                          z->obuf, z->ocap, z->emit,
                                          z->ectx);
    case OVL_ZIPOLD_REDUCE:
        return (int32_t)unc_reduce_decode(z->al, z->in, z->p, z->usize,
                                          z->crc, z->obuf, z->ocap, z->emit,
                                          z->ectx);
    case OVL_ZIPOLD_IMPLODE:
        return (int32_t)unc_implode_decode(z->al, z->in, z->p, z->usize,
                                           z->crc, z->mmlbug, z->emit,
                                           z->ectx);
    default:
        return -1;
    }
}
