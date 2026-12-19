/* ovl_zipold.c — zip's Shrink, Reduce and Implode, and tar's reader, in an
 * overlay only they keep.
 *
 * Shrink, Reduce and Implode are called from the zip reader in `ovl_exo`
 * (FORMATS.md, *Shrink*, *Reduce*): the image patches itself into the host
 * vector as ovl_codecs.c does, and the eager release keeps it for zip.
 * Tar's reader is here since 2026-10-17 (src/fmt_tar.c says why), and the
 * Mac OS X sidecars (src/unc_sidecar.c): zip calls them from `ovl_exo`
 * through the vector this image patches, and tar from inside it
 * (DECISIONS.md 2026-10-17, *the sidecars Mac OS X left beside the file*).
 *
 * MAR, the LZ4 frame, Apple Backup and the Installer Tome were here until
 * 2026-12-19 and are `ovl_martome` now: a tar or a zip kept 14,700 B of them
 * (DECISIONS.md, *what zip and tar kept that only a Tome reads*).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"
#include "ovl_zipold_exports_gen.h"

const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_CODEC_EXPORTS:
        OVL_ZIPOLD_EXPORTS_FILL((OverlayHostFns *)a);
        return 0;
    case OVL_TAR_EXTRACT:
        return (int32_t)unc_tar_extract((UncCtx *)a);
    default:
        return -1;
    }
}
