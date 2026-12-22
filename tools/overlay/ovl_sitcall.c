/* ovl_sitcall.c — the fork decoders' image's (ovl_sitdec.c) side of the
 * methods' images: each decoder's name, defined as a call to the image that
 * carries it (ovl_sitmeth.h). An image that cannot be had is UNC_ERR_MEM, a per-entry
 * error, as from every other image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_sitmeth.h"

extern const OverlayHost *g_ovl_host;

static int sit_meth(int32_t id, SitMethArgs *m)
{
    return (int)g_ovl_host->call(id, OVL_SITMETH_DECODE, m, NULL);
}

static int sit_lz(int32_t id, UncBufIn *in, UncAlloc *al, uint32_t outlen,
                  UncForkOut *f)
{
    SitMethArgs m;
    m.in = in; m.al = al; m.outlen = outlen; m.f = f;
    return sit_meth(id, &m);
}

int unc_sit13_decode(UncBufIn *in, UncAlloc *al, uint32_t outlen,
                     UncForkOut *f)
{
    return sit_lz(OVL_ID_SIT13, in, al, outlen, f);
}

int unc_sit14_decode(UncBufIn *in, UncAlloc *al, uint32_t outlen,
                     UncForkOut *f)
{
    return sit_lz(OVL_ID_SIT14, in, al, outlen, f);
}

int unc_arsenic_decode(UncBufIn *in, UncAlloc *al, uint32_t outlen,
                       UncForkOut *f)
{
    return sit_lz(OVL_ID_ARSENIC, in, al, outlen, f);
}

int unc_ccube_decode(UncCtx *c, UncFork fork, const uint8_t *stored,
                     uint32_t n, uint32_t outlen, uint8_t *obuf, uint32_t ocap)
{
    SitMethArgs m;
    m.c = c; m.fork = fork; m.stored = stored; m.n = n; m.outlen = outlen;
    m.obuf = obuf; m.ocap = ocap;
    return sit_meth(OVL_ID_CCUBE, &m);
}
