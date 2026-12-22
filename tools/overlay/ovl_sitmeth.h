/* ovl_sitmeth.h — a StuffIt method in an image of its own, and its caller.
 *
 * The StuffIt fork decoders' image (ovl_sitdec.c, called by the two
 * containers' images, ovl_stuffit.c and ovl_sit5.c) decodes the small
 * methods itself; methods 13, 14 and 15 and C-Cube's JPEG are an image each,
 * entered at OVL_SITMETH_DECODE through the host's `call` (overlay.h), so an
 * archive keeps only the methods it uses (mac/release_plan.inc.c).
 * ovl_sitcall.c is the caller's side, linked into the fork decoders' image
 * under the decoders' own names; SITMETH_IMAGE below is the callee's, one
 * line in each method image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_SITMETH_H
#define OVL_SITMETH_H

#include "overlay.h"
#include "ovl_host_gen.h"

/* Every argument either kind of method takes: methods 13, 14 and 15 the
 * reader, the allocator, the length and the fork writer; C-Cube the rest. */
typedef struct SitMethArgs {
    UncBufIn   *in;
    UncAlloc   *al;
    uint32_t    outlen;
    UncForkOut *f;
    UncCtx     *c;          /* C-Cube's */
    UncFork     fork;
    const uint8_t *stored;
    uint32_t    n;
    uint8_t    *obuf;
    uint32_t    ocap;
} SitMethArgs;

/* A method image's entry: the host's vector for what it calls, then the
 * decoder. It has one entry point, OVL_SITMETH_DECODE, and is called at no
 * other (ovl_sitcall.c), so `which` is not looked at: 14 B an image. */
#define SITMETH_IMAGE(call) SITMETH_IMAGE_(call, )
/* The same, for a method that multiplies or divides 32-bit numbers: GCC
 * calls libgcc's __mulsi3 and __udivsi3 for those on a 68000, and this
 * forwards both to the application's (OverlayHost) instead of linking a
 * copy, 128 B an image. */
#define SITMETH_IMAGE_LIBGCC(call)                                        \
static const OverlayHost *g_ovl_host = (const OverlayHost *)-1;           \
int32_t __mulsi3(int32_t a, int32_t b);                                   \
int32_t __mulsi3(int32_t a, int32_t b) { return g_ovl_host->mulsi3(a, b); } \
uint32_t __udivsi3(uint32_t a, uint32_t b);                               \
uint32_t __udivsi3(uint32_t a, uint32_t b)                                \
{ return g_ovl_host->udivsi3(a, b); }                                     \
SITMETH_IMAGE_(call, g_ovl_host = host;)
#define SITMETH_IMAGE_(call, also)                                        \
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;             \
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b); \
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b) \
{                                                                         \
    SitMethArgs *m = (SitMethArgs *)a;                                    \
    (void)which;                                                          \
    (void)b;                                                              \
    g_ovl_fns = (const OverlayHostFns *)host->fns;                        \
    also                                                                  \
    return (int32_t)(call);                                               \
}

#endif
