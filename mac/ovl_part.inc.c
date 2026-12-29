/*
 * ovl_part.inc.c — the bundle in pieces, where memory is short.
 *
 * With memory enough the bundle is read whole at launch and this relocates
 * it, once. Where it does not fit, or a dialog took part of it back
 * (mac/ovl_load_eager.c, ovl_grow), what is in memory is this image, the
 * bundle's first, and after it whatever the work in hand needs: each image is
 * read from the application's file as it is wanted, and where there is no
 * room for it what came before and is done with goes first, so that the
 * sniffer's 27 KB become the decoders' (DECISIONS.md 2026-12-29, *no more
 * memory than one image at a time*).
 *
 * The image is tools/overlay/ovl_pieces.c; tests/ovlbox compiles it natively.
 *
 * What is in memory is the bundle's own block, locked: its directory, whose
 * first word counts the images that are here, in the order of their offsets
 * (what ovl_pack needs), and its second all there are; then the images. What
 * is in the file is found in the file's own directory.
 *
 * `ReadPartialResource` is System 7's, so the bytes are read through the File
 * Manager, from the resource fork the application runs from.
 *
 * SPDX-License-Identifier: 0BSD
 */

/* Free beside what a launch short of memory reads: the Open dialog wants some
 * 22 KB (DECISIONS.md 2026-12-28, *the bundle lent to the dialogs*). */
#define PART_LEAST (40L * 1024)
/* Free beside the room held for the decoders until the release: the progress
 * window, a set's records, an envelope peek's buffers. Where that would leave
 * less room than PART_HELD, down to PART_TIGHT. */
#define PART_BESIDE (24L * 1024)
#define PART_TIGHT  (10L * 1024)
#define PART_HELD   (36L * 1024)
/* What a set's setup runs with: its code and the set's, the plan, the sniffer
 * and a reader. */
#define PART_ROOM   (64L * 1024)

#ifdef UNC_AT_PIECES
/* Probe build only: what no screen shows otherwise, on the desktop's last
 * lines, one byte wide: a black mark in the column of each image read alone
 * (its id less 128), 61 for a launch that did not read the whole bundle, 62
 * for images dropped for others and 63 for one there was no room for
 * (tools/vmac/README.md). 0x824 is ScrnBase, 0x106 the bytes of a row; a 512
 * by 342 screen. */
static void part_mark(int col)
{
    char *p = *(char **)0x824L + 334L * *(short *)0x106L + col;
    int i;
    for (i = 0; i < 6; i++, p += *(short *)0x106L) *p = (char)0xFF;
}
#define PART_MARK(col) part_mark(col)
#else
#define PART_MARK(col) ((void)0)
#endif

/* An image carries no .bss, so what it keeps starts non-zero. */
static const OverlayHost *gPartHost = (const OverlayHost *)1;
static Handle gPart = (Handle)1;    /* the bundle's block */
static Handle *gPartIn = (Handle *)1;   /* where the loader keeps it */
static Handle gPartOld = (Handle)1; /* the block it moved out of (part_move) */
#define PART_NONE ((Handle)1)
static long gPartAt = 1;            /* part_where's answer, once asked */
static unsigned long gPartFull = 1; /* the whole bundle's size */

static int part_read(long pos, void *to, long n)
{
    ParamBlockRec pb;
    pb.ioParam.ioCompletion = NULL;
    pb.ioParam.ioRefNum = LMGetCurApRefNum();
    pb.ioParam.ioBuffer = (Ptr)to;
    pb.ioParam.ioReqCount = n;
    pb.ioParam.ioPosMode = fsFromStart;
    pb.ioParam.ioPosOffset = pos;
    return PBReadSync(&pb) == noErr;
}

/* Where the bundle's bytes start in the file, or 0.
 * Source: Inside Macintosh I, The Resource Manager, *Format of a Resource
 * File*: a header of four longs (data, map, their lengths); at 24 in the map
 * the type list's offset; there a count less one, then eight bytes a type
 * (type, count less one, its references' offset from the type list); twelve
 * bytes a reference (id, name, a byte of attributes and three of offset in
 * the data, handle); and a long of length before each resource's bytes. */
static long part_where(void)
{
    unsigned char b[8];
    unsigned long data, types, at;
    unsigned n;
    if (!part_read(0, b, 8)) return 0;
    data = ovl_be32(b);
    types = ovl_be32(b + 4);
    if (!part_read((long)types + 24, b, 2)) return 0;
    types += ovl_be16(b);
    if (!part_read((long)types, b, 2)) return 0;
    n = ovl_be16(b);
    for (at = types + 2; ; at += 8) {
        if (!part_read((long)at, b, 8)) return 0;
        if (ovl_be32(b) == 0x4F564C59UL) break;             /* 'OVLY' */
        if (n-- == 0) return 0;
    }
    n = ovl_be16(b + 4);
    for (at = types + ovl_be16(b + 6); ; at += 12) {
        if (!part_read((long)at, b, 8)) return 0;
        if (ovl_be16(b) == OVL_ID_BUNDLE)
            return (long)(data + (ovl_be32(b + 4) & 0xFFFFFFUL) + 4);
        if (n-- == 0) return 0;
    }
}

/* The application's own dialogs and alerts, `purgeable, preload` in its file
 * (mac/macextract.r): what failed to find room has purged them, and each read
 * again as it is shown is two swaps on one floppy drive (DECISIONS.md
 * 2026-11-04, *the layouts the release did not hold*). Read again together
 * and held, or, once the images are read, purgeable as they were. */
static void part_layouts(int hold)
{
    static const ResType kinds[] = { 'DLOG', 'DITL', 'ALRT', 'dctb', 'dlgx' };
    unsigned i;
    short id;
    Handle h;
    SetResLoad(hold);
    for (i = 0; i < sizeof kinds / sizeof kinds[0]; i++)
        for (id = 129; id <= 146; id++) {
            h = GetResource(kinds[i], id);
            if (h == NULL || *h == NULL ||
                HomeResFile(h) != LMGetCurApRefNum()) continue;
            if (hold) HNoPurge(h);
            else HPurge(h);
        }
    SetResLoad(true);
}

#define PART_DIR ((unsigned char *)*gPart)
/* Images here, and in the file: fewer than 256 (tools/overlay/mkbundle.py). */
#define PART_HERE (PART_DIR[1])
#define PART_ALL  (PART_DIR[3])

/* The end of an entry's image, aligned as mkbundle.py aligns. */
static unsigned long part_past(const unsigned char *e)
{
    return (ovl_be32(e + 4) + ovl_be32(e + 8) + 3) & ~3UL;
}

/* The end of what is here. */
static unsigned long part_used(void)
{
    const unsigned char *b = PART_DIR;
    if (b[1] == 0) return 4 + b[3] * 12UL;
    return part_past(b + 4 + (b[1] - 1) * 12);
}

/* How many images are here up to `id`'s, itself included; 0 without it. */
static int part_upto(unsigned id)
{
    const unsigned char *b = PART_DIR;
    int i;
    for (i = 0; i < b[1]; i++)
        if (b[4 + i * 12 + 1] == id) return i + 1;
    return 0;
}

/* The file's entry of image `id`, into `ent`. */
static int part_find(unsigned id, unsigned char *ent)
{
    unsigned char t[96];
    int i, j;
    if (gPartAt == 1) gPartAt = part_where();
    if (gPartAt == 0) return 0;
    for (i = 0; i < PART_ALL; i++) {
        const unsigned char *e = t + (i & 7) * 12;
        if ((i & 7) == 0 && !part_read(gPartAt + 4 + i * 12L, t, 96)) return 0;
        if (e[1] != id) continue;
        for (j = 0; j < 12; j++) ent[j] = e[j];
        return 1;
    }
    return 0;
}

/* Whether a listed image is in the file and not here; its entry if so. */
static int part_lacks(unsigned k, unsigned char *ent)
{
    return !part_upto(OVL_ID_CRYPT + k) && part_find(OVL_ID_CRYPT + k, ent);
}

/* The block `n` bytes long, with `spare` free beside it. ReserveMem moves
 * what is relocatable out of the way; the block is locked, this code being in
 * it, and grows only into what is free right after it. Whether it did is
 * asked of the block: a 64K ROM leaves MemErr as it was, and two images of
 * three were refused there (measured, sys30.py --rom64). */
static int part_grow(unsigned long n, long spare)
{
    long more = (long)n - (long)GetHandleSize(gPart);
    if (more <= 0) return 1;
    if (FreeMem() - more < spare) return 0;
    ReserveMem((Size)more);
    SetHandleSize(gPart, (Size)n);
    return (unsigned long)GetHandleSize(gPart) >= n;
}

/* The directory and this image, with nothing after them, moved to a block of
 * `n` bytes, `spare` left free. A bundle read again under an envelope's layer
 * finds a heap in use, and its 3 KB a gap with something fixed above it, where
 * it could never grow (a DiskDoubler set on a 512Ke, "could not get ready for
 * the next archive", measured 2026-12-29). The old block runs until this call
 * returns (part_main) and goes at the next. */
static int part_move(unsigned long n, long spare)
{
    const unsigned char *from = PART_DIR;
    unsigned long i, used = part_used();
    Handle h;
    if (gPartOld != PART_NONE || FreeMem() - (long)n < spare) return 0;
    ReserveMem((Size)n);
    h = NewHandle((Size)n);
    if (h == NULL) return 0;
    HLock(h);
    for (i = 0; i < used; i++) ((unsigned char *)*h)[i] = from[i];
    gPartOld = gPart;
    gPart = h;
    return 1;
}

/* The same block, where it is or moved, with room for `n` bytes and for what
 * is read after them, as much as there is: the images a running one asks for
 * can move nothing, and what is allocated beside an exact block stops it. */
static int part_roomy(unsigned long n)
{
    unsigned long room;
    for (room = PART_ROOM; room > n; room -= 8192)
        if (part_grow(room, PART_BESIDE) || part_move(room, PART_BESIDE))
            return 1;
    for (room = PART_HELD; room > n; room -= 4096)
        if (part_grow(room, PART_TIGHT) || part_move(room, PART_TIGHT))
            return 1;
    return part_grow(n, 0) || part_move(n, 0);
}

/* The images of a list that are not here, read after those that are. Where
 * `spare` would not be left, what is after the image `floor` is dropped first
 * and the whole list counted again; 0 drops nothing. `all`: OVL_WANT_ALL, read
 * nothing if they do not all fit; OVL_WANT_HERE, read nothing. Returns whether
 * all are here. */
static int part_want(const unsigned char *k, int n, long spare, unsigned floor,
                     int all)
{
    unsigned char ent[12];
    int i, j, ok;
    for (;;) {
        unsigned long size = part_used();
        for (i = 0, ok = 1; i < n; i++) {
            if (!part_lacks(k[i], ent)) continue;
            ok = 0;
            size += (ovl_be32(ent + 8) + 3) & ~3UL;
        }
        if (ok || (all & OVL_WANT_HERE)) return ok;
#ifndef UNC_AT_TIGHT   /* probe: as if there were never any to spare */
        if (part_grow(size, spare)) break;
#endif
        i = part_upto(floor);
        if (floor == 0 || i == PART_HERE) {
            if (all) return 0;
            if (floor == OVL_ID_PIECES) part_roomy(size);
            else part_grow(size, 0);
            break;
        }
        PART_MARK(62);
        PART_DIR[1] = (unsigned char)i;
    }
    for (i = 0, ok = 1; i < n; i++) {
        unsigned long dst = part_used(), len;
        unsigned char *b, *e;
        if (!part_lacks(k[i], ent)) continue;
        len = ovl_be32(ent + 8);
        if (!part_grow(dst + len, 0) ||
            !part_read(gPartAt + (long)ovl_be32(ent + 4), PART_DIR + dst,
                       (long)len)) {
            PART_MARK(63);
            ok = 0;
            continue;
        }
        b = PART_DIR;
        gPartHost->fixup(b + dst, len, (long)(b + dst));
        /* Its entry goes after those of the images that are here. */
        e = b + 4 + b[1] * 12;
        for (j = 0; j < 12; j++) e[j] = ent[j];
        for (j = 0; j < 4; j++) e[7 - j] = (unsigned char)(dst >> (8 * j));
        b[1]++;
        PART_MARK(k[i]);
    }
    gPartHost->flush();
    return ok;
}

/* The room held after the last image given back. */
static void part_trim(void)
{
    if ((unsigned long)GetHandleSize(gPart) > part_used())
        SetHandleSize(gPart, (Size)part_used());
}

/* An image that was asked for and is not here (ovl_image_q), with the shared
 * images its own header names (tools/overlay/mkoverlay.sh). The shell's own
 * windows and the plan are asked for by the shell, with no image running and
 * nothing of the bundle in use: they may drop all but this one. A set's setup
 * calls the plan itself. Anything else may be wanted by an image that is
 * running, and drops nothing. */
static int part_miss(unsigned id, int top)
{
    unsigned char ent[12], t[9];
    int n = 0, i;
    unsigned floor = top ? OVL_ID_PIECES : 0;
    long spare = PART_TIGHT;
    if (!part_find(id, ent) ||
        !part_read(gPartAt + (long)ovl_be32(ent + 4), ent, 4)) return 0;
    for (i = 0; i < 8; i++)
        if (ent[2] >> i & 1) t[n++] = (unsigned char)(OVL_ID_CRC32 -
                                                      OVL_ID_CRYPT + i);
    t[n++] = (unsigned char)(id - OVL_ID_CRYPT);
    if (id == OVL_ID_DESTDLG || id == OVL_ID_SEGRUN) {
        floor = OVL_ID_PIECES;
        spare = PART_BESIDE;
    } else if (id == OVL_ID_PLAN && !part_upto(OVL_ID_SEGSETUP)) {
        floor = OVL_ID_PIECES;      /* what follows it is the decoders' */
        spare = 0x7FFFFFFFL;
    }
    n = part_want(t, n, spare, floor, 0);
    /* What was dropped for the dialog is the dialog's: ovl_grow stops at its
     * image and would find the room after it kept. */
    if (id == OVL_ID_DESTDLG) part_trim();
    return n;
}

/* The bundle, just read, or this image and the directory alone: relocated
 * where it is, once. The second takes with it as many of the images that
 * follow as leave a dialog room, in one read. */
static void part_fix(Handle *in)
{
    unsigned char *b, *e, ent[12];
    int n, i;
    gPartIn = in;
    gPart = *in;
    gPartOld = PART_NONE;
    gPartAt = 1;
    n = PART_HERE;
    /* Its size is taken here, while the application's disk is in: asked of
     * the file after a dialog, it was that disk put back in for four bytes. */
    gPartFull = part_past(PART_DIR + 4 + (PART_ALL - 1) * 12);
#ifdef UNC_AT_CORE
    /* Probe: never the whole bundle, but what runs before an archive's format
     * is known, or with UNC_AT_TIGHT this image alone, whatever the memory. */
#ifndef UNC_AT_CORE_COUNT
#define UNC_AT_CORE_COUNT 9
#endif
#define PART_MOST UNC_AT_CORE_COUNT
#else
#define PART_MOST PART_ALL
#endif
    if (n != PART_ALL) {
        unsigned long from = part_used(), to;
        PART_MARK(61);
        part_layouts(1);
        gPartAt = part_where();
        for (i = PART_MOST; gPartAt != 0 && i > n; i--) {
            if (!part_read(gPartAt + 4 + (i - 1) * 12L, ent, 12)) break;
            to = part_past(ent);
            if (!part_grow(to, PART_LEAST) && !part_move(to, PART_LEAST))
                continue;
            if (part_read(gPartAt + (long)from, PART_DIR + from,
                          (long)(to - from)))
                n = i;
            break;
        }
        PART_HERE = (unsigned char)n;
    }
    for (b = PART_DIR, e = b + 4; n > 0; n--, e += 12) {
        unsigned char *p = b + ovl_be32(e + 4);
        gPartHost->fixup(p, ovl_be32(e + 8), (long)p);
    }
    gPartHost->flush();
}

/* After a dialog: the sniffer, if it comes next, and room held for the images
 * the archive will want, before anything else is allocated above the block. */
static int part_room(int sniff)
{
    unsigned long size = gPartFull, have;
    long most;
    int ok = 1;
    part_layouts(1);
    if (sniff && !part_upto(OVL_ID_SNIFF)) ok = part_miss(OVL_ID_SNIFF, 1);
    have = (unsigned long)GetHandleSize(gPart);
    most = (long)have + FreeMem() - PART_BESIDE;
    if (most < PART_HELD) {
        most += PART_BESIDE - PART_TIGHT;
        if (most > PART_HELD) most = PART_HELD;
    }
    if ((long)size > most) size = most > 0 ? (unsigned long)most : 0;
    for (; size > have; size = size > 4096 ? size - 4096 : 0)
        if (part_grow(size, 0)) break;
    /* Too little to read a decoder into, and nothing here that is still
     * wanted: from the start, elsewhere. */
    if (!sniff && GetHandleSize(gPart) < PART_HELD) {
        PART_HERE = (unsigned char)part_upto(OVL_ID_PIECES);
        part_roomy(PART_HELD);
    }
    return ok;
}

static int32_t part_main(const OverlayHost *host, int32_t which, void *a,
                         void *b)
{
    THz z = ApplicationZone();
    GrowZoneUPP was = z->gzProc;
    int32_t r = 0;
    long m = (long)b;
    gPartHost = host;
    if (which != OVL_PART_FIX && gPartOld != PART_NONE) {
        DisposeHandle(gPartOld);
        gPartOld = PART_NONE;
    }
    /* No image may be lent (ovl_grow) while the block is worked on. */
    z->gzProc = NULL;
    switch (which) {
    case OVL_PART_FIX:
        part_fix((Handle *)a);
        break;
    case OVL_PART_ROOM:
        r = part_room((int)m);
        break;
    case OVL_PART_MISS:
        r = part_miss((unsigned)m, 0);
        break;
    case OVL_PART_STATE:
        r = PART_HERE != PART_ALL;
        break;
    case OVL_PART_WANT:
        r = part_want((const unsigned char *)a, (int)(m & 0xFF),
                      (m >> 16) * 1024L,
                      (m & OVL_WANT_DROP) ? OVL_ID_PLAN : 0,
                      (int)(m & (OVL_WANT_ALL | OVL_WANT_HERE)));
        break;
    case OVL_PART_TRIM:             /* the room held, for an image's buffers */
        part_trim();
        break;
    case OVL_PART_DONE:             /* and the layouts are purgeable again */
        part_layouts(0);
        break;
    }
    if (gPartOld != PART_NONE) {    /* moved: what this one has kept goes too */
        const unsigned char *e = PART_DIR + 4;
        unsigned long at = ovl_be32(e + 4), end = part_past(e);
        DetachResource(gPartOld);
        *gPartIn = gPart;
        if (e[1] == OVL_ID_PIECES)
            for (; at < end; at++)
                PART_DIR[at] = (*(unsigned char **)gPartOld)[at];
    }
    z->gzProc = was;
    return r;
}
