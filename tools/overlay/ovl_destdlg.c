/* ovl_destdlg.c — the destination dialog with a New
 * Folder button on every System, looking like System 7.0.1's and Mac OS
 * 9.2's own Save dialogs (DLOG/DITL 140 and 141, mac/macextract_destdlg.r).
 * Standard File before System 7 has no New Folder at all: neither 3.0's nor
 * 6.0.8's PACK 3 calls DirCreate.
 *
 * Shell code in an image, so that none of it is resident while the engine
 * extracts: run from the bundle, which the loader keeps whole and
 * locked until after this dialog, and given back with it (as the sniffer's
 * image is; DECISIONS.md 2026-10-21, *the probes that left with the bundle*).
 * Standard File calls the hook, the filter and the user item back here, all
 * before SFPPutFile returns. What an image may use: inline Toolbox traps
 * only (no glue links), nothing resident by name, no .bss (S, below, is
 * initialised so that it lands in .data).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include <Dialogs.h>
#include <StandardFile.h>
#include <Resources.h>
#include <Files.h>
#include <Icons.h>
#include <Gestalt.h>
#include <LowMem.h>
#include "macextract.h"
#include "../../mac/seg_types.h"
#include "../../mac/macextract_strings.h"

/* Everything this image keeps between calls, initialised so it is .data.
 * The bundle is read again between archives the Finder hands over
 * (ovl_reload), which starts it afresh: the icon is read again then. */
static struct {
    short       inited;         /* 1: always, so the struct is .data */
    short       haveSICN;       /* sicn holds a 16x16 bitmap to copy */
    CIconHandle cicn;           /* Mac OS 9's folder, disposed after the dialog */
    unsigned char sicn[32];
    Boolean     drawn;          /* item 10 has its drawing routine */
    short       step;           /* 0 idle; 1..len typing; then 103; then 101 */
    long        dir;
    unsigned char name[32];
    /* The count (below). */
    OvlDestArgs *a;
    short       lastDisk;       /* the volume k and need are for */
    unsigned char kind;         /* 0 nothing, 1 a total, 2 a lower bound */
    unsigned char co;           /* 0 not started, 1 running, 2 ended */
    unsigned char stop;         /* 1: end at the next callback */
    unsigned char shown;        /* the ended count has been written */
    unsigned char enough;       /* an envelope's entry: the count stops */
    unsigned char paused;       /* the archive's disk is out: no slices */
    unsigned char read;         /* item 1 reads Read */
    unsigned char modseen;      /* an entry named a module */
    unsigned char encseen;      /* an entry said it was encrypted */
    unsigned char counted;      /* a count of cfmt finished, Extract chosen */
    unsigned short mseen;       /* the methods its forks named, a bit each */
    long        cfmt, csize;    /* the archive it counted */
    long        mainSP, coSP;   /* each side's stack while the other runs */
    Ptr         stack;          /* the count's */
    Handle      units;          /* each fork's size in 512-byte units */
    unsigned long n, cap;       /* ... forks in it, room for */
    unsigned long k;            /* the chosen volume's block, in 512s */
    unsigned long need;         /* the forks so far, each rounded to k */
    unsigned long bytes;        /* ... and as they are, in bytes */
    unsigned long freeu;        /* the chosen volume's free space, in 512s */
    unsigned long sliceAt, shownAt;
    /* Item 12's two rows, as drawn: S is .data, carried in the image, so
     * no Str255. 47 characters is more than the item's 231 pixels hold. */
    unsigned char row[2][48];
#ifdef UNC_AT_DESTCOUNT
    unsigned long startAt, endAt, maxSlice, slices;
#endif
} S = { 1 };

/* The count: what the extraction needs, totalled while the dialog is up.
 *
 * The listing is the engine's, which runs a listing from start to end and
 * cannot stop part way, so it runs as a coroutine on a stack of its own:
 * the filter gives it a slice on each null event, and it hands control back
 * at its first callback after the slice is spent. Everything the Toolbox
 * draws is done on the application's stack, between slices; a click on a
 * folder, a drive or New is taken at the end of a slice. Only Extract and
 * Cancel end it, once SFPPutFile has returned.
 *
 * The stack is a block in the heap, below the heap's limit, which the
 * stack sniffer (the VBL task) takes for a stack that has run into the
 * heap: SysError 28, dsStknHeap. The sniffer does nothing while StkLowPt
 * is zero, so a slice zeroes it and puts it back. Source: the Macintosh
 * Plus ROM (v3), its VBL handler at $1B28: `move.l $110,d0; beq` past the
 * test, then `cmpa.l (ApplZone),sp`, then `moveq #28,d0; _SysError`
 * (disassembled 2026-12-11); StkLowPt $110 and Ticks $16A,
 * reference/sumacc/ws/tlasm/sysequ and the same ROM's `addq.l #1,$16A`. */
#define LM_STKLOWPT  (*(volatile long *)0x110L)
#define LM_TICKS     (*(volatile unsigned long *)0x16AL)
#define COUNT_STACK  8192L      /* the count's stack */
/* The count takes only what is free, and leaves this: an allocation refused
 * would have the bundle's tail given to it (mac/ovl_part.inc.c, part_lend),
 * and with it the reader that is counting. */
#define COUNT_FITS(n) (MaxBlock() >= (long)(n) + 512)
#define COUNT_SLICE  3UL        /* ticks of counting per null event */
#define COUNT_SHOW   20UL       /* ticks between redraws of the total */

/* co_swap(save, to): the callee-saved registers onto this stack, this
 * stack's pointer into *save, then the other stack's registers off `to`,
 * returning on it. The 68000 ABI's callee-saved set: d2-d7, a2-a6. */
void co_swap(long *save, long to);
__asm__(
    "\t.section .text.co_swap,\"ax\",@progbits\n"
    "\t.even\n"
    "co_swap:\n"
    "\tmove.l 4(%sp),%a0\n"
    "\tmove.l 8(%sp),%d0\n"
    "\tmovem.l %d2-%d7/%a2-%a6,-(%sp)\n"
    "\tmove.l %sp,(%a0)\n"
    "\tmove.l %d0,%sp\n"
    "\tmovem.l (%sp)+,%d2-%d7/%a2-%a6\n"
    "\trts\n"
    "\t.text\n");

static void PutStr(unsigned char *d, const char *s)
{
    while (*s && d[0] < 250) d[++d[0]] = (unsigned char)*s++;
}
static void PutNum(unsigned char *d, unsigned long n)
{
    Str255 t;
    short i;
    NumToString((long)n, t);
    for (i = 1; i <= t[0]; i++) d[++d[0]] = t[i];
}
static void PutSize(unsigned char *d, unsigned long u)
{
    if (u < 2048) {                   /* under 1 MB: whole kilobytes */
        PutNum(d, u >> 1);
        PutStr(d, S_DEST_K);
    } else {
        unsigned long mb = u >> 11;
        PutNum(d, mb);
        if (mb < 100) {
            unsigned long rem = u & 2047;   /* the tenth: rem * 10 >> 11 */
            d[++d[0]] = '.';
            d[++d[0]] = (unsigned char)('0' + (((rem << 3) + (rem << 1)) >> 11));
        }
        PutStr(d, S_DEST_MB);
    }
}
/* u rounded up to a multiple of k (both in 512-byte units): shift and
 * subtract, since a long divide would need libgcc. */
static unsigned long RoundUp(unsigned long u, unsigned long k)
{
    unsigned long d = k, q = 0, bit = 1, r = u;
    if (k < 2) return u;
    if ((k & (k - 1)) == 0) return (u + k - 1) & ~(k - 1);
    while (d < 0x80000000UL && (d << 1) <= r) { d <<= 1; bit <<= 1; }
    while (bit) {
        if (r >= d) { r -= d; q += bit; }
        d >>= 1;
        bit >>= 1;
    }
    if (r) q++;
    return q * k;
}

/* The chosen volume's block and free space, and the forks so far rounded
 * to that block: on the application's stack, between slices. */
static void TakeVolume(void)
{
    HParamBlockRec pb;
    unsigned long i;
    S.lastDisk = LMGetSFSaveDisk();
    pb.volumeParam.ioCompletion = NULL;
    pb.volumeParam.ioNamePtr = NULL;
    pb.volumeParam.ioVRefNum = -S.lastDisk;
    pb.volumeParam.ioVolIndex = 0;
    S.k = 1;
    S.freeu = 0;
    /* PBHGetVInfo: PBGetVInfo answers no more than 31,744 free blocks,
     * half of a 32 MB disk's. The block is a long, 83,456 bytes on a 5 GB
     * volume (both measured on Mac OS 9.2.2, DECISIONS.md 2026-12-27, *the
     * free space that stopped at 31,744 blocks*). */
    if (PBHGetVInfoSync(&pb) == noErr) {
        S.k = (unsigned long)pb.volumeParam.ioVAlBlkSiz >> 9;
        /* free blocks (16 bits) x block size in 512s (16 bits): one MULU */
        S.freeu = (unsigned long)(unsigned short)pb.volumeParam.ioVFrBlk *
                  (unsigned long)(unsigned short)S.k;
    }
    S.need = 0;
    for (i = 0; i < S.n; i++)
        S.need += RoundUp(((const unsigned long *)*S.units)[i], S.k);
}

/* Item 12, a user item of two rows, drawn here both when its words change
 * and on an update: the total, then the free space. A row is drawn only
 * from its first character that changed: the characters before it are
 * left as they are, the rest drawn over what was there in srcCopy, and
 * only what is left of the row past the new words erased, so a total that
 * grows is never blanked first. Static text erased its whole box and drew
 * again three times a second, which flickered (measured 2026-12-11: two
 * frames of a blank line in seventeen). A row is never wider than the
 * item, whose right edge is short of the buttons, so nothing wraps. */
static void DrawRow(DialogPtr dlg, short n, short from)
{
    const unsigned char *t = S.row[n];
    short ty, h, x;
    Handle ih;
    Rect r, e;
    FontInfo fi;
    Point pen;
    GetDialogItem(dlg, 12, &ty, &ih, &r);
    GetFontInfo(&fi);
    h = fi.ascent + fi.descent + fi.leading;
    r.top += n * h;
    if (from > t[0] + 1) from = t[0] + 1;
    x = r.left + TextWidth((Ptr)t, 1, from - 1);
    TextMode(srcCopy);
    MoveTo(x, r.top + fi.ascent);
    DrawText((Ptr)t, from, t[0] + 1 - from);
    TextMode(srcOr);
    GetPen(&pen);
    SetRect(&e, pen.h, r.top, r.right, r.top + h);
    if (e.left < e.right) EraseRect(&e);
}
static pascal void SizeLineItem(DialogPtr d, short item)
{
    (void)item;
    DrawRow(d, 0, 1);
    DrawRow(d, 1, 1);
}
/* A row's new words: drawn from the first character that differs, and not
 * at all when none does. */
static void SetRow(DialogPtr dlg, short n, const unsigned char *t)
{
    unsigned char *o = S.row[n];
    short i = 1;
    if (t[0] > 47) return;      /* never: the longest row is ~32 */
    while (i <= t[0] && i <= o[0] && t[i] == o[i]) i++;
    if (i > t[0] && t[0] == o[0]) return;
    BlockMoveData(t, o, t[0] + 1);
    DrawRow(dlg, n, i);
}

/* Item 12's words. Row 0: what the files hold and, in parentheses, what
 * they take on the chosen disk, every fork rounded to its blocks: "Size:
 * 816 K (938 K on disk)", growing while it counts; the longest, 99.9 MB
 * twice, is 204 of the row's 231 pixels. Row 1: the chosen volume's free
 * space, "Too big: only 785 K free." when the size on disk is more. With
 * nothing to count, the free space alone, on row 0. */
static void WriteSizeLine(DialogPtr dlg)
{
    Str255 t, f;
    GrafPtr save;
    Boolean big;
    if (LMGetSFSaveDisk() != S.lastDisk) TakeVolume();
    big = S.kind != 0 && S.need > S.freeu;   /* the volume just taken */
    t[0] = f[0] = 0;
    if (big) PutStr(f, S_DEST_TOOBIG);
    PutSize(f, S.freeu);
    PutStr(f, S_DEST_FREE);
    if (S.kind == 0) {
        BlockMoveData(f, t, f[0] + 1);
        f[0] = 0;
    } else {
        PutStr(t, S_DEST_SIZE);
        PutSize(t, (S.bytes >> 9) + ((S.bytes & 511) != 0));
        PutStr(t, " (");
        PutSize(t, S.need);
        PutStr(t, S_DEST_ONDISK ")");
    }
#ifdef UNC_AT_DESTCOUNT
    /* The probe build's figures, after the free space: the longest slice,
     * the slices, the count's ticks, the stack it used. Not after "Too
     * big", which they would carry past the row into the buttons. */
    if (!big) {
    PutStr(f, " [");
    PutNum(f, S.maxSlice);
    PutStr(f, " ");
    PutNum(f, S.slices);
    PutStr(f, " ");
    PutNum(f, (S.co == 2 ? S.endAt : LM_TICKS) - S.startAt);
    if (S.stack) {
        long u = 0;
        while (u < COUNT_STACK && S.stack[u] == (char)0x5A) u++;
        PutStr(f, " ");
        PutNum(f, (unsigned long)(COUNT_STACK - u));
    }
    PutStr(f, "]");
    }
#endif
    GetPort(&save);
    SetPort((GrafPtr)dlg);
    SetRow(dlg, 0, t);
    SetRow(dlg, 1, f);
    SetPort(save);
    S.shownAt = LM_TICKS;
}

/* The count's side: one fork into the total. */
static void CountFork(uint32_t bytes)
{
    unsigned long u;
    if (bytes == 0 || S.kind == 0) return;
    S.bytes += bytes;
    if (S.n >= S.cap) {
        if (COUNT_FITS((S.cap + 128) * 4)) {
            if (!S.units) S.units = NewHandle(0);
            if (S.units) SetHandleSize(S.units, (long)(S.cap + 128) * 4);
        } else
            S.kind = 0;
        if (S.kind == 0 || !S.units || MemError() != noErr) {
            S.kind = 0;
            return;
        }
        S.cap += 128;
    }
    u = (bytes >> 9) + ((bytes & 511) != 0);
    ((unsigned long *)*S.units)[S.n++] = u;
    S.need += RoundUp(u, S.k);
}
/* At every callback: back to the dialog once the slice is spent; 0 once
 * the count is to end. */
static int CountBreathe(void)
{
    if (S.stop) return 0;
    if (LM_TICKS - S.sliceAt >= COUNT_SLICE)
        co_swap(&S.coSP, S.mainSP);
    return !S.stop;
}
static int cs_begin(void *c, const UncEntryInfo *i)
{
    (void)c;
    if (!i->is_dir) {
        S.mseen |= (unsigned short)((1u << (i->method_data & 15)) |
                                    (1u << (i->method_rsrc & 15)));
        if (i->module_kind != UNC_MODULE_NONE) S.modseen = 1;
        if ((i->method_data | i->method_rsrc) & 0x90) S.encseen = 1;
        if (i->data_size == UNC_SIZE_UNKNOWN || i->rsrc_size == UNC_SIZE_UNKNOWN)
            S.kind = 0;
        CountFork(i->data_size);
        CountFork(i->rsrc_size);
    }
    if (S.kind == 0) return -1;
    /* An envelope's total is a lower bound, what its own entries hold
     * before the next layer is opened: its first says it. Listing the rest
     * decodes the whole of it (a 306 KB .hqx is 26 s on a Mac Plus) to say
     * no more, the total standing still the while. */
    if (S.kind == 2) {
        S.enough = 1;
        return -1;
    }
    return CountBreathe() ? 1 : -1;     /* 1: skipped, nothing decoded */
}
static int cs_tick(void *c, uint32_t done, uint32_t total)
{
    (void)c; (void)done; (void)total;
    return CountBreathe();
}
static int cs_write(void *c, UncFork f, const void *b, int32_t n)
{
    (void)c; (void)f; (void)b; (void)n;
    return 0;
}
static int cs_end(void *c, int st)
{
    (void)c; (void)st;
    return 0;
}
/* The count's reads, asynchronous: each is started with PBReadAsync and
 * the dialog given control back until it is done, so the total is drawn
 * and clicks are answered while the disk seeks, not after. What overlaps
 * is the driver's: a SCSI disk on a Mac Plus completes the call before it
 * returns, and nothing is yielded; the Sony driver's stepping and motor
 * waits are expected to run under interrupts, its byte transfer not
 * (hypothesis; Mini vMac's disks answer at once, so only a real floppy
 * measures it). An Eject or a folder Standard File reads waits behind the
 * one read in flight, the File Manager taking calls in order. The block
 * stays on this stack until the read is done, even when the count is to
 * end. Otherwise the shell's fio_read, uncached (mac/macextract_mac.c):
 * nothing read is the end only on eofErr. */
static int32_t cs_read(void *ctx, void *buf, int32_t len)
{
    FileIO *f = (FileIO *)ctx;
    ParamBlockRec pb;
    volatile short *res = &pb.ioParam.ioResult;
    uint32_t avail = f->size - f->pos;
    long cnt;
    if (len <= 0 || avail == 0) return 0;
    pb.ioParam.ioCompletion = NULL;
    pb.ioParam.ioRefNum = f->refNum;
    pb.ioParam.ioBuffer = (Ptr)buf;
    pb.ioParam.ioReqCount = (uint32_t)len < avail ? len : (long)avail;
    pb.ioParam.ioPosMode = fsFromStart;
    pb.ioParam.ioPosOffset = (long)f->pos;
    PBReadAsync(&pb);
    while (*res > 0)
        if (!S.stop) co_swap(&S.coSP, S.mainSP);
    cnt = pb.ioParam.ioActCount;
    if (cnt < 0) cnt = 0;
    f->pos += (uint32_t)cnt;
    if (cnt == 0 && *res != eofErr) return -1;
    return (int32_t)cnt;
}

static void *cs_alloc(void *ctx, uint32_t size)
{
    return COUNT_FITS(size) ? S.a->alloc(ctx, size) : NULL;
}

/* The listing: the archive read from its start through a FileIO of the
 * count's own, the engine allocating through the application's allocator
 * with a budget of its own, as an extraction's is taken. */
static int32_t CountList(UncSink *sk, UncProgress *pg)
{
    const SegSetupFns *f = (const SegSetupFns *)S.a->fns;
    FileIO fio;
    UncIO io;
    MacAlloc ma;
    UncAlloc al;
    UncOptions opt;
    long keepShort = *S.a->shortBy;
    int32_t z;
    unsigned short i;
    fio.refNum = S.a->ref;
    fio.size = (uint32_t)S.a->size;
    fio.pos = 0;
    io.ctx = &fio;
    io.read = cs_read;
    io.seek = f->fio_seek;
    io.tell = f->fio_tell;
    io.size = f->fio_size;
    ma.budget = ma.initial = ma.lowmark = 0;
    ma.taken = 0;
    al.ctx = &ma;
    al.alloc = cs_alloc;
    al.free = S.a->free;
    for (i = 0; i < sizeof opt; i++) ((char *)&opt)[i] = 0;
    opt.list_only = 1;
    if (f->unc_format_is_envelope((UncFormat)S.a->fmt)) S.kind = 2;
    z = f->unc_extract_as((UncFormat)S.a->fmt, &io, sk, &al, pg, &opt);
    *S.a->shortBy = keepShort;
    return z;
}

/* The count's stack starts here (CountStart) and never returns from it. */
static void CountMain(void)
{
    UncSink sk;
    UncProgress pg;
    int32_t z;
    sk.ctx = NULL;
    sk.begin_entry = cs_begin;
    sk.write = cs_write;
    sk.end_entry = cs_end;
    sk.comment = NULL;
    sk.set_info = NULL;
    sk.reopen = NULL;
    pg.ctx = NULL;
    pg.tick = cs_tick;
    z = CountList(&sk, &pg);
    if ((z != UNC_OK && !S.enough) || S.n == 0) S.kind = 0;
    S.co = 2;
#ifdef UNC_AT_DESTCOUNT
    S.endAt = LM_TICKS;
#endif
    for (;;) co_swap(&S.coSP, S.mainSP);
}

/* The application's side. A stack whose first co_swap pops eleven zeroed
 * registers but A5, the resident engine's globals, and returns into
 * CountMain. */
static void CountStart(void)
{
    long *sp;
    long a5;
    short i;
    S.co = 2;                   /* unless the stack is had */
    S.stack = COUNT_FITS(COUNT_STACK) ? NewPtr(COUNT_STACK) : NULL;
    if (!S.stack) {
        S.kind = 0;
        return;
    }
#ifdef UNC_AT_DESTCOUNT
    for (i = 0; i < COUNT_STACK; i++) S.stack[i] = 0x5A;
    S.startAt = LM_TICKS;
#endif
    __asm__ volatile ("move.l %%a5,%0" : "=d" (a5));
    sp = (long *)(S.stack + COUNT_STACK);
    *--sp = 0;                  /* CountMain's return address: none */
    *--sp = (long)CountMain;    /* where co_swap's rts lands */
    for (i = 0; i < 11; i++) *--sp = 0;
    sp[9] = a5;                 /* d2-d7, a2-a4, then a5, a6 */
    S.coSP = (long)sp;
    S.co = 1;
}
static void CountSlice(void)
{
    long low = LM_STKLOWPT;
    LM_STKLOWPT = 0;
    S.sliceAt = LM_TICKS;
    co_swap(&S.mainSP, S.coSP);
    LM_STKLOWPT = low;
#ifdef UNC_AT_DESTCOUNT
    if (LM_TICKS - S.sliceAt > S.maxSlice) S.maxSlice = LM_TICKS - S.sliceAt;
    S.slices++;
#endif
}
/* The archive's volume is in a drive: a count that read an ejected one
 * would put up the System's disk-swap alert over the dialog, on a one-drive
 * Mac whose user has just taken the archive's floppy out to put the
 * destination's in. ioVDrvInfo is the drive, 0 once the volume is offline
 * (Inside Macintosh IV, the File Manager's PBHGetVInfo and the VCB's
 * vcbDrvNum). */
static Boolean ArchiveOnline(void)
{
    HParamBlockRec pb;
    pb.volumeParam.ioCompletion = NULL;
    pb.volumeParam.ioNamePtr = NULL;
    pb.volumeParam.ioVRefNum = S.a->avol;
    pb.volumeParam.ioVolIndex = 0;
    pb.volumeParam.ioVDrvInfo = 1;  /* a 64K ROM's MFS call does not set it */
    return PBHGetVInfoSync(&pb) == noErr && pb.volumeParam.ioVDrvInfo != 0;
}
/* The dialog took the bundle's tail, and with it the reader: a count that
 * was running cannot go on, nor unwind. What it had allocated but its stack
 * stays allocated. */
static void CountLost(void)
{
    if (S.co != 2) S.kind = 0;
    S.co = 2;
}
/* On each null event: start, or give the count a slice while its archive
 * is online; the total is written every COUNT_SHOW ticks while it runs,
 * and once when it ends. */
static void CountIdle(DialogPtr d)
{
    if (*S.a->cut > 1) CountLost();
    if (S.co == 0) {
        if (S.kind) CountStart();
        else S.co = 2;          /* nothing to count: written once */
    }
    if (S.co == 1) {
        S.paused = !ArchiveOnline();
        if (!S.paused) CountSlice();
    }
    if (S.co == 2 && S.stack) {     /* the dialog may want it */
        DisposePtr(S.stack);
        S.stack = NULL;
    }
    if (S.co == 2 ? !S.shown : LM_TICKS - S.shownAt >= COUNT_SHOW) {
        if (S.co == 2) S.shown = 1;
        WriteSizeLine(d);
    }
}
/* After the dialog: a count still running ends at its next callback, the
 * engine unwinding as from any abort, and gives its memory back. */
static void CountEnd(void)
{
    if (*S.a->cut > 1) CountLost();
    S.stop = 1;
    while (S.co == 1) CountSlice();
    if (S.stack) { DisposePtr(S.stack); S.stack = NULL; }
    if (S.units) { DisposeHandle(S.units); S.units = NULL; }
}

/* QuickDraw's gray, which an image cannot reach as qd.gray. Aligned: a
 * Pattern is eight bytes, so GCC may place it at an odd offset, and the
 * 68000 ROM's PenPat copies it with `move.l (a1)+` — an address error on
 * a Mac Plus as this dialog first draws (DECISIONS.md 2026-11-14, *the gray
 * at an odd address*). */
static const Pattern kGray __attribute__((aligned(2))) =
    { { 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55, 0xAA, 0x55 } };

/* Gestalt, guarded: there is no Gestalt trap on a 64K ROM or before System
 * 6.0.4. The same guard as ZoneProbe's. */
static Boolean GestaltOK(long selector, long *resp)
{
    *resp = 0;
    if (*(const short *)0x028EL <= 0) return false;          /* ROM85 */
    if (GetOSTrapAddress(0xA1AD) == GetToolTrapAddress(_Unimplemented))
        return false;
    return Gestalt(selector, resp) == noErr;
}

/* The folder on the New button, chosen as Apple's own button chooses on the
 * two Systems that have one (read out of each System and Finder file, and
 * matched pixel for pixel on screen):
 *   cicn -6046, in Mac OS 9.2's System file and not in 7.0.1's, 6.0.8's or
 *     3.0's: Mac OS 9's button draws it. Needs Color QuickDraw ('qd  ' >=
 *     0x100); System 7 on a Mac Plus has neither;
 *   else ics# -3999, its black-and-white bits copied: System 7.0.1's
 *     button (which answers no Gestalt('icon'), measured);
 *   else the Finder's SICN 128, first icon, copied: Systems 3.0 and 6.0.8
 *     have no button to copy and no small icon in the System file.
 * Read at launch, while the startup disk, which holds the Finder, is in. */
static void LoadFolderIcon(void)
{
    long r;
    short cur, ref;
    Handle h;
    if (S.cicn || S.haveSICN) return;
    if (GestaltOK('qd  ', &r) && r >= 0x100
            && (S.cicn = GetCIcon(-6046)) != NULL)
        return;
    h = GetResource('ics#', -3999);
    if (h && GetHandleSize(h) >= 32) {
        BlockMoveData(*h, S.sicn, 32);
        S.haveSICN = 1;
        return;
    }
    if (*(const short *)0x028EL <= 0) return;   /* ROM85: no OpenRFPerm */
    cur = CurResFile();
    /* Opened, a resource file's preloaded resources are read: the Finder's
     * are its code, about 78 KB of a System 6.0.8 floppy for this 32-byte
     * icon (traced on mv-1M-1d, DECISIONS.md 2026-12-12, *the Finder read
     * for its icon*). */
    SetResLoad(false);
    ref = OpenRFPerm(LMGetFinderName(), LMGetBootDrive(), fsRdPerm);
    SetResLoad(true);
    if (ref == -1) return;
    h = Get1Resource('SICN', 128);
    if (h && GetHandleSize(h) >= 32) {
        BlockMoveData(*h, S.sicn, 32);
        S.haveSICN = 1;
    }
    /* Never close a file this application was already using: with another
     * shell than the Finder, FinderName can name this application. */
    if (ref != LMGetSysMap() && ref != LMGetCurApRefNum())
        CloseResFile(ref);
    UseResFile(cur);
}

/* Item 10: New's word and folder, and the divider below it, drawn once per
 * repaint, as Apple's button is drawn rather than titled. Every position
 * is measured off Apple's own dialogs. Not drawn from the hook: Mac OS 9
 * smooths text, and smoothed text drawn over itself pass after pass lost
 * its grey edges. */
static void DrawNewButton(DialogPtr d)
{
    GrafPtr save;
    Rect r;
    /* The word at a fixed pen, not centred. Apple's ink starts 14 px in on
     * System 7.0.1 and 15 on Mac OS 9.2, and both fonts put ink one pixel
     * after the pen, so the pen differs by one, told apart by the icon.
     * Mac OS 9 smooths against the port's background colour, not the
     * pixels under the text: it gets the button face, grey 221. */
    RGBColor face = { 0xDDDD, 0xDDDD, 0xDDDD }, was;
    GetPort(&save);
    SetPort((GrafPtr)d);
    if (S.cicn) {
        GetBackColor(&was);
        RGBBackColor(&face);
    }
    MoveTo(S.cicn ? 266 : 265, 102);
    DrawString("\p" S_NF_NEW);
    if (S.cicn) {
        RGBBackColor(&was);
        SetRect(&r, 298, 90, 314, 106);
        PlotCIcon(&r, S.cicn);
    } else if (S.haveSICN) {
        BitMap bm;
        bm.baseAddr = (Ptr)S.sicn;
        bm.rowBytes = 2;
        SetRect(&bm.bounds, 0, 0, 16, 16);
        SetRect(&r, 304, 88, 320, 104);
        CopyBits(&bm, &((GrafPtr)d)->portBits, &bm.bounds, &r, srcOr, NULL);
    }
    /* System 7.0.1's divider: one row, every other pixel. */
    PenPat(&kGray);
    MoveTo(251, 119);
    LineTo(333, 119);
    PenNormal();
    SetPort(save);
}

static pascal void NewButtonItem(DialogPtr d, short item)
{
    (void)item;
    DrawNewButton(d);
}

/* Create's ring where the Dialog Manager draws none (before System 7):
 * three pixels wide, four outside the button, corners of 16 — the ring
 * System 7.0.1 draws itself, compared on screen pixel for pixel. */
static pascal void RingItem(DialogPtr d, short item)
{
    short t;
    Handle h;
    Rect r;
    (void)item;
    GetDialogItem(d, 1, &t, &h, &r);
    InsetRect(&r, -4, -4);
    PenSize(3, 3);
    FrameRoundRect(&r, 16, 16);
    PenNormal();
}

/* The New Folder window, System 7's own layout (DITL 141). */
static int AskFolderName(Str255 name)
{
    DialogPtr d;
    short hit, type;
    Handle h;
    Rect r;
    d = GetNewDialog(141, NULL, (WindowPtr)-1);
    if (!d) return 0;
    /* Create is the default: from System 7 on, the Dialog Manager is told
     * so and draws the System's own ring around it. */
    {   long v;
        if (GestaltOK('sysv', &v) && v >= 0x0700) SetDialogDefaultItem(d, 1);
        else
        {   GetDialogItem(d, 5, &type, &h, &r);
            SetDialogItem(d, 5, type, (Handle)NewUserItemUPP(RingItem), &r); } }
    SelectDialogItemText(d, 3, 0, 32767);
    do ModalDialog(NULL, &hit); while (hit != 1 && hit != 2);
    GetDialogItem(d, 3, &type, &h, &r);
    GetDialogItemText(h, name);
    DisposeDialog(d);
    return hit == 1 && name[0] > 0;
}

/* Creating the folder, then moving Standard File into it, on every System
 * in the same order, through pseudo-items Standard File has had since
 * System 3.0 (its PACK 3 and 6.0.8's, disassembled):
 *   101, then 4096 + each character, then 103: reread the list, which now
 *   shows the folder; type-select it; open the selection. This moves 3.0
 *   and 6.0.8, and System 3.0's 101 rereads from its own copy of the
 *   directory, never from CurDirStore;
 *   then CurDirStore = the folder and 101 again: what moves Mac OS 9.2,
 *   whose Save dialog does not type-select from a hook and ignores a 103
 *   with nothing selected. A no-op on 3.0 and 6.0.8.
 * Neither 3.0's nor 6.0.8's 103 checks that a row is selected, so it is
 * sent only once the folder is known to be in the list. */
static pascal short DestHook(short item, DialogPtr dlg)
{
    Str255 name;
    HParamBlockRec pb;
    if (!S.drawn) {
        short t;
        Handle h;
        Rect r;
        GrafPtr save;
        GetDialogItem(dlg, 10, &t, &h, &r);
        SetDialogItem(dlg, 10, t, (Handle)NewUserItemUPP(NewButtonItem), &r);
        GetDialogItem(dlg, 12, &t, &h, &r);
        SetDialogItem(dlg, 12, t, (Handle)NewUserItemUPP(SizeLineItem), &r);
        GetPort(&save);
        SetPort((GrafPtr)dlg);
        InvalRect(&r);
        SetPort(save);
        S.drawn = true;
    }
    if (LMGetSFSaveDisk() != S.lastDisk) WriteSizeLine(dlg);
    if (S.step) {
        short n = S.step++;
        if (n <= S.name[0]) return 0x1000 + S.name[n];
        if (n == S.name[0] + 1) return sfHookOpenFolder;
        S.step = 0;
        LMSetCurDirStore(S.dir);
        return sfHookRebuildList;
    }
    if (item != 9 || !AskFolderName(name)) return item;
    if (name[0] > 31) name[0] = 31;
    /* DirCreate; HFileParam.ioDirID carries the parent in and the new
     * directory out. The resident MyDirCreate, which an image cannot name. */
    pb.fileParam.ioCompletion = NULL;
    pb.fileParam.ioNamePtr = name;
    pb.fileParam.ioVRefNum = -LMGetSFSaveDisk();
    pb.fileParam.ioDirID = LMGetCurDirStore();
    if (PBDirCreateSync(&pb) != noErr) {
        SysBeep(1);             /* a name already taken only beeps */
        return item;
    }
    S.dir = pb.fileParam.ioDirID;
    BlockMoveData(name, S.name, name[0] + 1);
    S.step = 1;
    return sfHookRebuildList;
}

/* Item 1 reads Read while Option is down, and Extract again when it comes
 * up (the maintainer, 2026-12-13). No event says that a modifier went
 * down or up, but every event Standard File hands the filter, null ones
 * included, carries the keys held when it was posted, so the title follows
 * them; it is set only when it differs, and only from one of these two
 * words to the other, so a title Standard File gives the button itself is
 * left alone. What the dialog was ended with is the word the button
 * showed, not the ending event's keys: decided by those, an Option-Return
 * extracted under System 7.0.1 (2026-12-13; that Standard File handles
 * Return before the filter sees it is a hypothesis). */
static Boolean PSame(const unsigned char *a, const unsigned char *b)
{
    short i;
    for (i = 0; i <= a[0]; i++)
        if (a[i] != b[i]) return false;
    return true;
}

static void ReadTitle(DialogPtr d, Boolean opt)
{
    static const unsigned char kRead[] = "\p" S_DEST_READ;
    static const unsigned char kExtract[] = "\p" S_DEST_EXTRACT;
    const unsigned char *to = opt ? kRead : kExtract;
    short t;
    Handle h;
    Rect r;
    Str255 now;
    GetDialogItem(d, 1, &t, &h, &r);
    GetControlTitle((ControlHandle)h, now);
    if (PSame(now, opt ? kExtract : kRead))
        SetControlTitle((ControlHandle)h, to);
    else if (!PSame(now, to))
        return;
    S.read = opt;
}

/* A press on New is tracked here so the word and folder are drawn again
 * after it: Mac OS 8 and 9 repaint a pressed button outside any update.
 * Cmd-N presses it too. */
static pascal Boolean DestFilter(DialogPtr d, EventRecord *e, short *item)
{
    ReadTitle(d, (e->modifiers & optionKey) != 0);
    if (e->what == mouseDown) {
        short t;
        Handle h;
        Rect r;
        Point p = e->where;
        GrafPtr save;
        GetPort(&save);
        SetPort((GrafPtr)d);
        GlobalToLocal(&p);
        GetDialogItem(d, 9, &t, &h, &r);
        if (PtInRect(p, &r)) {
            short part = TrackControl((ControlHandle)h, p, NULL);
            DrawNewButton(d);
            SetPort(save);
            if (part) {
                *item = 9;
                return true;
            }
            e->what = nullEvent;
            return false;
        }
        SetPort(save);
    }
    if (e->what == keyDown && (e->modifiers & cmdKey)
            && ((e->message & charCodeMask) | 0x20) == 'n') {
        *item = 9;
        return true;
    }
    if (e->what == nullEvent) CountIdle(d);
    return false;
}

/* The prompt is the layout's item 11: Standard File writes this call's
 * into item 3, parked off-screen. */
/* Standard File's pieces in the System file, held from launch to the
 * dialog. Opened from the Finder, no Open dialog has loaded them, and on one
 * floppy drive the System disk is out by the time the dialog opens: it was
 * asked for to read them, the archive's disk went out, and the dialog opened
 * on the System disk with nothing to count. At launch the System disk is in
 * for the Toolbox anyway. Measured on mv-1M-1d, System 6.0.8, the reads
 * traced (DECISIONS.md 2026-12-12, *the dialog that asked for the System*).
 * Only a resource its file marks purgeable is touched, so nothing the System
 * keeps is made purgeable; read again with resources not loaded, so the
 * release reads nothing. */
static void HoldSF(int hold)
{
    static const ResType t[5] = { 'PACK', 'PACK', 'CDEF', 'CDEF', 'PAT ' };
    static const short id[5] = { 3, 0, 0, 1, 17 };
    int i;
    if (!hold) SetResLoad(false);
    for (i = 0; i < 5; i++) {
        Handle h = GetResource(t[i], id[i]);
        if (h && *h && (GetResAttrs(h) & resPurgeable)) {
            if (hold) HNoPurge(h);
            else HPurge(h);
        }
    }
    SetResLoad(true);
}

static int32_t Ask(OvlDestArgs *a)
{
    SFReply dest;
    Point where;
    where.v = a->v;
    where.h = a->h;
    LoadFolderIcon();           /* a no-op unless a reload started S afresh */
    S.drawn = false;
    S.step = 0;
    S.a = a;
    S.lastDisk = 0;
    S.kind = *a->cut > 1 ? 0 : a->kind;     /* no reader here to count with */
    S.co = S.stop = S.shown = S.enough = S.paused = S.read = 0;
    S.modseen = S.encseen = S.counted = 0;
    S.mseen = 0;
    S.n = S.cap = 0;
    S.bytes = 0;
    S.shownAt = 0;
    S.row[0][0] = S.row[1][0] = 0;
#ifdef UNC_AT_DESTCOUNT
    S.maxSlice = S.slices = S.startAt = S.endAt = 0;
#endif
    SFPPutFile(where, "\p", "\p" S_SF_DEST_NAME, NewDlgHookUPP(DestHook),
               &dest, 140, NewModalFilterUPP(DestFilter));
    CountEnd();
    /* Cancelled, the Open dialog may come back and this one after it: the
     * folder icon and Standard File's pieces are kept, not read again from
     * the startup disk. */
    if (!dest.good) return 0;
    /* A count that walked every header says which methods the archive
     * uses, for the release that follows (OVL_DEST_METHODS). */
    if (S.kind == 1 && S.co == 2) {
        S.counted = 1;
        S.cfmt = a->fmt;
        S.csize = a->size;
    }
    HoldSF(0);
    if (S.cicn) {               /* heap the engine's budget would lose */
        DisposeCIcon(S.cicn);
        S.cicn = NULL;
    }
    S.haveSICN = 0;
    a->vol = dest.vRefNum;
    a->read = S.read;
    return 1;
}

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)host;
    (void)b;
    switch (which) {
    case OVL_SELFTEST:
        return 0x4F4B;
    case OVL_DEST_LOADICON:
        LoadFolderIcon();
        HoldSF(1);
        return 0;
    case OVL_DEST_RELEASE:
        HoldSF(0);
        return 0;
    case OVL_DEST_ASK:
        return Ask((OvlDestArgs *)a);
    case OVL_DEST_METHODS: {
        /* Asked once, by the release plan, for the archive just counted:
         * the fork methods its headers named, 0x10000 for a module and
         * 0x20000 for an entry that said it was encrypted; -1 for any other
         * archive or a count that did not finish. */
        const OvlArgs *g = (const OvlArgs *)a;
        const UncIO *io = (const UncIO *)g->in;
        int32_t m;
        if (!S.counted || (long)g->len != S.cfmt ||
            (long)io->size(io->ctx) != S.csize)
            return -1;
        S.counted = 0;
        m = (int32_t)S.mseen;
        if (S.modseen) m |= 0x10000L;
        if (S.encseen) m |= 0x20000L;
        return m;
    }
    default:
        return -1;
    }
}
