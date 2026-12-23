/* ovl_cryptzip.c — zip's traditional cipher.
 *
 * Its key update calls the CRC-32 once or twice a byte: the four-bit one of
 * ovl_crcsmall.c, which no other image has any use for since the other
 * ciphers left this one (DECISIONS.md 2026-12-22, *the ciphers an archive's
 * format names*).
 *
 * src/unc_crypt.c is compiled in UNMODIFIED, restricted by UNC_CRYPT_GROUPS
 * to the ciphers this image holds; ovl_cryptmain.h is its entry.
 * SPDX-License-Identifier: 0BSD
 */
#define UNC_CRYPT_GROUPS 0x10       /* UNC_CG_ZIP */
#include "ovl_cryptmain.h"
