/* ovl_uub64.c — uuencode and base64 as an overlay of their own, since
 * 2026-12-19 (DECISIONS.md, *the text envelopes, an image each*): a .uu or a
 * .b64 kept MIME's 9 KB, which only a MIME message calls. MIME keeps its own
 * image (ovl_text.c), which still carries both, and the whole bundle.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The probes are the sniffer's image's.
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
    case OVL_UU_EXTRACT:
        return trk_extract(host, unc_uu_extract, (UncCtx *)a);
    case OVL_B64_EXTRACT:
        return trk_extract(host, unc_b64_extract, (UncCtx *)a);
    default:
        return -1;
    }
}
