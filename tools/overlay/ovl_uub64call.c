/* ovl_uub64call.c — MIME's side of uuencode and base64: the decoders' own
 * names (src/unc_internal.h), defined as calls to the image that carries them
 * (ovl_uub64.h). MIME keeps this image beside its own (KEEP_UUB64), so it is
 * there; one that cannot be had is UNC_ERR_MEM, which `unc_b64_pull` leaves
 * in the input's sticky error (a per-entry failure, as from every other
 * image) and the line helpers can only answer as a line that is not uu
 * data.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_uub64.h"

extern const OverlayHost *g_ovl_host;

static int32_t uub64_call(int32_t which, UuB64Args *g)
{
    return g_ovl_host->call(OVL_ID_UUB64, which, g, NULL);
}

uint32_t unc_b64_pull(UncB64 *b, UncBufIn *in, uint8_t *out, uint32_t room)
{
    UuB64Args g;
    int32_t n;
    g.b = b; g.in = in; g.out = out; g.room = room;
    n = uub64_call(OVL_UUB64_PULL, &g);
    if (n < 0) { in->err = (int)n; n = 0; }
    return (uint32_t)n;
}

int32_t unc_uu_data_line(uint8_t *buf, int32_t len, uint8_t *out, int *mask)
{
    UuB64Args g;
    g.line = buf; g.len = len; g.out = out; g.mask = mask;
    return uub64_call(OVL_UUB64_DATALINE, &g);
}

int unc_uu_line_is_data(const uint8_t *p, int32_t len)
{
    UuB64Args g;
    g.line = (uint8_t *)p; g.len = len;
    return (int)uub64_call(OVL_UUB64_ISDATA, &g);
}

int unc_uu_mode_lock(const uint8_t *buf, int32_t len, int32_t at)
{
    UuB64Args g;
    g.line = (uint8_t *)buf; g.len = len; g.at = at;
    return (int)uub64_call(OVL_UUB64_MODELOCK, &g);
}

void unc_uu_name_span(const uint8_t *buf, int32_t len, int32_t *soff,
                      int32_t *eoff)
{
    UuB64Args g;
    g.line = (uint8_t *)buf; g.len = len; g.soff = soff; g.eoff = eoff;
    (void)uub64_call(OVL_UUB64_NAMESPAN, &g);
}
