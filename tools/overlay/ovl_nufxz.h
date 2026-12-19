/* ovl_nufxz.h — ShrinkIt's deflate and bzip2 threads in an image of their
 * own, and the NuFX image's calls of it (ovl_nufxcall.c), through the
 * host's `call`. Both decoders take the same arguments but for the zlib
 * header's two bytes, so one structure holds them.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_NUFXZ_H
#define OVL_NUFXZ_H

#include "overlay.h"
#include "ovl_host_gen.h"

typedef struct NufxZArgs {
    UncBufIn *in;
    UncAlloc *al;
    const uint8_t *h;           /* deflate's: the zlib header's two bytes */
    uint32_t  total;
    int     (*emit)(void *ctx, const uint8_t *p, int32_t n);
    void     *ctx;
    uint8_t  *stage;
    uint32_t  cap;
} NufxZArgs;

/* fmt_nufx_defl.c's and fmt_nufx_bz2.c's, as the two images see them. */
int unc_nufx_inflate(UncBufIn *in, UncAlloc *al, const uint8_t h[2],
                     uint32_t total,
                     int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                     void *ctx, uint8_t *stage, uint32_t cap);

#endif
