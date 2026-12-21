/* ovl_zipold.h — zip's Shrink, Reduce and Implode in an image of their own,
 * and the zip image's calls of it (ovl_zipoldcall.c), through the host's
 * `call`. The three decoders take nearly the same arguments, so one
 * structure holds them: `p` is Implode's general-purpose flags or Reduce's
 * compression factor, `mmlbug` Implode's alone, `obuf` and `ocap` Shrink's
 * and Reduce's staging.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_ZIPOLD_H
#define OVL_ZIPOLD_H

#include "overlay.h"
#include "ovl_host_gen.h"

/* ZipOldArgs is generated from src/unc_images.h (UNC_CALL_ARGS). */
#include "ovl_calls_gen.h"

#endif
