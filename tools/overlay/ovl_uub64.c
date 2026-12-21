/* ovl_uub64.c — uuencode and base64 as an overlay of their own: the readers
 * of a `.uu`, a `begin-base64` file and a bare base64 body, and what MIME
 * calls into from its image (ovl_uub64call.c, ovl_uub64.h): base64 a buffer
 * of the input a call, and uuencode's line helpers.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The PROBES are not here: they are in the
 * sniffer's image with every other probe (DECISIONS.md 2026-10-21, *the
 * probes that left with the bundle*); fmt_uu_probe.c and fmt_b64_probe.c are
 * linked for the helpers the decoders share with them.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_uub64.h"
#include "ovl_sittrack.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    const UuB64Args *g = (const UuB64Args *)a;
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_UU_EXTRACT:
        return trk_extract(host, unc_uu_extract, (UncCtx *)a);
    case OVL_B64_EXTRACT:
        return trk_extract(host, unc_b64_extract, (UncCtx *)a);
    case OVL_UUB64_PULL:
        return (int32_t)unc_b64_pull(g->b, g->in, g->out, g->room);
    case OVL_UUB64_DATALINE:
        return unc_uu_data_line(g->line, g->len, g->out, g->mask);
    case OVL_UUB64_ISDATA:
        return unc_uu_line_is_data(g->line, g->len);
    case OVL_UUB64_MODELOCK:
        return unc_uu_mode_lock(g->line, g->len, g->at);
    case OVL_UUB64_NAMESPAN:
        unc_uu_name_span(g->line, g->len, g->soff, g->eoff);
        return 0;
    default:
        return -1;
    }
}
