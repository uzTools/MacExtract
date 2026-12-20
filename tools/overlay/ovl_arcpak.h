/* ovl_arcpak.h — ARC's Crushed and Distilled (PAK's methods 0x0a and 0x0b) in
 * an image of their own, and the ARC image's calls of it (ovl_arcpakcall.c),
 * through the host's `call`. Two calls: an entry's tables, and then a buffer
 * of its output at a time (fmt_arcpak_priv.h).
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_ARCPAK_H
#define OVL_ARCPAK_H

#include "overlay.h"
#include "ovl_host_gen.h"
#include "fmt_arcpak_priv.h"

typedef struct ArcPakArgs {
    ArcDec  *d;
    UncCtx  *c;           /* init only */
    uint8_t *out;         /* fill only */
    int32_t  cap;
} ArcPakArgs;

#endif
