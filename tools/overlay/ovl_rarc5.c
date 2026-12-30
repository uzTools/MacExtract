/* ovl_rarc5.c — RAR 5's key and cipher, and its keyed checksums.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_rarcall.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    const RarArgs *g = (const RarArgs *)a;
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_RARC_KEY:
        return (int32_t)unc_rar5_key((RarAes *)g->obj, g->x,
                                     (const uint8_t *)g->in, g->n, g->seal,
                                     g->ps);
    case OVL_RARC_AES:
        unc_rar_aes((RarAes *)g->obj, g->x, (uint8_t *)g->out, g->n);
        return 0;
    case OVL_RARC_SUM:
        unc_rar5_sum((RarAes *)g->obj, g->x, (uint8_t *)g->out, g->y);
        return 0;
    default:
        return -1;
    }
}
