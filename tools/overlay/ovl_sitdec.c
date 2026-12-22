/* ovl_sitdec.c — StuffIt's fork decoders (methods 0 to 8 and the
 * Optimizer treatments, src/fmt_sitdec.c) as an image of their own, called
 * by StuffIt classic's container and StuffIt 5's (the generated
 * ovl_sitdeccall.c) through the host's `call`, and kept by any StuffIt
 * archive with an entry to decode (src/unc_images.h, the SITMETH group;
 * DECISIONS.md 2026-12-22, *StuffIt's container and its methods*).
 *
 * It calls the images of methods 13, 14, 15 and C-Cube as it did from the
 * container (ovl_sitcall.c). The decoder source is compiled in UNMODIFIED;
 * every engine helper it calls is defined by ovl_forwards_gen.c as a
 * forward through the host vector (tools/overlay/mkforwards.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_sitmeth.h"
#include "ovl_calls_gen.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;
/* For the methods in images of their own (ovl_sitcall.c). */
const OverlayHost *g_ovl_host = (const OverlayHost *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    const SitDecArgs *d = (const SitDecArgs *)a;
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    g_ovl_host = host;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_SITDEC_FORK:
        return (int32_t)unc_sit_decode_fork(d->c, d->fork, d->at,
                                            d->complen, d->outlen,
                                            d->method, d->optdec,
                                            d->wantcrc, d->iobuf, d->iocap,
                                            d->obuf, d->ocap, d->cr);
    default:
        return -1;
    }
}
