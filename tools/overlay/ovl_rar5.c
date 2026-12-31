/* ovl_rar5.c — RAR 5's method, and the checksum -htb asks of it.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_rarcall.h"
#include "ovl_twin.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    const RarArgs *g = (const RarArgs *)a;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_RAR5_RUN:
        return (int32_t)unc_rar5_run((RarLz *)g->obj);
    case OVL_RAR5_HASH0:
        unc_rar_blake_init((RarBlake *)g->obj);
        return 0;
    case OVL_RAR5_HASH:
        unc_rar_blake_add((RarBlake *)g->obj, (const uint8_t *)g->in, g->n);
        return 0;
    case OVL_RAR5_HASHED:
        unc_rar_blake_end((RarBlake *)g->obj, (uint8_t *)g->out);
        return 0;
    case OVL_RAR5_REOPEN:
        return ovl_twin(a, b);
    default:
        return -1;
    }
}
