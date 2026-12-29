/* ovl_shim.c — what the engine links against when its decoders are overlays.
 *
 * One shim per entry point `src/*.c` would otherwise have provided: it asks
 * the loader for the image, dispatches into it, and returns what the engine
 * expects. The engine is unchanged and does not know the difference; the
 * point is that a decoder's code is not resident until an archive turns out
 * to want it, and code is the only thing that costs the engine budget on a
 * Macintosh (FORMATS.md, *What the application costs the engine*).
 *
 * NOTHING HERE KNOWS WHEN AN IMAGE IS READ. `ovl_image()` answers with one
 * whether the bundle was read at launch and this one kept, or the resource is
 * being fetched now because this shim asked — mac/ovl_load_eager.c and
 * mac/ovl_load_lazy.c, selected by UNC_OVL_LAZY at build time and
 * described in mac/ovl_load.h. The two were separate branches until
 * 2026-09-25 and this file was ~340 lines of the difference between them,
 * identical on both sides.
 *
 * FAILURE TO LOAD is handled, not ignored. Where the signature allows it the
 * shim returns UNC_ERR_MEM; where it does not, it clears the cipher kind so
 * the entry decodes undecrypted and fails its CRC — a per-entry error, which
 * is what this engine does with every other allocation failure. What it must
 * never do is silently return with the cipher half-initialised.
 */
#include "overlay.h"
#include "ovl_host_gen.h"
#include "ovl_host_init_gen.h"
#include "ovl_load.h"
#include "unc_internal.h"
#include <Memory.h>

static OverlayHostFns gOvlFns = OVL_HOST_FNS_INIT;

/* libgcc's, as linked here: what an image calls for a 32-bit multiply or
 * divide in place of a copy of its own (overlay.h). Not on a host that has
 * no such routines (the host lane's native loader test). */
#if defined(__m68k__)
extern int32_t __mulsi3(int32_t, int32_t);
extern uint32_t __udivsi3(uint32_t, uint32_t);
#define OVL_MULSI3  __mulsi3
#define OVL_UDIVSI3 __udivsi3
#else
#define OVL_MULSI3  NULL
#define OVL_UDIVSI3 NULL
#endif

/* Not static: the eager release hands it to the image that plans it
 * (mac/ovl_load_eager.c, ovl_plan), which asks the sniffer's. Its `call`
 * is how an image calls another (ovl_call, below). */
const OverlayHost gOvlHost = { ovl_call, OVL_MULSI3, OVL_UDIVSI3,
                                      (const struct OverlayHostFns *)&gOvlFns,
                                      ovl_fixup, ovl_flush_code };

/* Ready the shared images an image calls: the CRCs, the bit reader and the
 * coders, which plant themselves in the host vector and so must be there
 * before any image that reaches them through it is entered, or the call
 * jumps to zero. Which ones are in the image's own header, a byte at offset
 * 2 that tools/overlay/mkoverlay.sh writes from src/unc_images.h's
 * UNC_IMAGE_USES, a bit a shared image in the order of their ids; the
 * release keeps exactly the ones a kept image uses
 * (mac/release_plan.inc.c). Where one cannot be had the caller reports a
 * per-entry memory error, which is what this shell does with every other
 * allocation failure.
 *
 * The vector is patched to an ADDRESS, so a bit of gShared holds only while
 * the image it points into stays put: the eager release moves what it keeps
 * and calls ovl_shared_invalidate, and the next entry plants the vector
 * again. The lazy lifetime never moves an image and never calls it. */
static unsigned char gShared;

static OverlayEntry ovl_ready(short id)
{
    OverlayEntry e = ovl_image(id);
    unsigned m, bit = 1;
    short v = OVL_ID_CRC32;
    if (e == NULL) return NULL;
    /* In pieces an image may have gone and come back elsewhere: every time. */
    if (gOvlCut) gShared = 0;
    m = ((const unsigned char *)(const void *)e)[2] & ~(unsigned)gShared;
    for (; m != 0; v++, bit <<= 1) {
        OverlayEntry sh;
        if (!(m & bit)) continue;
        m &= ~bit;
        sh = ovl_image(v);
        if (sh == NULL) return NULL;
        sh(&gOvlHost, OVL_EXPORTS, &gOvlFns, NULL);
        gShared |= (unsigned char)bit;
    }
    return e;
}

void ovl_shared_invalidate(void)
{
    gShared = 0;
}

/* Image `id`, entered at `which` with a and b, or UNC_ERR_MEM where it
 * cannot be had: a per-entry error, as every shim below reports it. The
 * decoders' dispatch (ovl_run), the set code's hooks in the sniffer's image
 * (ovl_segrun.c) and an image calling another (OverlayHost's `call`)
 * all come through here. Not a sibling call:
 * GCC's moves the four arguments up the stack, 76 bytes where this is 48
 * (measured, Retro68's GCC at -Os). */
__attribute__((optimize("no-optimize-sibling-calls")))
int32_t ovl_call(int32_t id, int32_t which, void *a, void *b)
{
    OverlayEntry e = ovl_ready((short)id);
    if (!e) return UNC_ERR_MEM;
    return e(&gOvlHost, which, a, b);
}

static OverlayEntry ovl_entry(void)
{
    return ovl_image(OVL_ID_CRYPT);
}

/* The sniffer and every probe, 'OVLY' 144, since 2026-10-21. Run from the
 * bundle BEFORE the release, which is what its answer decides, and given
 * back with everything else: a later layer under an envelope is sniffed
 * with the bundle still whole, and the next archive in the Finder's list
 * after the reload. No image means no answer, and UNKNOWN is the honest
 * one — with the bundle missing, nothing could be extracted anyway. Its
 * probes and its StuffIt tracker call the CRC images through the vector,
 * which is why every way in is ovl_call's, which readies them, and not
 * ovl_image's: the three are patched in before the image runs, as for any
 * other (gUses). The codecs are not needed (DECISIONS.md 2026-10-21, *the
 * probes that left with the bundle*). */
UncFormat unc_sniff(UncIO *io)
{
    int32_t r = ovl_call(OVL_ID_SNIFF, OVL_SNIFF, io, NULL);
    return r < 0 ? UNC_FORMAT_UNKNOWN : (UncFormat)r;
}

/* In the same image: the envelope a file would be unwrapped as, for the
 * scan of a folder for a set's parts inside envelopes. */
UncFormat unc_sniff_envelope(UncIO *io)
{
    int32_t r = ovl_call(OVL_ID_SNIFF, OVL_SNIFF_ENVELOPE, io, NULL);
    return r < 0 ? UNC_FORMAT_UNKNOWN : (UncFormat)r;
}

/* In the same image: where a fat installer's part 1 ends. A StuffIt set
 * keeps the bundle whole while it joins (ovl_release_if_unwanted), so the
 * image is there when part 1 is opened; without it the answer is the
 * fork's own length, which is what a part with no 'endD' gets anyway. */
uint32_t unc_segment_first_end(const UncSegmentDesc *desc, UncIO *rsrc,
                               uint32_t datalen)
{
    OvlArgs g;
    int32_t r;
    g.obj = (void *)desc; g.in = rsrc; g.len = datalen;
    r = ovl_call(OVL_ID_SNIFF, OVL_SEG_FIRST_END, &g, NULL);
    return r == UNC_ERR_MEM ? datalen : (uint32_t)r;
}


/* In the same image: which set a file belongs to (src/unc_segid.c). Asked
 * with the bundle whole, before the release, and again while a set is
 * read, by the part search a disk swap starts (mac/seg_run.inc.c,
 * SegPartOf). The bundle is whole then for every scheme but four: a spanned
 * zip's parts are placed by name and never asked, Compact Pro's and
 * Apple Backup's are matched in their reader's image, which the set keeps,
 * and a message/partial part is described in its reader's image too, by the
 * set code itself (tools/overlay/ovl_segrun.c, describe_part). No image is
 * no set:
 * UNC_ERR_FORMAT, which a match reads as 0. */
static int32_t seg_id(short id, int32_t which, const void *obj,
                      const void *in, uint32_t len)
{
    OvlArgs g;
    int32_t r;
    g.obj = (void *)obj; g.in = in; g.len = len;
    r = ovl_call(id, which, &g, NULL);
    return r == UNC_ERR_MEM ? UNC_ERR_FORMAT : r;
}

int unc_segment_describe_as(UncIO *io, UncFormat scheme,
                            UncSegmentDesc *desc)
{
    return (int)seg_id(OVL_ID_SNIFF, OVL_SEG_DESCRIBE, desc, io,
                       (uint32_t)scheme);
}


int unc_segment_describe(UncIO *io, UncSegmentDesc *desc)
{
    return (int)seg_id(OVL_ID_SNIFF, OVL_SEG_DESCRIBE, desc, io,
                       OVL_SEG_EVERY);
}

/* Every decoder, by one table and one function (DECISIONS.md 2026-10-23,
 * *the shims that were one function*, and 2026-11-11, *the release
 * decided in the bundle*).
 *
 * The engine calls each format's entry point by name, as it does on Linux,
 * and on this build every one of those names did the same four things with
 * two different constants: ready the image's shared images (ovl_ready),
 * find the image, return UNC_ERR_MEM if either failed, and call the image at
 * its entry point. Since
 * 2026-10-23 the four things are ovl_run, once; since 2026-11-11 every name
 * IS ovl_run, an alias, and the constants are a row of gRun, found by the
 * format the engine is reading — UncCtx.fmt, which unc_extract_as sets, and
 * which the segment joiner sets to the set's scheme (src/unc_segment.c). A
 * row is the image (as an offset from 128, six bits), the entry point
 * (eight) and a flag; two bytes a format, where a name of its own was an
 * 18-byte call. What has to be planted first is the image's (gUses), not
 * the format's.
 *
 * A format with no row reaches the ciphers' self-test and returns its
 * 0x4F4B, which the shell reports as an error of no name: every format the
 * engine table or a segment scheme sends here needs one, and
 * tools/check_ovl_rows.py (ci.sh) fails on one that has none.
 *
 * Failure to load is a per-entry error like any other allocation failure —
 * UNC_ERR_MEM, and the rest of the archive still comes out. */
#define RUN_MATCH  0x8000   /* a set whose release keeps this image and not
                             * the sniffer's: its parts are matched here
                             * (unc_segment_match), by OVL_SEG_MATCH */
#define RUN(id, which, flags) \
    ((unsigned short)((((id) - OVL_ID_CRYPT) << 8) | (which) | (flags)))

/* A row for every FORMAT of src/unc_formats.h, from its run column; NORUN
 * is 0, as a format with no row always was. */
#define NORUN 0
#define GRUN_ROW(f, n, k, x, run, keep, join) [f] = run,
static const unsigned short gRun[UNC_FORMAT__COUNT] = {
    UNC_FORMATS(GRUN_ROW)
};

int unc_segment_match(const UncSegmentDesc *desc, const uint8_t *head,
                      int32_t len)
{
    short id = OVL_ID_SNIFF;
    int32_t r;
    /* A scheme whose set keeps its reader's image and not the sniffer's
     * is matched in that image, which gRun names (RUN_MATCH above). */
    if (desc) {
        unsigned short how = gRun[desc->scheme];
        if (how & RUN_MATCH)
            id = (short)(OVL_ID_CRYPT + ((how >> 8) & 0x3f));
    }
    r = seg_id(id, OVL_SEG_MATCH, desc, head, (uint32_t)len);
    return r > 0 ? (int)r : 0;
}

#define OVL_CALL(which, gp) (e(&gOvlHost, (which), (gp), NULL))

void unc_crypt_apply(UncCrypt *cr, uint8_t *buf, uint32_t len, uint32_t pos)
{
    OverlayEntry e = ovl_entry(); OvlArgs g;
    if (!e) { cr->kind = UNC_CRYPT_NONE; return; }
    g.obj = cr; g.out = buf; g.len = len; g.pos = pos;
    OVL_CALL(OVL_CRYPT_APPLY, &g);
}

#define VOID_KEYED(fn, code)                                              \
void fn(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen)                  \
{                                                                         \
    OverlayEntry e = ovl_entry(); OvlArgs g;                              \
    if (!e) { cr->kind = UNC_CRYPT_NONE; return; }                        \
    g.obj = cr; g.in = pw; g.len = pwlen;                                 \
    OVL_CALL(code, &g);                                                   \
}
VOID_KEYED(unc_crypt_packit_xor, OVL_CRYPT_PACKIT_XOR)
VOID_KEYED(unc_crypt_rc4,        OVL_CRYPT_RC4)
VOID_KEYED(unc_crypt_xor,        OVL_CRYPT_XOR)

/* The two key setups that build their table on the heap. They take the
 * allocator and return UNC_ERR_MEM when it says no, so — unlike the
 * keyed shims above — a missing overlay is reported rather than absorbed
 * into UNC_CRYPT_NONE (DECISIONS.md 2026-09-19, the transient tables). */
#define INT_KEYED_AL(fn, code)                                            \
int fn(UncCrypt *cr, UncAlloc *al, const uint8_t *pw, uint16_t pwlen)     \
{                                                                         \
    OverlayEntry e = ovl_entry(); OvlArgs g;                              \
    if (!e) return UNC_ERR_MEM;                                           \
    g.obj = cr; g.al = al; g.in = pw; g.len = pwlen;                      \
    return (int)OVL_CALL(code, &g);                                       \
}
INT_KEYED_AL(unc_crypt_cpt,        OVL_CRYPT_CPT)
INT_KEYED_AL(unc_crypt_packit_des, OVL_CRYPT_PACKIT_DES)

/* Giving the table back goes through the overlay too, because the block
 * belongs to unc_crypt.c's own accounting. It is reachable whenever there
 * is anything to free: cr->tab is non-NULL only if a key setup ran, which
 * needed this image, and ovl_release_if_unwanted runs once after the sniff
 * and never during an extraction.
 *
 * And this is the ONE path allowed to find the image gone, which is why it
 * asks quietly. fmt_cpt.c, fmt_sit.c and fmt_packit.c free unconditionally at
 * cleanup, encrypted or not, and the resident unc_crypt_free is a no-op on a
 * NULL table — so an unencrypted Compact Pro, whose directory let the release
 * drop the ciphers, arrives here with nothing to free and no image to do it
 * with. Recording that as `wa` made the alarm fire on every such archive
 * (measured 2026-09-25: `wa=128` on derived-BootTime.cpt, extraction
 * complete, e1=0), and an alarm that fires when nothing is wrong cannot be
 * read when something is: `wa` is how the preload bug was found. */
void unc_crypt_free(UncCrypt *cr, UncAlloc *al)
{
    OverlayEntry e = ovl_image_q(OVL_ID_CRYPT, 1); OvlArgs g;
    if (!e) return;
    g.obj = cr; g.al = al;
    OVL_CALL(OVL_CRYPT_FREE, &g);
}

int unc_crypt_zip(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen)
{
    OverlayEntry e = ovl_entry(); OvlArgs g;
    if (!e) return UNC_ERR_MEM;
    g.obj = cr; g.in = pw; g.len = pwlen;
    return (int)OVL_CALL(OVL_CRYPT_ZIP, &g);
}

int unc_crypt_sit(UncCrypt *cr, UncAlloc *al, const uint8_t *pw,
                  uint16_t pwlen,
                  const uint8_t entrykey[16], const uint8_t mkey[8],
                  int scheme)
{
    OverlayEntry e = ovl_entry(); OvlArgs g; const uint8_t *pair[2];
    if (!e) return UNC_ERR_MEM;
    pair[0] = entrykey; pair[1] = mkey;
    g.obj = cr; g.al = al; g.in = pw; g.len = pwlen; g.out = (void *)pair;
    g.pos = (uint32_t)scheme;
    return (int)OVL_CALL(OVL_CRYPT_SIT, &g);
}

void unc_crypt_pf(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen,
                  uint16_t keylen)
{
    OverlayEntry e = ovl_entry(); OvlArgs g;
    if (!e) { cr->kind = UNC_CRYPT_NONE; return; }
    g.obj = cr; g.in = pw; g.len = pwlen; g.extra = keylen;
    OVL_CALL(OVL_CRYPT_PF, &g);
}

int unc_crypt_sit5_key(const uint8_t *pw, uint16_t pwlen,
                       const uint8_t hash[UNC_SIT5_KEYLEN],
                       uint8_t out[UNC_SIT5_KEYLEN])
{
    OverlayEntry e = ovl_entry(); OvlArgs g;
    if (!e) return UNC_ERR_MEM;
    g.obj = (void *)hash; g.in = pw; g.len = pwlen; g.out = out;
    return (int)OVL_CALL(OVL_CRYPT_SIT5_KEY, &g);
}

int unc_crypt_winzip_aes(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen,
                         const uint8_t *salt, int keybytes,
                         const uint8_t verifier[2])
{
    OverlayEntry e = ovl_entry(); OvlArgs g; const uint8_t *pair[2];
    if (!e) return UNC_ERR_MEM;
    pair[0] = salt; pair[1] = verifier;
    g.obj = cr; g.in = pw; g.len = pwlen; g.out = (void *)pair;
    g.extra = (uint32_t)keybytes;
    return (int)OVL_CALL(OVL_CRYPT_WINZIP_AES, &g);
}

void unc_hmac_final(UncHmac *m, uint8_t out[20])
{
    OverlayEntry e = ovl_entry(); OvlArgs g;
    if (!e) return;
    g.obj = m; g.out = out;
    OVL_CALL(OVL_HMAC_FINAL, &g);
}

int unc_password(UncCtx *c, int again)
{
    OverlayEntry e = ovl_entry(); OvlArgs g;
    if (!e) return UNC_ERR_MEM;
    g.obj = c; g.len = (uint32_t)again;
    return (int)OVL_CALL(OVL_PASSWORD, &g);
}

int unc_resfork_find(const uint8_t *fork, uint32_t forklen, uint32_t type,
                     int16_t id, uint32_t *off, uint32_t *len)
{
    OverlayEntry e = ovl_entry(); OvlArgs g;
    if (!e) return UNC_ERR_MEM;
    g.in = fork; g.len = forklen; g.pos = type; g.extra = id;
    g.off_out = off; g.len_out = len;
    return (int)OVL_CALL(OVL_RESFORK_FIND, &g);
}

static int ovl_run(UncCtx *c)
{
    unsigned short how = gRun[c->fmt];
    return (int)ovl_call(OVL_ID_CRYPT + ((how >> 8) & 0x3f), how & 0xff, c,
                         NULL);
}

/* The engine's two dispatches (src/unc_internal.h). A set's reader is
 * gRun's row for the scheme; a format read as a file is gRun's row for the
 * format, but for one: a zip part's row is the set's, zip's reader, and
 * one part on its own is what the resident unc_zipseg_extract refuses. A
 * lone StuffIt part and a lone `SPLT` are read in the sniffer's image since
 * 2026-11-13 (DECISIONS.md, *the hooks that went to the sniffer*).
 * tools/check_ovl_rows.py reads the comparison as a row. */
int unc_run(UncCtx *c) __attribute__((alias("ovl_run")));

int unc_run_file(UncCtx *c)
{
    if (c->fmt == UNC_FORMAT_ZIPSEG) return unc_zipseg_extract(c);
    return ovl_run(c);
}

#define DECODER(fn) int fn(UncCtx *c) __attribute__((alias("ovl_run")));
UNC_DECODERS(DECODER)
