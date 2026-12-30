/* ovl_rarcall.h — RAR's methods and ciphers in images of their own, and the
 * calls of them (ovl_rarcall.c), through the host's `call`. The decoder's
 * state is the caller's and is used in place.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_RARCALL_H
#define OVL_RARCALL_H

#include "overlay.h"
#include "ovl_host_gen.h"
#include "fmt_rar_priv.h"

typedef struct RarArgs {
    void       *obj;            /* RarLz*, RarAes* or RarBlake* */
    const void *in;
    void       *out;
    const RarSeal *seal;
    UncProgressState *ps;
    uint32_t    n;
    int         x, y;
} RarArgs;

#endif
