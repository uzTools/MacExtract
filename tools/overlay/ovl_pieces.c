/*
 * ovl_pieces.c — the bundle's first image: it relocates the bundle at launch
 * and, where memory is short, reads the others one by one
 * (mac/ovl_part.inc.c). Alone with the directory it is also 'OVLY'
 * OVL_ID_FIRST, what is read where the bundle does not fit
 * (tools/overlay/mkbundle.py). It is entered before anything is relocated,
 * so it may carry no relocation: mkoverlay.sh fails the build on one
 * (OVL_NORELOC, tools/overlay/gen_images.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include <Files.h>
#include <Memory.h>
#include <Resources.h>
#include <LowMem.h>
#include "../../mac/ovl_load.h"
#include "../../mac/ovl_part.inc.c"

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    return part_main(host, which, a, b);
}
