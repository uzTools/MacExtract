/*
 * ovl_plan.c — what the release keeps, decided in the bundle
 * (mac/release_plan.inc.c), and read there where the bundle is in pieces
 * (mac/ovl_part_plan.inc.c). Until 2026-12-29 it was in the image of a set's
 * setup, which an archive that is no set never runs.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include <Memory.h>
#include "macextract.h"
#include "unc_internal.h"             /* UNC_ENC_* */
#include "../../mac/ovl_load.h"

/* What a peek allocates with, outside the engine's budget, which is not taken
 * until after the release (mac/seg_setup.inc.c has the same two). */
static void *peek_alloc(void *ctx, uint32_t size)
{
    (void)ctx;
    return NewPtr((Size)size);
}
static void peek_free(void *ctx, void *ptr)
{
    (void)ctx;
    if (ptr) DisposePtr((Ptr)ptr);
}

#include "../../mac/release_plan.inc.c"
#include "../../mac/ovl_part_plan.inc.c"

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    switch (which) {
    case OVL_RELEASE_PLAN: {
        const OvlArgs *g = (const OvlArgs *)a;
        return release_plan_read(host, (UncFormat)g->len, (UncIO *)g->in,
                                 (unsigned char *)b);
    }
    case OVL_PLAN_SET:
        part_set(host, (UncFormat)(long)a);
        return 0;
    case OVL_LAYER_RELEASE:
        return layer_fits(host, (unsigned char *)b, (UncFormat)(long)a);
    default:
        return UNC_ERR_IO;
    }
}
