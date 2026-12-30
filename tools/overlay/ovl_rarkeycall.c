/* ovl_rarkeycall.c — RAR's side of RAR 3's and 5's ciphers: their own names,
 * defined as calls of the image that carries each (ovl_rarcall.h). A file of
 * its own, so that tools/stack_depth.py sees that no key calls a method. An
 * image that cannot be had is UNC_ERR_MEM, a per-entry error, as from every
 * other image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_rarcall.h"

extern const OverlayHost *g_ovl_host;

static int rar_call(int32_t image, int32_t which, RarArgs *g)
{
    return (int)g_ovl_host->call(image, which, g, NULL);
}

int unc_rar3_key(RarAes *a, int slot, const uint8_t *pw, uint32_t len,
                 const RarSeal *s, int salted, UncProgressState *ps)
{
    RarArgs g;
    g.obj = a; g.x = slot; g.in = pw; g.n = len; g.seal = s; g.y = salted;
    g.ps = ps;
    return rar_call(OVL_ID_RARC3, OVL_RARC_KEY, &g);
}

int unc_rar5_key(RarAes *a, int slot, const uint8_t *pw, uint32_t len,
                 const RarSeal *s, UncProgressState *ps)
{
    RarArgs g;
    g.obj = a; g.x = slot; g.in = pw; g.n = len; g.seal = s; g.ps = ps;
    return rar_call(OVL_ID_RARC5, OVL_RARC_KEY, &g);
}

/* The image that made the slot's key has the other half of it. */
void unc_rar_aes(RarAes *a, int slot, uint8_t *p, uint32_t n)
{
    RarArgs g;
    g.obj = a; g.x = slot; g.out = p; g.n = n;
    (void)rar_call(a->s[slot].set == 5 ? OVL_ID_RARC5 : OVL_ID_RARC3,
                   OVL_RARC_AES, &g);
}

void unc_rar5_sum(RarAes *a, int slot, uint8_t *sum, int bytes)
{
    RarArgs g;
    g.obj = a; g.x = slot; g.out = sum; g.y = bytes;
    (void)rar_call(OVL_ID_RARC5, OVL_RARC_SUM, &g);
}
