/*
 * ovl_segsetup.c — a segmented set's setup as an image of its own,
 * bundled so that it is read at launch and given back with the bundle
 * before the engine takes its budget. The code is mac/seg_setup.inc.c,
 * which the lazy and resident instruments compile into the application
 * (mac/macextract_mac.c, UNC_SHELL_IMAGES); here every resident call goes
 * through the SegSetupFns the application passes as `b`.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include <Files.h>
#include "../../mac/fm_inline.h"  /* its own FSClose, GetEOF, FSWrite, FlushVol */
#include <Memory.h>
#include <Resources.h>
#include <Dialogs.h>
#include <LowMem.h>
#include "macextract.h"
#include "../../mac/seg_types.h"

/* In .data, not .bss: an image may carry initialised data and no .bss
 * (mkoverlay.sh), so it starts non-zero and is set on every entry. */
static const SegSetupFns *gF = (const SegSetupFns *)1;
#define SS(f) (gF->f)
static const SegRunExports *gX = (const SegRunExports *)1;
#define SX(f) (gX->f)

#include "../../mac/seg_setup.inc.c"
#include "unc_internal.h"             /* UNC_ENC_*, for the release's plan */
#include "../../mac/ovl_load.h"
#include "../../mac/ovl_part.inc.c"   /* before the plan, which reads with it */
#include "../../mac/release_plan.inc.c"
#include "../../mac/ovl_part_plan.inc.c"

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    if (which == OVL_PART_FIX) {
        part_fix((Handle)a);
        return 0;
    }
    if (which == OVL_PART_ROOM) {
        gPartHost = host;
        part_room((Handle)a);
        return 0;
    }
    if (which == OVL_RELEASE_PLAN) {
        const OvlArgs *g = (const OvlArgs *)a;
        return release_plan_read(host, (OverlayEntry)g->obj, (UncFormat)g->len,
                            (UncIO *)g->in, (unsigned char *)b);
    }
    if (which == OVL_LAYER_RELEASE) {
        return layer_fits(host, (unsigned char *)b, (UncFormat)(long)a);
    }
    if (which != OVL_SEGSETUP_RUN) return UNC_ERR_IO;
    gF = (const SegSetupFns *)b;
    gX = ((const SegSetupArgs *)a)->x;
    {   const SegSetupArgs *s = (const SegSetupArgs *)a;
        part_set(s->famSplit ? UNC_FORMAT_SPLIT
                             : s->famZip ? UNC_FORMAT_ZIPSEG : s->desc->scheme);
    }
    return SegSetup((const SegSetupArgs *)a);
}
