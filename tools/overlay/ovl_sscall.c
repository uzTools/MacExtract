/* ovl_sscall.c — the SpaceSaver image's side of methods 3 and 4: the
 * decoders' own names, defined as calls to the image that carries them
 * (ovl_sscall.h). An image that cannot be had is UNC_ERR_MEM, a per-entry
 * error, as from every other image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_sscall.h"

extern const OverlayHost *g_ovl_host;

static int ss_alg(int32_t which, SsState *s, const SsFork *f, uint8_t *iobuf,
                  uint32_t iocap)
{
    SsAlgArgs g;
    g.s = s; g.f = f; g.iobuf = iobuf; g.iocap = iocap;
    return (int)g_ovl_host->call(OVL_ID_SSALG, which, &g, NULL);
}

int unc_ss_alg3(SsState *s, const SsFork *f, uint8_t *iobuf, uint32_t iocap)
{
    return ss_alg(OVL_SSALG_3, s, f, iobuf, iocap);
}

int unc_ss_alg4(SsState *s, const SsFork *f, uint8_t *iobuf, uint32_t iocap)
{
    return ss_alg(OVL_SSALG_4, s, f, iobuf, iocap);
}
