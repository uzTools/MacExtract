/* ovl_text.c — MIME. Its parts may be base64 or uuencoded, which are an image
 * of their own (ovl_uub64.c) that it calls through ovl_uub64call.c.
 *
 * The decoder source is compiled in UNMODIFIED; every engine helper it calls
 * is defined by ovl_forwards_gen.c as a forward through the host vector
 * (tools/overlay/mkforwards.py). The PROBE is not here: it is in the
 * sniffer's image with every other probe (DECISIONS.md 2026-10-21, *the
 * probes that left with the bundle*).
 *
 * A `message/partial` set keeps this image and not the sniffer's, and its
 * parts are still being found and checked while the set is read: which set a
 * part belongs to (unc_mimeseg_describe, from the set code's part search) and
 * the length of this part's own headers (unc_mimeseg_head, from the joiner).
 * Both are here too, over the same header scan the sniffer's probe has
 * (fmt_mimeseg_probe.c, compiled in both), as Apple Backup's and Compact
 * Pro's matches are in their readers' images (DECISIONS.md 2026-12-23,
 * *message/partial keeping what it needs*).
 *
 * Not watched for a StuffIt archive (ovl_sittrack.h): a message is no
 * envelope, and what the shell does with a part is write it.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"

/* Initialised non-zero: a zero initialiser lands in .bss, which objcopy
 * leaves out of the image and mkoverlay.sh refuses. */
const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;
/* For uuencode's and base64's image (ovl_uub64call.c). */
const OverlayHost *g_ovl_host = (const OverlayHost *)-1;

/* Out of line, so that ovl_main's frame keeps the pushes of its widest call
 * as they were (tools/stack_depth.py). */
static __attribute__((noinline)) int32_t h_describe(const OvlArgs *g)
{
    return unc_mimeseg_describe((UncIO *)g->in, (UncSegmentDesc *)g->obj)
           == UNC_OK ? UNC_OK : UNC_ERR_FORMAT;
}
static __attribute__((noinline)) int32_t h_head(const OvlArgs *g)
{
    return (int32_t)unc_mimeseg_head((const UncSegmentDesc *)g->obj,
                                     (UncIO *)g->in, (int)g->pos, g->extra,
                                     g->off_out);
}

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)b;
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    g_ovl_host = host;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_MIME_EXTRACT:
        return unc_mime_extract((UncCtx *)a);
    case OVL_SEG_DESCRIBE:
        return h_describe((const OvlArgs *)a);
    case OVL_MIMESEG_HEAD:
        return h_head((const OvlArgs *)a);
    default:
        return -1;
    }
}
