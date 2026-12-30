/* ovl_rarppm.c — PPMd as RAR 3 has it, called by its method's image.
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
    case OVL_RARPPM_OPEN:
        return (int32_t)unc_rar_ppm_open((RarLz *)g->obj, g->x, g->n);
    case OVL_RARPPM_RUN:
        return (int32_t)unc_rar_ppm_run((RarLz *)g->obj, g->n, g->x);
    case OVL_RARPPM_BYTE:
        return (int32_t)unc_rar_ppm_byte((RarLz *)g->obj);
    default:
        return -1;
    }
}
