/* ovl_sniff.c — the entry of the sniffer's image: unc_sniff and the
 * twenty-six probes it walks, compiled unmodified, and the one lookup a
 * StuffIt set's part 1 needs (fmt_sitseg_end.c), the encryption check
 * and the envelope peek the release asks before it gives the bundle back
 * (unc_encinfo.c, unc_peek.c), and which set a file belongs to
 * (unc_segid.c), whose parsers are the probes'. The EAGER lifetime runs
 * it from the bundle before the release and gives it back with the rest;
 * the LAZY one reads it once and keeps it like any other image
 * (DECISIONS.md 2026-10-21, *the probes that left with the bundle*).
 *
 * Its forwards file leaves out unc_macbinary_probe, which this image
 * defines itself (tools/overlay/mkforwards.py, SNIFF). The CRCs it calls
 * (the probes', and the StuffIt tracker's over every entry header) are the
 * shared images' (src/unc_images.h, UNC_IMAGE_USES): every way into this
 * image is mac/ovl_shim.c's ovl_ready, which patches them in first.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"

const OverlayHostFns *g_ovl_fns = (const OverlayHostFns *)-1;

/* Out of line, so that ovl_main's frame keeps the pushes of
 * its widest call as they were (tools/stack_depth.py). */
static __attribute__((noinline)) int32_t h_emit(const OvlArgs *g)
{
    return (int32_t)unc_sitseg_emit((UncCtx *)g->obj,
                                    (const UncSegmentDesc *)g->in, g->len,
                                    (int)g->pos, (const int *)g->out);
}
static __attribute__((noinline)) int32_t h_payload(const OvlArgs *g)
{
    return (int32_t)unc_ddseg_payload((const UncSegmentDesc *)g->obj,
                                      (const uint8_t *)g->in, (int32_t)g->len,
                                      (int)g->pos, g->extra, g->off_out);
}
static __attribute__((noinline)) int32_t h_head(const OvlArgs *g)
{
    return (int32_t)unc_mimeseg_head((const UncSegmentDesc *)g->obj,
                                     (UncIO *)g->in, (int)g->pos, g->extra,
                                     g->off_out);
}

static __attribute__((noinline)) int32_t h_split_head(const OvlArgs *g)
{
    const UncSegmentDesc *d = (const UncSegmentDesc *)g->obj;
    int (*hdr)(const UncSegmentDesc *, UncIO *, int, uint32_t, uint32_t *) =
        d->scheme == UNC_FORMAT_ASDGSEG ? unc_asdgseg_head : unc_fragseg_head;
    return (int32_t)hdr(d, (UncIO *)g->in, (int)g->pos, g->extra, g->off_out);
}

int32_t ovl_sittrack(int32_t which, void *a, int32_t status);

/* Private File's reader (src/fmt_pf.c), which runs from this image as the
 * sets' hooks do. Its output is the StuffIt archive under it, watched as an
 * envelope's is (ovl_sittrack.h) for the methods that archive uses. */
static __attribute__((noinline)) int32_t h_pf(void *c)
{
    int32_t r;
    ovl_sittrack(OVL_TRACK_WRAP, c, 0);
    r = (int32_t)unc_pf_extract((UncCtx *)c);
    ovl_sittrack(OVL_TRACK_DONE, c, r);
    return r;
}

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    g_ovl_fns = (const OverlayHostFns *)host->fns;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_TRACK_WRAP:
    case OVL_TRACK_DONE:
    case OVL_TRACK_RESULT:
        return ovl_sittrack(which, a, (int32_t)(long)b);
    case OVL_SNIFF:
        return (int32_t)unc_sniff((UncIO *)a);
    case OVL_SNIFF_ENVELOPE:
        return (int32_t)unc_sniff_envelope((UncIO *)a);
    case OVL_ARCHIVE_ENCRYPTED:
        return (int32_t)unc_archive_encrypted((UncFormat)(long)b, (UncIO *)a);
    case OVL_ZIP_SCAN:
        return unc_zip_scan((UncIO *)a);
    case OVL_ENVELOPE_PEEK: {
        int enc;
        UncFormat f = unc_envelope_peek((UncIO *)a, (UncAlloc *)b, &enc);
        return (int32_t)(((enc + 1) << 8) | (int)f);
    }
    case OVL_SEG_FIRST_END: {
        const OvlArgs *g = (const OvlArgs *)a;
        return (int32_t)unc_segment_first_end(
            (const UncSegmentDesc *)g->obj, (UncIO *)g->in, g->len);
    }
    case OVL_SEG_DESCRIBE: {
        const OvlArgs *g = (const OvlArgs *)a;
        UncIO *io = (UncIO *)g->in;
        UncSegmentDesc *d = (UncSegmentDesc *)g->obj;
        return (int32_t)(g->len == OVL_SEG_EVERY
                         ? unc_segment_describe(io, d)
                         : unc_segment_describe_as(io, (UncFormat)g->len, d));
    }
    case OVL_SEG_MATCH: {
        const OvlArgs *g = (const OvlArgs *)a;
        return (int32_t)unc_segment_match((const UncSegmentDesc *)g->obj,
                                          (const uint8_t *)g->in,
                                          (int32_t)g->len);
    }
    case OVL_PF_EXTRACT:
        return h_pf(a);
    case OVL_SITSEG_EXTRACT:
        return (int32_t)unc_sitseg_extract((UncCtx *)a);
    /* No OVL_DDSEG_EXTRACT: the shell joins every `SPLT` part, so the
     * lone-part reader (src/fmt_ddseg.c) is the host's. Its run row stays
     * (tools/check_ovl_rows.py: a format sent to ovl_run needs one) and
     * answers -1 here, as any entry this image does not have. */
    case OVL_SITSEG_EMIT:
        return h_emit((const OvlArgs *)a);
    case OVL_DDSEG_PAYLOAD:
        return h_payload((const OvlArgs *)a);
    case OVL_MIMESEG_HEAD:
        return h_head((const OvlArgs *)a);
    case OVL_SPLIT_HEAD:
        return h_split_head((const OvlArgs *)a);
    default:
        return -1;
    }
}
