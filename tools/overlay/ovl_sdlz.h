/* ovl_sdlz.h — SuperDisk!'s SlowFastA and SlowFastB (methods 10 and 11) in an
 * image of their own, and the SuperDisk! image's calls of it
 * (ovl_sdlzcall.c), through the host's `call`. Both take one block: the
 * decoding state, the block's body and its two lengths.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_SDLZ_H
#define OVL_SDLZ_H

#include "overlay.h"
#include "ovl_host_gen.h"
#include "fmt_superdisk_priv.h"

typedef struct SdLzArgs {
    SdState       *s;
    const uint8_t *src;
    uint32_t       len;
    uint32_t       ulen;
} SdLzArgs;

/* fmt_superdisk_lz.c's, as the two images see them. */
int sd_slowfastb(SdState *s, const uint8_t *src, uint32_t len, uint32_t ulen);
int sd_slowfasta(SdState *s, const uint8_t *src, uint32_t len, uint32_t ulen);

#endif
