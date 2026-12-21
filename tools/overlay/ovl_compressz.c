/* ovl_compressz.c — Unix compress (.Z) as an overlay of its own.
 *
 * It was in ovl_exo.c with zlib, gzip and the zip reader, 30 KB of which a
 * .Z kept all of for a 482 B reader (DECISIONS.md 2026-12-15, *the .Z that
 * kept zlib*). Nothing calls into it and it calls only the shared LZW image's
 * LZW, through the host vector, as every decoder does. The PROBE is not
 * here: it is in the sniffer's image with every other probe.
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
    case OVL_COMPRESSZ_EXTRACT:
        return trk_extract(host, unc_compressz_extract, (UncCtx *)a);
    default:
        return -1;
    }
}
