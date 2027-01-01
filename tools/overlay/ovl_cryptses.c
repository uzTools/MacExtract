/* ovl_cryptses.c — zip's strong encryption, AES with a password, kept only by
 * a zip whose directory names one (mac/release_plan.inc.c, CS_SES).
 *
 * Entered twice over: the zip image calls the key setup itself
 * (ovl_zipsescall.c, generated), so it needs no shim in the application, and
 * a refill's transform comes through CRYPT as every cipher's does
 * (ovl_cryptmain.h). The sources are compiled in UNMODIFIED.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_calls_gen.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

/* unc_crypt.c's, which this image does not carry: nothing here has a table
 * to keep but the one it made. */
void unc_crypt_clear(UncCrypt *cr, int kind, uint32_t blocksize)
{
    cr->kind = kind;
    cr->blocksize = blocksize;
}

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_CRYPT_APPLY: {
        OvlArgs *g = (OvlArgs *)a;
        unc_crypt_ses_run((UncCrypt *)g->obj, (uint8_t *)g->out, g->len);
        return 0;
    }
    case OVL_CRYPT_SES: {
        const ZipSesArgs *z = (const ZipSesArgs *)a;
        return (int32_t)unc_crypt_ses(z->cr, z->al, z->io, z->pw, z->pwlen,
                                      z->crc, z->usize, z->csize, z->used);
    }
    default:
        return -1;
    }
}
