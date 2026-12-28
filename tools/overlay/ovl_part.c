/*
 * ovl_part.c — the bundle's core, where the whole bundle does not fit.
 *
 * A resource of its own beside the bundle ('OVLY' OVL_ID_PART), read only
 * when the launch, or a read between two archives, had no room for the
 * bundle (mac/ovl_load_eager.c, ovl_core): it reads the first images of the
 * bundle out of the application's file (mac/ovl_part.inc.c) and is released.
 * Its code would otherwise be resident for the machines that never run it.
 * It is entered as it is read, so it may carry no relocation
 * (mac/CMakeLists.txt checks).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include <Files.h>
#include <Memory.h>
#include <Resources.h>
#include <LowMem.h>
#include "../../mac/ovl_load.h"

#define PART_CORE_ONLY
#include "../../mac/ovl_part.inc.c"

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)host; (void)which; (void)a; (void)b;
    return (int32_t)part_core();
}
