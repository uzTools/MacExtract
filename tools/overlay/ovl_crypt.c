/* ovl_crypt.c — the cipher overlay every archive that may be encrypted
 * keeps: the password, the release of a key setup's table, ARC's XOR and
 * PackIt PMa5's, and the entry that passes every other cipher on to the
 * image that holds it (ovl_cryptdes.c, ovl_cryptrc4.c, ovl_cryptcpt.c,
 * ovl_cryptzip.c, ovl_cryptaes.c: src/unc_images.h; DECISIONS.md 2026-12-22,
 * *the ciphers an archive's format names*). Id 128 is also the image
 * ovl_call falls back to for a format with no row, whose self-test this
 * one answers.
 *
 * src/unc_crypt.c is compiled in UNMODIFIED, restricted by UNC_CRYPT_GROUPS
 * to the ciphers this image holds; ovl_cryptmain.h is its entry.
 * SPDX-License-Identifier: 0BSD
 */
#define UNC_CRYPT_GROUPS 0x01       /* UNC_CG_XOR */
#define UNC_CRYPT_FWD 1
#include "ovl_cryptmain.h"
