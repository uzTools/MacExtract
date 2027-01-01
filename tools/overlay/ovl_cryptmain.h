/* ovl_cryptmain.h — the entry of every cipher image, included by each
 * tools/overlay/ovl_crypt*.c after it has defined UNC_CRYPT_GROUPS (the
 * ciphers it carries: src/unc_crypt.c) and, for CRYPT itself, UNC_CRYPT_FWD.
 *
 * One resource has one start address, so every cipher entry arrives through
 * ovl_main with a `which` and a struct (OvlArgs), whichever image holds the
 * cipher. The shims in mac/ovl_shim.c call CRYPT, which always holds the
 * password, the table's release and the XOR ciphers (ARC's, PackIt PMa5's),
 * and which passes the rest on, the same `which` and the same struct, to the
 * image that holds it (OverlayHost's `call`): an archive that cannot have a
 * cipher does not keep its image, and the call then answers UNC_ERR_MEM,
 * which every key setup already reports (DECISIONS.md 2026-12-22, *the
 * ciphers an archive's format names*). A decoder's refill passes through the
 * same two steps for a cipher that is not CRYPT's.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "unc_crypt.c"

#define OWN(cg) ((UNC_CRYPT_GROUPS) & (cg))

#ifdef UNC_CRYPT_FWD
/* Which image holds each entry, as an offset from CRYPT's id (0: here), by
 * `which` less OVL_CRYPT_APPLY, and which holds the transform of each kind of
 * cipher (apply's own `which` is answered by the second). */
#define HELD(img) ((unsigned char)(OVL_ID_##img - OVL_ID_CRYPT))
static const unsigned char kHeld[OVL_CRYPT_PF - OVL_CRYPT_APPLY + 1] = {
    /* APPLY, CPT, PACKIT_DES, PACKIT_XOR, RC4, SIT, SIT5_KEY, WINZIP_AES */
    0, HELD(CRYPTCPT), HELD(CRYPTDES), 0, HELD(CRYPTRC4), HELD(CRYPTDES),
    HELD(CRYPTRC4), HELD(CRYPTAES),
    /* XOR, ZIP, HMAC_FINAL, PASSWORD, RESFORK_FIND, FREE, PF */
    0, HELD(CRYPTZIP), HELD(CRYPTAES), 0, HELD(CRYPTDES), 0, HELD(CRYPTRC4)
};
static const unsigned char kKindHeld[UNC_CRYPT_SES + 1] = {
    /* NONE, XOR, PIT_XOR, PIT_DES, SIT_DES, SIT_CBC, SIT_NEWDE, RC4, ZIP,
     * CPT, AES, SES */
    0, 0, 0, HELD(CRYPTDES), HELD(CRYPTDES), HELD(CRYPTDES), HELD(CRYPTDES),
    HELD(CRYPTRC4), HELD(CRYPTZIP), HELD(CRYPTCPT), HELD(CRYPTAES),
    HELD(CRYPTSES)
};
#endif

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    OvlArgs *g = (OvlArgs *)a;
    (void)host; (void)b; (void)g;
#ifdef UNC_CRYPT_FWD
    if (which >= OVL_CRYPT_APPLY && which <= OVL_CRYPT_PF) {
        unsigned img = kHeld[which - OVL_CRYPT_APPLY];
        if (which == OVL_CRYPT_APPLY) {
            unsigned k = (unsigned)((UncCrypt *)g->obj)->kind;
            img = k <= UNC_CRYPT_SES ? kKindHeld[k] : 0;
        }
        if (img) return host->call(OVL_ID_CRYPT + (int32_t)img, which, a, b);
    }
#endif
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;

    case OVL_CRYPT_APPLY:
        unc_crypt_apply((UncCrypt *)g->obj, (uint8_t *)g->out, g->len, g->pos);
        return 0;

#if OWN(UNC_CG_CPT)
    /* The three key setups that build their table on the heap take the
     * allocator and can fail with UNC_ERR_MEM, which is why these two
     * return what they used to discard (DECISIONS.md 2026-09-19, the
     * transient tables). */
    case OVL_CRYPT_CPT:
        return (int32_t)unc_crypt_cpt((UncCrypt *)g->obj, (UncAlloc *)g->al,
                                      (const uint8_t *)g->in,
                                      (uint16_t)g->len);
#endif
#if OWN(UNC_CG_DES)
    case OVL_CRYPT_PACKIT_DES:
        return (int32_t)unc_crypt_packit_des((UncCrypt *)g->obj,
                                             (UncAlloc *)g->al,
                                             (const uint8_t *)g->in,
                                             (uint16_t)g->len);
    case OVL_CRYPT_SIT:
        /* entrykey[16] and mkey[8] both arrive: `in` is the password,
         * `out` points at a two-pointer array so one struct carries
         * both, and `pos` — "a second length" — carries which of the
         * three fork ciphers this entry wants (UNC_SIT_SCHEME_*). */
        return (int32_t)unc_crypt_sit((UncCrypt *)g->obj, (UncAlloc *)g->al,
                                      (const uint8_t *)g->in, (uint16_t)g->len,
                                      ((const uint8_t **)g->out)[0],
                                      ((const uint8_t **)g->out)[1],
                                      (int)g->pos);
    case OVL_RESFORK_FIND:
        return (int32_t)unc_resfork_find((const uint8_t *)g->in, g->len,
                                         g->pos, (int16_t)g->extra,
                                         g->off_out, g->len_out);
#endif
#ifdef UNC_CRYPT_FWD
    case OVL_CRYPT_FREE:
        unc_crypt_free((UncCrypt *)g->obj, (UncAlloc *)g->al);
        return 0;
    case OVL_PASSWORD:
        return (int32_t)unc_password((UncCtx *)g->obj, (int)g->len);
#endif
#if OWN(UNC_CG_XOR)
    case OVL_CRYPT_PACKIT_XOR:
        unc_crypt_packit_xor((UncCrypt *)g->obj, (const uint8_t *)g->in,
                             (uint16_t)g->len);
        return 0;
    case OVL_CRYPT_XOR:
        unc_crypt_xor((UncCrypt *)g->obj, (const uint8_t *)g->in,
                      (uint16_t)g->len);
        return 0;
#endif
#if OWN(UNC_CG_RC4)
    case OVL_CRYPT_RC4:
        unc_crypt_rc4((UncCrypt *)g->obj, (const uint8_t *)g->in,
                      (uint16_t)g->len);
        return 0;
    case OVL_CRYPT_PF:
        unc_crypt_pf((UncCrypt *)g->obj, (const uint8_t *)g->in,
                     (uint16_t)g->len, (uint16_t)g->extra);
        return 0;
    case OVL_CRYPT_SIT5_KEY:
        return (int32_t)unc_crypt_sit5_key((const uint8_t *)g->in,
                                           (uint16_t)g->len,
                                           (const uint8_t *)g->obj,
                                           (uint8_t *)g->out);
#endif
#if OWN(UNC_CG_ZIP)
    case OVL_CRYPT_ZIP:
        return (int32_t)unc_crypt_zip((UncCrypt *)g->obj,
                                      (const uint8_t *)g->in, (uint16_t)g->len);
#endif
#if OWN(UNC_CG_AES)
    case OVL_CRYPT_WINZIP_AES:
        return (int32_t)unc_crypt_winzip_aes((UncCrypt *)g->obj,
                                             (const uint8_t *)g->in,
                                             (uint16_t)g->len,
                                             ((const uint8_t **)g->out)[0],
                                             (int)g->extra,
                                             ((const uint8_t **)g->out)[1]);
    case OVL_HMAC_FINAL:
        unc_hmac_final((UncHmac *)g->obj, (uint8_t *)g->out);
        return 0;
#endif
    default:
        return -1;
    }
}
