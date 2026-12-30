/* ovlbox_plan.c — the eager release's plan, compiled into the host lane.
 *
 * On the Macintosh the plan runs in an image of its own
 * (tools/overlay/ovl_plan.c), which is Toolbox code that only the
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

int ovlbox_short;                 /* a 512 KB heap: PLAN_SHORT */
#define PLAN_SHORT() ovlbox_short
/* The image that reads the others (tools/overlay/ovl_pieces.c) and the plan's
 * own part of it, compiled here too. */
#include "Files.h"
#include "Resources.h"
#include "ovlbox.h"
/* The sink test has a FreeMem of its own, the engine's. */
#define FreeMem() ovlbox_freemem()
/* The plan is not run from its image here, which may be gone: what a
 * Macintosh never drops is then the first image, the packed ones'
 * dictionary. */
#define PART_FLOOR (part_upto(OVL_ID_PLAN) ? OVL_ID_PLAN : OVL_ID_PIECES)
#include "ovl_part.inc.c"
int ovlbox_pieces(int32_t which, void *a, long b);
#define PLAN_PIECES(host, which, a, b) \
    ((void)(host), ovlbox_pieces((which), (a), (long)(b)))
#include "release_plan.inc.c"
#include "ovl_part_plan.inc.c"

static const OverlayHost *ovlbox_host(void);
int ovlbox_pieces(int32_t which, void *a, long b)
{
    return (int)part_main(&gOvlHost, which, a, (void *)b);
}
/* Image `id` in the bundle's block: 0 not there, 1 packed, 2 ready to run.
 * ovl_image_q(id, 1) says only the last. */
int ovlbox_has(short id);
int ovlbox_has(short id)
{
    int i = part_upto((unsigned)id);
    return i == 0 ? 0 : OVL_PACKED(PART_DIR + 4 + (i - 1) * 12) ? 1 : 2;
}
/* The id of the `i`th image in the block, 0 past the last. */
short ovlbox_nth(int i);
short ovlbox_nth(int i)
{
    return i < PART_HERE ? (short)PART_DIR[4 + i * 12 + 1] : (short)0;
}
/* What a set's setup asks (tools/overlay/ovl_segsetup.c). */
void ovlbox_part_set(UncFormat scheme);
void ovlbox_part_set(UncFormat scheme) { part_set(ovlbox_host(), scheme); }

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

/* The shared images an image calls, as the plan reads them (gUses): the
 * loader test holds each image's own header to it, the two being written
 * from one table by two programs (the C preprocessor and mkoverlay.sh). */
unsigned ovlbox_plan_uses(short id);
unsigned ovlbox_plan_uses(short id)
{
    return (unsigned)(id - OVL_ID_CRYPT) < sizeof gUses ? gUses[id - OVL_ID_CRYPT]
                                                         : 0;
}

int ovlbox_plan(UncFormat fmt, UncIO *io, unsigned char *out);
int ovlbox_plan(UncFormat fmt, UncIO *io, unsigned char *out)
{
    return release_plan_read(ovlbox_host(), fmt, io, out);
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
    return release_plan(ans_host(dest, -1), 0, fmt, io, out);
}

int32_t ovlbox_layer_answers(UncIO *io, unsigned char *dir, int32_t track);
int32_t ovlbox_layer_answers(UncIO *io, unsigned char *dir, int32_t track)
{
    return release_layer(ans_host(-1, track), dir, io);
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
int ovlbox_layer(UncFormat fmt, unsigned char *dir);
int ovlbox_layer(UncFormat fmt, unsigned char *dir)
{
    return layer_fits(ovlbox_host(), dir, fmt);
}


/* ---------------------------------------------------------------------------
 * The plan's whole input space, for tests/ovlbox/ovlbox_golden.c.
 *
 * `sniff` answers what a case says (a peek's format and encryption answer, an
 * archive's encryption answer, a zip directory's walk), and the listing the
 * plan runs when the destination dialog's count did not see the archive is a
 * stand-in that reports the entries a case names, or fails. Nothing here is
 * the plan's: it only supplies the plan's inputs.
 * ------------------------------------------------------------------------ */
static struct {
    int peek_as, peek_enc, arch_enc;
    int32_t zip, dest;
    int spec;
} gG;

static int32_t g_sniff(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)host; (void)a; (void)b;
    if (which == OVL_ENVELOPE_PEEK)
        return ((int32_t)(gG.peek_enc + 1) << 8) | (gG.peek_as & 0xff);
    if (which == OVL_ARCHIVE_ENCRYPTED) return gG.arch_enc;
    if (which == OVL_ZIP_SCAN) return gG.zip;
    return -1;
}

/* The entries a listing reports: data method, resource method, module. */
static const unsigned char kSpecs[][3] = {
    {0,0,0}, {1,0,0}, {2,0,0}, {3,0,0}, {4,0,0}, {5,0,0}, {6,0,0}, {7,0,0},
    {8,0,0}, {9,0,0}, {10,0,0}, {11,0,0}, {12,0,0}, {13,0,0}, {14,0,0},
    {15,0,0}, {0,13,0}, {0,10,0}, {0x80,0,0}, {0x10,0,0}, {0,0,1}, {5,9,0},
    {0x8d,0,0}
};
#define GOLDEN_SPECS ((int)(sizeof kSpecs / sizeof kSpecs[0]))

static int g_extract(UncFormat f, UncIO *io, UncSink *sk, UncAlloc *al,
                     UncProgress *pg, const UncOptions *opt)
{
    UncEntryInfo ei;
    unsigned i;
    (void)f; (void)io; (void)al; (void)pg; (void)opt;
    if (gG.spec < 0) return UNC_ERR_MEM;
    for (i = 0; i < sizeof ei; i++) ((char *)&ei)[i] = 0;
    ei.method_data = kSpecs[gG.spec][0];
    ei.method_rsrc = kSpecs[gG.spec][1];
    ei.module_kind = kSpecs[gG.spec][2];
    sk->begin_entry(sk->ctx, &ei);
    return UNC_OK;
}

static int32_t g_call(int32_t id, int32_t which, void *a, void *b)
{
    /* The plan asks the sniffer through the host's call, which readies the
     * CRCs it uses (mac/ovl_shim.c). */
    if (id == OVL_ID_SNIFF) return g_sniff(NULL, which, a, b);
    return which == OVL_DEST_METHODS ? gG.dest : -1;
}

int ovlbox_golden_specs(void);
int ovlbox_golden_specs(void) { return GOLDEN_SPECS; }

/* One plan. `sniff` 0 for none; `spec` -1 for a listing that fails. */
int ovlbox_golden_plan(UncFormat fmt, int sniff, int peek_as, int peek_enc,
                       int arch_enc, int32_t zip, int32_t dest, int spec,
                       UncIO *io, unsigned char *out);
int ovlbox_golden_plan(UncFormat fmt, int sniff, int peek_as, int peek_enc,
                       int arch_enc, int32_t zip, int32_t dest, int spec,
                       UncIO *io, unsigned char *out)
{
    OverlayHost h = gOvlHost;
    OverlayHostFns fns = *(const OverlayHostFns *)gOvlHost.fns;
    gG.peek_as = peek_as; gG.peek_enc = peek_enc; gG.arch_enc = arch_enc;
    gG.zip = zip; gG.dest = dest; gG.spec = spec;
    fns.extract_as = g_extract;
    h.call = g_call;
    h.fns = (const struct OverlayHostFns *)&fns;
    return release_plan(&h, sniff, fmt, io, out);
}

/* The layer release over a directory of every image, two keeps each:
 * `dir` is set up by the caller (a count, then twelve bytes an image). */
int32_t ovlbox_golden_layer(UncIO *io, unsigned char *dir, short drop, int as,
                            int32_t track);
int32_t ovlbox_golden_layer(UncIO *io, unsigned char *dir, short drop, int as,
                            int32_t track)
{
    ovlbox_layer_set(drop, as);
    return ovlbox_layer_answers(io, dir, track);
}
