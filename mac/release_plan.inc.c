/*
 * release_plan.inc.c — what the eager release keeps, decided in an image.
 *
 * mac/ovl_load_eager.c gives back the images an archive cannot want once its
 * format is known, and keeps the rest. Which ones it keeps is decided here:
 * by format, by the envelope peek's answer under an envelope, and by the
 * archive's own directory where it says no entry is encrypted. Included by
 * tools/overlay/ovl_plan.c, so that the decision is in the bundle while
 * the bundle is whole — which is the only time it runs — and goes back with
 * it; the resident loader keeps only the list it is handed (DECISIONS.md
 * 2026-11-11, *the release decided in the bundle*). tests/ovlbox compiles
 * it natively, as the host lane's stand-in for the image.
 *
 * Its includer provides peek_alloc and peek_free, the plain NewPtr and
 * DisposePtr the peek runs on: the engine's budget is not taken until after
 * the release.
 *
 * SPDX-License-Identifier: 0BSD
 */

/* What each format keeps (DECISIONS.md 2026-10-23, *the shims that were
 * one function*), by format: its decoder's image as an offset from 128,
 * plus one so that 0 can mean "not here", and KEEP_CRYPT if an entry might
 * be encrypted. That flag is the eligibility rule the mechanism has always
 * had: a format that MAY carry an encrypted entry keeps the ciphers, because
 * encryption is discovered per entry and the release must decide before it
 * knows — unless the archive says otherwise before anything is decoded
 * (release_plan below): Compact Pro's and zip's directory, StuffIt 5's
 * header, and a listing of StuffIt classic or PackIt that saw every entry.
 * ARC alone has nothing to read for them. Which ciphers it keeps is the
 * format's own (KEEP_CIPHER, gCipherSet): CRYPT, which holds the password
 * and ARC's XOR, and the one image beside it that holds the cipher its
 * entries can be encrypted with; a zip's two are told apart by its
 * directory (DECISIONS.md 2026-12-22, *the ciphers an archive's format
 * names*). A format's METHOD GROUP
 * (src/unc_images.h) is images that its archive's own headers choose among
 * — StuffIt's methods, zip's Shrink, Reduce and Implode, SuperDisk!'s
 * SlowFastA and SlowFastB, ARC's Crushed and Distilled, and the rest —
 * kept when a listing of the archive names a method the image decodes
 * (meth_images); one loop over the table, no flag a group.
 *
 * An ENVELOPE, KEEP_PEEK, keeps its own reader and what the format under it
 * keeps, when the first bytes of its payload say what that is
 * (unc_envelope_peek; DECISIONS.md 2026-11-03, *the envelope that said what
 * it held*); when they say another envelope, it keeps the whole bundle, and
 * when they say nothing, its own reader and `gUnnamed` below (DECISIONS.md
 * 2026-11-11, *the head that named nothing*).
 *
 * A format that is NOT here keeps the whole bundle, which costs memory and
 * loses nothing: the segment schemes that join to a FILE (StuffIt's,
 * DiskDoubler's, plain NAME.001, yEnc's), because what they join is unknown
 * until it is joined; and any format nobody has added here yet, which is the
 * answer that cannot be wrong. Each of those peaks flat, at 8.3 KB at most,
 * under the grant FORMATS.md gives the whole bundle at each tier (*What each
 * format is granted*), and the layer under it is released for its own format
 * from the whole bundle (DECISIONS.md 2026-12-19, *the formats that keep the
 * whole bundle*).
 *
 * MIME, message/partial and Private File were three of them until
 * 2026-12-23. A MIME message keeps its reader and the image its reader calls
 * for a uuencoded or base64 part (KEEP_UUB64); what a part is, is never
 * opened by the shell (a message is no envelope, IsLayer in
 * mac/macextract_mac.c). A message/partial set keeps the same two, and its
 * set code (gIsSet): the part search and the joiner's header check are in
 * the reader's image (tools/overlay/ovl_text.c), and the joined message is
 * read by the same walk. Private File keeps its
 * reader, which is the sniffer's image, the two ciphers it and a StuffIt 5
 * archive can need and everything the StuffIt archive it always decrypts to
 * can need (KEEP_UNDER_SIT, release_plan below); the layer gives back what
 * its archive does not use as an envelope's does (release_layer). */
#include "unc_formats.h"
#include "unc_images.h"

/* A format's keep word: its decoder's image as an offset from 128, plus one
 * so that 0 can mean "not here", in the low seven bits; KEEP_PEEK, KEEP_CRYPT
 * if an entry might be encrypted (the eligibility rule the mechanism has
 * always had) and KEEP_ZLIB, which zip's reader calls into from its own
 * image (tools/overlay/ovl_zlibcall.h): it stays in gzip's; and above them
 * the number of its method group, 0 for none. */
#define KEEP_CRYPT  0x80
#define KEEP_ZLIB   0x100
#define KEEP_GROUP_SHIFT 9
/* Above the sixteen bits the fields below fill (the word was an unsigned
 * short until 2026-12-23): MIME's reader calls uuencode's and base64's image;
 * Private File's payload is a StuffIt archive, classic or 5, which it keeps
 * everything for (release_plan). */
#define KEEP_UUB64      0x10000UL
#define KEEP_UNDER_SIT  0x20000UL
#define KEEP_PEEK       0x40000UL   /* 0x40 until the image took the bit,
                                     * 2027-01-01 */
/* Which ciphers a format that may be encrypted can have, in the top three
 * bits of the word (with KEEP_CRYPT, which says it may be): CRYPT, which
 * every one keeps for the password and for ARC's and PackIt PMa5's XOR, and
 * beside it the image of the one cipher a format's entries can be
 * encrypted with: StuffIt classic's and PackIt PMa6's DES, StuffIt 5's RC4,
 * Compact Pro's, and zip's two, which its directory then tells apart
 * (cipher_images). 0 is every one. */
#define KEEP_CIPHER_SHIFT 13
#define KEEP_CIPHERS      0xE000
#define KEEP_CIPHER(c)    ((c) << KEEP_CIPHER_SHIFT)
#define KEEP_CRYPT_XOR    (KEEP_CRYPT | KEEP_CIPHER(1))
#define KEEP_CRYPT_DES    (KEEP_CRYPT | KEEP_CIPHER(2))
#define KEEP_CRYPT_RC4    (KEEP_CRYPT | KEEP_CIPHER(3))
#define KEEP_CRYPT_CPT    (KEEP_CRYPT | KEEP_CIPHER(4))
#define KEEP_CRYPT_ZIP    (KEEP_CRYPT | KEEP_CIPHER(5))
#define KEEP_GROUP(row) (((row) >> KEEP_GROUP_SHIFT) & 0xf)
#define KEEP_IMAGE_MASK 0x7f
/* Group numbers, from 1, in src/unc_images.h's order. */
#define MG_ENUM(g, listed) MG_##g,
enum { MG_NONE, UNC_METHOD_GROUPS(MG_ENUM) MG__COUNT };
#if MG__COUNT > 16
#error "a keep word has four bits for its method group"
#endif
#define KEEP(id, flags) \
    ((unsigned long)(((id) - OVL_ID_CRYPT + 1) | (flags)))
#define KEEPG_WORD(id, flags, g) \
    ((unsigned long)(KEEP(id, flags) | ((unsigned long)MG_##g << KEEP_GROUP_SHIFT)))
/* A row for every FORMAT of src/unc_formats.h, from its keep column, with
 * the image its run column names; NOKEEP is 0, the whole bundle. */
#define KEEP_IMAGE_RUN(id, which, flags) id
#define KEEP_IMAGE_NORUN                 OVL_ID_CRYPT
#define KEEP_COL_KEEP(flags)             KEEP_HAS, flags
#define KEEP_COL_KEEPG(flags, g)         KEEP_HASG, flags, g
#define KEEP_COL_NOKEEP                  KEEP_NONE, 0
#define KEEP_HAS(id, flags)              KEEP(id, flags)
#define KEEP_HASG(id, flags, g)          KEEPG_WORD(id, flags, g)
#define KEEP_NONE(id, flags)             0
#define KEEP_CALL(id, ...)               KEEP_CALL2(id, __VA_ARGS__)
#define KEEP_CALL2(id, m, ...)           m(id, __VA_ARGS__)
#define KEEP_SET_ROW(f, n, k, x, run, keep, join) \
    [f] = KEEP_CALL(KEEP_IMAGE_##run, KEEP_COL_##keep),
static const unsigned long gKeepSet[UNC_FORMAT__COUNT] = {
    UNC_FORMATS(KEEP_SET_ROW)
};

/* What an envelope whose payload's first bytes name nothing keeps beside its
 * own reader: the sniffer for the layer under it, the readers of the two
 * formats only an END can name — Compact Pro's index, SuperDisk!'s last
 * record (src/unc_peek.c) — SuperDisk!'s LZSS methods, which nothing before
 * its blocks says it needs, and the ciphers Compact Pro may want (CRYPT and its own). A layer
 * that is anything else reads the bundle again, as under a peek that was
 * wrong (mac/ovl_load_eager.c). Each an offset from 128. */
/* A set scheme, which keeps its run-time shell code (ovl_segrun.c): the
 * rows with a join (src/unc_formats.h). */
#define KEEP_JOINS_JOIN_READ(flags, reader) 1
#define KEEP_JOINS_JOIN_EMIT(flags)         1
#define KEEP_JOINS_NOJOIN                   0
#define KEEP_JOIN_ROW(f, n, k, x, run, keep, join) [f] = KEEP_JOINS_##join,
static const unsigned char gIsSet[UNC_FORMAT__COUNT] = {
    UNC_FORMATS(KEEP_JOIN_ROW)
};

/* What the join of a set into a file calls, on a machine short of memory
 * (release_plan): the set code, the sniffer (the join's hooks, and the next
 * layer's sniff), the text image (the part search), this image (the
 * layer's release), and last, for yEnc's sets alone, its reader. */
static const unsigned char gJoined[] = {
    OVL_ID_SEGRUN - OVL_ID_CRYPT, OVL_ID_SNIFF - OVL_ID_CRYPT,
    OVL_ID_TEXT - OVL_ID_CRYPT, OVL_ID_PLAN - OVL_ID_CRYPT,
    OVL_ID_YENC - OVL_ID_CRYPT
};

/* Whether the whole bundle leaves too little: 32 KB free on a 512 KB
 * Macintosh with it held, over 500 KB at 1 MB. */
#ifndef PLAN_SHORT
#define PLAN_SHORT() (FreeMem() < 128L * 1024)
#endif

/* Whether the bundle is in pieces, asked of the image that reads them
 * (mac/ovl_part.inc.c) by every plan; and that image, called. */
static unsigned char gPieces = 2;
#define PLAN_PART() (gPieces == 1)
#ifndef PLAN_PIECES
#define PLAN_PIECES(host, which, a, b) \
    ((host)->call(OVL_ID_PIECES, (which), (a), (b)))
#endif

static const unsigned char gUnnamed[] = {
    OVL_ID_SNIFF - OVL_ID_CRYPT, OVL_ID_PLAN - OVL_ID_CRYPT,
    OVL_ID_CPT - OVL_ID_CRYPT, OVL_ID_SUPERDISK - OVL_ID_CRYPT,
    OVL_ID_SDLZ - OVL_ID_CRYPT, 0, OVL_ID_CRYPTCPT - OVL_ID_CRYPT
};

/* The shared images (the CRCs and the codecs; src/unc_images.h, UNC_IMAGE_USES)
 * that each image calls, a bit a shared image, which mac/ovl_shim.c patches
 * into the host vector before it enters the image. Indexed as the plan lists
 * an image, by its offset from 128. What a plan keeps is the images it lists
 * and these. */
#define USES_ROW(img, bits) [OVL_ID_##img - OVL_ID_CRYPT] = (bits),
static const unsigned char gUses[OVL_ID_SHIP - OVL_ID_CRYPT + 1] = {
    UNC_IMAGE_USES(USES_ROW)
};

/* The shared images the images listed from `from` to `k` use, once each,
 * after them; returns the new end. */
static unsigned char *shared_images(const unsigned char *from,
                                    unsigned char *k)
{
    const unsigned char *p;
    unsigned m = 0, i;
    for (p = from; p < k; p++) m |= gUses[*p];
    for (i = 0; m != 0; i++, m >>= 1)
        if (m & 1) *k++ = (unsigned char)(OVL_ID_CRC32 - OVL_ID_CRYPT + i);
    return k;
}

/* Which of its methods an archive's forks use (StuffIt's, ShrinkIt's,
 * SpaceSaver's, LZH's, zip's, SuperDisk!'s): the listing the
 * destination dialog's count makes (tools/overlay/ovl_destdlg.c, CountList
 * and cs_begin), run here when that count did not see this archive — cut
 * short, a layer under an envelope, or no dialog at all. A bit per method
 * nibble, 0x10000 for an entry naming a module; -1 if the listing did not
 * finish (a cut archive, a read error), which keeps every method. It reads
 * the headers and skips the forks, allocating only the reader's buffers,
 * through walk_alloc below, before the engine's budget is taken. */
#include "ovl_host_gen.h"
static int at_begin(void *c, const UncEntryInfo *i)
{
    int32_t *m = (int32_t *)c;
    if (!i->is_dir) {
        *m |= (1L << (i->method_data & 15)) | (1L << (i->method_rsrc & 15));
        if (i->module_kind != UNC_MODULE_NONE) *m |= 0x10000L;
        if ((i->method_data | i->method_rsrc) & 0x90) *m |= 0x20000L;
    }
    return 1;
}
static int at_write(void *c, UncFork f, const void *b, int32_t n)
{
    (void)c; (void)f; (void)b; (void)n;
    return 0;
}
static int at_end(void *c, int st)
{
    (void)c; (void)st;
    return 0;
}
static int at_tick(void *c, uint32_t done, uint32_t total)
{
    (void)c; (void)done; (void)total;
    return 1;
}
/* The listing's buffers, as handles moved to the top of the heap and
 * locked there: NewPtr puts a block as low as it can and moves what is
 * relocatable out of its way, and what moved does not come back, so the
 * walk left a hole below the bundle's free space (measured: 638 B more
 * between FreeMem and MaxBlock, and derived-Library_ISBN_Barcoder.sit
 * 4.4 % slower to extract at 4 MB). The handle is kept in the block's
 * first four bytes. A 64K ROM has no MoveHHi, and the block stays where
 * NewHandle put it: called there, it bombed ID = 03 at Extract on a
 * Macintosh 512K (DECISIONS.md 2026-12-24, *the MoveHHi the release
 * plan called on a 64K ROM*). ROM85 through the seam the host lane points
 * at a variable (mac/ovl_load.h, tests/run_overlay_host.sh). */
#ifndef OVL_LOWMEM_ROM85
#define OVL_LOWMEM_ROM85 0x028EL
#endif
static void *walk_alloc(void *ctx, uint32_t size)
{
    Handle h = NewHandle((Size)size + 4);
    (void)ctx;
    if (h == NULL) return NULL;
    if (*(const short *)OVL_LOWMEM_ROM85 > 0) MoveHHi(h);
    HLock(h);
    *(Handle *)(void *)*h = h;
    return *h + 4;
}
static void walk_free(void *ctx, void *ptr)
{
    (void)ctx;
    if (ptr) DisposeHandle(*(Handle *)(void *)((char *)ptr - 4));
}

static int32_t at_count(const OverlayHost *host, UncFormat fmt, UncIO *io)
{
    UncSink sk;
    UncProgress pg;
    UncAlloc al;
    UncOptions opt;
    int32_t m = 0;
    unsigned i;
    sk.ctx = &m;
    sk.begin_entry = at_begin;
    sk.write = at_write;
    sk.end_entry = at_end;
    sk.comment = NULL;
    sk.set_info = NULL;
    sk.reopen = NULL;
    pg.ctx = NULL;
    pg.tick = at_tick;
    al.ctx = NULL;
    al.alloc = walk_alloc;
    al.free = walk_free;
    for (i = 0; i < sizeof opt; i++) ((char *)&opt)[i] = 0;
    opt.list_only = 1;
    if (PLAN_PART()) {      /* in pieces, the reader in the sniffer's room */
        unsigned char t[9], *k;
        t[0] = (unsigned char)((gKeepSet[fmt] & KEEP_IMAGE_MASK) - 1);
        k = shared_images(t, t + 1);
        PLAN_PIECES(host, OVL_PART_WANT, t,
                    (void *)((k - t) | OVL_WANT_KB(16) | OVL_WANT_DROP));
        PLAN_PIECES(host, OVL_PART_TRIM, NULL, NULL);
    }
    if (io->seek(io->ctx, 0) < 0) return -1;
    if (((const OverlayHostFns *)host->fns)->extract_as(fmt, io, &sk, &al,
                                                        &pg, &opt) != UNC_OK)
        m = -1;
    io->seek(io->ctx, 0);
    return m;
}

/* The method groups (src/unc_images.h): where each group's mask comes from,
 * and its images, each an offset from 128 and the method bits that keep it.
 * A fork's method in a StuffIt archive is its nibble. */
#define MG_LISTED_COUNT      0
#define MG_LISTED_COUNT_ONLY 1
#define MG_LISTED_ZIPSCAN    2
#define MG_LISTED_ROW(g, listed) MG_LISTED_##listed,
static const unsigned char gListed[MG__COUNT] = {
    MG_LISTED_COUNT, UNC_METHOD_GROUPS(MG_LISTED_ROW)
};
typedef struct MethImage {
    unsigned char group, image;
    int32_t mask;
} MethImage;
#define MI_ROW(g, img, mask) { MG_##g, OVL_ID_##img - OVL_ID_CRYPT, mask },
static const MethImage gMeth[] = { UNC_METHOD_IMAGES(MI_ROW) };
#define METH_END (gMeth + sizeof gMeth / sizeof gMeth[0])
/* Whether a mask (negative: every one) keeps an image of a group. */
static int meth_uses(int32_t m, const MethImage *p)
{
    return m < 0 || (m & p->mask);
}

/* What the archive's headers name, as at_count answers: a bit per method,
 * 0x10000 for a module and 0x20000 for an encrypted fork (0x80 or
 * `NewDE`'s 0x10 on a StuffIt classic method byte, which its listing reports
 * as stored: UncEntryInfo, method_data). Those the destination dialog's
 * count of this archive saw (OVL_DEST_METHODS), else those the listing above
 * names, and a zip's those its directory names (zm);
 * -1 (every one) under an envelope, whose payload is not a file yet
 * (release_layer gives back StuffIt's rest), or if neither finished. PackIt's
 * is the count's alone: its listing decodes every block to find where the
 * next begins, which is the whole archive read twice on the way to the first
 * entry. Asked once per plan: the count answers once. */
static int32_t meth_mask(const OverlayHost *host, int32_t zm, UncFormat fmt,
                         UncFormat as, unsigned grp, UncIO *io)
{
    OvlArgs g;
    int32_t m = -1;
    /* A zip's parts are not a zip: a set keeps every method (its count, which
     * reads one stream, is not asked). */
    if (as == fmt && fmt != UNC_FORMAT_ZIPSEG) {
        /* A zip's methods are those its directory names, which the sniffer
         * walked with the encryption check (`zm`, release_plan below): neither
         * count is asked. The listing is the whole reader, which cost every
         * zip two ticks at 4 MB, and neither count sees a Mac OS X sidecar's
         * own method (fmt_exo.c reads the sidecar and never offers it). -1
         * where the walk could not read the directory: every method stays. */
        if (gListed[grp] == MG_LISTED_ZIPSCAN) {
            m = zm;
        } else {
            /* In pieces the dialog counted nothing, and may be gone. */
            g.len = (uint32_t)fmt;
            g.in = io;
            if (!PLAN_PART())
                m = host->call(OVL_ID_DESTDLG, OVL_DEST_METHODS, &g, NULL);
            /* No file for a set's setup (release_plan_read): every method. */
            if (m < 0 && io && gListed[grp] != MG_LISTED_COUNT_ONLY)
                m = at_count(host, fmt, io);
        }
    }
    return m;
}

/* The method images an archive keeps, one per out byte, from the mask above
 * (`m`); returns the end. */
static unsigned char *meth_images(int32_t m, unsigned grp, unsigned char *k)
{
    const MethImage *p;
    for (p = gMeth; p < METH_END; p++)
        if (p->group == grp && meth_uses(m, p)) *k++ = p->image;
    return k;
}

/* The cipher images a format keeps beside CRYPT (src/unc_images.h, the
 * CRYPT* rows), a bit each, by the code in its keep word (KEEP_CIPHER): 0
 * is every one, for a row that names none. A zip's three are told apart by
 * its directory (unc_zip_scan, `zc` in release_plan). */
#define CS_DES 1
#define CS_RC4 2
#define CS_CPT 4
#define CS_ZIP 8
#define CS_AES 16
#define CS_SES 32
#define CS_ZIPS (CS_ZIP | CS_AES | CS_SES)
static const unsigned char gCipherSet[8] = {
    CS_DES | CS_RC4 | CS_CPT | CS_ZIPS,             /* none named: every one */
    0,                                              /* XOR: CRYPT's own */
    CS_DES, CS_RC4, CS_CPT, CS_ZIPS, 0, 0
};

static unsigned char *cipher_images(unsigned cs, unsigned char *k)
{
    *k++ = 0;                                   /* OVL_ID_CRYPT */
    if (cs & CS_DES) *k++ = OVL_ID_CRYPTDES - OVL_ID_CRYPT;
    if (cs & CS_RC4) *k++ = OVL_ID_CRYPTRC4 - OVL_ID_CRYPT;
    if (cs & CS_CPT) *k++ = OVL_ID_CRYPTCPT - OVL_ID_CRYPT;
    if (cs & CS_ZIP) *k++ = OVL_ID_CRYPTZIP - OVL_ID_CRYPT;
    if (cs & CS_AES) *k++ = OVL_ID_CRYPTAES - OVL_ID_CRYPT;
    if (cs & CS_SES) *k++ = OVL_ID_CRYPTSES - OVL_ID_CRYPT;
    return k;
}

/* What the layer under a peeked envelope gives back, kept by the plan for
 * it: the envelope's own reader and the format the peek named. In .data
 * (an image carries no .bss), set by every plan that peeks. */
static unsigned char gLayerDrop = 0xFF, gLayerAs = 0xFF;

/* An image's keep count, less one, in the bundle's directory at `b`
 * (tools/overlay/mkbundle.py: a count, then twelve bytes an image, its id
 * first and its keep count at +3; mac/ovl_load_eager.c, ovl_keep). */
static void dir_drop(unsigned char *b, unsigned id)
{
    unsigned n = ((unsigned)b[0] << 8) | b[1];
    for (b += 4; n != 0; n--, b += 12)
        if ((((unsigned)b[0] << 8) | b[1]) == id) {
            if (b[3] != 0) b[3]--;
            return;
        }
}

/* The shared images a directory's images still use, once some went back: a
 * shared image none of the images left calls goes too. The directory's
 * counts are the plan's (a kept image is nonzero); a shared image is kept
 * once, however many images call it. */
static void shared_resync(unsigned char *b)
{
    unsigned n = ((unsigned)b[0] << 8) | b[1], m = 0, left, pass;
    unsigned char *e;
    for (pass = 0; pass < 2; pass++)
        for (e = b + 4, left = n; left != 0; left--, e += 12) {
            unsigned me = ((unsigned)e[0] << 8) | e[1];
            if (me < OVL_ID_CRC32 || me > OVL_ID_LZAH) {
                if (pass == 0 && e[3] != 0)
                    m |= gUses[me - OVL_ID_CRYPT];
            } else if (pass == 1 && !((m >> (me - OVL_ID_CRC32)) & 1)) {
                e[3] = 0;
            }
        }
}

/* The layer under a peeked envelope, once it is sniffed and before what
 * it keeps is packed (mac/ovl_load_eager.c, OVL_LAYER): the envelope's
 * reader, the sniffer and this image go back, and for a StuffIt archive
 * the methods the envelope's output did not name, which the sniffer's
 * image watched it write (tools/overlay/ovl_sittrack.c): no read of the
 * file. A watch that lost its place answers -1, and every method stays. */
static int32_t release_layer(const OverlayHost *host, unsigned char *bundle,
                             UncIO *io)
{
    /* What the layer was planned as, which the loader compares with what it
     * turned out to be: the format the peek named, OVL_PEEK_UNNAMED where
     * it named none, and for Private File's layer, planned as classic, the
     * kind the tracker saw. */
    int32_t as = gLayerAs == UNC_FORMAT_UNKNOWN ? OVL_PEEK_UNNAMED : gLayerAs;
    (void)io;
    dir_drop(bundle, OVL_ID_CRYPT + gLayerDrop);
    dir_drop(bundle, OVL_ID_SNIFF);
    if (gLayerAs < UNC_FORMAT__COUNT &&
        KEEP_GROUP(gKeepSet[gLayerAs]) == MG_SITMETH) {
        int32_t m = host->call(OVL_ID_SNIFF, OVL_TRACK_RESULT, NULL, NULL);
        const MethImage *p;
        for (p = gMeth; p < METH_END; p++)
            if (p->group == MG_SITMETH && !meth_uses(m, p))
                dir_drop(bundle, OVL_ID_CRYPT + p->image);
        /* And the ciphers, for a classic archive none of whose entries said
         * it was encrypted (a StuffIt 5 one's peek has answered). A layer
         * under Private File was planned as classic and may be either
         * (release_plan): the tracker says which (0x40000), the reader of
         * the other kind and the cipher of the other kind go back, and a
         * StuffIt 5 archive keeps CRYPT and RC4 for its own entries. */
        if (gLayerAs == UNC_FORMAT_SIT && m >= 0) {
            if (m & 0x40000L) {
                dir_drop(bundle, OVL_ID_STUFFIT);
                dir_drop(bundle, OVL_ID_CRYPTDES);
                as = UNC_FORMAT_SIT5;
            } else {
                dir_drop(bundle, OVL_ID_SIT5);
                dir_drop(bundle, OVL_ID_CRYPTRC4);
                if (!(m & 0x20000L)) {
                    dir_drop(bundle, OVL_ID_CRYPT);
                    dir_drop(bundle, OVL_ID_CRYPTDES);
                }
            }
        }
    }
    dir_drop(bundle, OVL_ID_PLAN);
    dir_drop(bundle, OVL_ID_SEGSETUP);      /* a set's: it has run */
    shared_resync(bundle);
    return as;
}

/* The layer's release, and whether what is left reads the layer, which was
 * sniffed as `fmt`: what it was planned as, or, where a head named nothing,
 * one of the formats only an end can name (gUnnamed). */
static int layer_fits(const OverlayHost *host, unsigned char *bundle,
                      UncFormat fmt)
{
    int32_t as = release_layer(host, bundle, NULL);
    return as == (int32_t)fmt ||
           (as == OVL_PEEK_UNNAMED &&
            (fmt == UNC_FORMAT_COMPACTPRO || fmt == UNC_FORMAT_CPTSEG ||
             fmt == UNC_FORMAT_SUPERDISK));
}

/* The row for `fmt`, or 0. A peek answers in a byte, so the bound is
 * checked here rather than trusted. */
static unsigned long keep_row(unsigned fmt)
{
    return fmt < UNC_FORMAT__COUNT ? gKeepSet[fmt] : 0;
}

/* The plan for `fmt`, read from `io` where it has to be, into `out`:
 * out[0] the format a peek named under an envelope (0 if none), out[1] the
 * envelope's own reader, for the layer under it to give back, and from
 * out[2] the images to keep, each as an offset from 128, one per keep — an
 * image kept twice is listed twice. Returns how many, or 0 to keep the
 * whole bundle. `sniff` is whether the sniffer's image can be asked,
 * which answers the peek and the encryption check, called through
 * host->call so that the CRCs it uses are patched in first
 * (mac/ovl_shim.c, ovl_ready); without it every answer is UNKNOWN. */
static int release_plan(const OverlayHost *host, int sniff,
                        UncFormat fmt, UncIO *io, unsigned char *out)
{
    unsigned char *k = out + 2;
    unsigned long row;
    unsigned grp, want, inner = 0;
    unsigned pfc = 0;       /* a Private File's own cipher images */
    int under = 0;          /* ... whose payload is a StuffIt archive */
    int enc = UNC_ENC_UNKNOWN;
    int32_t zm = -1;        /* a zip's methods, from its directory's walk */
    unsigned zc = CS_ZIPS;  /* and the ciphers its directory names */
    unsigned cs;            /* the cipher images beside CRYPT */
    int32_t m = -1;         /* what a count or a listing of it names */
    UncFormat as = fmt;     /* whose rules the ciphers and zipold follow */

    /* The sniffer's image (OVL_ID_SNIFF) is in no keep set, on purpose: it
     * has answered by the time this runs, and every later sniff — the next
     * archive after the reload — finds the bundle whole (DECISIONS.md
     * 2026-10-21, *the probes that left with the bundle*). An envelope that
     * was peeked into keeps it for the layer under it, which is sniffed
     * after this. */
    row = keep_row(fmt);
    if (!row) {
        /* A set that joins to a file: what the file is, is known once it is
         * joined, so every decoder is kept and none is read again. Where
         * that leaves too little for the dialog that asks for a part — a
         * 512 KB Macintosh, where it bombed, "Standard File not present" —
         * what the join calls is kept, and the layer under it reads the
         * bundle again as under a peek that was wrong: gLayerAs is no
         * format, so no layer is the one it was planned as (DECISIONS.md
         * 2026-12-27, *the part a 512 KB Macintosh could not ask for*). */
        if (fmt >= UNC_FORMAT__COUNT || !gIsSet[fmt] ||
            !(PLAN_PART() || PLAN_SHORT()))
            return 0;
        gLayerDrop = OVL_ID_SEGRUN - OVL_ID_CRYPT;
        gLayerAs = OVL_PEEK_JOINED;
        out[0] = OVL_PEEK_JOINED;
        out[1] = OVL_ID_SEGRUN - OVL_ID_CRYPT;
        want = sizeof gJoined - (fmt != UNC_FORMAT_YENCSEG);
        for (grp = 0; grp < want; grp++) k[grp] = gJoined[grp];
        return (int)(shared_images(k, k + want) - k);
    }
    want = (row & KEEP_IMAGE_MASK) - 1;
    if (row & KEEP_PEEK) {
        UncAlloc pal;
        int32_t r;
        if (!sniff) return 0;
        pal.ctx = NULL;
        pal.alloc = peek_alloc;
        pal.free = peek_free;
        r = host->call(OVL_ID_SNIFF, OVL_ENVELOPE_PEEK, io, &pal);
        enc = (int)((r >> 8) & 0xff) - 1;
        as = (UncFormat)(r & 0xff);
        /* For the layer under it, which this image gives back with the
         * envelope's reader and the sniffer (release_layer): it is kept
         * until then, a peeked envelope's every keep list says so. */
        gLayerDrop = (unsigned char)want;
        gLayerAs = (unsigned char)as;
        if (as == UNC_FORMAT_UNKNOWN) {
            unsigned i;
            out[0] = OVL_PEEK_UNNAMED;
            out[1] = (unsigned char)want;
            k[0] = (unsigned char)want;
            for (i = 0; i < sizeof gUnnamed; i++) k[1 + i] = gUnnamed[i];
            return (int)(shared_images(k, k + 1 + sizeof gUnnamed) -
                         (out + 2));
        }
        row = keep_row(as);
        /* A message/partial part is a set's, which needs its set code beside
         * its reader, and only its own plan keeps that (gIsSet, below): a
         * layer that peeks as one keeps the whole bundle, as it did while the
         * set had no row. */
        if (!row || (row & (KEEP_PEEK | KEEP_UNDER_SIT)) ||
            as == UNC_FORMAT_MIMESEG) return 0;
        inner = (row & KEEP_IMAGE_MASK) - 1;
        /* One image can serve both: an LZ4 frame and the MAR in it are
         * both `ovl_zipold`'s, kept twice and given back once. Kept once
         * and given back with the frame, the MAR layer ran with its image
         * gone, "Archive damaged." (measured 2026-11-03; DECISIONS.md, *the
         * frame mar 0.2.0 reads*). */
    } else if (row & KEEP_UNDER_SIT) {
        /* Private File: what its payload is, a StuffIt archive PF Encrypt
         * made before it encrypted it (src/fmt_pf.c), is not in its first
         * bytes, which are ciphertext: it is planned as an envelope whose
         * peek named a classic archive, with the reader of the other kind
         * (`under`) and RC4, which Private File and a StuffIt 5 archive's
         * entries are keyed with, beside it. The layer's own release
         * (release_layer) says from what the tracker watched which kind it
         * was, and gives the other back; no read of the file. A payload
         * that is neither is what a wrong peek is: the bundle is read
         * again. */
        under = 1;
        pfc = gCipherSet[(row & KEEP_CIPHERS) >> KEEP_CIPHER_SHIFT];
        gLayerDrop = (unsigned char)want;
        gLayerAs = UNC_FORMAT_SIT;
        as = UNC_FORMAT_SIT;
        row = keep_row(as);
        inner = (row & KEEP_IMAGE_MASK) - 1;
    }

    /* A zip's directory is walked once, by the sniffer, for both the
     * encryption answer below and the methods its entries name
     * (src/unc_encinfo.c, unc_zip_scan). */
    if (fmt == UNC_FORMAT_ZIP && sniff) {
        int32_t zr = host->call(OVL_ID_SNIFF, OVL_ZIP_SCAN, io, NULL);
        enc = (int)(zr & 3) - 1;
        zm = (zr >> 2) & (2 * UNC_ZIP_SCAN_NOMETH - 1);
        if (zm >= UNC_ZIP_SCAN_NOMETH) zm = -1;
        /* An encrypted record's method says which: 99 is WinZip's AES. */
        if (enc == UNC_ENC_YES && ((zr >> UNC_ZIP_SCAN_CIPHER) & 7))
            zc = (((zr >> UNC_ZIP_SCAN_CIPHER) & UNC_ZIP_SCAN_ZIPCRYPT)
                      ? CS_ZIP : 0) |
                 (((zr >> UNC_ZIP_SCAN_CIPHER) & UNC_ZIP_SCAN_AES)
                      ? CS_AES : 0) |
                 (((zr >> UNC_ZIP_SCAN_CIPHER) & UNC_ZIP_SCAN_SES)
                      ? CS_SES : 0);
    }

    /* Compact Pro and zip keep a per-entry encryption flag in a directory
     * that can be walked before anything is decoded, and StuffIt 5's header
     * says whether its reader can decrypt anything at all, so for those
     * three the ciphers are kept only when an entry can need them
     * (unc_archive_encrypted; under an envelope, the peek's answer over the
     * first bytes, which only StuffIt 5's header can give). Anything else —
     * a format that flags encryption per entry with no directory (StuffIt,
     * PackIt: answered below from a listing), one that does not flag it at
     * all (ARC), or a header or directory that would not read — answers
     * UNKNOWN, and UNKNOWN is treated as YES.
     *
     * This is the only place the answer may be acted on: there is no reload,
     * so releasing the ciphers on a maybe would lose an entry rather than
     * cost a disk access. */
    if ((row & KEEP_CRYPT) && (as == UNC_FORMAT_COMPACTPRO ||
                               as == UNC_FORMAT_ZIP || as == UNC_FORMAT_SIT5)) {
        if (as == fmt && sniff && fmt != UNC_FORMAT_ZIP)
            enc = (int)host->call(OVL_ID_SNIFF, OVL_ARCHIVE_ENCRYPTED, io,
                                  (void *)(long)fmt);
        if (enc == UNC_ENC_NO) row &= ~(KEEP_CRYPT | KEEP_CIPHERS);
    }

    /* StuffIt's and PackIt's headers say per entry too, and what their
     * listing walked says whether any did. StuffIt: the method bytes, which
     * the same count reads for its methods, carry the encrypted bits.
     * PackIt: a block's header is inside the ciphertext, so a listing
     * without a password reports a PMa5 or PMa6 block as an entry with no
     * name and no sizes, and the count refuses an entry of unknown size
     * (ovl_destdlg.c, cs_begin) and ends unfinished: a count that finished
     * saw no encrypted block, and nothing else answers (no listing of its
     * own, which decodes the whole archive). Only a count that finished or a
     * listing that ended answers: anything else is -1, and the ciphers
     * stay. Under an envelope the layer's own plan decides (release_layer).
     * ARC has no flag at all (FORMATS.md, *Encryption*) and keeps them. */
    grp = KEEP_GROUP(row);
    if (grp) m = meth_mask(host, zm, fmt, as, grp, io);
    if ((row & KEEP_CRYPT) && as == fmt &&
        (fmt == UNC_FORMAT_SIT || fmt == UNC_FORMAT_PACKIT) &&
        m >= 0 && !(m & 0x20000L))
        row &= ~(KEEP_CRYPT | KEEP_CIPHERS);

    out[0] = 0;
    out[1] = (unsigned char)want;
    *k++ = (unsigned char)want;
    if (as != fmt) {
        out[0] = (unsigned char)as;
        *k++ = (unsigned char)inner;
        *k++ = OVL_ID_SNIFF - OVL_ID_CRYPT;
        *k++ = OVL_ID_PLAN - OVL_ID_CRYPT;
    }
    if (row & KEEP_ZLIB) *k++ = OVL_ID_EXO - OVL_ID_CRYPT;
    if (row & KEEP_UUB64) *k++ = OVL_ID_UUB64 - OVL_ID_CRYPT;
    if (under) *k++ = OVL_ID_SIT5 - OVL_ID_CRYPT;
    if (grp) k = meth_images(m, grp, k);
    cs = gCipherSet[(row & KEEP_CIPHERS) >> KEEP_CIPHER_SHIFT];
    cs &= (unsigned)~CS_ZIPS | zc;    /* a zip's directory */
    cs |= pfc;
    if (row & KEEP_CRYPT) k = cipher_images(cs, k);
    /* And a set its own shell code, which asks for and opens each part as
     * the join reaches it (mac/seg_run.inc.c). Under an envelope it is the
     * layer's: a peek that names a Compact Pro segment or a spanned zip's
     * part (an Apple Backup disk's 'RLDW' is at 0x600, past the head) is a
     * set the shell opens next, and the shell without its code gives the
     * layer "memory" before it asks for a part. */
    if (as < UNC_FORMAT__COUNT && gIsSet[as]) {
        *k++ = OVL_ID_SEGRUN - OVL_ID_CRYPT;
        /* And its setup, which a set opened by itself has behind it here.
         * It was kept unnamed while the plan was in that image, until
         * 2026-12-29. */
        if (as != fmt) *k++ = OVL_ID_SEGSETUP - OVL_ID_CRYPT;
    }
    /* And the shared images, because every image calls into them: the CRCs,
     * the bit reader, the Huffman and canonical coders, LZW and LZAH live
     * there and are reached through pointers in the host vector. Releasing
     * the bundle without keeping the ones an image uses left those pointers
     * aimed at memory that had been given back — which is not a wrong answer
     * but no answer at all: ovl_ready could not patch them and the archive
     * produced nothing. */
    k = shared_images(out + 2, k);
    return (int)(k - (out + 2));
}
