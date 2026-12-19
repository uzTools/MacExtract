/* ovl_lzhcall.c — the LZH image's side of -lh2- and -lh3-: the decoders'
 * own names, defined as calls to the image that carries them
 * (ovl_lzhdyn.h). An image that cannot be had is UNC_ERR_MEM, a per-entry
 * error, as from every other image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_lzhdyn.h"

extern const OverlayHost *g_ovl_host;

static int lzh_dyn(int32_t which, UncAlloc *al, UncBitIn *bi, uint32_t outlen,
                   UncPutRun put, void *pctx)
{
    LzhDynArgs g;
    g.al = al; g.bi = bi; g.outlen = outlen; g.put = put; g.pctx = pctx;
    return (int)g_ovl_host->call(OVL_ID_LZHDYN, which, &g, NULL);
}

int unc_lzdyn_decode(UncAlloc *al, UncBitIn *bi, uint32_t outlen,
                     UncPutRun put, void *pctx)
{
    return lzh_dyn(OVL_LZHDYN_2, al, bi, outlen, put, pctx);
}

int unc_lzst0_decode(UncAlloc *al, UncBitIn *bi, uint32_t outlen,
                     UncPutRun put, void *pctx)
{
    return lzh_dyn(OVL_LZHDYN_3, al, bi, outlen, put, pctx);
}
