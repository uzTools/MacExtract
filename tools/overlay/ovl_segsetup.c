/*
 * ovl_segsetup.c — a segmented set's setup as an image of its own,
 * bundled so that it is read at launch and given back with the bundle
 * before the engine takes its budget. The code is mac/seg_setup.inc.c,
 * which the resident control and the host tests compile into the program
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

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    if (which != OVL_SEGSETUP_RUN) return UNC_ERR_IO;
    gF = (const SegSetupFns *)b;
    gX = ((const SegSetupArgs *)a)->x;
    {   /* What the set keeps, read before its parts are looked for, where the
         * bundle is in pieces (mac/ovl_part_plan.inc.c). */
        const SegSetupArgs *s = (const SegSetupArgs *)a;
        host->call(OVL_ID_PLAN, OVL_PLAN_SET,
                   (void *)(long)(s->famSplit ? UNC_FORMAT_SPLIT
                                  : s->famZip ? UNC_FORMAT_ZIPSEG
                                              : s->desc->scheme), NULL);
    }
    return SegSetup((const SegSetupArgs *)a);
}
