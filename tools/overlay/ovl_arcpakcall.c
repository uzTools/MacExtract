/* ovl_arcpakcall.c — the ARC image's side of Crushed and Distilled: the
 * decoders' own names (fmt_arcpak_priv.h), defined as calls to the image that
 * carries them (ovl_arcpak.h). An image that cannot be had is UNC_ERR_MEM, a
 * per-entry error, as from every other image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_arcpak.h"

extern const OverlayHost *g_ovl_host;

int arc_pak_init(ArcDec *d, UncCtx *c)
{
    ArcPakArgs g;
    g.d = d; g.c = c; g.out = 0; g.cap = 0;
    return (int)g_ovl_host->call(OVL_ID_ARCPAK, OVL_ARCPAK_INIT, &g, NULL);
}

int32_t arc_pak_fill(ArcDec *d, uint8_t *out, int32_t cap)
{
    ArcPakArgs g;
    int32_t n;
    g.d = d; g.c = 0; g.out = out; g.cap = cap;
    n = g_ovl_host->call(OVL_ID_ARCPAK, OVL_ARCPAK_FILL, &g, NULL);
    if (n < 0) { d->fillend = (int)n; n = 0; }
    return n;
}
