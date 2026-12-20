/* ovl_sdlzcall.c — the SuperDisk! image's side of SlowFastA and SlowFastB:
 * the decoders' own names, defined as calls to the image that carries them
 * (ovl_sdlz.h). An image that cannot be had is UNC_ERR_MEM, a per-entry
 * error, as from every other image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_sdlz.h"

extern const OverlayHost *g_ovl_host;

static int sd_lz_call(int32_t which, SdState *s, const uint8_t *src,
                      uint32_t len, uint32_t ulen)
{
    SdLzArgs g;
    g.s = s; g.src = src; g.len = len; g.ulen = ulen;
    return (int)g_ovl_host->call(OVL_ID_SDLZ, which, &g, NULL);
}

int sd_slowfastb(SdState *s, const uint8_t *src, uint32_t len, uint32_t ulen)
{
    return sd_lz_call(OVL_SDLZ_B, s, src, len, ulen);
}

int sd_slowfasta(SdState *s, const uint8_t *src, uint32_t len, uint32_t ulen)
{
    return sd_lz_call(OVL_SDLZ_A, s, src, len, ulen);
}
