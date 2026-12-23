/*
 * unc_crypt_zip.c — zip's traditional cipher, key setup and the key update
 * the transform (unc_crypt.c, unc_crypt_apply) calls for each byte.
 *
 * Apart from unc_crypt.c because it is the one cipher that calls the CRC-32:
 * the Macintosh's zip cipher image (tools/overlay/ovl_cryptzip.c) links the
 * CRC the zip reader's image shares, and no other cipher image has any use
 * for it (DECISIONS.md 2026-12-22, *the ciphers an archive's format names*).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

/* The traditional zip cipher. Source: reference/notes/zip_appnote.txt,
 * section 6.1 — the three key constants, `update_keys` and
 * `decrypt_byte`, all of it written out there. */
int unc_crypt_zip(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen)
{
    uint16_t i;
    unc_crypt_clear(cr, UNC_CRYPT_ZIP, 1);
    cr->k0 = 305419896u;
    cr->k1 = 591751049u;
    cr->k2 = 878082192u;
    for (i = 0; i < pwlen; i++) unc_crypt_zip_update(cr, pw[i]);
    return UNC_OK;
}

void unc_crypt_zip_update(UncCrypt *cr, uint8_t b)
{
    cr->k0 = unc_crc32(cr->k0, &b, 1);
    cr->k1 += cr->k0 & 0xff;
    cr->k1 = cr->k1 * 134775813u + 1u;
    {
        uint8_t hi = (uint8_t)(cr->k1 >> 24);
        cr->k2 = unc_crc32(cr->k2, &hi, 1);
    }
}
