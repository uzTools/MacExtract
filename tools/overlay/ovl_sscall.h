/* ovl_sscall.h — SpaceSaver's methods 3 and 4 in an image of their own, and
 * the SpaceSaver image's calls of it (ovl_sscall.c), through the host's
 * `call`. The decoder state is the caller's and is used in place.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_SSCALL_H
#define OVL_SSCALL_H

#include "overlay.h"
#include "ovl_host_gen.h"
#include "ss_state.h"

typedef struct SsAlgArgs {
    SsState       *s;
    const SsFork  *f;
    uint8_t       *iobuf;
    uint32_t       iocap;
} SsAlgArgs;

#endif
