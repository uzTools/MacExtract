/*
 * ovl_part.inc.c — the bundle's images made ready: unpacked, relocated, and
 * where memory is short read one by one.
 *
 * With memory enough the bundle is read whole at launch, its decoders packed
 * (tools/overlay/mkbundle.py). This relocates the rest where it is, holds some
 * room after the last image, and unpacks into it a decoder that is asked for
 * before the release: the dialog's count, a peek, a set's parts. No image that
 * can be running moves for that. What the release keeps is unpacked in the
 * room of what it does not (part_settle), so it needs no memory (DECISIONS.md
 * 2026-12-29, *the decoders packed in the bundle*).
 *
 * Where it does not fit, or a dialog took part of it back
 * (part_lend), what is in memory is this image, the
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
/* Held after a whole bundle, for what is unpacked before the release: a
 * reader and the shared images it calls, twice for an envelope's. */
#define PART_GAP    (32L * 1024)
/* tools/overlay/mkbundle.py has both, and holds every image to them: how far
 * past its end an image that is unpacked over its packed bytes needs those to
 * reach, and what of this image's end is no dictionary. */
#define PART_MARGIN    32
#define PART_DICT_LESS 64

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
static short *gPartCut = (short *)1;    /* the loader's gOvlCut */
static Handle gPartOld = (Handle)1; /* the block it moved out of (part_move) */
#define PART_NONE ((Handle)1)
/* What a list the plan asks for drops nothing up to: the plan's own image,
 * which is running and so is here. */
#ifndef PART_FLOOR
#define PART_FLOOR OVL_ID_PLAN
#endif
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

/* An entry's bytes, and its image's once unpacked, aligned as mkbundle.py
 * aligns. */
#define PART_LEN(e) ovl_be16((e) + 10)
#define PART_ALIGN(n) (((unsigned long)(n) + 3) & ~3UL)
static unsigned part_size(const unsigned char *e)
{
    return OVL_PACKED(e) ? ovl_be16(e + 8) : PART_LEN(e);
}

/* The end of an entry's bytes. */
static unsigned long part_past(const unsigned char *e)
{
    return PART_ALIGN(ovl_be32(e + 4) + PART_LEN(e));
}

/* The end of the first `n` images here, or of the directory; and of all. */
static unsigned long part_end(int n)
{
    const unsigned char *b = PART_DIR;
    if (n == 0) return 4 + b[3] * 12UL;
    return part_past(b + 4 + (n - 1) * 12);
}
#define part_used() part_end(PART_HERE)

/* How many images are here up to `id`'s, itself included; 0 without it. */
static int part_upto(unsigned id)
{
    const unsigned char *b = PART_DIR;
    int i;
    for (i = 0; i < b[1]; i++)
        if (b[4 + i * 12 + 1] == id) return i + 1;
    return 0;
}

static void part_copy(const unsigned char *e, unsigned char *ent)
{
    int j;
    for (j = 0; j < 12; j++) ent[j] = e[j];
}

/* The entry of image `id`, into `ent`: PART_ISHERE from the directory in
 * memory, 1 from the file's, or 0. */
#define PART_ISHERE 2
static int part_find(unsigned id, unsigned char *ent)
{
    unsigned char t[96];
    int i = part_upto(id);
    if (i != 0) {
        part_copy(PART_DIR + 4 + (i - 1) * 12, ent);
        return PART_ISHERE;
    }
    if (PART_HERE == PART_ALL) return 0;
    if (gPartAt == 1) gPartAt = part_where();
    if (gPartAt == 0) return 0;
    for (i = 0; i < PART_ALL; i++) {
        const unsigned char *e = t + (i & 7) * 12;
        if ((i & 7) == 0 && !part_read(gPartAt + 4 + i * 12L, t, 96)) return 0;
        if (e[1] != id) continue;
        part_copy(e, ent);
        return 1;
    }
    return 0;
}

/* Whether a listed image is one there is and cannot be run yet, being packed
 * or in the file: its entry, and part_find's answer, if so. */
static int part_lacks(unsigned k, unsigned char *ent)
{
    int in = part_find(OVL_ID_CRYPT + k, ent);
    return in == PART_ISHERE && !OVL_PACKED(ent) ? 0 : in;
}

/* A stream unpacked from `s` to `d`, up to `end` (tools/overlay/ovlpack.c has
 * the format); an offset past `d` goes on back from `dict`, the dictionary's
 * end. In 68000 code because a bit is a shift and its carry, which C has no
 * name for; the C is the same loop, for the host lane, whose qemu half runs
 * this one. */
#if defined(__m68k__)
void part_lz(const unsigned char *s, unsigned char *d, unsigned char *end,
             const unsigned char *dict);
/* The next bit in C and X; the byte in %d0 ends in a 1 that says it is spent. */
#define PART_BIT(l) \
    "\tadd.b %d0,%d0\n\tbne.s " l "\n\tmove.b (%a0)+,%d0\n" \
    "\taddx.b %d0,%d0\n" l ":\n"
__asm__(
    "\t.section .text.part_lz,\"ax\",@progbits\n"
    "\t.even\n"
    "part_lz:\n"
    "\tmovem.l %d2-%d4/%a2-%a4,-(%sp)\n"
    "\tmove.l 28(%sp),%a0\n"            /* s */
    "\tmove.l 32(%sp),%a1\n"            /* d */
    "\tmove.l 36(%sp),%d4\n"            /* end */
    "\tmove.l 40(%sp),%a4\n"            /* dict */
    "\tmove.l %a1,%a2\n"                /* where the image starts */
    "\tmoveq #1,%d2\n"                  /* the offset */
    "\tmoveq #-128,%d0\n"
    ".Llz_next:\n"
    PART_BIT(".Llz_1")
    "\tbcs.s .Llz_new\n"
    "\tbsr.s .Llz_gamma\n"
    "\tsubq.w #1,%d1\n"
    ".Llz_lit:\n"
    "\tmove.b (%a0)+,(%a1)+\n"
    "\tdbra %d1,.Llz_lit\n"
    "\tcmp.l %d4,%a1\n"
    "\tbcc.s .Llz_done\n"
    PART_BIT(".Llz_2")
    "\tbcs.s .Llz_new\n"
    "\tbsr.s .Llz_gamma\n"
    "\tbra.s .Llz_match\n"
    ".Llz_new:\n"
    "\tbsr.s .Llz_gamma\n"
    "\tmoveq #0,%d2\n"
    "\tmove.w %d1,%d2\n"
    "\tsubq.w #1,%d2\n"
    "\tlsl.l #7,%d2\n"
    "\tmoveq #0,%d3\n"
    "\tmoveq #1,%d1\n"
    "\tmove.b (%a0)+,%d3\n"
    "\tlsr.b #1,%d3\n"
    "\tbcs.s .Llz_3\n"
    "\tbsr.s .Llz_more\n"
    ".Llz_3:\n"
    "\tor.b %d3,%d2\n"
    "\taddq.l #1,%d2\n"
    "\taddq.w #1,%d1\n"
    ".Llz_match:\n"
    "\tmove.l %a1,%a3\n"
    "\tsub.l %d2,%a3\n"
    "\tcmp.l %a2,%a3\n"
    "\tbcc.s .Llz_copy\n"
    "\tmove.l %a3,%d3\n"
    "\tsub.l %a2,%d3\n"
    "\tlea (%a4,%d3.l),%a3\n"
    ".Llz_dict:\n"
    "\tmove.b (%a3)+,(%a1)+\n"
    "\tsubq.w #1,%d1\n"
    "\tbeq.s .Llz_end\n"
    "\tcmp.l %a4,%a3\n"
    "\tbcs.s .Llz_dict\n"
    "\tmove.l %a2,%a3\n"
    ".Llz_copy:\n"
    "\tsubq.w #1,%d1\n"
    ".Llz_byte:\n"
    "\tmove.b (%a3)+,(%a1)+\n"
    "\tdbra %d1,.Llz_byte\n"
    ".Llz_end:\n"
    "\tcmp.l %d4,%a1\n"
    "\tbcs.s .Llz_next\n"
    ".Llz_done:\n"
    "\tmovem.l (%sp)+,%d2-%d4/%a2-%a4\n"
    "\trts\n"
    ".Llz_gamma:\n"
    "\tmoveq #1,%d1\n"
    ".Llz_g:\n"
    PART_BIT(".Llz_4")
    "\tbcs.s .Llz_ret\n"
    ".Llz_more:\n"
    PART_BIT(".Llz_5")
    "\taddx.w %d1,%d1\n"
    "\tbra.s .Llz_g\n"
    ".Llz_ret:\n"
    "\trts\n"
    "\t.text\n");
#else
#define PART_BIT() (bits = (bits & 0xFF) << 1, \
                    (void)((bits & 0xFF) || (bits = *s++ << 1 | 1)), \
                    bits & 0x100)
static void part_lz(const unsigned char *s, unsigned char *d,
                    unsigned char *end, const unsigned char *dict)
{
    const unsigned char *p;
    unsigned char *start = d;
    unsigned bits = 0x80, n, c;
    unsigned long off = 1;
    int literal = 0;
    while (d < end) {
        int fresh = PART_BIT() != 0;
        for (n = 1; !PART_BIT(); ) n = n * 2 + (PART_BIT() != 0);
        if (fresh) {
            c = *s++;
            off = ((unsigned long)(n - 1) << 7 | c >> 1) + 1;
            n = 1;
            if (!(c & 1))
                do n = n * 2 + (PART_BIT() != 0); while (!PART_BIT());
            n++;
            literal = 0;
        } else {
            literal = !literal;
            if (literal) {
                do *d++ = *s++; while (--n != 0);
                continue;
            }
        }
        if (off > (unsigned long)(d - start)) {
            p = dict - (off - (unsigned long)(d - start));
            while (n != 0 && p < dict) { *d++ = *p++; n--; }
            p = start;
        } else {
            p = d - off;
        }
        while (n != 0) { *d++ = *p++; n--; }
    }
}
#endif

/* `size` bytes unpacked from `s` to `d`, whose packed bytes may end
 * PART_MARGIN past where these do. The dictionary is this image, which nothing
 * relocates; the host lane's bundle has none. */
static void part_unpack(const unsigned char *s, unsigned char *d, unsigned size)
{
    const unsigned char *first = PART_DIR + 4;
    const unsigned char *dict = PART_DIR + ovl_be32(first + 4);
    if (first[1] == OVL_ID_PIECES) dict += PART_LEN(first) - PART_DICT_LESS;
    part_lz(s, d, d + size, dict);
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

/* An entry's image is at `at` now, `size` bytes that can be run. */
static void part_place(unsigned char *e, unsigned long at, unsigned size)
{
    e[4] = (unsigned char)(at >> 24);
    e[5] = (unsigned char)(at >> 16);
    e[6] = (unsigned char)(at >> 8);
    e[7] = (unsigned char)at;
    e[8] = e[9] = 0;
    e[10] = (unsigned char)(size >> 8);
    e[11] = (unsigned char)size;
}

/* An entry's bytes moved to `at`, an image that can be run relocated again by
 * the difference (mac/ovl_load_eager.c, ovl_pack). */
static void part_shift(unsigned char *e, unsigned long at)
{
    unsigned char *b = PART_DIR;
    unsigned long was = ovl_be32(e + 4);
    unsigned len = PART_LEN(e), full = ovl_be16(e + 8);
    BlockMoveData(b + was, b + at, (Size)len);
    if (full == 0) gPartHost->fixup(b + at, len, (long)at - (long)was);
    part_place(e, at, len);
    e[8] = (unsigned char)(full >> 8);
    e[9] = (unsigned char)full;
}

/* The room held after a whole bundle, if a dialog has some beside it. */
static void part_hold(void)
{
    long room;
    for (room = PART_GAP; room != 0; room -= 8192)
        if (part_grow(part_used() + room, PART_LEAST)) return;
}

/* An image made ready after the last one: unpacked from where it is in
 * memory (`in`, part_find's answer), whose place is then nobody's until the
 * next pack, or read, at the end of its own room if it is to be unpacked. */
static int part_take(const unsigned char *ent, int in)
{
    unsigned long dst = part_used(), at = dst;
    unsigned size = part_size(ent), len = PART_LEN(ent);
    unsigned char *b, *e;
    int j;
    /* To its aligned end: part_settle takes the block's for the last one's. */
    if (in == PART_ISHERE) {
        if (!part_grow(PART_ALIGN(dst + size), 0)) return 0;
        at = ovl_be32(ent + 4);
    } else {
        if (OVL_PACKED(ent)) at = (dst + size + PART_MARGIN - len) & ~1UL;
        if (!part_grow(PART_ALIGN(at + len), 0) ||
            !part_read(gPartAt + (long)ovl_be32(ent + 4), PART_DIR + at,
                       (long)len)) return 0;
    }
    b = PART_DIR;
    if (OVL_PACKED(ent)) part_unpack(b + at, b + dst, size);
    gPartHost->fixup(b + dst, size, (long)(b + dst));
    if (in == PART_ISHERE) {
        for (j = (part_upto(ent[1]) - 1) * 12; j < (b[1] - 1) * 12; j++)
            b[4 + j] = b[16 + j];
        b[1]--;
    }
    /* Its entry goes after those of the images that are here. */
    e = b + 4 + b[1] * 12;
    part_copy(ent, e);
    part_place(e, dst, size);
    b[1]++;
    return 1;
}

/* What is wanted of the images after `floor`, made ready where they are: the
 * others dropped, these moved to the end of the block and unpacked down from
 * there, in order, so that nothing is written over what is not yet read (each
 * is shorter packed). 0, and nothing done, if the block cannot hold them. */
static int part_settle(const unsigned char *k, int n, unsigned floor)
{
    unsigned char *b = PART_DIR, *from = b + 4 + part_upto(floor) * 12;
    unsigned char *past = b + 4 + b[1] * 12, *e, *w;
    unsigned long dst = part_end(part_upto(floor)), need = dst + PART_MARGIN, at;
    int i, pass, count = 0;
    if (from == past) return 0;
    for (pass = 0; pass < 2; pass++) {
        for (e = w = from; e < past; e += 12) {
            for (i = 0; i < n && OVL_ID_CRYPT + k[i] != e[1]; i++) ;
            if (i == n) continue;
            if (pass == 0) { need += PART_ALIGN(part_size(e)); continue; }
            part_copy(e, w);
            w += 12;
            count++;
        }
        if (pass == 0 && !part_grow(need, 0)) return 0;
    }
    b[1] = (unsigned char)(part_upto(floor) + count);
    at = (unsigned long)GetHandleSize(gPart) & ~3UL;
    for (e = w; e > from; ) {
        e -= 12;
        at -= PART_ALIGN(PART_LEN(e));
        part_shift(e, at);
    }
    for (e = from; e < w; e += 12) {
        unsigned size = part_size(e);
        if (OVL_PACKED(e)) {
            part_unpack(b + ovl_be32(e + 4), b + dst, size);
            gPartHost->fixup(b + dst, size, (long)(b + dst));
            part_place(e, dst, size);
        } else {
            part_shift(e, dst);
        }
        dst += PART_ALIGN(size);
    }
    gPartHost->flush();
    return 1;
}

/* The images of a list that cannot be run yet, unpacked or read after those
 * that are here. Where `spare` would not be left, the block is settled for the
 * list, and if that is not enough what is after the image `floor` is dropped
 * and the whole list counted again; a floor of 0 drops nothing. `all`:
 * OVL_WANT_ALL, read nothing if they do not all fit; OVL_WANT_HERE, read
 * nothing. Returns whether all can be run. */
static int part_want(const unsigned char *k, int n, long spare, unsigned floor,
                     int all)
{
    unsigned char ent[12];
    int i, in, ok, settled = 0;
    for (;;) {
        unsigned long size = part_used();
        for (i = 0, ok = 1; i < n; i++) {
            if ((in = part_lacks(k[i], ent)) == 0) continue;
            ok = 0;
            if (in != PART_ISHERE) {
                if (all & OVL_WANT_HERE) return 0;
                size += PART_MARGIN;
            }
            size += PART_ALIGN(part_size(ent));
        }
        if (ok) return ok;
#ifndef UNC_AT_TIGHT   /* probe: as if there were never any to spare */
        if (part_grow(size, spare)) break;
#endif
        if (floor != 0 && !settled) {
            settled = 1;
            if (part_settle(k, n, floor)) continue;
        }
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
        if ((in = part_lacks(k[i], ent)) == 0) continue;
        if (!part_take(ent, in)) {
            PART_MARK(63);
            ok = 0;
        } else if (in != PART_ISHERE) {
            PART_MARK(k[i]);
        }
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

/* An image that was asked for and cannot be run yet (ovl_image_q), with the
 * shared images its entry names (tools/overlay/mkbundle.py). The shell's own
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
    if (!part_find(id, ent)) return 0;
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
    /* What was dropped for the dialog is the dialog's: part_lend stops at its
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
    for (b = PART_DIR, e = b + 4, i = n; i > 0; i--, e += 12) {
        unsigned char *p = b + ovl_be32(e + 4);
        if (!OVL_PACKED(e)) gPartHost->fixup(p, PART_LEN(e), (long)p);
    }
    gPartHost->flush();
    if (n == PART_ALL) part_hold();
}

/* After a dialog: the sniffer, if it comes next, and room held for the images
 * the archive will want, before anything else is allocated above the block. */
static int part_room(int sniff)
{
    unsigned long size = gPartFull, have;
    long most;
    int ok = 1;
    if (PART_HERE == PART_ALL) {
        part_hold();
        return 1;
    }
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

/* The grow zone procedure while a dialog is up. It may fill the heap then, and
 * Standard File and the Dialog Manager answer a refused allocation with a
 * bomb: on a 512Ke under System 6.0.8 with some 10 KB of INITs, or a folder of
 * a few hundred files, "out of memory", "Standard File not present" or a
 * frozen screen (DECISIONS.md 2026-12-28, *the bundle lent to the dialogs*).
 * The Memory Manager calls this before it refuses, and again while that was
 * not enough: first the room held after the last image goes, then the last
 * image each time, in place, down to the destination dialog's, which may be
 * running, or to this one. The bundle's order is what is given up last
 * (tools/overlay/mkbundle.py).
 *
 * Once an image went the bundle is in pieces: its directory counts what is
 * here, and the rest is read as it is wanted (DECISIONS.md 2026-12-29, *no
 * more memory than one image at a time*). Any answer but 0 has the Memory
 * Manager try again (Inside Macintosh II, *Grow Zone Operations*). No A5 is
 * set up: an image has no globals but its own. */
static pascal long part_lend(Size need)
{
    unsigned long end = part_used();
    const unsigned char *e = PART_DIR + 4 + (PART_HERE - 1) * 12;
    (void)need;
    if ((unsigned long)GetHandleSize(gPart) <= end) {
        if (PART_HERE <= 1 || e[1] == OVL_ID_DESTDLG) return 0;
        PART_HERE--;
        *gPartCut = OVL_CUT;
        end = ovl_be32(e + 4);
    }
    SetHandleSize(gPart, (Size)end);
    return (long)end;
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
    /* No image may be lent (part_lend) while the block is worked on. */
    z->gzProc = NULL;
    switch (which) {
    case OVL_PART_FIX:
        gPartCut = (short *)b;
        part_fix((Handle *)a);
        break;
    case OVL_PART_ROOM:
        r = part_room((int)m);
        break;
    case OVL_PART_LEND:
        was = NewGrowZoneUPP(part_lend);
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
                      (m & OVL_WANT_DROP) ? PART_FLOOR : 0,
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
        /* The procedure is in what moved. */
        if (was != NULL && e[1] == OVL_ID_PIECES)
            was = (GrowZoneUPP)((Ptr)was + (*gPart - *gPartOld));
        if (e[1] == OVL_ID_PIECES)
            for (; at < end; at++)
                PART_DIR[at] = (*(unsigned char **)gPartOld)[at];
    }
    z->gzProc = was;
    return r;
}
