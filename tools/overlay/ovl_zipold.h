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

typedef struct ZipOldArgs {
    UncAlloc *al;
    UncBufIn *in;
    uint32_t  p;                /* Implode's flags, Reduce's factor */
    uint32_t  usize;
    uint32_t *crc;
    uint32_t  mmlbug;           /* Implode's */
    uint8_t  *obuf;             /* Shrink's and Reduce's */
    uint32_t  ocap;
    UncPutRun emit;
    void     *ectx;
} ZipOldArgs;

#endif
