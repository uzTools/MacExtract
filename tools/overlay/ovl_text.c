/* ovl_text.c — MIME with uuencode and base64 — the two it calls into as an overlay.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The PROBE is not here: it is in the
 * sniffer's image with every other probe (DECISIONS.md 2026-10-21, *the
 * probes that left with the bundle*).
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
    case OVL_MIME_EXTRACT:
        return trk_extract(host, unc_mime_extract, (UncCtx *)a);
    case OVL_UU_EXTRACT:
        return trk_extract(host, unc_uu_extract, (UncCtx *)a);
    case OVL_B64_EXTRACT:
        return trk_extract(host, unc_b64_extract, (UncCtx *)a);
    default:
        return -1;
    }
}
