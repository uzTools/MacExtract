/* ovl_lzhdyn.h — LHarc's -lh2- and -lh3- in an image of their own, and the
 * LZH image's calls of it (ovl_lzhcall.c), through the host's `call`. Both
 * decoders take the same arguments.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_LZHDYN_H
#define OVL_LZHDYN_H

#include "overlay.h"
#include "ovl_host_gen.h"

typedef struct LzhDynArgs {
    UncAlloc  *al;
    UncBitIn  *bi;
    uint32_t   outlen;
    UncPutRun  put;
    void      *pctx;
} LzhDynArgs;

#endif
