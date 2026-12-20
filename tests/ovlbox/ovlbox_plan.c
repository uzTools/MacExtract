/* ovlbox_plan.c — the eager release's plan, compiled into the host lane.
 *
 * On the Macintosh the plan runs in the set's setup image
 * (tools/overlay/ovl_segsetup.c), which is Toolbox code that only the
 * Retro68 build makes, so this lane has no such image to call. The loader
 * reaches the plan through OVL_PLAN, which this lane defines as
 * ovlbox_plan: the same source, mac/release_plan.inc.c, compiled here and
 * handed the sniffer's image exactly as the shell's ovl_plan hands it.
 * Natively the sniffer cannot be called, and the loader test's releases
 * (StuffIt, LZH) never ask it; under qemu-m68k the sink lane's envelopes
 * do, through the real image.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "ovl_load.h"

static void *peek_alloc(void *ctx, uint32_t size)
{
    (void)ctx;
    return NewPtr((Size)size);
}

static void peek_free(void *ctx, void *ptr)
{
    (void)ctx;
    if (ptr) DisposePtr((Ptr)ptr);
}

#include "release_plan.inc.c"

/* The host the plan calls images with. Where no image can be called — the
 * loader test natively, and with the shipped (Retro68) images under qemu,
 * which an m68k-linux binary cannot run (run_overlay_host.sh,
 * OVLBOX_NO_CALLS) — every call answers -1: no count, no watch, and the
 * listing is not run, so every method stays. */
#if !defined(__m68k__) || defined(OVLBOX_NO_CALLS)
static int32_t no_call(int32_t id, int32_t which, void *a, void *b)
{
    (void)id; (void)which; (void)a; (void)b;
    return -1;
}
static OverlayHost gNoCallHost;
static const OverlayHost *ovlbox_host(void)
{
    gNoCallHost = gOvlHost;
    gNoCallHost.call = no_call;
    return &gNoCallHost;
}
#else
static const OverlayHost *ovlbox_host(void)
{
    return &gOvlHost;
}
#endif

int ovlbox_plan(UncFormat fmt, UncIO *io, unsigned char *out);
int ovlbox_plan(UncFormat fmt, UncIO *io, unsigned char *out)
{
    return release_plan(ovlbox_host(), ovl_image(OVL_ID_SNIFF), fmt, io, out);
}

/* The plan and the layer release with a host that answers what the test
 * says, whatever the lane: `dest` for the destination dialog's count
 * (OVL_DEST_METHODS) and `track` for an envelope's tracker
 * (OVL_TRACK_RESULT), -1 to everything else. */
static int32_t gAnsDest = -1, gAnsTrack = -1;
static int32_t ans_call(int32_t id, int32_t which, void *a, void *b)
{
    (void)id; (void)a; (void)b;
    if (which == OVL_DEST_METHODS) return gAnsDest;
    if (which == OVL_TRACK_RESULT) return gAnsTrack;
    return -1;
}
static OverlayHost gAnsHost;
static const OverlayHost *ans_host(int32_t dest, int32_t track)
{
    gAnsDest = dest;
    gAnsTrack = track;
    gAnsHost = gOvlHost;
    gAnsHost.call = ans_call;
    return &gAnsHost;
}

int ovlbox_plan_answers(UncFormat fmt, UncIO *io, unsigned char *out,
                        int32_t dest);
int ovlbox_plan_answers(UncFormat fmt, UncIO *io, unsigned char *out,
                        int32_t dest)
{
    return release_plan(ans_host(dest, -1), NULL, fmt, io, out);
}

void ovlbox_layer_answers(UncIO *io, unsigned char *dir, int32_t track);
void ovlbox_layer_answers(UncIO *io, unsigned char *dir, int32_t track)
{
    release_layer(ans_host(-1, track), dir, io);
}

/* What a peek would have left for that layer to give back, for the loader
 * test, which has no peek: the envelope's reader and the format named. */
void ovlbox_layer_set(short drop, int as);
void ovlbox_layer_set(short drop, int as)
{
    gLayerDrop = (unsigned char)(drop - OVL_ID_CRYPT);
    gLayerAs = (unsigned char)as;
}

/* The layer under a peeked envelope (mac/ovl_load_eager.c, OVL_LAYER),
 * which the Macintosh runs in the same image. */
void ovlbox_layer(UncIO *io, unsigned char *dir);
void ovlbox_layer(UncIO *io, unsigned char *dir)
{
    release_layer(ovlbox_host(), dir, io);
}

