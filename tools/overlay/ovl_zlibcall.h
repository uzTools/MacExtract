/* ovl_zlibcall.h — zip's reader in an image of its own, and zlib's inflate
 * in the image it left (ovl_exo.c), called through the host's `call`.
 *
 * `ovl_zip` reads the zip, and its three calls of unc_inflate_raw
 * (src/fmt_exo.c) cross to `ovl_exo` as ovl_zlibcall.c defines the name
 * there; `ovl_exo` keeps gzip and zlib, which a gzip needs and a zip needs
 * beside its reader (mac/release_plan.inc.c, KEEP_ZLIB). The callbacks and
 * the reader's buffers are pointers into the caller's image and are used
 * as such: both images are kept while either runs.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_ZLIBCALL_H
#define OVL_ZLIBCALL_H

#include "overlay.h"
#include "ovl_host_gen.h"

/* Every argument of unc_inflate_raw. */
typedef struct ZlibArgs {
    UncBufIn *in;
    UncAlloc *al;
    uint8_t  *obuf;
    uint32_t  ocap;
    uint32_t  maxout;
    uint32_t *produced;
    uint32_t *crc;
    int     (*emit)(void *ctx, const uint8_t *p, int32_t n);
    void     *ectx;
} ZlibArgs;

#endif
