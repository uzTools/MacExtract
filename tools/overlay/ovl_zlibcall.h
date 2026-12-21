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

/* ZlibArgs is generated from src/unc_images.h (UNC_CALL_ARGS). */
#include "ovl_calls_gen.h"

#endif
