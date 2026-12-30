/* ovl_rarppmcall.c — RAR 3's method's side of PPMd: the model's own names,
 * defined as calls of the image that carries it (ovl_rarcall.h). An image that
 * cannot be had is UNC_ERR_MEM, a per-entry error, as from every other image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_rarcall.h"

extern const OverlayHost *g_ovl_host;

static int ppm_call(int32_t which, RarArgs *g)
{
    return (int)g_ovl_host->call(OVL_ID_RARPPM, which, g, NULL);
}

int unc_rar_ppm_open(RarLz *z, int order, uint32_t mb)
{
    RarArgs g;
    g.obj = z; g.x = order; g.n = mb;
    return ppm_call(OVL_RARPPM_OPEN, &g);
}

int unc_rar_ppm_run(RarLz *z, uint32_t goal, int escape)
{
    RarArgs g;
    g.obj = z; g.x = escape; g.n = goal;
    return ppm_call(OVL_RARPPM_RUN, &g);
}

int unc_rar_ppm_byte(RarLz *z)
{
    RarArgs g;
    g.obj = z;
    return ppm_call(OVL_RARPPM_BYTE, &g);
}
