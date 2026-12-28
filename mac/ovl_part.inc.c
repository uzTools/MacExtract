/*
 * ovl_part.inc.c — the bundle read in pieces, where memory is short.
 *
 * The bundle's CORE is its first images (tools/overlay/mkbundle.py): the
 * shared images the sniffer and the set code call, the sniffer, the
 * destination dialog, the set code and a set's setup. It is what runs before
 * an archive's format is known. Where the whole bundle does not fit, or a
 * dialog took the rest of it (mac/ovl_load_eager.c, ovl_grow), the core alone
 * is in memory and each image an archive wants is read from the application's
 * file and put after what is there (DECISIONS.md 2026-12-28, *the decoders
 * read once the archive is known*).
 *
 * Compiled into two images and into neither lifetime's resident code:
 * tools/overlay/ovl_part.c, a resource of its own that reads the core when
 * the launch could not read the bundle, and tools/overlay/ovl_segsetup.c,
 * which is in the core and reads the rest. tests/ovlbox compiles it natively.
 *
 * The directory names every image whatever is in memory. Its count says how
 * many are: those come first, in the order of their offsets, which is what
 * ovl_pack needs; the entries after them are the images still in the file.
 *
 * `ReadPartialResource` is System 7's, so the bytes are read through the File
 * Manager, from the resource fork the application runs from.
 *
 * SPDX-License-Identifier: 0BSD
 */

/* Free with the core in memory, or it is not worth holding: the Open dialog
 * wants some 22 KB (DECISIONS.md 2026-12-28, *the bundle lent to the
 * dialogs*), and bombs without. */
#define PART_LEAST (40L * 1024)
/* Left free beside the room held for images: the progress window, a set's
 * records and an envelope peek's buffers come before the release. */
#define PART_BESIDE (24L * 1024)

#ifdef UNC_AT_PIECES
/* Probe build only: what no screen shows otherwise, on the desktop's last
 * lines, one byte wide: a black mark in the column of each image read alone
 * (its id less 128), 60 for the core read alone, 61 for a bundle cut by a
 * dialog, 62 for room held whole and 63 for less (tools/vmac/README.md).
 * 0x824 is ScrnBase, 0x106 the bytes of a row; a 512 by 342 screen. */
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

/* The end of an entry's image, aligned as mkbundle.py aligns. */
static unsigned long part_past(const unsigned char *e)
{
    return (ovl_be32(e + 4) + ovl_be32(e + 8) + 3) & ~3UL;
}

/* The core in a block of its own, locked and not yet relocated, or NULL. As
 * low in the heap as it goes, as the bundle is (ovl_reload). */
static Handle part_core(void)
{
    long where = part_where();
    unsigned char b[12];
    unsigned long n;
    Handle h;
    if (where == 0 || !part_read(where, b, 4) ||
        !part_read(where + 4 + (long)b[3] * 12, b, 12)) return NULL;
    n = ovl_be32(b + 4);            /* the first image after the core */
    ReserveMem((Size)n);
    h = NewHandle((Size)n);
    if (h == NULL) return NULL;
    HLock(h);
    if (FreeMem() < PART_LEAST || !part_read(where, *h, (long)n)) {
        DisposeHandle(h);
        return NULL;
    }
    (*h)[1] = (*h)[3];
    part_layouts(1);
#ifdef UNC_AT_PIECES
    (*h)[2] = 1;            /* for part_room: the desktop is not drawn yet */
#endif
    return h;
}

#ifndef PART_CORE_ONLY
/* The host, whose relocation and flush are used here; set on the first entry
 * (OVL_PART_FIX). */
static const OverlayHost *gPartHost = (const OverlayHost *)1;

/* Every image that is in memory relocated where it is, just read. */
static void part_fix(Handle h)
{
    unsigned char *b = (unsigned char *)*h, *e = b + 4;
    unsigned n;
    for (n = ovl_be16(b); n != 0; n--, e += 12) {
        unsigned char *p = b + ovl_be32(e + 4);
        gPartHost->fixup(p, ovl_be32(e + 8), (long)p);
    }
    gPartHost->flush();
}

/* The bundle's handle once it is in pieces (part_room), else NULL's stand-in:
 * an image carries no .bss, so what it keeps starts non-zero. */
#define PART_WHOLE ((Handle)1)
static Handle gPart = PART_WHOLE;
static long gPartAt = 1;            /* part_where's answer, once asked */

/* Room for the images after the core, taken before anything else is
 * allocated above it: as much of the bundle's size as there is, less what
 * the shell takes before the release, which gives back the rest. ReserveMem
 * moves what is relocatable out of the way; the block is locked, this code
 * being in it, and grows only into what is free right after it. Whether it
 * did is asked of the block: a 64K ROM leaves MemErr as it was, and two
 * images of three were refused there (measured, sys30.py --rom64). */
static void part_room(Handle h)
{
    const unsigned char *b = (const unsigned char *)*h, *e;
    Size have = GetHandleSize(h), size = 0;
    long over;
    gPart = h;
    part_layouts(1);
    for (e = b + 4; e < b + ovl_be32(b + 8); e += 12)
        size += (Size)((ovl_be32(e + 8) + 3) & ~3UL);
    size += (Size)ovl_be32(b + 8);
    PART_MARK(b[2] ? 60 : 61);
    if (size <= have) return;
    over = size - have + PART_BESIDE - FreeMem();
    if (over > 0) size -= over;
    if (size > have) ReserveMem(size - have);
    for (; size > have; size -= 4096) {
        SetHandleSize(h, size);
        if (GetHandleSize(h) == size) { PART_MARK(over > 0 ? 63 : 62); return; }
    }
}

/* Image `id` in memory, read if it is not; 0 if it cannot be. */
static int part_load(unsigned id)
{
    unsigned char *b = (unsigned char *)*gPart, *e, *to, *at = NULL, t[12];
    unsigned long off, dst, len;
    int i;
    to = b + 4 + ovl_be16(b) * 12;
    for (e = b + 4; e < to; e += 12)
        if (ovl_be16(e) == id) return 1;
    /* In the file the images after the core are in the order of their ids,
     * whatever order the directory has come to. */
    e = b + 4 + b[3] * 12;
    off = part_past(e - 12);
    for (; e < b + ovl_be32(b + 8); e += 12)
        if (ovl_be16(e) == id) at = e;
        else if (ovl_be16(e) < id) off += (ovl_be32(e + 8) + 3) & ~3UL;
    if (at == NULL) return 0;
    if (gPartAt == 1) gPartAt = part_where();
    if (gPartAt == 0) return 0;
    dst = part_past(to - 12);
    len = ovl_be32(at + 8);
    if ((unsigned long)GetHandleSize(gPart) < dst + len) {
        SetHandleSize(gPart, (Size)(dst + len));
        if ((unsigned long)GetHandleSize(gPart) < dst + len) return 0;
    }
    if (!part_read(gPartAt + (long)off, b + dst, (long)len)) return 0;
    gPartHost->fixup(b + dst, len, (long)(b + dst));
    gPartHost->flush();
    /* Its entry goes after those of the images that are here. */
    for (i = 0; i < 12; i++) t[i] = at[i];
    t[4] = (unsigned char)(dst >> 24);
    t[5] = (unsigned char)(dst >> 16);
    t[6] = (unsigned char)(dst >> 8);
    t[7] = (unsigned char)dst;
    for (; at > to; at--) at[11] = at[-1];
    for (i = 0; i < 12; i++) to[i] = t[i];
    b[1]++;
    PART_MARK((int)id - OVL_ID_CRYPT);
    return 1;
}

/* Every image of a list, each an offset from 128. */
static void part_all(const unsigned char *k, int n)
{
    for (; n > 0; n--) part_load((unsigned)(OVL_ID_CRYPT + *k++));
}
#endif
