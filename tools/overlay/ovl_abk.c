/* ovl_abk.c — Apple Backup, an image of its own since 2026-12-22 (DECISIONS.md,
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
    case OVL_ABK_EXTRACT:
        return (int32_t)unc_abk_extract((UncCtx *)a);
    /* An Apple Backup set keeps this image and not the sniffer's, and its
     * disks are still being matched while it is read: the part search a
     * disk swap starts (mac/ovl_shim.c, unc_segment_match). */
    case OVL_SEG_MATCH: {
        const OvlArgs *g = (const OvlArgs *)a;
        return (int32_t)unc_abk_match((const UncSegmentDesc *)g->obj,
                                      (const uint8_t *)g->in,
                                      (int32_t)g->len);
    }
    default:
        return -1;
    }
}
