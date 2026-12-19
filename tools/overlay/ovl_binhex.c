/* ovl_binhex.c — BinHex 4 as an overlay, and since 2026-10-25 the other
 * two envelopes a Macintosh file travels in, MacBinary and AppleSingle/
 * AppleDouble. An envelope keeps the whole bundle, so in the shipped build
 * they cost nothing where they sit; the lazy build reads this image for
 * any of the three.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The probes are the sniffer's image's; what
 * a reader shares with them is resident (fmt_*_probe.c).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"
#include "ovl_sittrack.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_BINHEX_EXTRACT:
        return trk_extract(host, unc_binhex_extract, (UncCtx *)a);
    case OVL_MACBINARY_EXTRACT:
        return trk_extract(host, unc_macbinary_extract, (UncCtx *)a);
    case OVL_APPLEDOUBLE_EXTRACT:
        return trk_extract(host, unc_appledouble_extract, (UncCtx *)a);
    default:
        return -1;
    }
}
