/* ovl_lz4.c — the LZ4 frame mar 0.2.0 reads, an image of its own since 2026-12-22 (DECISIONS.md,
 * *MAR, the LZ4 frame, Apple Backup and the Installer Tome, an image each*).
 * They were `ovl_martome` from 2026-12-19, each keeping the other three.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The PROBES are in the sniffer's image.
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
    case OVL_LZ4_EXTRACT:
        return trk_extract(host, unc_lz4_extract, (UncCtx *)a);
    default:
        return -1;
    }
}
