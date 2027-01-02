/* ovl_shar.c — shell archives as an overlay.
 *
 * The decoder source is compiled in UNMODIFIED, with the command reader
 * (fmt_shar_cmd.c) that the sniffer's image has its own copy of for the
 * probe; every engine helper they call is defined by ovl_forwards_gen.c as
 * a forward through the host vector (tools/overlay/mkforwards.py).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"
#include "ovl_sittrack.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;
/* For the calls of the image that unpacks gzip and bzip2 (ovl_nufxcall.c). */
const OverlayHost *g_ovl_host = (const OverlayHost *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)b;
    g_ovl_host = host;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_SHAR_EXTRACT:
        return trk_extract(host, unc_shar_extract, (UncCtx *)a);
    default:
        return -1;
    }
}
