/* ovl_nufxcall.c — the NuFX image's side of its deflate and bzip2 threads:
 * the decoders' own names, defined as calls to the image that carries them
 * (ovl_nufxz.h). An image that cannot be had is UNC_ERR_MEM, a per-entry
 * error, as from every other image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_nufxz.h"

extern const OverlayHost *g_ovl_host;

int unc_nufx_inflate(UncBufIn *in, UncAlloc *al, const uint8_t h[2],
                     uint32_t total,
                     int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                     void *ctx, uint8_t *stage, uint32_t cap)
{
    NufxZArgs z;
    z.in = in; z.al = al; z.h = h; z.total = total; z.emit = emit;
    z.ctx = ctx; z.stage = stage; z.cap = cap;
    return (int)g_ovl_host->call(OVL_ID_NUFXZ, OVL_NUFXZ_INFLATE, &z, NULL);
}

int unc_bz2_decode(UncBufIn *in, UncAlloc *al, uint32_t total,
                   int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                   void *ctx, uint8_t *stage, uint32_t stagecap)
{
    NufxZArgs z;
    z.in = in; z.al = al; z.h = NULL; z.total = total; z.emit = emit;
    z.ctx = ctx; z.stage = stage; z.cap = stagecap;
    return (int)g_ovl_host->call(OVL_ID_NUFXZ, OVL_NUFXZ_BZ2, &z, NULL);
}
