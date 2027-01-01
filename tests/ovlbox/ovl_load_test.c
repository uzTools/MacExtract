/* ovl_load_test.c — the overlay loader, asserted off the Macintosh.
 *
 * Runs the REAL loader (mac/ovl_load_eager.c) against the REAL images
 * the build just wrote, through the mock Memory and Resource Managers in
 * tests/ovlbox/ovlbox.c. Every assertion here is a property that, until
 * 2026-09-26, could only be read off a probe build's completion alert on an
 * emulated Macintosh:
 *
 *   - the bundle is read ONCE and never re-read;
 *   - every relocation in every image lands at the address the image actually
 *     runs at — checked against the raw file's own trailer, arithmetic and
 *     all, including for a KEPT image whose copy is relocated a second time
 *     by the DIFFERENCE of two addresses;
 *   - the documented instruction-cache flush is reached at both fixup sites,
 *     and falls through without a trap on a 64K ROM;
 *   - what the release keeps and what it gives back, per format, and
 *     that an image wanted after the release is reported rather than
 *     returned.
 *
 * It does NOT call an image's entry point: the images are m68k code, this
 * program is built both natively and for m68k, and only the m68k lane could.
 * Calling them is tests/run_mac_sink.sh's overlay lane, which extracts
 * fixtures byte-exact through the same images under qemu-m68k.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ovlbox.h"
#include "overlay.h"
#include "macextract.h"

/* The loader's own header needs the engine's internals; both are on the
 * include path the harness passes. */
OverlayEntry ovl_image(short id);
OverlayEntry ovl_image_q(short id, int expected);
void ovl_preload(void);
void ovl_release_if_unwanted(UncFormat fmt, UncIO *io);
void ovlbox_layer_set(short drop, int as);

/* The envelope peek's allocator (ovl_load_eager.c). Nothing here runs a peek
 * — it calls into the sniffer's image, which this lane cannot execute — so
 * these only have to link. Here and not in ovlbox.c, which the sink test
 * links beside its own. */
Ptr NewPtr(Size n) { return (Ptr)malloc((size_t)n); }
void DisposePtr(Ptr p) { free(p); }
int ovl_reload(void);
int ovl_spent(void);
void ovl_lend(void);
int ovl_back(int sniff);
extern short gOvlCut;
int ovlbox_has(short id);          /* 1 packed, 2 ready (ovlbox_plan.c) */
void ovlbox_part_set(UncFormat scheme);
unsigned long ovl_be32(const unsigned char *p);
unsigned short ovl_be16(const unsigned char *p);
void ovl_fixup(unsigned char *base, unsigned long size, long delta);
extern short gWantedAfterRelease, gKeepFail, gRelFmt;
extern short gFlushHas, gFlushCalls;

/* The Ptr-level calls mac/mac_mocks.h declares and tests/mac_sink_test.c
 * defines. This program is not the sink test, so the two the loader reaches
 * are here — and nowhere else, which is why ovlbox.c does not define them:
 * the sink test's overlay lane links its own. */
void BlockMoveData(const void *src, void *dst, Size n)
{
    memmove(dst, src, (size_t)n);
}

static int gFails;

#define CHECK(cond, ...)                                                   \
    do { if (!(cond)) { printf("  FAIL: "); printf(__VA_ARGS__);           \
                        printf("\n"); gFails++; } } while (0)

/* Every decoder image, from the build's own inventory
 * (tools/overlay/images.py --c-ids, written by tests/run_overlay_host.sh). */
#include "ovl_test_ids.h"
static const short kIds[] = { OVL_TEST_IDS };
#define NIDS ((int)(sizeof kIds / sizeof kIds[0]))

/* The raw image as the build wrote it, for the expectations: its trailer says
 * which longs the loader must have patched, and its bytes say what they held
 * before. */
static unsigned char *raw_image(const char *dir, short id, long *len)
{
    char path[900];
    FILE *f;
    unsigned char *buf;
    long n;
    snprintf(path, sizeof path, "%s/%d.bin", dir, (int)id);
    f = fopen(path, "rb");
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    buf = (unsigned char *)malloc((size_t)n);
    if (buf == NULL || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        free(buf); fclose(f); return NULL;
    }
    fclose(f);
    *len = n;
    return buf;
}

/* Every relocation the trailer lists, at the address the image is loaded at.
 *
 * This is the check the build could not make: mkoverlay.sh asks a linked image
 * for its relocations, and the loader is what applies them. A delta computed
 * the wrong way round, an offset read little-endian, a trailer written for a
 * different image — all of them land here, per image, at its real address.
 */
static int check_quiet;
static int check_relocs(const char *what, short id, const unsigned char *mem,
                        const unsigned char *raw, long rawlen)
{
    unsigned long n, table, i;
    int bad = 0;
    if (rawlen < 4) return 0;
    n = ovl_be32(raw + rawlen - 4);
    if (n == 0 || n > ((unsigned long)rawlen - 4) / 4) return 0;
    table = (unsigned long)rawlen - 4 - n * 4;
    for (i = 0; i < n; i++) {
        unsigned long off = ovl_be32(raw + table + i * 4);
        unsigned long want, got;
        if (off + 4 > table) continue;
        /* Truncated to 32 bits, which is what the loader writes: four bytes,
         * big-endian. On the Macintosh a pointer IS 32 bits and the
         * truncation is invisible; on a 64-bit host it is the whole reason an
         * image cannot be CALLED here, only checked (the m68k lane calls
         * them). */
        want = (ovl_be32(raw + off) + (unsigned long)mem) & 0xFFFFFFFFUL;
        got = ovl_be32(mem + off);
        if (want != got) {
            printf("  FAIL: %s image %d: relocation at +%lu is 0x%08lx, "
                   "wanted 0x%08lx (base %p)\n", what, (int)id, off,
                   got, want, (const void *)mem);
            bad++;
            gFails++;
        }
    }
    if (!bad && n && !check_quiet)
        printf("  image %d: %lu relocation(s) correct at %p\n",
               (int)id, n, (const void *)mem);
    return bad;
}

#include "unc_formats.h"
#define IS_FORMAT(f, n, k, x, run, keep, join) [f] = 1,
static const unsigned char kIsFormat[UNC_FORMAT__COUNT] = {
    UNC_FORMATS(IS_FORMAT)
};

/* An image's bytes are the file's, but for the longs its trailer lists. */
static int same_but_relocs(const unsigned char *mem, const unsigned char *raw,
                           long rawlen)
{
    unsigned long n = ovl_be32(raw + rawlen - 4), i, table;
    unsigned char *want = (unsigned char *)malloc((size_t)rawlen);
    int same;
    memcpy(want, raw, (size_t)rawlen);
    if (n <= ((unsigned long)rawlen - 4) / 4) {
        table = (unsigned long)rawlen - 4 - n * 4;
        for (i = 0; i < n; i++)
            memcpy(want + ovl_be32(raw + table + i * 4),
                   mem + ovl_be32(raw + table + i * 4), 4);
    }
    same = memcmp(want, mem, (size_t)rawlen) == 0;
    free(want);
    return same;
}

/* The trailer's guards, on crafted input. ovl_fixup must leave an image alone
 * rather than patch something arbitrary: a count that cannot fit, an offset
 * inside the trailer itself, an image too short to have one. */
static void fixup_guards(void)
{
    unsigned char img[32];
    unsigned char before[32];
    int i;

    printf("ovl_fixup guards\n");

    /* n = 0: nothing happens, and the image is not touched. */
    memset(img, 0xAA, sizeof img);
    memset(img + 28, 0, 4);
    memcpy(before, img, sizeof img);
    ovl_fixup(img, sizeof img, 0x1000);
    CHECK(memcmp(img, before, sizeof img) == 0, "n=0 patched something");

    /* n larger than the image can hold: refused whole. */
    memset(img, 0xAA, sizeof img);
    img[28] = 0; img[29] = 0; img[30] = 0xFF; img[31] = 0xFF;
    memcpy(before, img, sizeof img);
    ovl_fixup(img, sizeof img, 0x1000);
    CHECK(memcmp(img, before, sizeof img) == 0, "an absurd count was applied");

    /* An offset that points INTO the trailer is skipped, not patched — this
     * is the guard that stands between a debug-section offset and a hang
     * (tools/overlay/mkreloctrailer.py). */
    memset(img, 0xAA, sizeof img);
    img[24] = 0; img[25] = 0; img[26] = 0; img[27] = 24;   /* off = 24 */
    img[28] = 0; img[29] = 0; img[30] = 0; img[31] = 1;    /* n = 1 */
    memcpy(before, img, sizeof img);
    ovl_fixup(img, sizeof img, 0x1000);
    CHECK(memcmp(img, before, sizeof img) == 0,
          "an offset inside the trailer was patched");

    /* A real one, and the arithmetic: +4 holds 0x00000010, delta 0x1000. */
    memset(img, 0, sizeof img);
    img[4] = 0; img[5] = 0; img[6] = 0; img[7] = 0x10;
    img[24] = 0; img[25] = 0; img[26] = 0; img[27] = 4;
    img[28] = 0; img[29] = 0; img[30] = 0; img[31] = 1;
    ovl_fixup(img, sizeof img, 0x1000);
    CHECK(ovl_be32(img + 4) == 0x1010UL, "0x10 + 0x1000 came out as 0x%lx",
          ovl_be32(img + 4));

    /* A negative delta, which is what the eager keep hands it when the copy
     * lands below the bundle. */
    ovl_fixup(img, sizeof img, -0x1000);
    CHECK(ovl_be32(img + 4) == 0x10UL, "a negative delta did not undo it");

    /* Too short to have a trailer at all. */
    for (i = 0; i < 4; i++) {
        unsigned char tiny[4];
        memset(tiny, 0x55, sizeof tiny);
        ovl_fixup(tiny, (unsigned long)i, 0x1000);
        CHECK(tiny[0] == 0x55, "a %d-byte image was patched", i);
    }
}

static int no_seek(void *ctx, unc_off_t pos)
{
    (void)ctx; (void)pos;
    return -1;
}

int main(int argc, char **argv)
{
    const char *rawdir = argc >= 2 ? argv[1] : NULL;
    UncIO io;
    int i;
    long reads0, flushes0;

    if (rawdir == NULL) {
        fprintf(stderr, "usage: %s <raw-image-dir>   ($OVLBOX_IMAGES is the "
                        "manifest the loader reads)\n", argv[0]);
        return 2;
    }
    memset(&io, 0, sizeof io);
    /* No archive: the release's listing of a StuffIt archive's headers
     * (mac/release_plan.inc.c, at_count) fails at its first seek and keeps
     * every method, as on a read error. */
    io.seek = no_seek;

    fixup_guards();

    if (getenv("OVLBOX_NO_FLUSH_ROUTE") != NULL) {
        /* A 64K ROM offers neither trap. The flush must fall through without
         * calling one, and every image must still load. */
        ovlbox_set_flush_route(0);
        printf("flush route: none (a 64K ROM)\n");
    }

    if (ovlbox_load_manifest(getenv("OVLBOX_IMAGES")) <= 0) {
        fprintf(stderr, "ovl_load_test: no images — $OVLBOX_IMAGES is %s\n",
                getenv("OVLBOX_IMAGES") ? getenv("OVLBOX_IMAGES") : "unset");
        return 2;
    }

    ovlbox_above = 400L * 1024;     /* every image unpacked beside the bundle */
    ovl_preload();
    printf("eager: preload read %ld resource(s), %ld flush(es)\n",
           ovlbox_reads, ovlbox_flushes);
    CHECK(ovlbox_reads == 1, "the bundle took %ld reads, not 1", ovlbox_reads);
    CHECK(ovlbox_flushes == (getenv("OVLBOX_NO_FLUSH_ROUTE") ? 0 : 1),
          "the bundle fixup flushed %ld time(s)", ovlbox_flushes);
    /* The flush route is latched now. */
    ovlbox_set_rom85(1);

    /* The launch holds room for a decoder before anything is allocated above
     * the bundle: one is unpacked with not a byte free. */
    ovlbox_free = 0;
    CHECK(ovl_image(OVL_ID_YENC) != NULL, "the launch held no room");
    ovlbox_free = 1L << 20;

    /* Every image is found, and every relocation in it is right where it
     * sits, inside the bundle, with no further read. */
    int packed = 0;
    printf("every image, found, unpacked and relocated\n");
    for (i = 0; i < NIDS; i++) {
        long rawlen = 0;
        unsigned char *raw = raw_image(rawdir, kIds[i], &rawlen);
        OverlayEntry e;
        long before = ovlbox_reads;
        CHECK(raw != NULL, "no raw image for id %d in %s", (int)kIds[i], rawdir);
        if (raw == NULL) continue;
        packed += ovlbox_has(kIds[i]) == 1;
        e = ovl_image(kIds[i]);
        CHECK(e != NULL, "image %d did not load", (int)kIds[i]);
        if (e == NULL) { free(raw); continue; }
        check_relocs("loaded", kIds[i], (const unsigned char *)e, raw, rawlen);
        CHECK(same_but_relocs((const unsigned char *)e, raw, rawlen),
              "image %d did not unpack to its bytes", (int)kIds[i]);
        {   /* what the image says it calls (mac/ovl_shim.c, ovl_ready reads
             * it) is what the plan keeps for it */
            extern unsigned ovlbox_plan_uses(short id);
            CHECK(((const unsigned char *)(const void *)e)[2] ==
                      ovlbox_plan_uses(kIds[i]),
                  "image %d's header says it uses %02x, the plan %02x",
                  (int)kIds[i], ((const unsigned char *)(const void *)e)[2],
                  ovlbox_plan_uses(kIds[i]));
        }
        CHECK(ovlbox_reads == before, "image %d cost a second read", (int)kIds[i]);
        free(raw);
    }

    CHECK(packed > 40, "only %d images were packed", packed);
    CHECK(ovlbox_filereads == 0, "a whole bundle was read in pieces");

    /* Nothing the loader hands out may move, and the mock is the instrument
     * for it: every unlocked block moves on every allocation here, where a
     * Macintosh compacts only when it must. So force an allocation and ask
     * again — an image the loader forgot to lock changes address, and its
     * relocations are then wrong for where it sits.
     *
     * It has never moved one: the loader locks the bundle at preload and
     * never unlocks it. This is what says so without a Macintosh. */
    printf("every image stays put across a compaction\n");
    {
        OverlayEntry before[NIDS];
        Handle junk;
        long moves0 = ovlbox_moves;
        for (i = 0; i < NIDS; i++) before[i] = ovl_image(kIds[i]);
        junk = NewHandle(64L * 1024);       /* whatever moves, moves now */
        CHECK(junk != NULL, "the mock heap refused 64 KB");
        for (i = 0; i < NIDS; i++) {
            OverlayEntry now = ovl_image(kIds[i]);
            CHECK(now == before[i], "image %d moved from %p to %p",
                  (int)kIds[i], (void *)before[i], (void *)now);
        }
        DisposeHandle(junk);
        printf("  %ld block(s) moved, none of them an image\n",
               ovlbox_moves - moves0);
    }

    reads0 = ovlbox_reads;
    flushes0 = ovlbox_flushes;

    /* The release, for StuffIt: its keeps — the decoder, the ciphers
     * (StuffIt flags encryption per entry, so the release cannot know and
     * must keep them), the method images and the shared images those call
     * — moved down to the start of
     * the bundle's own block, the rest of it cut off (ovl_pack). StuffIt
     * rather than LZH because its image is the one carrying real
     * relocations, and a KEPT image is relocated a second time, by the
     * DIFFERENCE between where it went and where it sat. That arithmetic is
     * the subtlest line in either loader and this is the only test of it
     * anywhere; the mock overwrites what the cut gave back, so an image
     * left above it fails here too. */
    printf("the release, for a StuffIt\n");
    ovl_release_if_unwanted(UNC_FORMAT_SIT, &io);
    CHECK(gKeepFail == 0, "a keep failed: kf=%d", (int)gKeepFail);
    CHECK(ovlbox_reads == reads0, "the release cost %ld disk read(s)",
          ovlbox_reads - reads0);
    /* All were unpacked above, so the pack's own is the one there is. */
    CHECK(ovlbox_flushes == flushes0 + (getenv("OVLBOX_NO_FLUSH_ROUTE") ? 0 : 1),
          "the pack flushed %ld time(s)", ovlbox_flushes - flushes0);
    {
        long rawlen = 0;
        unsigned char *raw = raw_image(rawdir, OVL_ID_STUFFIT, &rawlen);
        OverlayEntry e = ovl_image(OVL_ID_STUFFIT);
        CHECK(e != NULL, "the kept StuffIt image is gone");
        if (e && raw) check_relocs("kept", OVL_ID_STUFFIT,
                                   (const unsigned char *)e, raw, rawlen);
        free(raw);
        raw = raw_image(rawdir, OVL_ID_BITIN, &rawlen);
        e = ovl_image(OVL_ID_BITIN);
        CHECK(e != NULL, "the bit reader's image was not kept");
        if (e && raw) check_relocs("kept", OVL_ID_BITIN,
                                   (const unsigned char *)e, raw, rawlen);
        free(raw);
        /* The shared images the kept ones call stay, and the one none of
         * them calls goes: StuffIt's CRC is CRC-16/ARC, and nothing it keeps
         * reads XMODEM's. */
        CHECK(ovl_image_q(OVL_ID_CRCARC, 1) != NULL &&
              ovl_image_q(OVL_ID_HUFF, 1) != NULL &&
              ovl_image_q(OVL_ID_LZW, 1) != NULL &&
              ovl_image_q(OVL_ID_LZAH, 1) != NULL &&
              ovl_image_q(OVL_ID_CANON, 1) != NULL &&
              ovl_image_q(OVL_ID_CRC32, 1) != NULL,
              "a shared image a kept image calls was released");
        CHECK(ovl_image_q(OVL_ID_CRCXM, 1) == NULL,
              "CRC-16/XMODEM survived a StuffIt release");
        /* Method 13's code tables are where StuffIt's relocations went
         * when its methods left for images of their own: this is the kept
         * image that carries them now. */
        raw = raw_image(rawdir, OVL_ID_SIT13, &rawlen);
        e = ovl_image(OVL_ID_SIT13);
        CHECK(e != NULL, "method 13's image was not kept");
        if (e && raw) check_relocs("kept", OVL_ID_SIT13,
                                   (const unsigned char *)e, raw, rawlen);
        free(raw);
    }
    /* And what it gave back. A StuffIt entry may be encrypted and the
     * release cannot tell, so the ciphers STAY; every other decoder goes. */
    CHECK(ovl_image_q(OVL_ID_CRYPT, 1) != NULL,
          "the ciphers were released for a format that can carry one");
    /* No count told the release which methods the archive uses (this lane
     * has no destination dialog), so all four of StuffIt's method images
     * stay (mac/release_plan.inc.c, meth_images). */
    CHECK(ovl_image_q(OVL_ID_SIT13, 1) != NULL &&
          ovl_image_q(OVL_ID_SIT14, 1) != NULL &&
          ovl_image_q(OVL_ID_ARSENIC, 1) != NULL &&
          ovl_image_q(OVL_ID_CCUBE, 1) != NULL,
          "a StuffIt method image was released with no count to say so");
    CHECK(ovl_image_q(OVL_ID_LZH, 1) == NULL,
          "another format's decoder survived the release");
    /* Zip's Shrink and Reduce are their own image so that a format which
     * is not zip gives them back (FORMATS.md, *Reduce*). */
    CHECK(ovl_image_q(OVL_ID_ZIPOLD, 1) == NULL,
          "zip's Shrink and Reduce survived a StuffIt release");
    /* The sniffer's image has answered by now and is in no keep set
     * (DECISIONS.md 2026-10-21, *the probes that left with the bundle*). */
    CHECK(ovl_image_q(OVL_ID_SNIFF, 1) == NULL,
          "the sniffer's image survived the release");
    CHECK(gWantedAfterRelease == 0,
          "the quiet form of the ask still raised the alarm (wa=%d)",
          (int)gWantedAfterRelease);
    /* The LOUD form is what the alarm is for: a decoder asking for an image
     * after the release is a defect, and the diagnostic must say so. */
    CHECK(ovl_image(OVL_ID_LZH) == NULL, "a released image came back");
    CHECK(gWantedAfterRelease == OVL_ID_LZH,
          "wa=%d after asking for a released image", (int)gWantedAfterRelease);
    CHECK(ovlbox_reads == reads0, "something re-read the resource fork");
    printf("  rf=%d wa=%d kf=%d fc=%d fn=%d\n", (int)gRelFmt,
           (int)gWantedAfterRelease, (int)gKeepFail, (int)gFlushHas,
           (int)gFlushCalls);

    /* The reload, for the next archive in a Finder list (DECISIONS.md
     * 2026-10-12, *the reload that the list needs*): the block the StuffIt
     * release kept goes, the bundle comes back in ONE read after a
     * reservation of exactly its size, what the release gave back is
     * reachable again and correctly relocated, and a second release keeps
     * what the next format wants. */
    printf("the reload, for the next archive in a list\n");
    {
        long handles0 = ovlbox_handles, rawlen = 0;
        unsigned char *raw;
        OverlayEntry e;
        reads0 = ovlbox_reads;
        ovlbox_above = 0;           /* a release needs no room but its own */
        ovlbox_reserves = ovlbox_reserved = 0;
        CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
        CHECK(ovlbox_reads == reads0 + 1, "the reload took %ld read(s), not 1",
              ovlbox_reads - reads0);
        CHECK(ovlbox_reserves >= 1 &&
              ovlbox_reserved == ovlbox_resource_len(OVL_ID_BUNDLE),
              "ReserveMem asked %ld time(s), for %ld B at most, the bundle is %ld B",
              ovlbox_reserves, ovlbox_reserved,
              ovlbox_resource_len(OVL_ID_BUNDLE));
        CHECK(ovlbox_handles == handles0,
              "%ld handle(s) after the reload, %ld before: the kept block "
              "was not given back", ovlbox_handles, handles0);
        CHECK(ovlbox_has(OVL_ID_LZH) == 1,
              "an image the last release gave back is still gone");
        CHECK(ovlbox_has(OVL_ID_STUFFIT) == 1 &&
              ovl_image(OVL_ID_STUFFIT) == NULL,
              "an image was unpacked into no room");
        ovl_release_if_unwanted(UNC_FORMAT_LZH, &io);
        CHECK(ovlbox_filereads == 0, "a release out of a whole bundle, with no "
              "room but its own, read %ld image(s)", ovlbox_filereads);
        CHECK(gKeepFail == 0, "a keep failed after the reload: kf=%d",
              (int)gKeepFail);
        raw = raw_image(rawdir, OVL_ID_LZH, &rawlen);
        e = ovl_image(OVL_ID_LZH);
        CHECK(e != NULL, "the LZH image was not kept by the second release");
        if (e && raw) check_relocs("kept after a reload", OVL_ID_LZH,
                                   (const unsigned char *)e, raw, rawlen);
        free(raw);
        CHECK(ovl_image_q(OVL_ID_STUFFIT, 1) == NULL,
              "the second release kept the first archive's decoder");
    }

    /* An image a dialog's count unpacked, and the release after it with too
     * little room to unpack the rest beside it: it moves with what is kept
     * (part_settle), and method 13's carries relocations. */
    printf("the release, with a decoder already unpacked\n");
    {
        long rawlen = 0;
        unsigned char *raw = raw_image(rawdir, OVL_ID_SIT13, &rawlen);
        OverlayEntry was, e;
        ovlbox_above = 32L * 1024;
        CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
        ovlbox_free = 0;            /* nothing but the room held */
        CHECK(ovl_image(OVL_ID_LZH) != NULL, "no room was held for LZH's image");
        was = ovl_image(OVL_ID_SIT13);
        CHECK(was != NULL, "no room was held for method 13's");
        ovl_release_if_unwanted(UNC_FORMAT_SIT, &io);
        ovlbox_free = 1L << 20;
        e = ovl_image_q(OVL_ID_SIT13, 1);
        CHECK(e != NULL && e != was && !gKeepFail && ovlbox_filereads == 0,
              "method 13's image did not move, or something was read");
        if (e && raw) {
            check_relocs("settled", OVL_ID_SIT13, (const unsigned char *)e,
                         raw, rawlen);
            CHECK(same_but_relocs((const unsigned char *)e, raw, rawlen),
                  "method 13's bytes are another's");
        }
        free(raw);
    }

    /* The block grows to its last image's aligned end or not at all, whatever
     * is free: the settling takes the block's end for that. Asked with two
     * bytes more free each time, because a block two short is only made where
     * two are missing. Until 2026-12-30 what saw one was a scenario above or
     * below that happened on the size, and RAR's image moved them all. */
    printf("an image unpacked in every room up to its own\n");
    {
        long full, used, room;
        OverlayEntry e = NULL;
        ovlbox_above = 64L * 1024;
        ovlbox_free = 1L << 20;
        CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
        ovlbox_above = 0;
        CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
        used = (1L << 20) - ovlbox_freemem();   /* no room is held */
        ovlbox_above = 64L * 1024;
        ovlbox_free = used + 40L * 1024;        /* PART_LEAST: nor now */
        CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
        full = ovlbox_resource_len(OVL_ID_BUNDLE);
        CHECK(ovlbox_free - ovlbox_freemem() == used, "room was held");
        for (room = 0; room < 16384 && e == NULL; room += 2) {
            long now = ovlbox_free - ovlbox_freemem(), end;
            ovlbox_free = used + room > now ? used + room : now;
            e = ovl_image_q(OVL_ID_SIT13, 0);
            end = full + ovlbox_free - ovlbox_freemem() - used;
            if (end != full && (end & 3) != 0) {
                CHECK(0, "with %ld free the block ends at %ld", room, end);
                break;
            }
        }
        CHECK(e != NULL, "method 13's image never fitted");
        ovlbox_free = 1L << 20;
    }

    /* The bundle lent to a dialog (ovl_lend): each time the Memory Manager
     * asks, the last image goes and the others stay whole where they are,
     * down to the destination dialog's or the first; ovl_back reads the
     * sniffer again if it went and is wanted, and holds the room, which a
     * second dialog can take. Then every format's release, out of a bundle
     * lent in part, lent whole, never read whole, and in a heap with room for
     * little more than the format's own images: each keeps the images it
     * keeps out of a whole one, relocated where they are, and reads none
     * that is there. */
    printf("the bundle lent to a dialog, and read in pieces\n");
    {
        OverlayEntry e;
        long full = ovlbox_resource_len(OVL_ID_BUNDLE), got, last;
        long rawlen = 0, handles0, reads0;
        unsigned char *raw;
        extern short gPeeked;
        int k, f, taken, compared = 0, nested = 0, dropped = 0;
        ovlbox_above = 40L * 1024;
        CHECK(ovl_reload() != 0, "no bundle to lend");
        handles0 = ovlbox_handles;
        ovl_lend();
        reads0 = ovlbox_reads;
        CHECK(ovl_back(1) != 0 && ovlbox_reads == reads0 && gOvlCut == 1,
              "a loan nobody took read the bundle again");
        CHECK(ovlbox_growzone == NULL, "the procedure outlived the dialog");
        for (k = 0; k < 2; k++) {
            int seen = 0;
            ovl_lend();
            e = ovl_image_q(OVL_ID_SNIFF, 1);
            CHECK(e != NULL, "no sniffer before the loan");
            got = ovlbox_growzone(1000);
            CHECK(got == full && gOvlCut == 1 && ovlbox_has(OVL_ID_LZH) == 1,
                  "the room held was not lent first: %ld B of %ld", got, full);
            for (last = full + 1, taken = 0; (got = ovlbox_growzone(1000)) > 0;
                 taken++) {
                CHECK(got < last && gOvlCut == 2, "a loan gave nothing (%d)", k);
                last = got;
                if (ovl_image_q(OVL_ID_SNIFF, 1) == NULL) continue;
                seen = taken + 1;
                raw = raw_image(rawdir, OVL_ID_SNIFF, &rawlen);
                CHECK(ovl_image_q(OVL_ID_SNIFF, 1) == e, "the sniffer moved");
                CHECK(raw && !memcmp((const unsigned char *)e + rawlen - 4,
                                     raw + rawlen - 4, 4),
                      "the cut took the sniffer's last bytes");
                check_quiet = 1;
                if (raw) check_relocs("lent", OVL_ID_SNIFF,
                                      (const unsigned char *)e, raw, rawlen);
                check_quiet = 0;
                free(raw);
            }
            CHECK(taken > 4 && seen < taken, "%d image(s) lent, the sniffer "
                  "there after %d", taken, seen);
            CHECK(ovlbox_has(OVL_ID_LZH) == 0,
                  "an image that was lent still answers");
            reads0 = ovlbox_reads;
            ovlbox_above = full;
            CHECK(ovl_back(1) != 0 && ovl_image_q(OVL_ID_SNIFF, 1) != NULL,
                  "the sniffer did not come back");
            CHECK(ovlbox_reads == reads0 && gOvlCut == 2,
                  "the bundle was read again after the loan");
            CHECK(ovlbox_handles == handles0, "the loan left a handle");
            CHECK(ovl_reload() != 0, "no bundle to lend again");
        }
        for (f = 1; f < UNC_FORMAT__COUNT; f++) {
            /* 0 whole; 1 a few images lent; 2 all of them; 3 the launch had
             * no room; 4 nor much of any. */
            enum { WAYS = 5 };
            unsigned char kept[WAYS][NIDS];
            int way, n[WAYS], packed;
            if (!kIsFormat[f]) continue;    /* a number no format has */
            for (way = 0; way < WAYS; way++) {
                long room = way == 4 ? 86000 : way == 3 ? 200000 : 1L << 20;
                int had;
                ovlbox_no_room = way >= 3 ? 2 : 0;
                ovlbox_free = room;
                CHECK(ovl_reload() != 0, "format %d, way %d: no sniffer", f, way);
                CHECK(gOvlCut == 1 + (way >= 3), "way %d says gOvlCut %d", way,
                      gOvlCut);
                if (way == 1 || way == 2) {
                    ovl_lend();
                    for (k = 0; (way == 2 || k < 12) && ovlbox_growzone(1000) > 0;
                         k++) ;
                    CHECK(ovl_back(1) != 0, "no sniffer after a loan");
                }
                CHECK(way != 3 || ovlbox_freemem() >= 24L * 1024,
                      "%ld B left beside the room held", ovlbox_freemem());
                for (had = i = 0; i < NIDS; i++)
                    had += ovlbox_has(kIds[i]) != 0;
                CHECK(way != 0 || had == NIDS, "the whole bundle is %d", had);
                reads0 = ovlbox_filereads;
                ovlbox_part_set((UncFormat)f);
                ovl_release_if_unwanted((UncFormat)f, &io);
                packed = ovl_spent();
                CHECK(way == 0 || packed, "format %d was not released", f);
                for (n[way] = 0, i = 0; i < NIDS; i++) {
                    e = ovl_image_q(kIds[i], 1);
                    kept[way][i] = e != NULL || (!packed && ovlbox_has(kIds[i]));
                    CHECK(!packed || ovlbox_has(kIds[i]) != 1,
                          "format %d, way %d kept image %d packed", f, way,
                          (int)kIds[i]);
                    n[way] += e == NULL && kept[way][i];
                    if (e == NULL) continue;
                    n[way]++;
                    raw = raw_image(rawdir, kIds[i], &rawlen);
                    CHECK(raw != NULL, "no raw image %d", (int)kIds[i]);
                    if (raw == NULL) continue;
                    {
                        check_quiet = 1;
                        check_relocs("read alone", kIds[i],
                                     (const unsigned char *)e, raw, rawlen);
                        check_quiet = 0;
                        CHECK(same_but_relocs((const unsigned char *)e, raw,
                                              rawlen),
                              "format %d, way %d: image %d's bytes are "
                              "another's", f, way, (int)kIds[i]);
                    }
                    free(raw);
                }
                CHECK(way != 0 || ovlbox_filereads == reads0,
                      "a whole bundle was read in pieces");
                if (memcmp(kept[0], kept[way], sizeof kept[0]) == 0) {
                    compared += way != 0;
                    continue;
                }
                /* The whole bundle, or an envelope's layer beside it: here
                 * the envelope's own reader, and its layer afresh. */
                CHECK(gPeeked == OVL_PEEK_JOINED && n[way] >= 4 &&
                      n[way] < 12 && ovl_image_q(OVL_ID_SNIFF, 1) != NULL,
                      "format %d, way %d keeps %d images, whole %d, peek %d",
                      f, way, n[way], n[0], gPeeked);
                if (getenv("OVLBOX_KEPT"))
                    for (i = 0; i < NIDS; i++)
                        if (kept[0][i] != kept[way][i])
                            printf("    %d.%d: image %d whole %d here %d\n",
                                   f, way, (int)kIds[i], kept[0][i],
                                   kept[way][i]);
                if (n[0] == NIDS) nested++;
                else dropped++;
            }
        }
        CHECK(compared > 80, "only %d plans compared", compared);
        CHECK(nested > 40, "only %d envelopes and joined sets", nested);
        printf("  %d plan(s) keep the same images whole and in pieces, %d "
               "what the next layer needs, %d of them for want of room\n",
               compared, nested + dropped, dropped);
        ovlbox_free = 1L << 20;
        gKeepFail = 0;              /* this lane has none of a set's code */
        /* The CRCs read at launch into a block that cannot grow where it is:
         * the sniffer comes in another, for which they go first. */
        ovlbox_no_room = 2;
        ovlbox_above = 0;
        ovlbox_free = 47000;
        CHECK(ovl_reload() != 0 && ovl_image_q(OVL_ID_SNIFF, 1) != NULL,
              "no sniffer beside a block that cannot grow");
        k = (int)ovlbox_handles;
        CHECK(ovl_back(1) != 0 && ovlbox_handles == k - 1,
              "the block moved out of was not given back at the next call");
        ovlbox_above = full;
        /* Room for the sniffer, or for LZH's images, and not for both. */
        ovlbox_no_room = 2;
        ovlbox_free = 42000;     /* 40000 until the sniffer grew by shell
                                  * archives' probe; both take 46,226 B */
        CHECK(ovl_reload() != 0 && ovl_image_q(OVL_ID_SNIFF, 1) != NULL,
              "no sniffer in room for it");
        ovl_release_if_unwanted(UNC_FORMAT_LZH, &io);
        CHECK(ovl_image_q(OVL_ID_LZH, 1) && ovl_image_q(OVL_ID_LZHDYN, 1) &&
              ovl_image_q(OVL_ID_CANON, 1) && ovl_image_q(OVL_ID_LZAH, 1) &&
              ovl_image_q(OVL_ID_BITIN, 1) && !gKeepFail,
              "the sniffer's room was not LZH's");
        ovlbox_free = 1L << 20;
        /* No room at all beside what is there: a keep fails, nothing else. */
        CHECK(ovl_reload() != 0 && gOvlCut == 2, "no bundle in pieces");
        gKeepFail = 0;
        ovl_lend();
        while (ovlbox_growzone(1000) > 0) ;
        ovlbox_growzone = NULL;
        ovlbox_free = 0;
        ovl_release_if_unwanted(UNC_FORMAT_LZH, &io);
        CHECK(ovl_image_q(OVL_ID_LZH, 1) == NULL && gKeepFail,
              "an image was read into no room");
        gKeepFail = 0;
        /* No room for the sniffer: that is said. */
        ovlbox_free = 24000;
        CHECK(ovl_reload() == 0, "no room for the sniffer was not said");
        CHECK(ovl_image(OVL_ID_SNIFF) == NULL, "a sniffer in no room");
        ovlbox_free = 1L << 20;
        ovlbox_no_room = 1;
        CHECK(ovl_reload() == 0 && ovl_spent(),
              "no room for anything was not said");
        ovlbox_no_room = 0;
        CHECK(ovl_reload() != 0, "the bundle did not come back");
        ovl_release_if_unwanted(UNC_FORMAT_LZH, &io);
    }

    /* The layer under an envelope whose peek named the wrong format
     * (DECISIONS.md 2026-11-05, *the head that was not the file*). Nothing
     * here can run a peek, so `gPeeked` and the format the layer release
     * answers with (gLayerAs, ovlbox_layer_set) are set as the release leaves
     * them: a peek that said tar, and a layer that sniffs as LZH, whose decoder that
     * release gave back. The bundle is read again, once, and released for
     * LZH; a peek that was right reads nothing. */
    printf("the layer under a wrong peek reads the bundle again\n");
    {
        extern short gPeeked;
        reads0 = ovlbox_reads;
        gPeeked = UNC_FORMAT_TAR;
        ovlbox_layer_set((short)(OVL_ID_CRYPT + 255), UNC_FORMAT_TAR);
        ovl_release_if_unwanted(UNC_FORMAT_LZH, &io);
        CHECK(ovlbox_reads == reads0 + 1,
              "a wrong peek took %ld read(s), not 1", ovlbox_reads - reads0);
        CHECK(ovl_image_q(OVL_ID_LZH, 1) != NULL,
              "the layer's own decoder is not there after a wrong peek");
        CHECK(ovl_image_q(OVL_ID_BITIN, 1) != NULL &&
              ovl_image_q(OVL_ID_CANON, 1) != NULL &&
              ovl_image_q(OVL_ID_LZAH, 1) != NULL &&
              ovl_image_q(OVL_ID_CRCARC, 1) != NULL,
              "LZH's shared images are not there after a wrong peek");
        CHECK(ovl_image_q(OVL_ID_LZW, 1) == NULL &&
              ovl_image_q(OVL_ID_HUFF, 1) == NULL,
              "an image LZH does not call survived the release");
        CHECK(ovl_image_q(OVL_ID_ZIPOLD, 1) == NULL,
              "the bundle was read again and not released");
        CHECK(ovlbox_alerts == 0, "an alert for a reload that worked");
        reads0 = ovlbox_reads;
        gPeeked = UNC_FORMAT_LZH;
        ovlbox_layer_set((short)(OVL_ID_CRYPT + 255), UNC_FORMAT_LZH);
        ovl_release_if_unwanted(UNC_FORMAT_LZH, &io);
        CHECK(ovlbox_reads == reads0, "a peek that was right re-read the "
              "bundle %ld time(s)", ovlbox_reads - reads0);
        CHECK(gPeeked == 0, "a layer that was taken left gPeeked at %d",
              gPeeked);
        /* A head that named nothing (DECISIONS.md 2026-11-11, *the head
         * that named nothing*), as the release leaves it: the layer under
         * it, when it is SuperDisk!, keeps what was kept and reads
         * nothing; when it is LZH, it reads the bundle again, once. */
        reads0 = ovlbox_reads;
        gPeeked = OVL_PEEK_UNNAMED;
        ovlbox_layer_set((short)(OVL_ID_CRYPT + 255), UNC_FORMAT_UNKNOWN);
        ovl_release_if_unwanted(UNC_FORMAT_SUPERDISK, &io);
        CHECK(ovlbox_reads == reads0, "a SuperDisk! layer under a head that "
              "named nothing re-read the bundle %ld time(s)",
              ovlbox_reads - reads0);
        CHECK(gPeeked == 0, "that layer left gPeeked at %d", gPeeked);
        /* DiskDoubler's, whose image the plan does not keep there: a file too
         * small for the head to be judged was "Memory is too broken up" until
         * 2026-12-30. */
        reads0 = ovlbox_reads;
        gPeeked = OVL_PEEK_UNNAMED;
        ovlbox_layer_set((short)(OVL_ID_CRYPT + 255), UNC_FORMAT_UNKNOWN);
        ovl_release_if_unwanted(UNC_FORMAT_DISKDOUBLER, &io);
        CHECK(ovlbox_reads == reads0 + 1 && ovl_image_q(OVL_ID_DD, 1) != NULL,
              "a DiskDoubler layer under a head that named nothing took %ld "
              "read(s), its image %s", ovlbox_reads - reads0,
              ovl_image_q(OVL_ID_DD, 1) ? "there" : "not there");
        reads0 = ovlbox_reads;
        gPeeked = OVL_PEEK_UNNAMED;
        ovlbox_layer_set((short)(OVL_ID_CRYPT + 255), UNC_FORMAT_UNKNOWN);
        ovl_release_if_unwanted(UNC_FORMAT_LZH, &io);
        CHECK(ovlbox_reads == reads0 + 1, "an LZH layer under a head that "
              "named nothing took %ld read(s), not 1", ovlbox_reads - reads0);
        CHECK(ovl_image_q(OVL_ID_LZH, 1) != NULL,
              "the LZH decoder is not there after a head that named nothing");
        /* The same, and no room to read it into: one alert, and every
         * image answers NULL (LZH's here, which the release before this
         * one kept; the set code's on the Macintosh, whose image this
         * lane does not build), which is what RunExtract looks at before
         * it calls through it
         * (DECISIONS.md 2026-12-27, *the reload nobody checked*). The
         * bundle reads as spent, so the next archive asks for it again. */
        gPeeked = UNC_FORMAT_TAR;
        ovlbox_layer_set((short)(OVL_ID_CRYPT + 255), UNC_FORMAT_TAR);
        ovlbox_no_room = 1;
        ovl_release_if_unwanted(UNC_FORMAT_ZIPSEG, &io);
        CHECK(ovlbox_alerts == 1, "a reload that failed put up %ld alerts",
              ovlbox_alerts);
        CHECK(ovl_image_q(OVL_ID_LZH, 1) == NULL,
              "an image answers after a reload that failed");
        CHECK(ovl_spent() != 0,
              "the bundle reads as there after a reload that failed");
        ovlbox_no_room = 0;
        ovlbox_alerts = 0;
        CHECK(ovl_reload() != 0 && ovlbox_has(OVL_ID_LZH) != 0,
              "the reload after one that failed did not bring the bundle");
        /* and what the cases below start from */
        gPeeked = OVL_PEEK_UNNAMED;
        ovlbox_layer_set((short)(OVL_ID_CRYPT + 255), UNC_FORMAT_UNKNOWN);
        ovl_release_if_unwanted(UNC_FORMAT_LZH, &io);
    }

    /* A set that joins to a file (DECISIONS.md 2026-12-27, *the part a
     * 512 KB Macintosh could not ask for*): the whole bundle where there is
     * room for it, and where there is not what the join calls, the decoders
     * read again, once, for the layer under it. */
    printf("a set that joins to a file, with room for the bundle and without\n");
    {
        extern int ovlbox_short;
        CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
        ovl_release_if_unwanted(UNC_FORMAT_SITSEG, &io);
        CHECK(ovlbox_has(OVL_ID_STUFFIT) && !ovl_spent() &&
              ovl_image_q(OVL_ID_TEXT, 1) != NULL,
              "a set gave decoders back with room for them all");
        /* And with no room to unpack what the join calls beside it: those
         * alone, in the bundle's own block, and nothing read. */
        ovlbox_above = 0;
        CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
        reads0 = ovlbox_reads + ovlbox_filereads;
        ovl_release_if_unwanted(UNC_FORMAT_SITSEG, &io);
        CHECK(ovl_spent() && ovl_image_q(OVL_ID_TEXT, 1) != NULL &&
              !ovlbox_has(OVL_ID_STUFFIT) &&
              reads0 == ovlbox_reads + ovlbox_filereads,
              "a set with no room to unpack kept the bundle, or read it");
        ovlbox_above = 40L * 1024;
        CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
        ovlbox_short = 1;
        ovl_release_if_unwanted(UNC_FORMAT_SITSEG, &io);
        CHECK(ovl_image_q(OVL_ID_SNIFF, 1) != NULL &&
              ovl_image_q(OVL_ID_TEXT, 1) != NULL,
              "the join's images went with the release");
        CHECK(ovl_image_q(OVL_ID_STUFFIT, 1) == NULL,
              "a set short of room kept a decoder");
        reads0 = ovlbox_reads;
        ovl_release_if_unwanted(UNC_FORMAT_SIT, &io);
        CHECK(ovlbox_reads == reads0 + 1, "the layer under it took %ld "
              "read(s), not 1", ovlbox_reads - reads0);
        CHECK(ovl_image_q(OVL_ID_STUFFIT, 1) != NULL,
              "the joined archive's decoder is not there");
        ovlbox_short = 0;
    }

    /* The layer under an envelope gives back the envelope's reader, and
     * what it keeps is packed down again over it (ovl_pack, the second time
     * it runs for one archive). With the ciphers standing in for the
     * envelope's reader: they sit below StuffIt's image, which carries real
     * relocations, so StuffIt's image moves and must be relocated for where
     * it is now. */
    printf("the layer under an envelope packs what it keeps again\n");
    {
        extern short gPeeked;
        void ovlbox_layer_set(short drop, int as);
        long rawlen = 0;
        unsigned char *raw;
        OverlayEntry before, e;
        CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
        ovl_release_if_unwanted(UNC_FORMAT_SIT, &io);
        before = ovl_image_q(OVL_ID_STUFFIT, 1);
        gPeeked = UNC_FORMAT_SIT;
        ovlbox_layer_set(OVL_ID_CRYPT, UNC_FORMAT_SIT);
        ovl_release_if_unwanted(UNC_FORMAT_SIT, &io);
        CHECK(ovl_image_q(OVL_ID_CRYPT, 1) == NULL,
              "the envelope's reader survived the layer under it");
        raw = raw_image(rawdir, OVL_ID_STUFFIT, &rawlen);
        e = ovl_image_q(OVL_ID_STUFFIT, 1);
        CHECK(e != NULL && e != before,
              "the StuffIt image did not move down over the one given back");
        if (e && raw) check_relocs("moved down", OVL_ID_STUFFIT,
                                   (const unsigned char *)e, raw, rawlen);
        free(raw);
        CHECK(ovl_image_q(OVL_ID_BITIN, 1) != NULL &&
              ovl_image_q(OVL_ID_LZAH, 1) != NULL,
              "the shared images went with the layer above");
    }

    /* The ciphers, from what a count or a tracker saw: StuffIt classic and
     * PackIt give them back unless an entry said it was encrypted or no
     * count answered; ARC has nothing to read and keeps them. The plan's
     * keep list holds image 0 (OVL_ID_CRYPT) when they stay. */
    printf("the ciphers, from what a count or a tracker saw\n");
    {
        int ovlbox_plan_answers(UncFormat fmt, UncIO *io, unsigned char *out,
                                int32_t dest);
        int32_t ovlbox_layer_answers(UncIO *io, unsigned char *dir,
                                     int32_t track);
        static const struct { UncFormat f; int32_t dest; int crypt; }
        plan[] = {
            { UNC_FORMAT_SIT,    0x0004L,   0 },   /* method 2, no encrypted */
            { UNC_FORMAT_SIT,    0x20004L,  1 },   /* ...an encrypted fork */
            { UNC_FORMAT_SIT,    0x30004L,  1 },   /* ...and a module */
            { UNC_FORMAT_SIT,    -1L,       1 },   /* no count finished */
            { UNC_FORMAT_PACKIT, 0x0011L,   0 },   /* methods 0 and 4 */
            { UNC_FORMAT_PACKIT, 0x20011L,  1 },
            { UNC_FORMAT_PACKIT, -1L,       1 },
            { UNC_FORMAT_ARC,    0x0004L,   1 }    /* no flag to read */
        };
        unsigned char out[64], dir[4 + 12 * 4];
        unsigned k, j;
        int n;
        for (k = 0; k < sizeof plan / sizeof plan[0]; k++) {
            int has = 0;
            n = ovlbox_plan_answers(plan[k].f, &io, out, plan[k].dest);
            CHECK(n > 0, "format %d: an empty keep list", (int)plan[k].f);
            for (j = 0; j < (unsigned)n; j++)
                if (out[2 + j] == 0) has = 1;
            CHECK(has == plan[k].crypt,
                  "format %d, count %ld: the ciphers are %s, wanted %s",
                  (int)plan[k].f, (long)plan[k].dest,
                  has ? "kept" : "given back",
                  plan[k].crypt ? "kept" : "given back");
        }
        /* The layer under an envelope: a directory of the envelope's reader
         * (BinHex), the ciphers, the sniffer and the plan's image, a keep
         * each; the tracker's answer decides the ciphers. */
        {
            static const struct { int32_t track; int crypt; } lay[] = {
                { 0x0004L, 0 }, { 0x20004L, 1 }, { -1L, 1 }
            };
            static const short ids[4] = { OVL_ID_BINHEX, OVL_ID_CRYPT,
                                          OVL_ID_SNIFF, OVL_ID_PLAN };
            for (k = 0; k < sizeof lay / sizeof lay[0]; k++) {
                memset(dir, 0, sizeof dir);
                dir[0] = 0;
                dir[1] = 4;
                for (j = 0; j < 4; j++) {
                    dir[4 + 12 * j] = (unsigned char)(ids[j] >> 8);
                    dir[4 + 12 * j + 1] = (unsigned char)ids[j];
                    dir[4 + 12 * j + 3] = 1;
                }
                ovlbox_layer_set(OVL_ID_BINHEX, UNC_FORMAT_SIT);
                ovlbox_layer_answers(&io, dir, lay[k].track);
                CHECK(dir[4 + 12 + 3] == (lay[k].crypt ? 1 : 0),
                      "a StuffIt layer the tracker answered %ld: the ciphers "
                      "hold %d keep(s), wanted %d", (long)lay[k].track,
                      (int)dir[4 + 12 + 3], lay[k].crypt);
                CHECK(dir[4 + 3] == 0 && dir[4 + 24 + 3] == 0 &&
                      dir[4 + 36 + 3] == 0,
                      "the envelope's reader, the sniffer and the plan's "
                      "image did not all go with the layer");
            }
        }
    }

    /* SuperDisk!'s SlowFastA and SlowFastB (OVL_ID_SDLZ), from what a
     * count saw: kept when a fork names method 10 or more (a listing
     * reports the highest its blocks name, 15 for any past 15), given back
     * for the context predictors (1 to 9) and for stored forks (0), and kept
     * when no count finished. */
    printf("SuperDisk!'s LZSS methods, from what a count saw\n");
    {
        int ovlbox_plan_answers(UncFormat fmt, UncIO *io, unsigned char *out,
                                int32_t dest);
        static const struct { int32_t dest; int lz; } sd[] = {
            { 0x0001L, 0 },     /* stored only */
            { 0x0081L, 0 },     /* method 7 */
            { 0x03FFL, 0 },     /* methods 0 to 9 */
            { 0x0401L, 1 },     /* method 10 */
            { 0x0801L, 1 },     /* method 11 */
            { 0x0881L, 1 },     /* 7 and 11 */
            { 0x2000L, 1 },     /* 13, which is declined per entry */
            { 0x8000L, 1 },     /* 15: a method byte past 15 */
            { -1L,     1 }      /* no count finished */
        };
        unsigned char out[64];
        unsigned k, j;
        for (k = 0; k < sizeof sd / sizeof sd[0]; k++) {
            int has = 0, own = 0, n;
            n = ovlbox_plan_answers(UNC_FORMAT_SUPERDISK, &io, out,
                                    sd[k].dest);
            CHECK(n > 0, "SuperDisk!: an empty keep list");
            for (j = 0; j < (unsigned)n; j++) {
                if (out[2 + j] == OVL_ID_SDLZ - OVL_ID_CRYPT) has = 1;
                if (out[2 + j] == OVL_ID_SUPERDISK - OVL_ID_CRYPT) own = 1;
            }
            CHECK(own, "SuperDisk!, count %lx: its own image is not kept",
                  (long)sd[k].dest);
            CHECK(has == sd[k].lz,
                  "SuperDisk!, count %lx: the LZSS image is %s, wanted %s",
                  (long)sd[k].dest, has ? "kept" : "given back",
                  sd[k].lz ? "kept" : "given back");
        }
    }

    /* ARC's Crushed and Distilled (OVL_ID_ARCPAK), from what a count saw:
     * kept when an entry names method 10 or 11, given back for the methods
     * below and for ARC 7's Trimmed (listed as 12), and kept when no count
     * finished. */
    printf("ARC's Crushed and Distilled, from what a count saw\n");
    {
        int ovlbox_plan_answers(UncFormat fmt, UncIO *io, unsigned char *out,
                                int32_t dest);
        static const struct { int32_t dest; int pak; } ap[] = {
            { 0x0004L, 0 },     /* squeezed only */
            { 0x03FEL, 0 },     /* methods 1 to 9 */
            { 0x0400L, 1 },     /* method 10: Crushed, or Trimmed */
            { 0x0800L, 1 },     /* method 11: Distilled */
            { 0x0A06L, 1 },     /* 1, 2 and 9, with 11 */
            { 0x1000L, 0 },     /* 12: ARC 7's Trimmed, listed as such */
            { 0x1400L, 1 },     /* Trimmed and Crushed together */
            { 0x8000L, 0 },     /* 15: 0x7f, compress */
            { -1L,     1 }      /* no count finished */
        };
        unsigned char out[64];
        unsigned k, j;
        for (k = 0; k < sizeof ap / sizeof ap[0]; k++) {
            int has = 0, own = 0, n;
            n = ovlbox_plan_answers(UNC_FORMAT_ARC, &io, out, ap[k].dest);
            CHECK(n > 0, "ARC: an empty keep list");
            for (j = 0; j < (unsigned)n; j++) {
                if (out[2 + j] == OVL_ID_ARCPAK - OVL_ID_CRYPT) has = 1;
                if (out[2 + j] == OVL_ID_ARC - OVL_ID_CRYPT) own = 1;
            }
            CHECK(own, "ARC, count %lx: its own image is not kept",
                  (long)ap[k].dest);
            CHECK(has == ap[k].pak,
                  "ARC, count %lx: the PAK image is %s, wanted %s",
                  (long)ap[k].dest, has ? "kept" : "given back",
                  ap[k].pak ? "kept" : "given back");
        }
    }

    /* An envelope whose layer may be anything keeps the bundle whole where
     * its reader has its memory beside it, and not otherwise: gzip around
     * BinHex was "not enough memory" on a 512Ke (2026-12-30), and `.Z` around
     * any envelope had always been. */
    printf("an envelope's reader has its memory, the bundle whole or not\n");
    {
        static const struct { UncFormat f; long needs; } ev[] = {
            { UNC_FORMAT_GZIP, 53L * 1024 }, { UNC_FORMAT_COMPRESS_Z, 121L * 1024 }
        };
        int j, whole = 0, cut = 0;
        long room;
        for (j = 0; j < 2; j++)
            for (room = 8; room <= 256; room += 4) {
                ovlbox_above = 64L * 1024;
                ovlbox_free = 1L << 20;
                CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
                ovlbox_free = (1L << 20) - ovlbox_freemem() + room * 1024;
                ovl_release_if_unwanted(ev[j].f, &io);
                if (ovlbox_has(OVL_ID_ARSENIC)) whole++;
                else cut++;
                CHECK(ovlbox_freemem() >= ev[j].needs,
                      "format %d, %ld KB beside the bundle: %ld B left",
                      (int)ev[j].f, room, ovlbox_freemem());
            }
        CHECK(whole > 10 && cut > 10, "whole %d times, cut %d", whole, cut);
        printf("  whole %d times, cut %d\n", whole, cut);
    }

    /* A list made ready in the block that holds it packed (part_settle), with
     * every other image dropped: the bundle's first two images, its first
     * three, and so on. They unpack to more than they took, so what is still
     * packed must wait at the block's end. Until 2026-12-30 that was seen only
     * where a format's own images happened to lie so. */
    printf("the bundle's first images made ready where they are\n");
    {
        int ovlbox_pieces(int32_t which, void *a, long b);
        short ovlbox_nth(int i);
        int n, i, settled = 0;
        for (n = 2; n < NIDS; n++) {
            unsigned char t[NIDS];
            ovlbox_above = 64L * 1024;
            ovlbox_free = 1L << 20;
            CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
            ovlbox_free = 1L << 20;
            for (i = 0; i < n; i++)
                t[i] = (unsigned char)(ovlbox_nth(i) - OVL_ID_CRYPT);
            /* The room held after the last image given back, and more left
             * free than there is: only the settling can make them ready. */
            (void)ovlbox_pieces(OVL_PART_TRIM, NULL, 0);
            if (!ovlbox_pieces(OVL_PART_WANT, t,
                               n | OVL_WANT_DROP | OVL_WANT_KB(8000)))
                continue;
            settled += ovlbox_nth(n) == 0;      /* the others were dropped */
            for (i = 0; i < n; i++) {
                long rawlen = 0;
                short id = (short)(t[i] + OVL_ID_CRYPT);
                OverlayEntry e = ovl_image_q(id, 1);
                unsigned char *raw = raw_image(rawdir, id, &rawlen);
                CHECK(e != NULL && raw != NULL &&
                      same_but_relocs((const unsigned char *)e, raw, rawlen),
                      "image %d, made ready among the first %d, is another's",
                      (int)id, n);
                free(raw);
            }
        }
        CHECK(settled > NIDS / 2, "only %d lists were settled", settled);
        printf("  %d lists\n", settled);
        ovlbox_above = 0;
        ovlbox_free = 1L << 20;
        CHECK(ovl_reload() != 0, "the reload did not bring the bundle back");
    }

    printf("mock heap: %ld handle(s) live, %ld relocatable move(s)\n",
           ovlbox_handles, ovlbox_moves);

    if (gFails) {
        printf("ovl_load_test: %d FAILURE(S)\n", gFails);
        return 1;
    }
    printf("ovl_load_test: ok\n");
    return 0;
}
