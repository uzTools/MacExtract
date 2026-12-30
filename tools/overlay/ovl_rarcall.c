/* ovl_rarcall.c — the caller's side of RAR's other images: the decoders' own
 * names, defined as calls of the image that carries each (ovl_rarcall.h).
 * An image that cannot be had is UNC_ERR_MEM, a per-entry error, as from
 * every other image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_rarcall.h"

extern const OverlayHost *g_ovl_host;

static int rar_call(int32_t image, int32_t which, RarArgs *g)
{
    return (int)g_ovl_host->call(image, which, g, NULL);
}

static int rar_lz(int32_t image, int32_t which, RarLz *z)
{
    RarArgs g;
    g.obj = z;
    return rar_call(image, which, &g);
}

int unc_rar3_run(RarLz *z) { return rar_lz(OVL_ID_RAR3, OVL_RAR3_RUN, z); }
int unc_rar3_tables(RarLz *z) { return rar_lz(OVL_ID_RAR3, OVL_RAR3_TABLES, z); }
int unc_rar5_run(RarLz *z) { return rar_lz(OVL_ID_RAR5, OVL_RAR5_RUN, z); }

void unc_rar_blake_init(RarBlake *b)
{
    RarArgs g;
    g.obj = b;
    (void)rar_call(OVL_ID_RAR5, OVL_RAR5_HASH0, &g);
}

void unc_rar_blake_add(RarBlake *b, const uint8_t *p, uint32_t n)
{
    RarArgs g;
    g.obj = b; g.in = p; g.n = n;
    (void)rar_call(OVL_ID_RAR5, OVL_RAR5_HASH, &g);
}

void unc_rar_blake_end(RarBlake *b, uint8_t out[32])
{
    RarArgs g;
    g.obj = b; g.out = out;
    (void)rar_call(OVL_ID_RAR5, OVL_RAR5_HASHED, &g);
}
