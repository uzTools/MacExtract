/* ovl_zlibcall.c — the zip image's side of zlib: unc_inflate_raw, defined as
 * a call to the image that carries zlib (ovl_zlibcall.h). An image that
 * cannot be had is UNC_ERR_MEM, a per-entry error, as from every other
 * image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_zlibcall.h"

extern const OverlayHost *g_ovl_host;

int unc_inflate_raw(UncBufIn *in, UncAlloc *al,
                    uint8_t *obuf, uint32_t ocap,
                    uint32_t maxout, uint32_t *produced, uint32_t *crc,
                    int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                    void *ectx)
{
    ZlibArgs z;
    z.in = in; z.al = al; z.obuf = obuf; z.ocap = ocap; z.maxout = maxout;
    z.produced = produced; z.crc = crc; z.emit = emit; z.ectx = ectx;
    return (int)g_ovl_host->call(OVL_ID_EXO, OVL_ZLIB_INFLATE, &z, NULL);
}
