/* ovl_zipoldcall.c — the zip image's side of Shrink, Reduce and Implode:
 * the decoders' own names, defined as calls to the image that carries them
 * (ovl_zipold.h). An image that cannot be had is UNC_ERR_MEM, a per-entry
 * error, as from every other image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_zipold.h"

extern const OverlayHost *g_ovl_host;

int unc_shrink_decode(UncAlloc *al, UncBufIn *in, uint32_t usize,
                      uint32_t *crc, uint8_t *obuf, uint32_t ocap,
                      UncPutRun emit, void *ectx)
{
    ZipOldArgs z;
    z.al = al; z.in = in; z.p = 0; z.usize = usize; z.crc = crc;
    z.mmlbug = 0; z.obuf = obuf; z.ocap = ocap; z.emit = emit;
    z.ectx = ectx;
    return (int)g_ovl_host->call(OVL_ID_ZIPOLD, OVL_ZIPOLD_SHRINK, &z, NULL);
}

int unc_reduce_decode(UncAlloc *al, UncBufIn *in, uint32_t factor,
                      uint32_t usize, uint32_t *crc, uint8_t *obuf,
                      uint32_t ocap, UncPutRun emit, void *ectx)
{
    ZipOldArgs z;
    z.al = al; z.in = in; z.p = factor; z.usize = usize; z.crc = crc;
    z.mmlbug = 0; z.obuf = obuf; z.ocap = ocap; z.emit = emit;
    z.ectx = ectx;
    return (int)g_ovl_host->call(OVL_ID_ZIPOLD, OVL_ZIPOLD_REDUCE, &z, NULL);
}

int unc_implode_decode(UncAlloc *al, UncBufIn *in, uint32_t flags,
                       uint32_t usize, uint32_t *crc, uint32_t mmlbug,
                       UncPutRun emit, void *ectx)
{
    ZipOldArgs z;
    z.al = al; z.in = in; z.p = flags; z.usize = usize; z.crc = crc;
    z.mmlbug = mmlbug; z.obuf = NULL; z.ocap = 0; z.emit = emit;
    z.ectx = ectx;
    return (int)g_ovl_host->call(OVL_ID_ZIPOLD, OVL_ZIPOLD_IMPLODE, &z, NULL);
}
