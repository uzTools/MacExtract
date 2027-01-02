/*
 * macextract_mac.c — minimal Macintosh Toolbox shell around
 * libmacextract. Compile-only target (M10): built with Retro68 for
 * plain 68000, floor System 6.0.x on a 1 MB Mac Plus; the same binary
 * runs unchanged through Mac OS 9.
 *
 * Design (see CLAUDE.md M10):
 *   - SFGetFile to pick an archive, then SFPutFile to pick where the
 *     output goes — opening in the archive's own folder, so Return
 *     means "beside it"; loop back to SFGetFile until Cancel.
 *   - Event loop on GetNextEvent + SystemTask, on every System.
 *   - Progress in a titled window with a Cancel button (and Cmd-.),
 *     under an Apple menu and a File menu, so System 7 can switch out.
 *   - Streaming writes to the data fork and resource fork (HOpenRF),
 *     then PBSetCatInfo for the Finder info, extended Finder info and
 *     three dates, the Get Info comment through the Desktop Manager, and
 *     the lock last (StampCat).
 *   - 31-character, colon-free name sanitization with collision
 *     suffixes; the engine's reversible '/'->':' swap is undone here
 *     (':' in an engine component was '/' in the original Mac name).
 *   - SetApplLimit stack bump before GrowApplZone.
 *   - Engine memory goes through NewPtr with a FreeMem()-derived
 *     budget: allocation failures surface as clean per-entry errors.
 *
 * SPDX-License-Identifier: 0BSD
 */

#ifdef UNC_SINK_TEST
#include "mac_mocks.h"      /* Linux-backed Toolbox mocks (test build) */
#else
#include <Dialogs.h>
#include <Devices.h>
#include <Events.h>
#include <Files.h>
#include "fm_inline.h"     /* FSRead and six more, expanded inline */
#include <Fonts.h>
#include <Gestalt.h>
#include <Memory.h>
#include <Menus.h>
#include <OSUtils.h>
#include <Quickdraw.h>
#include <Resources.h>
#include <StandardFile.h>
#include <TextUtils.h>
#include <ToolUtils.h>
#include <Traps.h>
#include <Windows.h>
#endif

#include "macextract.h"
#include "macextract_strings.h"   /* every word the user reads */

/* The destination dialog, a set's setup and its set code run as images
 * (tools/overlay/ovl_destdlg.c, ovl_segsetup.c, ovl_segrun.c), so that
 * none is resident while the engine extracts: in the bundle.
 * The host tests compile the shell without images: it links them in there and
 * keeps Standard File's own Save dialog. */
#if defined(UNC_AT_OVERLAY)
#define UNC_SHELL_IMAGES 1
#include "ovl_load.h"     /* ovl_image: the autotest build runs the setup too */
#endif

#define kProgressDLOG   146     /* the Finder's Copy layout */
#define kDoneALRT       129
#define kCancelItem     1
#define kStatusItem     2
#define kBarItem        3
#define kDetailItem     4
#define kFileMENU       128     /* File > Open..., Quit */
#define kOpenITEM       1
#define kAppleMENU      129     /* About MacExtract..., its only item */
#define kAboutALRT      134
#define kNoReloadALRT   135     /* the next archive's decoders: no room */
#define kNoMemoryALRT   137     /* no room to run at all */

/* Extra stack over the 8 KB default, giving a 12 KB stack.
 *
 * It is not free: SetApplLimit lowers ApplLimit and GrowApplZone then grows
 * the heap up to it, so a byte of stack is a byte off FreeMem() and therefore
 * off the engine's budget, at the same 1:1 rate CODE costs it (FORMATS.md,
 * *What the application costs the engine*). It was 24 KB, unpriced, and
 * cutting it to 12 KB returned **12,272 B** to every extraction on every
 * machine, at no cost in speed.
 *
 * MEASURED 2026-08-31, and it took two instruments because the first one was
 * wrong. `-D UNC_AT_STACK` now reports both:
 *
 *   SAMPLE — the stack POINTER, taken in the progress pump, the sink, the
 *     allocator and inside the Dialog Manager's own filter and user-item
 *     procs, where the Toolbox's frames are below us. **5,200 B** on the
 *     heaviest fixture in the corpus, **3,134 B** through the password
 *     dialog, and CONSTANT as the stack is swept 16/20/24/32 KB.
 *
 *   PAINT — the region painted at launch and read back. Rejected as a stack
 *     measurement: it tracks the SIZE of the region (9,288 -> 25,392 over
 *     that same sweep) and its lowest dirty word sits a near-constant 5-7 KB
 *     above ApplLimit. The stack is anchored at the TOP of the region, so
 *     depth-from-top would be the constant if this were the stack; instead
 *     offset-from-ApplLimit is. It is not the stack.
 *
 * The heap is not the writer either: the zone's bkLim and ApplLimit are the
 * same address, measured. *Hypothesis, not measured:* a ROM routine sizing a
 * stack buffer from the space available, which would explain both the
 * anchoring and the tracking — and which is safe under a smaller stack by
 * construction, because such a routine takes less when there is less.
 *
 * SWEPT DOWN as well, which is what set the size. As the stack shrinks the
 * PAINT figure CONVERGES on the SAMPLE — 9,288 -> 6,828 -> 5,604 at 16, 12
 * and 10 KB against a SAMPLE that never moves off 5,200 — so the adaptive
 * consumer is squeezed out and what is left is the real requirement, about
 * 5,600 B. Both paths still ran correctly at 10 KB.
 *
 * 12 KB is 2.1x that, and 24 -> 4 KB of bump is **20,464 B** returned to the
 * engine. Verified byte-exact at this size on every tier: 1 MB, 512 KB and
 * System 7 on 2026-08-31, and Mac OS 9.2 on 2026-09-04 — this sentence had
 * named that tier for four days before it ran. What the measurement cannot
 * see is a real Macintosh
 * with INITs loaded and a fragmented System heap, where the Toolbox may want
 * more than an emulator with a stripped System Folder does — MANUAL_TESTS.md
 * carries that, as it does for the memory reserve. */
#ifndef UNC_STACK_BUMP_KB
#define UNC_STACK_BUMP_KB 4
#endif
#define kStackBump      ((long)UNC_STACK_BUMP_KB * 1024L)
/* Heap kept back from the engine for the Toolbox and File Manager.
 *
 * A FLAT 20 KB: kMemReserveMax equals kMemReserveMin, so the quarter-of-free
 * rule this held between 2026-08-24 and 2026-08-30 bites nowhere, and the
 * 80 KB it was a flat constant of before that is gone. 32 KB from 2026-08-30
 * to 2026-08-31, when the thing it is FOR was measured at last, then 24 KB,
 * then this.
 *
 * WHAT THE RESERVE ACTUALLY COVERS, measured 2026-08-31 and narrower than it
 * looks: the progress dialog is created BEFORE the budget is taken, so it is
 * already out of FreeMem() and the reserve never pays for it. What is left is
 * only what the shell allocates DURING extraction — File Manager buffers, and
 * a dialog that opens mid-run. On a heavy 1 MB extraction (engine peak
 * 472,137 B) the shell's share at the tightest moment measured **-33 B**:
 * nothing beyond the engine, to within sampling skew. The largest figure ever
 * recorded is 13,242 B, and 20 KB is 1.5x that.
 * Both earlier values were unmeasured. Budget on a 1 MB Mac Plus:
 * 566,164 -> 615,348 B, measured on the machine, at no cost in speed —
 * the reserve only decides how the heap is divided, and what is released
 * goes to the engine 1:1 (FORMATS.md, *What the application costs the
 * engine*).
 *
 * What it is worth keeping back was measured rather than assumed, twice
 * and in two currencies. With `-D UNC_AT_RESERVE`, which prints a
 * FreeMem() low-water mark, the shell and Toolbox used **13,242 B** at
 * their worst with the engine holding its budget and the progress dialog
 * up (559,136 B against 647,096 free, engine peak 74,718, 1 MB System
 * 6.0.8); the password path — the most dialog-heavy moment this
 * application has — used **22,508 B** of total heap, engine and shell
 * together. Over all 67 fixtures of the 1 MB sample the tightest moment
 * during writes left 121 KB free, with the Toolbox and File Manager
 * together taking under 1 KB while the engine sat at its peak.
 *
 * CONTIGUITY IS NO LONGER THE UNKNOWN. Every figure above measures VOLUME,
 * while the reserve's real job is one contiguous block — GetNewDialog needs
 * a block, not n free bytes. `-D UNC_AT_CONTIG` samples MaxBlock() at the
 * moment each dialog and alert is created, and the smallest ever seen is
 * **118,508 B on a 512 KB Macintosh** (against 122,808 B of free heap) and
 * **652,112 B at 1 MB**: the whole free heap, near enough, every time. The
 * structural reason is that no dialog is created while the engine holds a
 * big allocation — the progress dialog goes up before extraction starts, and
 * a password or "locate part" dialog opens BETWEEN entries, after the
 * previous entry's blocks are freed. Contiguity was guarding a case this
 * application's shape does not produce. Nor can it see a stripped System Folder with no INITs, a
 * RAM-backed emulated disk, or the absence of fragmentation pressure. A
 * real Plus with a Chooser extension, a floppy's File Manager buffers or
 * an AppleShare volume all cost more. MANUAL_TESTS.md carries this as
 * something only real hardware can settle.
 *
 * PRICING IT NEEDS A JOB THAT JUST BARELY FITS, which took three
 * attempts: a 3.7 KB archive never fires the progress pump, and an
 * archive too big for the budget has its big allocation REFUSED before it
 * happens, so the run that fails hardest stresses the heap least. */
#define kMemReserveMax  (20L * 1024)
#define kMemReserveMin  (20L * 1024)

/* ------------------------------------------------------------------ */
/* UNC_AT_TIMING — where an extraction's seconds go, on the Mac itself */
/*                                                                    */
/* A Linux profile sees the decoders and nothing else; a screenshot    */
/* clock sees the whole run and nothing inside it. This splits the run */
/* into File Manager reads, File Manager writes, the rest of the File  */
/* Manager (create, SetEOF, close, FlushVol, catalog) and what is left */
/* over, which is the engine. Autotest builds only.                    */
/*                                                                    */
/* TickCount is 60 Hz and most of these calls are shorter than a tick, */
/* so each measurement rounds to 0 or 1 — but where the boundary falls */
/* is independent of the call, so the SUM is unbiased and its error    */
/* grows as the square root of the call count. At ~200 calls that is   */
/* under half a second on a 70-second run.                             */
/* ------------------------------------------------------------------ */
#ifdef UNC_AT_TIMING
static long gTkRun, gTkRead, gTkWrite, gTkMeta, gTkBack;
#define TK_T0        long tk0_ = TickCount()
#define TK_ADD(acc)  ((acc) += TickCount() - tk0_)
#else
#define TK_T0        ((void)0)
#define TK_ADD(acc)  ((void)0)
#endif

/* ------------------------------------------------------------------ */
/* Runtime environment checks                                         */
/* ------------------------------------------------------------------ */

#ifndef UNC_SINK_TEST
#ifdef UNC_MAC_AUTOTEST
static Boolean gHasWNE;     /* at_idle only; the application has one path */
#endif

#ifdef UNC_AT_CONTIG
/* The reserve's real job, measured for the first time.
 *
 * Every reserve figure this project has is a VOLUME — FreeMem() low-water
 * marks, appetite in bytes. But GetNewDialog needs ONE BLOCK, and a heap with
 * 100 KB free in scraps cannot open a dialog that wants 4 KB contiguous. The
 * reserve exists for that, and until now nothing had measured it: FORMATS.md,
 * *What the reserve is for, measured at last*.
 *
 * MaxBlock() is the answer — the largest contiguous block the Memory Manager
 * could hand out — sampled at the moment each dialog and alert is created,
 * which is precisely when it matters. The lowest such sample across a run is
 * what the reserve has to cover. */
static long gMinContig = 0x7FFFFFFFL;
static long gContigN;
static void ContigSample(void)
{
    long m = MaxBlock();
    gContigN++;
    if (m < gMinContig) gMinContig = m;
}
#else
#define ContigSample() ((void)0)
#endif

/* Does this application have a PARTITION, or the whole machine? The two
 * memory messages depend on it: "give MacExtract more in Get Info" is the
 * fix inside a partition and points at a control that does not exist
 * outside one.
 *
 * gHasWNE is NOT the test, and the run that disproved it is worth keeping:
 * on System 6.0.8 booted straight into this application, with no MultiFinder
 * anywhere on the volume, TrapAvailable(_WaitNextEvent) is TRUE — the trap
 * is in the System file whether the Process Manager is loaded or not. Advice
 * chosen from it told the owner of a plain 1 MB Mac Plus to raise a memory
 * size that machine has not got (2026-08-31).
 *
 * What answers it is the SHAPE of the heap. An application with the machine
 * to itself has a zone reaching most of RAM; one inside a partition has a
 * zone far smaller than RAM, whatever the machine. Both configurations this
 * runs in are far from the line: a 1 MB Plus with no MultiFinder is a
 * ~700 KB zone under a 1 MB MemTop, and System 7 at the declared 400 KB
 * minimum is a ~400 KB zone under 4 MB. A 512 KB Macintosh, where the zone
 * is ~220 KB of 512 KB, is on the correct side of it too. */
static int HasPartition(void)
{
    long zone = (long)LMGetApplLimit() - (long)ApplicationZone();
    return zone + 512L * 1024L < (long)LMGetMemTop();
}

/* Grows the application heap zone to ApplLimit. MaxApplZone where the ROM
 * has it; on the 64K ROM, three calls it has: ask how far the zone can grow,
 * ask for one block that big, give it back.
 *
 * Source: Inside Macintosh II, The Memory Manager. II-30: MaxApplZone is
 * `[Not in ROM]`, and Retro68 emits it as a trap, which bombs on a 64K ROM
 * (FORMATS.md, *A true Macintosh 512K*). II-38: MaxMem returns "the size in
 * bytes of the largest contiguous free block in the zone after the
 * compaction", and for the original application heap zone sets grow to "the
 * maximum number of bytes by which the zone can grow". II-13: an allocation
 * the compacted zone cannot satisfy makes the Memory Manager try "expanding
 * the zone by the requested number of bytes (rounded up to the nearest 1K
 * bytes)". The test is ROM85, the low-memory word at 0x028E, > 0 on a 128K
 * ROM or later, as ovl_reloc.c's flush and the date code read it: <= 0 on
 * the emulated 64K-ROM 512K, which takes this path and launches, and > 0 on
 * the three tiers, whose budgets are MaxApplZone's to the byte (measured
 * 2026-11-06). It replaced the ROM version word at ROMBase+8, 12 B more
 * (DECISIONS.md 2026-11-06, *the two calls a 64K ROM lacks*).
 *
 * Why not one path: every growth through an allocation purges the zone's
 * purgeable blocks first, MaxMem's and a bare NewPtr's alike, and with them
 * every dialog and alert layout the resource file preloads; the destination
 * dialog then read its own from MacExtract's disk, which on a Mac with one
 * floppy drive asked for that floppy over the archive's. MaxApplZone purges
 * nothing (measured on System 6.0.8; DECISIONS.md 2026-11-04, *the layouts
 * the release did not hold*). A 64K ROM has no HFS without a Hard Disk 20,
 * so it never runs MacExtract off one floppy drive. */
static void GrowApplZone(void)
{
    if (*(const short *)0x028EL > 0) {                  /* ROM85 */
        MaxApplZone();
    } else {
        /* Its two results are D0 and A0 (II-38); multiversal 057c802 makes
         * the call inline (pull request 20), where it was 44 B of glue. */
        Size grow;
        Size largest = MaxMem(&grow);
        Ptr p = NewPtr(largest + grow);
        if (p != NULL)
            DisposePtr(p);
    }
}

#ifdef UNC_MAC_AUTOTEST
static Boolean TrapAvailable(short trap)
{
    /* Multiversal names: kToolboxTrapType/kOSTrapType. */
    TrapType tt = (trap & 0x0800) ? kToolboxTrapType : kOSTrapType;
    return NGetTrapAddress((uint16_t)trap, tt) !=
           NGetTrapAddress(_Unimplemented, kToolboxTrapType);
}
#endif
#endif

/* ------------------------------------------------------------------ */
/* UncIO over a RAM buffer                                            */
/*                                                                    */
/* The whole archive is slurped into RAM up front and decoded from    */
/* there. This is deliberate, not just an optimization: on a real Mac */
/* the extractor otherwise reads the input file while the sink is      */
/* creating output files on the SAME volume, and interleaving File     */
/* Manager reads with catalog-changing operations on one volume        */
/* corrupts the reader's file mark (the input reads start returning    */
/* zeros). Reading everything before any output file exists sidesteps  */
/* that entirely — and archives targeted here are small.               */
/* ------------------------------------------------------------------ */

typedef struct {
    const uint8_t *data;
    uint32_t       size;
    uint32_t       pos;
} MemIO;

static int32_t xio_read(void *ctx, void *buf, int32_t len)
{
    MemIO *m = (MemIO *)ctx;
    const uint8_t *src = m->data + m->pos;
    uint8_t *dst = (uint8_t *)buf;
    uint32_t avail = m->size - m->pos;
    uint32_t n = (len <= 0) ? 0
               : ((uint32_t)len < avail ? (uint32_t)len : avail);
    uint32_t i;
    for (i = 0; i < n; i++) dst[i] = src[i];
    m->pos += n;
    return (int32_t)n;
}
static int xio_seek(void *ctx, unc_off_t pos)
{
    MemIO *m = (MemIO *)ctx;
    m->pos = (pos > m->size) ? m->size : pos;   /* clamp, like SetFPos@EOF */
    return 0;
}
static unc_off_t xio_tell(void *ctx) { return ((MemIO *)ctx)->pos; }
static unc_off_t xio_size(void *ctx) { return ((MemIO *)ctx)->size; }

/* ------------------------------------------------------------------ */
/* UncIO straight off the input file — the default                     */
/*                                                                    */
/* The archive used to be slurped whole into a NewPtr block first, on  */
/* the grounds that reading the input while output files are created   */
/* on the same volume makes the reads return zeros. That claim came    */
/* from the confounded period (BLOCKERS.md) and does NOT reproduce:    */
/* UNC_AT_INTERLEAVE reads a 278 KB file three ways on one volume —    */
/* undisturbed, and twice more with 67 file creations interleaved,     */
/* sequentially and seeking before every read — and gets the same      */
/* CRC-32 every time, at 4 MB and at 1 MB. The bullet directly after   */
/* it in DECISIONS.md ("deep writes corrupt the volume") was already   */
/* withdrawn for the same reason.                                     */
/*                                                                    */
/* It matters on the floor target: the buffer was subtracted from the */
/* engine's budget before extraction began, so on a 1 MB Mac Plus a    */
/* 278 KB archive cost the engine 278 KB it could otherwise have used. */
/*                                                                    */
/* Every read positions explicitly with SetFPos rather than trusting   */
/* the file mark, which is the exact shape the reproduction exercised. */
/* Build with UNC_MAC_SLURP_ARCHIVE to get the old path back.          */
/* ------------------------------------------------------------------ */

#include "seg_types.h"     /* FileIO, SegHost, EnvSink: shared with ovl_segsetup */

/* The archive cache. On one floppy drive every switch between reading
 * the archive and touching the destination is a disk swap, and a file's
 * create, writes and close all touch the destination: read in 4 KB pieces,
 * the archive cost a swap every 4 KB and two or three a file (the
 * maintainer's Mac Plus, 2026-11-17; DECISIONS.md 2026-11-19, *the archive
 * read ahead*). So once the first entry begins — the decoder has its
 * buffers by then — the archive is read in blocks of whatever is free
 * less kCacheKeep, and a swap is needed only when a block runs out. A
 * decoder allocation it stands in the way of discards it (mal_alloc). */
typedef char kCacheKeepIsReserve[kCacheKeep == kMemReserveMax + 16L * 1024 ? 1 : -1];
/* A handle, so that it can sit at the top of the heap (fio_read): a fixed
 * block in the middle left the heap in two pieces once it went, and a
 * decoder block too large for either was refused (derived-Cool_Tools__.sit
 * at 512 KB, 2026-11-20). Nothing allocates between its dereference and
 * its use, so it is never locked. */
static SegCache gC;                 /* seg_types.h names its fields */
static Boolean gCacheOn;            /* set by the first entry's begin */
#if !defined(UNC_MAC_AUTOTEST) && !defined(UNC_SINK_TEST)
static unsigned char gSurState;     /* beside gCacheOn: two one-byte statics
                                     * leave no alignment hole (see the
                                     * folder around the root, below) */
#endif

/* A set's parts are held whole in the same block (DECISIONS.md
 * 2026-12-01, *the set read ahead whole*) by the set code (cache_hold,
 * mac/seg_run.inc.c); gCacheOfs is where the served part's bytes begin.
 * A drop leaves SegHost.held as it was: gCacheUsed 0 says none is. */
static void cache_drop(void)
{
    if (gCache) { DisposeHandle(gCache); gCache = NULL; }
    gCacheCap = gCacheUsed = 0;
}

/* The set code points the cache at the part it has just opened (NULL when
 * it lets one go; held parts stay). A part opened is one not held, and
 * the block becomes its window, sized afresh. */
static void cache_part(FileIO *f, SegHost *h, int part)
{
    if (f == NULL && gCacheUsed) { gCacheIO = NULL; return; }
    cache_drop();
    gCacheIO = f;
    gCacheHost = h;
    gCachePart = part;
    gCacheOfs = 0;
}

static int32_t fio_read(void *ctx, void *buf, int32_t len)
{
    FileIO *f = (FileIO *)ctx;
    uint32_t avail = f->size - f->pos;
    uint32_t n = (len <= 0) ? 0
               : ((uint32_t)len < avail ? (uint32_t)len : avail);
    long cnt;
    OSErr err;

    if (n == 0) return 0;
    /* A held part is served before the first entry too: a set's
     * directory may be in one. */
    if (f == gCacheIO && (gCacheOn || !f->refNum)) {
        /* A held part whose block went to the decoder (mal_alloc): open
         * it again, at the same place, or asked for. */
        if (!f->refNum && !gCache &&
            !(gCacheHost && gCacheHost->reopen(gCacheHost, gCachePart)))
            return -1;
        /* At the top of the heap, so that a decoder block taken while it
         * is there lands below it, and its going leaves one piece. A 64K
         * ROM has no MoveHHi, and gets no cache (ROM85). */
        if (!gCache && *(const short *)0x028EL > 0) {
            /* No more than the archive has left: a block of all that is
             * free cost every run 3.5 s on a 4 MB Mac Plus, moved to the
             * top whatever the archive's size (DECISIONS.md 2026-11-19). */
            cnt = MaxBlock() - kCacheKeep;
            if (cnt > (long)avail) cnt = (long)avail;
            if (cnt > 0 && (gCache = NewHandle(cnt)) != NULL) {
                MoveHHi(gCache);
                gCacheCap = cnt;
                gCacheLen = 0;
            }
        }
        /* An open part beside held ones (SegFill could not hold it) is
         * read straight off its disk. */
        if (gCache && (long)n <= gCacheCap && !(f->refNum && gCacheUsed)) {
            if (f->refNum && (f->pos < gCacheBase ||
                f->pos + n > gCacheBase + (uint32_t)gCacheLen)) {
                cnt = gCacheCap < (long)avail ? gCacheCap : (long)avail;
                gCacheLen = 0;
                gCacheBase = f->pos;
                if (SetFPos(f->refNum, fsFromStart, (long)f->pos) == noErr &&
                    FSRead(f->refNum, &cnt, *gCache) == noErr)
                    gCacheLen = cnt;
            }
            if (f->pos + n <= gCacheBase + (uint32_t)gCacheLen) {
                BlockMoveData(*gCache + gCacheOfs + (f->pos - gCacheBase), buf, (long)n);
                f->pos += n;
                return (int32_t)n;
            }
        }
    }
    {
    TK_T0;
    cnt = 0;
    err = SetFPos(f->refNum, fsFromStart, (long)f->pos);
    if (err == noErr) {
        cnt = (long)n;
        err = FSRead(f->refNum, &cnt, buf);
    }
    TK_ADD(gTkRead);
    }
    if (cnt < 0) cnt = 0;
    f->pos += (uint32_t)cnt;
    /* Nothing read is end of file only on eofErr: FSRead answers noErr
     * only with all n bytes, so any other answer with none is an I/O
     * error, SetFPos's included. Bytes delivered are returned, and the
     * next read fails. */
    if (cnt == 0 && err != eofErr) return -1;
    return (int32_t)cnt;
}
static int fio_seek(void *ctx, unc_off_t pos)
{
    FileIO *f = (FileIO *)ctx;
    f->pos = (pos > f->size) ? f->size : pos;   /* clamp, like SetFPos@EOF */
    return 0;
}
static unc_off_t fio_tell(void *ctx) { return ((FileIO *)ctx)->pos; }
static unc_off_t fio_size(void *ctx) { return ((FileIO *)ctx)->size; }

/* An open file, from its start, for the engine. */
__attribute__((noinline)) static void FioSet(UncIO *io, FileIO *f, short ref,
                                             long size)
{
    f->refNum = ref;
    f->size = (uint32_t)size;
    f->pos = 0;
    io->ctx = f;
    io->read = fio_read;
    io->seek = fio_seek;
    io->tell = fio_tell;
    io->size = fio_size;
}

/* ------------------------------------------------------------------ */
/* UncAlloc over NewPtr with a budget                                 */
/* ------------------------------------------------------------------ */
/* What a memory refusal COST, kept so the alert at the end can say it.
 *
 * "Out of memory" on its own leaves the user guessing at the Get Info box.
 * The allocator is the one place that knows the number, and it knows it at
 * the moment of refusal rather than by predicting anything — so this is
 * measured, not estimated, and cannot disagree with what actually happened.
 *
 * The two refusals have OPPOSITE fixes and are kept apart: over budget
 * means the partition is too small, and a NewPtr that fails while the
 * budget still had room means the heap has no piece big enough, which a
 * bigger partition may not cure and quitting something else will.
 *
 * NOT inside UNC_AT_BUDGET: that build is a diagnostic and these two are
 * the shipped message. */
static long gShortBy;      /* largest budget shortfall, in bytes; 0 = none */
#if !defined(UNC_SINK_TEST) && !defined(UNC_MAC_AUTOTEST)
/* The password dialog's buffer (*Asking for a password*): a length byte,
 * then up to UNC_PASSWORD_MAX characters. It was a Str63, one short, and
 * the 64th character went past it. Declared here, beside gSegShort, so
 * the 65 bytes fill the hole that byte left: 0 B of A5, where declared
 * with its dialog it cost 16 (DECISIONS.md 2026-11-06, *the 64th
 * character of a password*). */
static unsigned char gPassBuf[UNC_PASSWORD_MAX + 1];
#endif
/* A segmented set went on without one of its parts: one never found, or
 * one the user cancelled in the part dialog. A run that then fails did
 * so because a part is missing, and says that, not "damaged". */
static Boolean gSegShort;
static int  gShortPiece;   /* NewPtr failed though the budget allowed it   */
/* Entries whose METHOD this build cannot read, for the alert that asks
 * for the file rather than blaming the machine. Run-level like the two
 * above, and reset by RunExtract. */
static int  gUnsupported;

#if defined(UNC_AT_BUDGET) && !defined(UNC_AT_RESERVE)
static long gFreeAtStart;  /* FreeMem() before the reserve is taken off */
#endif
#ifdef UNC_AT_BUDGET
/* The result grid reports what the engine USED and never what it was
 * ALLOWED, so a budget refusal and a genuine shortage look identical on
 * screen. Worse, mal_alloc returns NULL for two unrelated reasons — the
 * budget said no, or NewPtr itself failed — and those have opposite
 * fixes ("the reserve is too big" vs "the heap is fragmented"). These
 * make both visible. See tools/vmac/README.md. */
static long gBudget;        /* what the engine was actually given        */
#ifdef UNC_AT_BUDGET
short gFirstEntryErr;       /* the first per-entry status that was not OK */
#endif
static long gRefusedSize;   /* size of the FIRST refused allocation      */
static long gRefusedWhy;    /* 1 = over budget, 2 = NewPtr returned NULL */
static long gRefusedMaxBlk; /* MaxBlock() at that moment: contiguity vs total */
static long gMaxBlk0;       /* MaxBlock() as the budget is taken: the largest
                             * free block the release left, not the total */
static long gRefusedFree;   /* FreeMem() at the SAME moment. FreeMem-MaxBlock
                             * is the fragmentation; without both, the gap has
                             * to be inferred from the start-of-run figure. */
static long gRefusedHeld;   /* bytes the engine held when it was refused */
/* Live-block table: the addresses are what a MaxBlock figure cannot give.
 * The heap is fragmented somewhere between the Arsenic block and the
 * transform request (OPEN_ITEMS.md section 5); knowing WHERE each live
 * block sits, against the zone's own bounds, says which one splits it. */
#define kLiveMax 8
static Ptr  gLiveAddr[kLiveMax];
static long gLiveSize[kLiveMax];
static int  gLiveN;
static Ptr  gSnapAddr[4];
static long gZoneLo, gZoneHi;

static void live_add(Ptr p, long n)
{
    if (gLiveN < kLiveMax) { gLiveAddr[gLiveN] = p; gLiveSize[gLiveN] = n;
                             gLiveN++; }
}

static void live_del(Ptr p)
{
    int i;
    for (i = 0; i < gLiveN; i++)
        if (gLiveAddr[i] == p) {
            gLiveN--;
            gLiveAddr[i] = gLiveAddr[gLiveN];
            gLiveSize[i] = gLiveSize[gLiveN];
            return;
        }
}

/* Snapshot the four LARGEST live blocks, biggest first — the small ones
 * cannot account for a 125 KB split. */
static void live_snapshot(void)
{
    int i, k;
    long best;
    int taken[kLiveMax], bi;
    for (i = 0; i < gLiveN; i++) taken[i] = 0;
    for (k = 0; k < 4; k++) {
        best = -1; bi = -1;
        for (i = 0; i < gLiveN; i++)
            if (!taken[i] && gLiveSize[i] > best) { best = gLiveSize[i]; bi = i; }
        if (bi < 0) break;
        taken[bi] = 1;
        gSnapAddr[k] = gLiveAddr[bi];
    }
    gZoneLo = (long)(Ptr)ApplicationZone();
    gZoneHi = (long)LMGetApplLimit();
}

#ifdef UNC_AT_HANDLES
/* Does MoveHHi move anything at all here? Measured around the call for the
 * first allocation big enough to matter, in the real heap state rather than
 * a synthetic one. Equal values mean MoveHHi is a no-op and the reverted
 * relocatable-blocks remedy never had a chance. */
static long gMoveBefore, gMoveAfter;   /* the block's ADDRESS, not MaxBlock:
                                        * MaxBlock is blind to where in a
                                        * free run a block sits, so it can
                                        * never fail. See tools/vmac/README.md. */
#endif
#endif
/* ------------------------------------------------------------------ */

/* MacAlloc: seg_types.h, which the destination dialog's image shares. */

/* The budget is taken at the engine's FIRST ALLOCATION, not before the
 * extraction starts, and on this branch that is a correctness requirement
 * rather than a tidiness one.
 *
 * The ciphers live in an `OVLY` resource and are fetched when an archive
 * turns out to be encrypted — which is DURING the extraction, long after the
 * budget was computed. Budgeting up front therefore promises the engine heap
 * that the overlay then takes: the engine believes it may hold N bytes, the
 * overlay loads 5,988 of them, and what fails is a NewPtr the budget said was
 * affordable — `gRefusedWhy` = 2, the refusal this shell deliberately
 * distinguishes from an over-budget one because the two have opposite fixes.
 *
 * Measured on the `code-segments` experiment, where the same mistake was
 * larger and therefore visible: a budget taken before the loader ran read
 * 726,122 B against a real 650,880 B, and an archive extracted to within
 * about 5 KB of a NewPtr failure. That branch was retired; this is the part
 * of it worth keeping, and it applies to any mechanism that brings code in
 * after the budget has been granted.
 *
 * PurgeSpace rather than FreeMem for the same reason: a released overlay is a
 * purgeable Handle, so FreeMem understates what the engine can actually have.
 * Source: Inside Macintosh II-42 — "the total amount of free memory that
 * would be available if all purgeable blocks were purged". It is NOT in the
 * 64K ROM, as this note said until 2026-11-06: it bombs there (measured,
 * tools/vmac/traptest), so a 64K ROM takes FreeMem alone. */
static void mal_take_budget(MacAlloc *a);

#ifdef UNC_AT_RESERVE
/* Low-water mark of FreeMem() across a whole run — the instrument that priced
 * kMemReserveMax. The engine is capped at its budget, so what this sees is the
 * UNUSED remainder of the reserve: the part held back for the Toolbox, the
 * File Manager and the dialogs and never touched. Sampled at every engine
 * allocation and in the progress pump.
 *
 * Read it off the completion alert, where it is PREPENDED — the report window
 * clips a long line at its right edge, which cost one run. And note what the
 * first two runs taught: with a 3.7 KB fixture the pump never fires, and with
 * an archive too big for the budget the engine's allocation is REFUSED before
 * it happens, so the heap is never stressed and the mark stays high. Price the
 * reserve with a fixture that FITS and is heavy (FORMATS.md, *Budget*). */
static long gFreeAtStart;  /* FreeMem() before the reserve is taken off */
static long gMinFree = 0x7FFFFFFFL;
static void ReserveSample(void)
{
    long f = FreeMem();
    if (f < gMinFree) gMinFree = f;
}
#else
#define ReserveSample() ((void)0)
#endif

#ifdef UNC_AT_STACK
/* What the 32 KB stack is actually worth, measured rather than assumed.
 *
 * kStackBump raises the stack from the 8 KB default to 32 KB and had never
 * been priced. It is not free: SetApplLimit lowers ApplLimit and GrowApplZone
 * then grows the heap up to it, so every byte of stack is a byte off
 * FreeMem() and therefore off the engine's budget — the same 1:1 rate CODE
 * costs it (FORMATS.md, *What the application costs the engine*).
 *
 * The region between ApplLimit and the stack base belongs to the stack alone,
 * because the heap may not grow past ApplLimit. So painting it at launch and
 * reading it back at the end gives the deepest the stack ever went. The CPU
 * runs in supervisor mode here, so interrupt frames land on this same stack
 * and are counted with everything else.
 *
 * WHAT IT CANNOT SEE: a path no fixture took. This is a watermark over the
 * archives actually replayed, not a bound over the call graph — FORMATS.md's
 * *Stack* has the static bound, and the two answer different questions. Read
 * them together or neither. */
#define kStackPaint 0x5A5A5A5AL
static long gStkLimit;   /* ApplLimit after the bump: the floor the stack has */
static long gStkTop;     /* SP inside main(), one frame below the stack base  */
static long gStkDeep;    /* lowest address the paint was overwritten at       */

/* The other instrument, and the one the paint should always have been read
 * against. The paint records bytes WRITTEN, which is a lower bound on how far
 * the stack pointer went; this records the pointer itself, which is exact at
 * the moment it is sampled. Neither is sufficient alone:
 *
 *   - the paint sees everywhere, including inside a Toolbox call this code
 *     cannot sample from, but cannot tell a stack write from anything else;
 *   - the sample is unambiguous, but only at the points it is taken.
 *
 * Sampled where the deep chains actually are: the progress pump, which every
 * decoder calls from inside its own recursion, the sink write path, and the
 * allocator. Cost is a compare and a store. */
static long gStkMinSP = 0x7FFFFFFFL;
static void StackSample(void)
{
    long here;
    if ((long)&here < gStkMinSP) gStkMinSP = (long)&here;
}
#ifdef UNC_AT_STACK
/* Standard File is the biggest blind spot the SAMPLE has: its modal loop is
 * the Toolbox's own and has no filter of ours in it, so a deep excursion
 * inside SFGetFile goes unseen while the paint — which does see it — cannot
 * say whether a write was the stack. SFPGetFile takes a dialog hook, called
 * on every pass of that loop with the File Manager's and Dialog Manager's
 * frames below us, which is exactly where to sample.
 *
 * Probe builds only: the shipped path stays SFGetFile, because a hook is
 * shell code and shell code costs the engine its budget one for one. */
static pascal short SFHook(short item, DialogPtr dlg)
{
    (void)dlg;
    StackSample();
    return item;
}
#endif

static void StackPaint(void)
{
    long probe;
    long lo = (((long)LMGetApplLimit()) + 3) & ~3L;
    long hi = (((long)&probe) - 256) & ~3L;   /* this frame, plus slack */
    long *p;

    gStkLimit = lo;
    gStkTop   = (long)&probe;
    gStkDeep  = lo;
    for (p = (long *)lo; (long)p < hi; p++) *p = kStackPaint;
}

/* COUNTED, not scanned to the first transition, and the two dead ends are
 * worth keeping because each looked like an answer:
 *
 *   - scanning UP from ApplLimit for the first dirty long gave the same
 *     31,680 B for a 3 KB BinHex file and a 34-entry StuffIt 5 archive;
 *   - scanning DOWN from the stack base for the first CLEAN long gave 724 B
 *     for both, which is less than one measured frame in the shell.
 *
 * Both are wrong for the same reason: a frame is made by MOVING the stack
 * pointer, and a frame holding an uninitialised buffer never writes most of
 * itself. So clean longs sit INSIDE the region the stack used, and dirty
 * longs sit below anything else that writes down there. A single transition
 * finds a hole, not a boundary.
 *
 * What survives that: the LOWEST dirty long is a true lower bound on how far
 * something went, and the COUNT of dirty longs says whether that something
 * covered the region or poked one word into it. */
static long gStkDirty;      /* dirty longs in the whole painted region      */
static long gStkLowest;     /* lowest dirty long, as an offset above ApplLimit */
static long gStkBand[4];    /* dirty longs per quarter, band 3 = nearest the
                             * stack base. A stack dirties from the TOP down,
                             * so band 3 carries its use and anything alone in
                             * band 0 is somebody else's write. */
static long gStkFirst[4];   /* the four lowest dirty offsets: the six words
                             * that are dirty in EVERY run, at the same place,
                             * whatever the archive */
static long gStkFirstVal;   /* and what the lowest one CONTAINS. Three
                             * derived metrics in a row measured the wrong
                             * thing here, so this reports the bytes and lets
                             * the reader decide: a value that looks like an
                             * address in the application zone names its
                             * writer, and a value that looks like anything
                             * else rules the heap out. */
static long gStkMark;       /* lowest dirty offset in band 3 = the watermark */
static void StackRead(void)
{
    long *p = (long *)gStkLimit;
    long *top = (long *)((gStkTop - 256) & ~3L);
    long span = ((long)top - gStkLimit) / 4;
    int b;

    gStkDirty = 0;
    gStkLowest = -1;
    gStkMark = -1;
    for (b = 0; b < 4; b++) { gStkBand[b] = 0; gStkFirst[b] = -1; }
    for (; p < top; p++) {
        if (*p != kStackPaint) {
            long off = (long)p - gStkLimit;
            if (gStkDirty == 0) gStkFirstVal = *p;
            if (gStkDirty < 4) gStkFirst[gStkDirty] = off;
            gStkDirty++;
            if (gStkLowest < 0) gStkLowest = off;
            b = (int)(off / span);
            if (b > 3) b = 3;
            gStkBand[b]++;
            /* The watermark is the lowest dirty long that is NOT one of the
             * words System 6 and System 3.0 write about 1 KB above ApplLimit
             * (System 7 writes none). 4 KB is the cut: those sit at 1,020 to
             * 1,036 whatever the stack size — they move WITH ApplLimit, so
             * they are relative to it and shrinking the stack does not strand
             * them in the heap. An earlier version took "lowest dirty in the
             * top quarter" instead and saturated at the quarter boundary the
             * moment the stack was made smaller than four times the depth. */
            if (off >= 4096 && gStkMark < 0) gStkMark = off;
        }
    }
    gStkDeep = gStkTop;
}

/* Two checkpoints, because the first run of this probe reported the SAME
 * watermark for a 3 KB BinHex file and a 34-entry StuffIt 5 archive — which
 * means the writer is not the decoder. gStkSelf reads the region back the
 * instant after painting it (it must be 0, or the instrument is broken) and
 * gStkInit reads it once the Toolbox is up but before any archive is opened. */
static long gStkSelf, gStkInit;
static void StackMark(long *where)
{
    StackRead();
    *where = gStkDirty;
}
#else
#define StackPaint() ((void)0)
#define StackRead()  ((void)0)
#define StackMark(w)  ((void)0)
#define StackSample() ((void)0)
#endif


static void mal_take_budget(MacAlloc *a)
{
    /* See mal_take_budget's note above for why this is PurgeSpace. */
    long total, contig;
    long freenow;
    long reserve;
    /* The archive cache is no part of what the engine may have: a window
     * goes now, and a set's held parts are counted free, and go when an
     * allocation wants their room (mal_alloc). */
    if (!gCacheUsed) cache_drop();
    /* PurgeSpace is not in the 64K ROM (measured 2026-11-06 with the
     * Hard Disk 20 file's HFS loaded, tools/vmac/traptest): there the
     * budget is FreeMem alone, the floor. */
    freenow = FreeMem();
    if (*(const short *)0x028EL > 0) {                  /* ROM85 */
        PurgeSpace(&total, &contig);
        if (freenow < total) freenow = total;
    }
    if (gCache) freenow += gCacheCap;
    reserve = freenow / 4;
    if (reserve > kMemReserveMax) reserve = kMemReserveMax;
    if (reserve < kMemReserveMin) reserve = kMemReserveMin;
#if defined(UNC_AT_BUDGET) || defined(UNC_AT_RESERVE)
    gFreeAtStart = freenow;
#endif
    a->budget = freenow - reserve;
    if (a->budget < 32L * 1024) a->budget = 32L * 1024;
    a->initial = a->budget;      /* for peak-usage = initial - lowmark */
    a->lowmark = a->budget;
    a->taken = 1;
#ifdef UNC_AT_BUDGET
    gBudget = a->initial;
    gMaxBlk0 = MaxBlock();
#endif
}

/* From here up a block is a locked handle. NewPtr takes the lowest place there
 * is, and to have it moves what is relocatable below the free space out of the
 * way of all it was asked for: 5 s a megabyte on a Mac Plus for eight blocks of
 * some hundred bytes (measured; DECISIONS.md 2026-12-30, *the megabyte that
 * took six seconds*). NewHandle takes the free space as it lies. */
#define kBigBlock (256UL * 1024)

static void *mal_alloc(void *ctx, uint32_t size)
{
    StackSample();
    MacAlloc *a = (MacAlloc *)ctx;
    Ptr p;
    if (!a->taken) mal_take_budget(a);
    /* Compared unsigned, before any signed sum: with a 32-bit long,
     * `(long)size + 16` went negative from 0x7FFFFFF0 and passed the
     * budget, and from 0xFFFFFFF0 wrapped to a block NewPtr granted.
     * Below this bound every sum here fits. No shortfall is recorded: no
     * memory size covers it (DECISIONS.md 2026-11-07, *the request a
     * signed long could not hold*). */
    if (size >= 0x7FFFFFF0UL) return NULL;
    if ((long)size + 16 > a->budget) {
        /* How much more the budget would have had to be, at this moment.
         * The engine already holds initial - budget, so this is exactly
         * what the application's memory size is short by. Keep the
         * LARGEST: it is the one that has to be covered. */
        long shortby = (long)size + 16 - a->budget;
        if (shortby > gShortBy) gShortBy = shortby;
#ifdef UNC_AT_BUDGET
        if (gRefusedWhy == 0) { gRefusedSize = (long)size; gRefusedWhy = 1; }
#endif
        return NULL;
    }
#ifdef UNC_AT_HANDLES
    {
        Handle h = NewHandle((long)size + 16);
        p = NULL;
        if (h != NULL) {
            if (gMoveBefore == 0 && size >= 65536L) gMoveBefore = (long)*h;
            MoveHHi(h);              /* 64K ROM: a UNC_AT_HANDLES build only */
            if (gMoveAfter == 0 && size >= 65536L) gMoveAfter = (long)*h;
            HLock(h);
            p = *h;
            *(Handle *)(p + 8) = h;
        }
    }
#else
    Handle big = size >= kBigBlock ? NewHandle((long)size + 16) : NULL;
    if (big != NULL) {
        p = *big;
        HLock(big);
    } else
        p = NewPtr((long)size + 16);
    if (p == NULL && gCache) {      /* the decoder's need comes first */
        cache_drop();
        p = NewPtr((long)size + 16);
    }
#endif
    if (p == NULL) {
        gShortPiece = 1;
#ifdef UNC_AT_BUDGET
        if (gRefusedWhy == 0) { gRefusedSize = (long)size; gRefusedWhy = 2;
                                gRefusedMaxBlk = MaxBlock();
                                gRefusedFree = FreeMem();
                                gRefusedHeld = a->initial - a->budget;
                                live_snapshot(); }
#endif
        return NULL;
    }
    *(long *)p = (long)size;
#ifndef UNC_AT_HANDLES
    *(Handle *)(p + 8) = big;
#endif
    ReserveSample();
    a->budget -= (long)size + 16;
    if (a->budget < a->lowmark) a->lowmark = a->budget;  /* track peak usage */
#ifdef UNC_AT_BUDGET
    live_add(p, (long)size);
#endif
    return p + 16;
}

static void mal_free(void *ctx, void *ptr)
{
    MacAlloc *a = (MacAlloc *)ctx;
    Ptr p = (Ptr)ptr - 16;
    a->budget += *(long *)p + 16;
#ifdef UNC_AT_BUDGET
    live_del(p);
#endif
#ifdef UNC_AT_HANDLES
    { Handle h = *(Handle *)(p + 8); HUnlock(h); DisposeHandle(h); }
#else
    if (*(Handle *)(p + 8) != NULL) DisposeHandle(*(Handle *)(p + 8));
    else DisposePtr(p);
#endif
}

/* ------------------------------------------------------------------ */
/* Progress dialog                                                    */
/* ------------------------------------------------------------------ */

typedef struct {
    DialogPtr dlg;
    Boolean   cancelled;
    long      lastTicks;    /* TickCount of the last pump, for the 10 Hz gate */
    long      pumpTicks;    /* ... and of the last pump from either place */
    long      startTicks;   /* TickCount when this layer began, for the ETA */
    long      callTicks;    /* TickCount of the last callback, for a stall */
    long      stall;        /* ticks in gaps between callbacks, off the ETA */
    short     shownPct;     /* what the bar and the text currently say, so an */
    long      shownRem;     /* unchanged reading costs no redraw and no flicker */
    uint32_t  wrote;        /* bytes written, for a set with no known end */
} Progress;

/* What the dialog says: the percentage, returned, and the time left in
 * whole seconds through *rem, -1 for "no estimate". Held back for the
 * first two seconds and below 1%, where the estimate is meaningless and
 * would show a wild number that then collapses.
 *
 * The time left comes from the byte counts, not the percentage, which
 * stands still while elapsed grows and made the estimate climb
 * (DECISIONS.md 2026-10-16, *the estimate that went back up*). Both are
 * scaled to 16 bits so every product fits 32 bits on a 68000, where
 * 64-bit division is a library call; elapsed*(t-d)/d in two steps since
 * elapsed*(t-d) overflows past 18 minutes. Outside the UNC_SINK_TEST
 * fence so tests/mac_sink_test.c --eta runs it. */
static short ProgressReading(long elapsed, uint32_t done, uint32_t total,
                             long *rem)
{
    unsigned long d = done, t = total;
    short pct;

    while (t > 0xFFFF) { t >>= 1; d >>= 1; }
    if (d > t) d = t;
    pct = (short)(d * 100 / t);
    *rem = -1;
    if (pct > 0 && elapsed > 120)
        *rem = (long)(((unsigned long)elapsed / d * (t - d) +
                       (unsigned long)elapsed % d * (t - d) / d) / 60);
    return pct;
}

/* The time left as it will be SHOWN, from a reading and what is on screen:
 * -1 while estimating, seconds under a minute (5 at least), else whole
 * minutes in seconds. Within one percent it only falls: the scaled `d`
 * above moves in steps of up to 8 KB on a large archive, and a reading
 * taken between two of them is late by up to one, which a 1 KB progress
 * step showed as a minute flickering up and down, 547 times in a 4-hour
 * 400 MB run (DECISIONS.md 2026-11-06, *the step a click waits for*). A
 * real slowdown shows at the next percent. Outside the fence for --eta. */
static long ProgressShown(long rem, short pct, short shownPct, long shownRem)
{
    if (rem >= 0)
        rem = rem < 5 ? 5 : rem < 60 ? rem : (rem + 30) / 60 * 60;
    if (pct == shownPct && shownRem >= 0 && rem > shownRem)
        rem = shownRem;
    return rem;
}

/* Pascal-string builders. NumToString is the only number formatter the
 * Toolbox offers and it writes a whole Str255, so appending needs these;
 * outside the sink test's #ifndef, since a Read's lines use them. */
static void PStrCat(Str255 d, const char *s)
{
    while (*s && d[0] < 255) d[++d[0]] = (unsigned char)*s++;
}

static void PStrCatNum(Str255 d, long n)
{
    Str255 t;
    short i;
    NumToString(n, t);
    for (i = 1; i <= (short)t[0] && d[0] < 255; i++) d[++d[0]] = t[i];
}

#ifndef UNC_SINK_TEST
/* ---- progress bar -------------------------------------------------
 * The bar is a DITL userItem. The Dialog Manager will not draw it, so
 * BarUserItem is installed as its draw proc: that is what repaints it on
 * an update event, and prog_tick calls BarDraw directly in between. The
 * percentage lives in a file static because a userItem proc is handed
 * nothing but the dialog and the item number. (The no-global-state rule
 * is an ENGINE rule; the shell already keeps gBarPct and friends.) */
static short gBarPct = 0;       /* below 0, a barber pole: nothing to measure */
static unsigned char gBarPole;  /* how far its stripes have slid */

/* The System 7 Finder's copy bar: done in dark grey, the rest lavender,
 * inside a black frame. Measured on screen (System 7.5.5, Mac II, 256
 * colours) and the same two values the Finder's own barber-pole PICTs
 * 11000-11003 carry, in its 7.0.1 and 7.5.5 versions; neither the window
 * nor the control colour table changes them. Only with Color QuickDraw:
 * ROM85 bit 14 is clear where it is present. A colour Mac at one bit per
 * pixel maps the two to black and white, as before. */
static const RGBColor kBarDone = { 0x4444, 0x4444, 0x4444 };
static const RGBColor kBarLeft = { 0xCCCC, 0xCCCC, 0xFFFF };
#define BarInColour() ((LMGetROM85() & 0x4000) == 0)

/* Sets the port as well: every modal dialog since the last draw — the
 * password, a missing part, the pump's own About and Open — leaves it
 * wherever it ended, and after the password on System 6.0.8 the bar and
 * prog_tick's line after it were drawn at the screen's top-left
 * (DECISIONS.md 2026-11-07, *the port a dialog leaves*). */
static void BarDraw(DialogPtr d)
{
    Rect r, fill;
    short w, kind;
    Handle h;

    SetPort((GrafPtr)d);
    GetDialogItem(d, kBarItem, &kind, &h, &r);
    PenNormal();
    FrameRect(&r);
    r.left++; r.top++; r.right--; r.bottom--;   /* inside the frame */
    if (gBarPct < 0) {
        /* The Finder's own two colours, in stripes four pixels wide that
         * slide right two at a time. */
        Pattern p;
        RGBColor back;
        Boolean c = BarInColour();
        unsigned b = 0xF0F0u >> (gBarPole & 7);
        for (w = 0; w < 8; w++) {
            ((unsigned char *)&p)[w] = (unsigned char)b;
            b = (b << 1 | (b >> 7 & 1)) & 0xFFu;
        }
        gBarPole += 2;
        if (c) {
            GetBackColor(&back);
            RGBForeColor(&kBarDone);
            RGBBackColor(&kBarLeft);
        }
        FillRect(&r, &p);
        if (c) {
            ForeColor(blackColor);
            RGBBackColor(&back);
        }
        return;
    }
    w = (short)((long)(r.right - r.left) * gBarPct / 100);
    fill = r;
    fill.right = (short)(r.left + w);
    {   Boolean c = BarInColour();
        if (c) RGBForeColor(&kBarDone);
        if (fill.right > fill.left) PaintRect(&fill);
        fill.left = fill.right;
        fill.right = r.right;
        if (c) {
            RGBForeColor(&kBarLeft);
            PaintRect(&fill);
            ForeColor(blackColor);
        } else
            EraseRect(&fill);
    }
}

static pascal void BarUserItem(WindowPtr w, short item)
{
    StackSample();   /* inside ModalDialog: the Toolbox's frames are below us */
    (void)item;      /* the bar is the only userItem it is installed on */
    BarDraw((DialogPtr)w);
}

/* One event path on every System, 3.0 to 9: GetNextEvent and SystemTask,
 * which MultiFinder and System 7 still give the processor away in, and
 * nothing that asks which System this is (DECISIONS.md 2026-10-12, *the
 * application nobody could leave*). The menu bar is what System 7 needs
 * to let the user switch out; a press is only seen at the next pump, so a
 * click shorter than the gap between two of them is lost — hold the
 * button. No Cmd-Q and no dragging the window: 64 B between them, and
 * Cmd-. and the Finder already cover both.
 *
 * Quit is Cancel: the application quits after an archive whose decoders
 * it released, which every extraction that reaches this pump has. */
/* In the background: the Finder, say, brought forward while extracting.
 * A dialog put up then lands behind the front application's windows and
 * never draws (the maintainer's LC 475, 2026-10-30), so WaitForFront asks
 * the user to come back first. Set from the suspend and resume events the
 * SIZE resource asks for; only MultiFinder and System 7 on send them, so
 * on System 3.0 and a System 6 without MultiFinder this stays false. */
static Boolean gBackground;
#ifndef UNC_MAC_AUTOTEST
static void QueueAsk(void);
#endif

/* A cancel from the button or Cmd-.: the 8-tick flash a dialog gives a
 * button pressed without tracking, the only sign before the outcome that
 * it was seen. The press is read from the progress callback, usually
 * after it is over, when TrackControl has nothing left to highlight. */
static inline __attribute__((always_inline)) void CancelFlash(ControlHandle c)
{
    long t;
    HiliteControl(c, 1);
    Delay(8, &t);
    HiliteControl(c, 0);
}

static void ProgressPump(Progress *pr)
{
    ReserveSample();
    EventRecord ev;
    WindowPtr w;
    long r;
    /* Cancel is the window's one control. */
    ControlHandle c = pr->dlg ? ((WindowPeek)pr->dlg)->controlList : NULL;

    /* A barber pole slides here and not in prog_tick: writes pump too, and
     * the input may stand still for all that a block of it expands to. */
    if (gBarPct < 0) BarDraw(pr->dlg);
    SystemTask();
    if (GetNextEvent(everyEvent, &ev)) {
        if (ev.what == osEvt && (ev.message & 0xFF000000) == SUSPENDRESUMEBITS) {
            gBackground = (ev.message & RESUME) == 0;
            return;
        }
        if (ev.what == keyDown &&
            (ev.modifiers & cmdKey) &&
            (char)(ev.message & charCodeMask) == '.') {
            pr->cancelled = true;
            if (c) CancelFlash(c);
            return;
        }
        if (ev.what == mouseDown && FindWindow(ev.where, &w) == inMenuBar &&
            (r = MenuSelect(ev.where)) != 0) {
            HiliteMenu(0);
            if ((short)(r >> 16) == kAppleMENU) {
                NoteAlert(kAboutALRT, NULL);   /* prog_tick sets the port */
#ifndef UNC_MAC_AUTOTEST
            } else if ((short)r == kOpenITEM) {
                QueueAsk();
#endif
            } else
                pr->cancelled = true;
            return;
        }
        if (IsDialogEvent(&ev)) {
            DialogPtr hit;
            short item;
            if (DialogSelect(&ev, &hit, &item) &&
                hit == pr->dlg && item == kCancelItem) {
                pr->cancelled = true;
                CancelFlash(c);
            }
        }
    }
}

static int prog_tick(void *ctx, uint32_t done, uint32_t total)
{
    StackSample();
    Progress *pr = (Progress *)ctx;
    long now = TickCount();
    short pct;
    long elapsed, rem;
    Handle h;
    short kind;
    Rect box;

    /* The engine calls back every 1 KB of input, so a gap of 5 seconds
     * is a wait: a part dialog, a swap, the set read into memory, the
     * System asking for a disk. It is not the extraction's rate. */
    if (now - pr->callTicks > 300 || total == UNC_PROGRESS_KEY)
        pr->stall += now - pr->callTicks;
    pr->callTicks = now;
    if (now - pr->lastTicks < 6) return pr->cancelled ? 0 : 1;   /* ~10 Hz */
    pr->lastTicks = now;
    /* One 10 Hz gate for the pump wherever it runs: a write may have
     * just pumped, and twice as many pumps cost 0.5 % of the time. */
    if (now - pr->pumpTicks >= 6) {
        pr->pumpTicks = now;
        ProgressPump(pr);
    }
    if (pr->cancelled) return 0;
    if (total == UNC_SIZE_UNKNOWN || total == 0 || !pr->dlg)
        return 1;

    elapsed = now - pr->startTicks - pr->stall;
    if (total == UNC_PROGRESS_KEY) {
        /* A key being made: the bar is its own, and the archive's begins
         * when it is done (the maintainer, 2026-12-30: it looked frozen). */
        pct = (short)done;
        rem = -2;
    } else if (total - UNC_PROGRESS_OPEN <= 256) {
        /* A set nobody knows the end of: the part, what has come out, and a
         * bar that only shows it is alive. */
        pct = -(short)(total - UNC_PROGRESS_OPEN);
        rem = (long)(pr->wrote >> 10);
    } else
        pct = ProgressReading(elapsed, done, total, &rem);

    /* Redraw nothing if the estimate as shown and the percentage have
     * not changed: SetDialogItemText erases and redraws the item, and
     * redrawing the same "about 3 minutes" every second flickered on an
     * LC 475. */
    if (pct >= 0) rem = ProgressShown(rem, pct, pr->shownPct, pr->shownRem);
    if (pct == pr->shownPct && rem == pr->shownRem) return 1;
    gBarPct = pct;
    BarDraw(pr->dlg);   /* and sets the port for the line below */
    pr->shownPct = pct;
    pr->shownRem = rem;

    {
        Str255 s;
        s[0] = 0;
        if (pct < 0) {
            PStrCat(s, S_PROG_PART);
            PStrCatNum(s, -pct);
            PStrCat(s, S_PROG_GAP);
            PStrCatNum(s, rem);
            PStrCat(s, S_PROG_KB);
            goto drawn;
        }
        PStrCatNum(s, pct);
        PStrCat(s, S_PROG_PERCENT);
        if (rem < 0) {
            PStrCat(s, rem == -2 ? S_PROG_PASSWORD : S_PROG_ESTIMATING);
        } else if (rem < 60) {
            PStrCat(s, S_PROG_ABOUT);
            PStrCatNum(s, rem);
            PStrCat(s, S_PROG_SECONDS);
        } else {
            long mins = rem / 60;
            PStrCat(s, S_PROG_ABOUT);
            PStrCatNum(s, mins);
            PStrCat(s, mins == 1 ? S_PROG_MINUTE : S_PROG_MINUTES);
        }
drawn:
        /* Not SetDialogItemText: it erases the item before drawing it, and
         * on an LC 475 that blank was seen on some changes of the
         * percentage and not others, as the refresh fell. The item keeps
         * the text for an update; the line is drawn over the old one in
         * srcCopy, which paints each character's background, and only
         * what lies right of it is erased. The baseline is the item's top
         * plus the font's ascent, where TextEdit puts a static text's
         * first line: checked by eye against an update on the LC
         * (DECISIONS.md 2026-10-18, *the comment the root kept*). */
        GetDialogItem(pr->dlg, kDetailItem, &kind, &h, &box);
        if (h) {
            FontInfo fi;
            Point pen;
            PtrToXHand(s + 1, h, s[0]);
            GetFontInfo(&fi);
            MoveTo(box.left, (short)(box.top + fi.ascent));
            TextMode(srcCopy);
            DrawString(s);
            TextMode(srcOr);
            GetPen(&pen);
            if (pen.h < box.right) {
                box.left = pen.h;
                EraseRect(&box);
            }
        }
    }
    return 1;
}
#endif

#ifdef UNC_MAC_AUTOTEST
/* Autotest-only: the sink records each extracted file (folder id + leaf
 * name) so main() can CRC its forks back through the File Manager after
 * extraction. */
#define AT_MAXREC 128
static struct { long dir; Str63 name; } gATrec[AT_MAXREC];
static int   gATnrec;
static short gATrecVol;   /* main sets this; sink records only for it */
static void unc_at_record(short vol, long dir, ConstStr255Param name)
{
    int i;
    if (vol != gATrecVol || gATnrec >= AT_MAXREC) return;
    gATrec[gATnrec].dir = dir;
    for (i = 0; i <= name[0]; i++) gATrec[gATnrec].name[i] = name[i];
    gATnrec++;
}
#endif

/* ------------------------------------------------------------------ */
/* Disk sink: HFS files, both forks, then catalog info                */
/* ------------------------------------------------------------------ */

/* The folder memo's reach (MacSink.memoPath): eight levels, 96 bytes of
 * path, which every fixture's common folders fit. */
enum { kMemoComps = 8, kMemoPath = 96 };

typedef struct MacSink {
    short        vRefNum;      /* destination volume */
    long         rootDirID;    /* destination folder */
    long         curDirID;     /* directory of the current entry */
    Str63        curName;      /* sanitized current file name */
    FileIO       again;        /* a file of before, being read (sink_reopen) */
    UncEntryInfo cur;
    int          entries, errors, unsupported;
    int          vetoed;         /* PBSetCatInfo refusals (StampCat) */
    int          inexact;    /* restored, but not the original file */
    /* The shape of what was written, for the envelope unwrap in
     * ExtractOne: one file is what an envelope layer yields, and
     * lastName/lastDir say where it landed. Files only: a folder entry
     * never reaches sink_end (sink_begin returns 1 for it), and no format
     * the unwrap goes on through makes one (DECISIONS.md 2026-11-07, *the
     * folder count that never counted*). */
    int          fileCount;
    Str63        lastName;
    long         lastDir;
    OSType       lastType;
    Progress    *pr;
    /* The folder whose modification date is being preserved, and that
     * date: a ONE-entry cache (DirHold, DirFlush). 0 holds nothing. */
    long          heldDir;
    unsigned long heldMd;
    /* A folder at the top of the output whose custom-icon bit (0x0400) is
     * held back until the run ends (IconFlush). 0 holds none. */
    long          iconDir;
    /* The folders the previous entries' paths went through: the path's
     * bytes up to the end of component k, and the folder it named, for
     * the first kMemoComps components within kMemoPath bytes. An entry
     * whose path starts with the same bytes is in the same folders, so
     * they are not looked up again: `EnsureDir` was 38 s of a 312-file
     * archive's 223 (OPEN_ITEMS.md, *Where a .sit.hqx's time goes*;
     * DECISIONS.md 2026-11-22, *the folders looked up again*). */
    /* When this entry's file was created (GetDateTime), for StampCat,
     * which builds a new file's record instead of reading it back. */
    unsigned long madeAt;
    uint8_t       memoPath[kMemoPath];
    uint8_t       memoEnd[kMemoComps];
    long          memoDir[kMemoComps];
    int           memoN;
#ifndef UNC_MAC_STAGE_WRITES
    /* Streaming write path: each chunk goes straight to disk as the engine
     * delivers it, so the shell never holds a whole fork in RAM. Exactly one
     * fork is open at a time; switching forks closes and flushes the open one
     * first, and the byte position of each is remembered so a fork can be
     * reopened if the engine comes back to it. */
    short        openRef;            /* refNum of the open fork, 0 if none  */
    int          openIsRsrc;         /* which fork openRef refers to        */
    uint32_t     dataPos, rsrcPos;   /* bytes written to each fork so far   */
    int          dataSized, rsrcSized; /* SetEOF already done for this fork */
    int          wrErr;              /* a write failed; fail the entry      */
    OSErr        wrOSErr;            /* the FIRST write error of this entry */
#else
    /* Staging write path: forks are accumulated in RAM and written in
     * sink_end at shallow depth. Costs the shell one whole fork of RAM,
     * which is what bounds the file size a 1 MB machine can extract. */
    Ptr          dataBuf, rsrcBuf;   /* whole-fork RAM staging */
    uint32_t     dataLen, dataCap, rsrcLen, rsrcCap;
    int          bufErr;
    int          dropData, dropRsrc; /* fork dropped (unknown-size fallback) */
    int          sharedBuf;          /* dataBuf+rsrcBuf are ONE NewPtr block */
#endif
} MacSink;

/* ------------------------------------------------------------------ */
/* The run report                                                     */
/*                                                                    */
/* What the user is told at the end of a run, above the one-line      */
/* outcome: every name this shell had to change, and every entry that */
/* failed without stopping the archive. Both are collected AS THEY    */
/* HAPPEN, because neither can be recovered afterwards — the engine's */
/* name for an entry is gone by the time the walk moves on, and a     */
/* failed entry's file has been deleted by then.                      */
/*                                                                    */
/* Names go in WHOLE. The list exists to say which file became which, */
/* and eighteen photographs whose names differ at character 34 are    */
/* one line repeated eighteen times if the names are cut to fit a     */
/* row (2026-08-29). So the text is packed end to end in one block    */
/* and the box wraps it; what a line costs is what its names are,     */
/* not a per-line ceiling every short line pays for.                  */
/*                                                                    */
/* In the heap, as many lines as memory allows (the maintainer,      */
/* 2026-12-13): until then a fixed pool, 6 KB and 64 lines, which     */
/* every extraction paid 6,528 B of A5 for whether it reported        */
/* anything or not. kRepFirst bytes are taken before the engine's     */
/* budget is (RepReset), so a run always has them; past them the text */
/* grows in kRepStep blocks charged to the engine's budget as a       */
/* decoder's block is, while the budget has room, so the reserve the  */
/* Toolbox and the File Manager hold is never taken. When no more     */
/* fits the rest are COUNTED and the count is shown, so the report    */
/* never presents itself as complete when it is not.                  */
/* ------------------------------------------------------------------ */

#define kRepFirst  2048        /* taken before the budget: always there */
#define kRepStep   2048        /* each block the text grows by */
#define kRepLine   160         /* asked for when a line starts */
/* The last bytes are FAILURES' to take. An archive with more long names
 * than memory holds is ordinary — the crowd of renames would otherwise
 * fill it and push out the one line the user has to act on, which is
 * what happened the first time this ran against 100 alike names. */
#define kRepKeepB  1024        /* bytes held back */

/* The text, line after line: a 2-byte length and a 2-byte preferred
 * break, big-endian, then the line's bytes. The break is where a line
 * would rather wrap: after the archive's own name, so a wrapped line
 * reads as the name on one row and what became of it on the next; 0,
 * anywhere. A Read's listing goes in the same text (LstAdd), so the
 * window, its rows and Save as Text read one thing. */
static Handle gRepText;
static long   gRepTextLen, gRepTextCap;
static long   gRepLines;       /* lines in it: each keeps 8 B for its rows */
static long   gRepCur;         /* the report line being appended to, or -1 */
static long   gRepN;           /* report lines kept */
static long   gRepMore;        /* report lines there was no room for */
static MacAlloc *gMal;         /* the running layer's allocator, or NULL */

static void TextDrop(void)
{
    if (gRepText) DisposeHandle(gRepText);
    gRepText = NULL;
    gRepTextLen = gRepTextCap = gRepLines = 0;
}

/* Room for `need` more bytes of text, growing it if it must: while a
 * layer runs, out of the engine's budget, as mal_alloc's blocks are, and
 * the archive cache dropped as for them; outside one, out of what is
 * free above kMemReserveMax. Either way 8 B a line are left for the
 * window's rows, which are built when it opens. */
static int TextRoom(long need)
{
    long cap, grow;
    if (gRepTextLen + need <= gRepTextCap) return 1;
    cap = gRepTextLen + need + kRepStep;
    grow = cap - gRepTextCap;
    if (gMal && gMal->taken
            ? grow + 16 + 8L * gRepLines > gMal->budget
            : FreeMem() < kMemReserveMax + grow + 8L * gRepLines)
        return 0;
    if (!gRepText) gRepText = NewHandle(cap);
    else SetHandleSize(gRepText, cap);
    if ((!gRepText || MemError() != noErr) && gCache) {
        cache_drop();
        if (!gRepText) gRepText = NewHandle(cap);
        else SetHandleSize(gRepText, cap);
    }
    if (!gRepText || MemError() != noErr) return 0;
    if (gMal && gMal->taken) {
        gMal->budget -= grow;
        if (gMal->budget < gMal->lowmark) gMal->lowmark = gMal->budget;
    }
    gRepTextCap = cap;
    return 1;
}

/* Folders this run created: which directory id, and a hash of the whole
 * component name it was made for. It answers one question, asked at
 * every folder whose shortened name is already taken — is that
 * directory one this run made for a DIFFERENT name? — and the answer is
 * what lets a folder be numbered `~1` the way a file is.
 *
 * A hash rather than the name because the table has to hold every
 * folder of an ordinary archive rather than the first few: 8 bytes a
 * row against 68 puts 200 folders in the 1,600 B that held 24.
 *
 * IT NEVER EVICTS, and that is the load-bearing property. A row lost
 * after its folder was numbered would send the rest of that folder's
 * files into a DIFFERENT folder — one archive folder split across two
 * on disk, which is worse than the merge numbering replaces. A full
 * table stops numbering and merges exactly as this shell did before
 * 2026-09-03, which is the direction a failure has to fall. */
#define kDirMemo 200

typedef struct { long dir; uint32_t hash; } DirMemoRow;
#ifdef UNC_SINK_TEST
static DirMemoRow gDirMemo[kDirMemo];
#else
/* tools/build_mac.sh counts kDirMemo rows of 8 B. */
typedef char DirMemoRowIs8[sizeof(DirMemoRow) == 8 ? 1 : -1];
/* Not in bss: the link puts it on Retro68ApplyRelocations, whose bytes and
 * Retro68Relocate's are dead once mac/mac_start.c has run them, before
 * main (mac/CMakeLists.txt, the --defsym; tools/build_mac.sh fails a link
 * where the two no longer hold kDirMemo rows). Nothing reads a row before
 * RepDirMemo writes it (gDirMemoN), so the code it lands on needs no
 * clearing (DECISIONS.md 2026-11-13, *the memo on the relocator*). */
extern DirMemoRow gDirMemo[kDirMemo];
#endif
static short gDirMemoN;

/* Set when a TOP-LEVEL folder this run made found gDirMemo full. A folder
 * at the top that is already on the disk and not in the memo is numbered
 * `~1` rather than descended into, so extracting the same archive twice
 * gives a second folder instead of `~1` files inside the first
 * (DECISIONS.md 2026-10-11, *the folder that is already there*) — but a
 * top folder the memo had no room for would read the same on its second
 * visit and be numbered too: one archive folder split in two. So once
 * that has happened, the top merges for the rest of the run, as before.
 * One flag rather than a table of its own: a table was 64 B of A5. */
static Boolean gTopLost;

#ifdef UNC_SINK_TEST
/* Line i of the report's text and its length, for tests/mac_sink_test.c. */
static const char *RepLineAt(long i, int *len)
{
    long at = 0;
    const unsigned char *p = gRepText ? (const unsigned char *)*gRepText : NULL;
    *len = 0;
    while (p && at + 4 <= gRepTextLen) {
        int n = (p[at] << 8) | p[at + 1];
        if (i-- == 0) { *len = n; return (const char *)p + at + 4; }
        at += 4 + n;
    }
    return "";
}

/* The first report line, NUL-terminated, for tests/mac_sink_test.c. */
static const char *RepFirstLine(void)
{
    static char line[512];
    const unsigned char *p;
    long n;
    line[0] = 0;
    if (!gRepText || gRepTextLen < 4) return line;
    p = (const unsigned char *)*gRepText;
    n = (p[0] << 8) | p[1];
    if (n > (long)sizeof line - 1) n = sizeof line - 1;
    memcpy(line, p + 4, (size_t)n);
    line[n] = 0;
    return line;
}
#endif

/* This file's report, empty, its first kRepFirst bytes taken now:
 * before the engine's budget is, which is measured from what is free. */
static void RepReset(void)
{
    TextDrop();
    gRepText = NewHandle(kRepFirst);
    gRepTextCap = gRepText ? kRepFirst : 0;
    gRepN = 0;
    gRepCur = -1;
    gRepMore = 0;
    gDirMemoN = 0;
    gTopLost = false;
}

/* Start a line. `urgent` is a failure, which may take from the reserve. */
static int RepNew(int urgent)
{
    unsigned char *p;
    gRepCur = -1;
    if (!TextRoom(urgent ? kRepLine : kRepLine + kRepKeepB)) {
        gRepMore++;
        return 0;
    }
    p = (unsigned char *)*gRepText + gRepTextLen;
    p[0] = p[1] = p[2] = p[3] = 0;
    gRepCur = gRepTextLen;
    gRepTextLen += 4;
    gRepLines++;
    gRepN++;
    return 1;
}

static void RepPut(unsigned char c)
{
    unsigned char *p;
    long n;
    if (gRepCur < 0 || !TextRoom(1)) return;
    p = (unsigned char *)*gRepText;
    p[gRepTextLen++] = c;
    n = gRepTextLen - gRepCur - 4;
    p[gRepCur] = (unsigned char)(n >> 8);
    p[gRepCur + 1] = (unsigned char)n;
}

static void RepCat(const char *s)
{
    while (*s) RepPut((unsigned char)*s++);
}

/* A Pascal name, whole. */
static void RepCatP(const unsigned char *p)
{
    short i;
    for (i = 1; i <= (short)p[0]; i++) RepPut(p[i]);
}

/* Raw engine bytes: one path component, MacRoman, with the engine's
 * reversible '/'->':' swap undone so the line shows the name the archive
 * meant rather than the one the engine carries. */
/* Mark the end of the name: where this line prefers to wrap. */
static void RepMarkBreak(void)
{
    if (gRepCur >= 0) {
        unsigned char *p = (unsigned char *)*gRepText + gRepCur;
        long n = gRepTextLen - gRepCur - 4;
        p[2] = (unsigned char)(n >> 8);
        p[3] = (unsigned char)n;
    }
}

static void RepCatBytes(const uint8_t *b, int len)
{
    int i;
    if (len == 0) {                  /* an entry the archive did not name */
        RepCat(S_REP_UNNAMED);
        return;
    }
    for (i = 0; i < len; i++) RepPut(b[i] == ':' ? '/' : b[i]);
}

/* ------------------------------------------------------------------ */
/* Read: the archive listed, not extracted                            */
/*                                                                    */
/* Option-click on Extract, or Option-Return, lists the archive in    */
/* the report window instead (the maintainer, 2026-12-13): each entry */
/* its path and its size, a folder its path and a colon. An envelope  */
/* is decoded into the chosen folder as for an extraction and deleted */
/* afterwards, whatever happened, so that what is listed is the       */
/* archive inside it; only the last layer is read with `list_only`.   */
/* ------------------------------------------------------------------ */

static Boolean gRead;          /* this run lists */
static Boolean gLstOnly;       /* this layer: lines only, nothing written */
static long    gLstFiles, gLstDirs;
static uint32_t gLstBytes;     /* the files' forks together, saturating */
static long    gLstMore;       /* entries there was no memory to list */

/* One line onto gRepText: `n` bytes of `b`, then `tail`. With `swap`, an
 * engine path ('/' between components, ':' for a '/' inside one): the two
 * are swapped, and a control character is left out — a custom icon's file
 * is "Icon" and a return, which the Finder and Expander show as "Icon",
 * and which would end the line in Save as Text. 0 when there is no memory
 * for it. */
static int TextLine(const uint8_t *b, long n, short brk,
                    const unsigned char *tail, int swap)
{
    long i, j = 0;
    unsigned char *p;
    gRepCur = -1;                /* a report line ends where this begins */
    if (!TextRoom(4 + n + tail[0])) return 0;
    p = (unsigned char *)*gRepText + gRepTextLen;
    for (i = 0; i < n; i++) {
        unsigned char c = b[i];
        if (swap) {
            if (c < 0x20) continue;
            c = c == '/' ? ':' : c == ':' ? '/' : c;
        }
        p[4 + j++] = c;
    }
    BlockMoveData(tail + 1, p + 4 + j, tail[0]);
    j += tail[0];
    p[0] = (unsigned char)(j >> 8);
    p[1] = (unsigned char)j;
    p[2] = (unsigned char)(brk >> 8);
    p[3] = (unsigned char)brk;
    gRepTextLen += 4 + j;
    gRepLines++;
    return 1;
}

/* A size as the destination dialog writes one: whole K, rounded up, under
 * 1 MB; then MB with a tenth under 100. */
static void LstSize(Str255 d, uint32_t n)
{
    uint32_t k = (n >> 10) + ((n & 1023) != 0);
    if (k < 1024) {
        PStrCatNum(d, (long)k);
        PStrCat(d, S_DEST_K);
    } else {
        uint32_t mb = k >> 10, rem = k & 1023;
        PStrCatNum(d, (long)mb);
        if (mb < 100) {
            d[++d[0]] = '.';
            d[++d[0]] = (unsigned char)('0' + (((rem << 3) + (rem << 1)) >> 10));
        }
        PStrCat(d, S_DEST_MB);
    }
}

static void LstSum(uint32_t n)
{
    gLstBytes = gLstBytes + n < gLstBytes ? 0xFFFFFFFFUL : gLstBytes + n;
}

/* An entry's line: "Folder:Read Me: 12 K", "Tool: 48 K + 210 K resource",
 * "Folder:". A size the archive does not give is left out. Not inlined:
 * its Str255 would sit in sink_begin's frame under every chain through
 * it, +140 B (tools/stack_depth.py --shell), where it is needed only
 * before the rest of sink_begin runs. */
static __attribute__((noinline)) void LstAdd(const UncEntryInfo *e)
{
    Str255 tail;
    long n = e->name_len;
    tail[0] = 0;
    if (n && e->name[n - 1] == '/') n--;
    if (e->is_dir) {
        PStrCat(tail, ":");
        gLstDirs++;
    } else {
        uint32_t d = e->data_size, r = e->rsrc_size;
        int hasR = r != UNC_SIZE_UNKNOWN && r != 0;
        gLstFiles++;
        if (d != UNC_SIZE_UNKNOWN && (d || !hasR)) {
            PStrCat(tail, ": ");
            LstSize(tail, d);
            LstSum(d);
        }
        if (hasR) {
            PStrCat(tail, tail[0] ? " + " : ": ");
            LstSize(tail, r);
            PStrCat(tail, S_LST_RSRC);
            LstSum(r);
        }
    }
    if (n == 0 ? !TextLine((const uint8_t *)S_REP_UNNAMED,
                           sizeof S_REP_UNNAMED - 1, 0, tail, 0)
               : !TextLine(e->name, n, 0, tail, 1))
        gLstMore++;
}

/* "<archive's name> renamed to <what is on the disk>" — the line this
 * whole report exists for. `what` prefixes it for a folder.
 *
 * `urgent` takes from the reserve the failures hold, and one line does:
 * a folder that could not be numbered and went into another one. An
 * archive that produces it has a hundred alike folder names and so a
 * hundred ordinary rename lines, which is exactly the crowd the reserve
 * exists to keep the consequential line out of (2026-09-03; measured
 * against 101 folders, where the line was dropped without it). */
static void RepRenamedAt(int urgent, const char *what, const uint8_t *orig,
                         int olen, const unsigned char *now, const char *verb)
{
    if (!RepNew(urgent)) return;
    RepCat(what);
    RepCatBytes(orig, olen);
    RepMarkBreak();
    RepCat(verb);
    RepCatP(now);
}

static void RepRenamed(const char *what, const uint8_t *orig, int olen,
                       const unsigned char *now, const char *verb)
{
    RepRenamedAt(0, what, orig, olen, now, verb);
}

/* A name the archive states in characters MacRoman has no byte for.
 * The line names what IS on the disk and not what was asked for,
 * because what was asked for cannot be drawn on this Macintosh at all:
 * a report that printed it would print a row of substitutes twice and
 * call it a rename. */
static void RepLostChars(const char *what, const unsigned char *now)
{
    if (!RepNew(0)) return;
    RepCat(what);
    RepCatP(now);
    RepMarkBreak();
    RepCat(S_REP_LOST_CHARS);
}

/* djb2 over one path component, raw engine bytes. Raw because a
 * component cannot hold a '/' — that is the engine's separator — so its
 * bytes and the name this shell writes are one to one, and any
 * difference at all is a different folder.
 *
 * Shifts and adds: the 68000 has no 32x32 multiply. The length goes in
 * at the end so that a name and the same name repeated cannot agree. */
#include "dir_hash.inc.c"         /* DirHash, which ovl_twin.c has too */

static void RepDirMemo(long dir, uint32_t hash)
{
    if (gDirMemoN >= kDirMemo) return;      /* full: it says nothing, ever */
    gDirMemo[gDirMemoN].dir = dir;
    gDirMemo[gDirMemoN].hash = hash;
    gDirMemoN++;
}

/* Is `dir` this run's, and is it this name's?
 *
 *   0  this run did not make it, or no longer remembers — a folder that
 *      was on the volume before the run reads the same as one the table
 *      had no room for, and both are descended into;
 *   1  this run made it, for a DIFFERENT name: another folder;
 *   2  this run made it for THIS name: the same folder again.
 *
 * A directory can hold more than one row, because a folder that could
 * not be numbered and went into another one is memoed under its own
 * name as well — that is what stops it being announced again by every
 * file inside it. */
static int RepDirKnown(long dir, uint32_t hash)
{
    short i;
    int ours = 0;
    for (i = 0; i < gDirMemoN; i++) {
        if (gDirMemo[i].dir != dir) continue;
        if (gDirMemo[i].hash == hash) return 2;
        ours = 1;
    }
    return ours;
}

/* An entry that failed on its own without stopping the archive, named
 * as the ARCHIVE names it — the file this shell would have written is
 * not on the disk to be looked for, because a failed entry's partial
 * output is deleted. */
static void RepEntryFailed(const uint8_t *orig, int olen, const char *why)
{
    if (!RepNew(1)) return;
    RepCatBytes(orig, olen);
    RepMarkBreak();
    RepCat(why);
}

/* The same, for the failure the engine reports once the entry has been
 * accepted. The reason is what the user can act on, so each says what is
 * wrong rather than naming the error. */
static void RepFailed(const uint8_t *orig, int olen, int status)
{
    if (!RepNew(1)) return;
    RepCatBytes(orig, olen);
    RepMarkBreak();
    switch (status) {
    case UNC_ERR_TOOLARGE:
        RepCat(S_REP_TOOLARGE);
        break;
    case UNC_ERR_MEM:
        RepCat(S_REP_MEM);
        break;
    case UNC_ERR_UNSUPPORTED:
        RepCat(S_REP_UNSUPPORTED);
        break;
    case UNC_ERR_NESTED:
        /* A mail part nested past what the MIME walk follows. The
         * engine's own words, for the reason below. */
        RepCat(": ");
        RepCat(unc_strerror(status));
        break;
    case UNC_ERR_MODULE:
        /* The only case here that does not carry its own sentence, and
         * deliberately: on this target a string literal is .rodata in
         * the A5 world, resident for every extraction, and the engine
         * already has this one word for word. What the user needs first
         * is that the archive is not damaged — it wants a StuffIt 2.0
         * add-on, and only StuffIt Deluxe 2.0 with that module opens
         * it. WHICH module is in the CLI's report and not in this one,
         * for the same reason (cli/main.c, module_name). */
        RepCat(" ");
        RepCat(unc_strerror(status));
        break;
    case UNC_ERR_CRC:
        RepCat(S_REP_CRC);
        break;
    case UNC_ERR_TRUNCATED:
    case UNC_ERR_SEGMENTED:     /* its data was in a part that is missing */
        RepCat(S_REP_TRUNCATED);
        break;
    case UNC_ERR_ENCRYPTED:
    case UNC_ERR_PASSWORD:
        RepCat(S_REP_ENCRYPTED);
        break;
    case UNC_ERR_SINK:
        RepCat(S_REP_SINK);
        break;
    case UNC_ERR_IO:
        RepCat(S_REP_IO);
        break;
    default:
        RepCat(S_REP_FAILED);
        break;
    }
}

/* The last '.' of a name, when what follows it is a 1..4 character
 * alphanumeric extension: its offset, or -1 for a name that has none. */
static int ExtStart(const unsigned char *b, int len)
{
    int i, j, tail;
    for (i = len - 1; i > 0; i--) {
        if (b[i] != '.') continue;
        tail = len - i - 1;
        if (tail < 1 || tail > 4) return -1;
        for (j = i + 1; j < len; j++) {
            unsigned char c = b[j];
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                  (c >= 'a' && c <= 'z')))
                return -1;
        }
        return i;
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* UTF-8 names, folded into the bytes an HFS name holds               */
/* ------------------------------------------------------------------ */

/* MacRoman 0x80..0xFF as Unicode: the standard Apple layout, the same
 * table the Linux CLI carries (cli/main.c). */
static const unsigned short kMacRomanHigh[128] = {
    0x00C4,0x00C5,0x00C7,0x00C9,0x00D1,0x00D6,0x00DC,0x00E1,
    0x00E0,0x00E2,0x00E4,0x00E3,0x00E5,0x00E7,0x00E9,0x00E8,
    0x00EA,0x00EB,0x00ED,0x00EC,0x00EE,0x00EF,0x00F1,0x00F3,
    0x00F2,0x00F4,0x00F6,0x00F5,0x00FA,0x00F9,0x00FB,0x00FC,
    0x2020,0x00B0,0x00A2,0x00A3,0x00A7,0x2022,0x00B6,0x00DF,
    0x00AE,0x00A9,0x2122,0x00B4,0x00A8,0x2260,0x00C6,0x00D8,
    0x221E,0x00B1,0x2264,0x2265,0x00A5,0x00B5,0x2202,0x2211,
    0x220F,0x03C0,0x222B,0x00AA,0x00BA,0x03A9,0x00E6,0x00F8,
    0x00BF,0x00A1,0x00AC,0x221A,0x0192,0x2248,0x2206,0x00AB,
    0x00BB,0x2026,0x00A0,0x00C0,0x00C3,0x00D5,0x0152,0x0153,
    0x2013,0x2014,0x201C,0x201D,0x2018,0x2019,0x00F7,0x25CA,
    0x00FF,0x0178,0x2044,0x20AC,0x2039,0x203A,0xFB01,0xFB02,
    0x2021,0x00B7,0x201A,0x201E,0x2030,0x00C2,0x00CA,0x00C1,
    0x00CB,0x00C8,0x00CD,0x00CE,0x00CF,0x00CC,0x00D3,0x00D4,
    0xF8FF,0x00D2,0x00DA,0x00DB,0x00D9,0x0131,0x02C6,0x02DC,
    0x00AF,0x02D8,0x02D9,0x02DA,0x00B8,0x02DD,0x02DB,0x02C7
};

/* Mac OS X names a file with a letter and its accent apart (Source: TN1150,
 * *Unicode Subtleties*), and so do the archives it makes. Each accent MacRoman
 * has, as its code point less U+0300, then the letters it has it on, each with
 * the one byte for both. tools/run_macnames.py makes the list again. */
static const char kAccents[] =
    "\x00" "A\xCB" "E\xE9" "I\xED" "O\xF1" "U\xF4"
           "a\x88" "e\x8F" "i\x93" "o\x98" "u\x9D"
    "\x01" "A\xE7" "E\x83" "I\xEA" "O\xEE" "U\xF2"
           "a\x87" "e\x8E" "i\x92" "o\x97" "u\x9C"
    "\x02" "A\xE5" "E\xE6" "I\xEB" "O\xEF" "U\xF3"
           "a\x89" "e\x90" "i\x94" "o\x99" "u\x9E"
    "\x03" "A\xCC" "N\x84" "O\xCD" "a\x8B" "n\x96" "o\x9B"
    "\x08" "A\x80" "E\xE8" "I\xEC" "O\x85" "U\x86" "Y\xD9"
           "a\x8A" "e\x91" "i\x95" "o\x9A" "u\x9F" "y\xD8"
    "\x0A" "A\x81" "a\x8C"
    "\x27" "C\x82" "c\x8D";

/* The byte for letter `c` with accent `m`, 0 for none. */
static uint8_t WithAccent(uint8_t c, uint8_t m)
{
    const uint8_t *p = (const uint8_t *)kAccents;
    const uint8_t *end = p + sizeof kAccents - 1;
    uint8_t on = 0;

    while (p < end) {
        if (*p < 0x40) { on = (uint8_t)(*p++ == m); continue; }
        if (on && *p == c) return p[1];
        p += 2;
    }
    return 0;
}

/* One engine path, UTF-8 -> MacRoman, IN PLACE. Returns the new length
 * and sets one bit of *lost per path component that lost a character.
 * Nothing is written past the new length: a comment marked
 * UNC_META_CMT_UTF8 is folded here too, in the engine's own buffer,
 * which has no byte after it to spare (include/macextract.h).
 *
 * An HFS name is MacRoman bytes and StuffIt 5 states its names in UTF-8
 * (macextract.h, `name_utf8`), so without this the Macintosh writes the
 * same mojibake the Linux CLI wrote until 2026-09-22. The whole path is
 * folded at the door rather than component by component, so that the
 * folder walk, the folder hash, the 31-character cut and every line of
 * the report go on seeing one name, of one length, in one encoding.
 * Two properties make that safe: UTF-8 never puts a 0x2F byte inside a
 * multi-byte sequence, so the engine's '/' separators survive, and the
 * fold only ever shortens, so the output never overtakes the input.
 *
 * A code point MacRoman has no byte for becomes '_' — every Japanese
 * name in the corpus is one, and no System that boots on a 68000 Mac
 * Plus can draw it. A byte that does not begin a valid sequence is
 * passed through as itself: the name is then not UTF-8, the only other
 * encoding this shell knows is MacRoman, and passing it on is what
 * happened before this function existed. That rule is stated rather
 * than measured — all 525 entries of the 31 StuffIt 5 fixtures here
 * are valid UTF-8.
 *
 * 68000: one pass, byte-wise, no recursion, no allocation. */
static int Utf8ToMacRoman(uint8_t *p, int len, uint32_t *lost)
{
    int i = 0, o = 0, comp = 0;

    *lost = 0;
    while (i < len) {
        uint8_t b = p[i];
        uint32_t cp;
        int n, k, ok;

        if (b < 0x80) {                       /* ASCII, separators and all */
            if (b == '/' && comp < 31) comp++;
            p[o++] = b;
            i++;
            continue;
        }
        if      ((b & 0xE0) == 0xC0) { cp = (uint32_t)(b & 0x1F); n = 1; }
        else if ((b & 0xF0) == 0xE0) { cp = (uint32_t)(b & 0x0F); n = 2; }
        else if ((b & 0xF8) == 0xF0) { cp = (uint32_t)(b & 0x07); n = 3; }
        else                         { p[o++] = b; i++; continue; }
        ok = (i + n < len);
        for (k = 1; ok && k <= n; k++)
            if ((p[i + k] & 0xC0) != 0x80) ok = 0;
        if (!ok) { p[o++] = b; i++; continue; }
        for (k = 1; k <= n; k++)
            cp = (cp << 6) | (uint32_t)(p[i + k] & 0x3F);
        i += n + 1;
        if (cp >= 0x300 && cp <= 0x327 && o) {
            uint8_t one = WithAccent(p[o - 1], (uint8_t)(cp - 0x300));
            if (one) { p[o - 1] = one; continue; }
        }
        /* A sequence that codes a value below 0x80 is overlong, and an
         * overlong '/' would put a separator inside a component. It is
         * not a character this can write either way. */
        ok = 0;
        if (cp >= 0x80) {
            for (k = 0; k < 128; k++)
                if ((uint32_t)kMacRomanHigh[k] == cp) {
                    p[o++] = (uint8_t)(0x80 + k);
                    ok = 1;
                    break;
                }
        }
        if (!ok) {
            p[o++] = '_';
            *lost |= (uint32_t)1 << comp;
        }
    }
    return o;
}

/* One engine path component -> Pascal Str63: undo the '/'->':' swap,
 * strip any stray ':' (illegal in an HFS name), fit it into 31 chars.
 *
 * THE EXTENSION IS KEPT and the stem is what gets cut, so
 * `LongDocumentName.txt` becomes `LongDocumen.txt` and never
 * `LongDocumentName.tx`. A Macintosh file is opened by the type and
 * creator sink_end stamps on it — but a file that arrived WITH a suffix
 * generally came off a machine that has neither, and carries no fork
 * and no Finder types for this shell to stamp, so the suffix is the
 * only thing that says what opens it (2026-08-29, at the maintainer's
 * ask; it was the first thing cut for a few hours, which was backwards).
 *
 * Returns nonzero when the result is NOT the archive's own name, which
 * is what puts a line in the report. */
static int ComponentToStr63(const uint8_t *comp, int len, Str63 out)
{
    int i, o = 0, stem = len, ext = -1;

    if (len > 31) {
        ext = ExtStart(comp, len);
        /* 31 minus the suffix has to leave a stem to cut down to. */
        if (ext > 0 && 31 - (len - ext) >= 1) stem = 31 - (len - ext);
        else ext = -1;
    }
    for (i = 0; i < stem && o < 31; i++) {
        unsigned char b = comp[i];
        if (b == ':') b = '/';           /* reversible swap undone */
        out[++o] = b;
    }
    if (ext > 0)
        for (i = ext; i < len && o < 31; i++) {
            unsigned char b = comp[i];
            if (b == ':') b = '/';
            out[++o] = b;
        }
    if (o == 0) out[++o] = '_';
    out[0] = (unsigned char)o;
    return o != len;
}

/* Insert a collision suffix "~1".."~99" BEFORE the extension, within 31
 * chars: `bababibibo.txt` numbers to `bababibibo~1.txt`, and a name with
 * no room left for the whole stem loses stem rather than suffix. The
 * extension survives here for the same reason it survives the cut above.
 *
 * TWO digits since 2026-08-29, because one is not enough: names that are
 * alike for 31 characters differ after it, and an archive holding
 * eighteen photographs called "Photograph Of The Summer Of 1994 noNN"
 * ran out at "~9" — measured on a Mac Plus, where it then took the whole
 * extraction down with it (BLOCKERS.md). */
static void BumpName(Str63 name, int attempt)
{
    Str63 tmp;
    int len = name[0];
    int ext = ExtStart(name + 1, len);
    int extlen = ext > 0 ? len - ext : 0;
    int sufflen = attempt > 9 ? 3 : 2;
    int stem = ext > 0 ? ext : len;
    int o = 0, i;

    if (31 - extlen - sufflen < 1) { extlen = 0; ext = -1; }  /* no room */
    if (stem > 31 - extlen - sufflen) stem = 31 - extlen - sufflen;
    for (i = 0; i < stem; i++) tmp[++o] = name[i + 1];
    tmp[++o] = '~';
    if (sufflen == 3) tmp[++o] = (unsigned char)('0' + attempt / 10);
    tmp[++o] = (unsigned char)('0' + attempt % 10);
    for (i = 0; i < extlen; i++) tmp[++o] = name[ext + i + 1];
    tmp[0] = (unsigned char)o;
    BlockMoveData(tmp, name, o + 1);
}

/* DirCreate via the parameter-block call (the Multiversal interfaces
 * expose PBDirCreateSync only; HFileParam.ioDirID carries the parent
 * in and the new directory id out). */
static OSErr MyDirCreate(short vRefNum, long parent, StringPtr name,
                         long *created)
{
    HParamBlockRec pb;
    OSErr err;
    pb.fileParam.ioCompletion = NULL;
    pb.fileParam.ioNamePtr = name;
    pb.fileParam.ioVRefNum = vRefNum;
    pb.fileParam.ioDirID = parent;
    err = PBDirCreateSync(&pb);
    *created = pb.fileParam.ioDirID;
    return err;
}

/* Create (or descend into) one directory level, NUMBERING a folder whose
 * shortened name is already taken by a different folder of this run —
 * `Correspondence With The Publisher A` and `...B` shorten alike and
 * become `Correspondence With The Publish` and
 * `Correspondence With The Publ~1`, the way two files in that position
 * are numbered by `BumpName`. Until 2026-09-03 the second folder was
 * descended into and the two archive folders became one on disk
 * (OPEN_ITEMS.md, at the maintainer's ask).
 *
 * `name` carries the number back out, so the caller reports the name
 * that is on the disk. `*isNew` says whether this walk made the
 * directory — a folder is reported once, where it is made — `*numbered`
 * that the name on the disk is not the one that went in, and `*merged`
 * that a folder went into one this run had made for another name after
 * all, which is what happens past `~99`.
 *
 * A directory THIS RUN DID NOT MAKE is descended into below the top
 * level: inside a folder this run made, nothing else can be there. At
 * the TOP (`top`), it is numbered instead — a folder the user already
 * had, or one an earlier run left, gets a `~1` beside it, and the files
 * inside keep their own names. Until 2026-10-11 it was descended into
 * there too, and a second extraction of one archive put `name~1` files
 * through the first one's tree (DECISIONS.md 2026-10-11, *the folder
 * that is already there*). */
static unsigned long DirMd(short vol, long dir, unsigned long md,
                           unsigned short fl);
static void DirHold(MacSink *s, long dir);

/* Looked up FIRST, and created only when the name is free: the parent's
 * date is held (DirHold) only before a create that will happen, so
 * descending into a folder that is already there — every component of
 * every path — costs one catalog call and touches no cache. Until
 * 2026-10-17 it created first and read dupFNErr as "already there", two
 * calls on that path. */
static OSErr EnsureDir(MacSink *s, long parent, Str63 name, uint32_t hash,
                       int top, long *dirID, int *isNew, int *merged,
                       int *numbered)
{
    short vRefNum = s->vRefNum;
    Str63 base;
    int attempt;

    *isNew = 0;
    *merged = 0;
    *numbered = 0;
    BlockMoveData(name, base, name[0] + 1);

    for (attempt = 0; ; attempt++) {
        uint32_t seen;
        /* The lookup's block and the create's, one after the other in one
         * union: the two side by side, the create inlined from
         * MyDirCreate, were 96 B more of sink_begin's frame. */
        union { CInfoPBRec c; HParamBlockRec h; } u;
#define pb u.c
        Str63 tmp;
        OSErr err;
        /* There already: file or folder? */
        BlockMoveData(name, tmp, name[0] + 1);
        pb.dirInfo.ioNamePtr = tmp;
        pb.dirInfo.ioVRefNum = vRefNum;
        pb.dirInfo.ioDrDirID = parent;
        pb.dirInfo.ioFDirIndex = 0;
        err = PBGetCatInfoSync(&pb);
        if (err == fnfErr) {
            DirHold(s, parent);
            u.h.fileParam.ioCompletion = NULL;
            u.h.fileParam.ioNamePtr = name;
            u.h.fileParam.ioVRefNum = vRefNum;
            u.h.fileParam.ioDirID = parent;
            err = PBDirCreateSync(&u.h);         /* MyDirCreate's call */
            if (err != noErr) return err;
            *dirID = u.h.fileParam.ioDirID;
            *isNew = 1;
            if (top && gDirMemoN >= kDirMemo) gTopLost = true;
            return noErr;
        }
        if (err != noErr) return err;
        if (!(pb.dirInfo.ioFlAttrib & ioDirMask)) {
            /* A FILE holds the name: the folder is numbered past it, as
             * past a folder already there, and the file is not touched.
             * At the top that is the layer this archive came out of
             * (`Foo.hqx` holding `Foo` holding `Foo/`), or the archive
             * extracted beside itself (DECISIONS.md 2026-11-07, *the
             * file in the folder's place*); below it, an archive holding
             * both `X` and `X/`, whose every entry under `X/` failed
             * until the same day (*the folder numbered past a file*). */
            if (attempt >= 99) return dupFNErr;
        } else {
            *dirID = pb.dirInfo.ioDrDirID;
            seen = (uint32_t)RepDirKnown(*dirID, hash);
            if (top && seen == 0 && !gTopLost)
                seen = 1;                /* already there: not ours */
            if (seen != 1) return noErr; /* not ours, or the same folder */
            /* Ours, under another name: a different folder. Number it —
             * unless the numbers have run out, where merging is what is
             * left and is what this shell did with every one of them
             * before. `BumpName` writes two digits and no more.
             *
             * The merged folder is memoed under its own name too, so the
             * files inside it descend quietly instead of announcing the
             * merge once each. */
            if (attempt >= 99) {
                *merged = 1;
                RepDirMemo(*dirID, hash);
                return noErr;
            }
        }
        BlockMoveData(base, name, base[0] + 1);
        BumpName(name, attempt + 1);
        *numbered = 1;
    }
#undef pb
}

/* ------------------------------------------------------------------ */
/* File Manager via explicit HFS param blocks                         */
/* ------------------------------------------------------------------ */
/* Drive the traps through param blocks we fill in ourselves, zeroing the whole
 * block first. This is what made the Mac shell work at all, after a long
 * period in which every open silently failed.
 *
 * The field that mattered is ioMisc, measured 2026-10-13: Retro68's
 * HOpen/HOpenRF glue leaves it as stack garbage and the File Manager uses it
 * as an access path buffer. Rebuilding the M10-era shell with a verbatim copy
 * of that glue fails, and the same copy with ioMisc = NULL alone passes
 * (DECISIONS.md, *the bug was the footnote*; tools/retro68-hopen-repro/).
 *
 * Field layout: Multiversal CIncludes HParamBlockRec. */
static OSErr MyOpenFork(short vol, long dir, ConstStr255Param name,
                        SignedByte perm, int rsrc, short *refOut)
{
    HParamBlockRec pb;
    unsigned char q[65];
    long z;
    OSErr err;
    *refOut = 0;
    for (z = 0; z < (long)sizeof pb; z++) ((char *)&pb)[z] = 0;
    /* A data fork whose name begins with a period is opened as a partial
     * pathname, a colon first. _Open looks for a DRIVER of the name before
     * the File Manager sees it: "All drivers, exclusive of desk
     * accessories, must have a name that begins with a period; otherwise,
     * the Open call is passed on to the File Manager" (Inside Macintosh
     * IV, The Device Manager), and "if the first character of a pathname
     * is a colon ... it must be a partial pathname" (IV, The File
     * Manager). A tar's `.Sony` or `.AOut` opened the disk or the serial
     * driver for writing (measured, 6.0.8). _OpenRF is the File Manager's
     * alone. No name here is longer than a Str63. */
    if (!rsrc && name[0] > 0 && name[0] < 64 && name[1] == '.') {
        q[0] = (unsigned char)(name[0] + 1);
        q[1] = ':';
        BlockMoveData(name + 1, q + 2, name[0]);
        name = q;
    }
    pb.ioParam.ioNamePtr = (StringPtr)name;
    pb.ioParam.ioVRefNum = vol;
    pb.ioParam.ioPermssn = perm;
    pb.fileParam.ioDirID = dir;
    err = rsrc ? PBHOpenRFSync(&pb) : PBHOpenSync(&pb);
    *refOut = pb.ioParam.ioRefNum;
    return err;
}

/* Create a file (type/creator are stamped later by sink_end). */
static OSErr MyHCreate(short vol, long dir, ConstStr255Param name)
{
    HParamBlockRec pb;
    long z;
    for (z = 0; z < (long)sizeof pb; z++) ((char *)&pb)[z] = 0;
    pb.ioParam.ioNamePtr = (StringPtr)name;
    pb.ioParam.ioVRefNum = vol;
    pb.fileParam.ioDirID = dir;
    return PBHCreateSync(&pb);
}

/* Delete a file — used to remove the partial output of an entry that was
 * cancelled or failed (the file was created in sink_begin before decoding). */
static OSErr MyHDelete(short vol, long dir, ConstStr255Param name)
{
    HParamBlockRec pb;
    long z;
    for (z = 0; z < (long)sizeof pb; z++) ((char *)&pb)[z] = 0;
    pb.ioParam.ioNamePtr = (StringPtr)name;
    pb.ioParam.ioVRefNum = vol;
    pb.fileParam.ioDirID = dir;
    return PBHDeleteSync(&pb);
}
#if !defined(UNC_MAC_AUTOTEST) && !defined(UNC_SINK_TEST)
/* The surrounding folder (DECISIONS.md 2026-12-13, *the folder around the
 * root*): each layer is written into a new folder named after the archive
 * the user opened, and SurEnd takes out the one item of a folder that
 * holds one. gSurState: 0 not made yet, 1 made (gSurDir), 2 none. Statics,
 * not the sink's: a Tome's pass over its resource fork (ExtractOne, gFork
 * 2) is a new sink whose parts go in the same folder. */
static ConstStr255Param gArcName;   /* what the user opened (layer 0) */
static long gSurDir;
static short gSurLen;               /* of it, its suffixes off */

__attribute__((noinline)) static void SurMake(MacSink *s)
{
    Str63 nm;
    long dir;
    int n, i, attempt;
    OSErr err;

    gSurState = 2;
    gSurDir = 0;                   /* until this layer has one */
    /* An HFS name already: its suffixes come off, ".sit.hqx" as two, a
     * suffix being 1 to 3 characters after the last '.' that do not start
     * with a digit ("Foo 1.2" keeps its ".2"; a part's ".#1" goes). */
    n = gArcName[0];
    for (;;) {
        for (i = n; i > 1 && gArcName[i] != '.'; i--) ;
        if (i <= 1 || n - i > 3 ||
            (gArcName[i + 1] >= '0' && gArcName[i + 1] <= '9')) break;
        n = i - 1;
    }
    gSurLen = (short)n;
    for (attempt = 0; ; attempt++) {
        BlockMoveData(gArcName, nm, n + 1);
        nm[0] = (unsigned char)n;
        if (attempt) BumpName(nm, attempt);
        err = MyDirCreate(s->vRefNum, s->rootDirID, nm, &dir);
        if (err == noErr) break;
        if (err != dupFNErr || attempt >= 99) return;   /* flat, as before */
    }
    s->rootDirID = gSurDir = dir;
    gSurState = 1;
}
#endif

/* Unlock one file (PBHRstFLock): an envelope layer the archive locked has
 * to be unlocked before the unwrap can delete it. StampCat does the
 * locking, last, after the forks and the catalog entry. */
static OSErr MyHUnlock(short vol, long dir, ConstStr255Param name)
{
    HParamBlockRec pb;
    long z;
    for (z = 0; z < (long)sizeof pb; z++) ((char *)&pb)[z] = 0;
    pb.ioParam.ioNamePtr = (StringPtr)name;
    pb.ioParam.ioVRefNum = vol;
    pb.fileParam.ioDirID = dir;
    return PBHRstFLockSync(&pb);
}

/* A folder's modification date, held across the changes INSIDE it.
 *
 * The File Manager sets a folder's modification date to now whenever an
 * item is created in it or deleted from it, so a folder stamped with its
 * archived date when its entry arrived lost that date to the first file
 * written inside (DECISIONS.md 2026-10-16, *the folders that lost their
 * icons*). Rather than remember every folder's date until the run ends —
 * a table, and a bound on how many folders keep theirs — the date of the
 * folder being written into is held while the run writes there, and put
 * back when it moves on (DirHold, below): constant memory, no limit
 * (DECISIONS.md 2026-10-17, *the metadata, carried to the disk*, *the date
 * held once per folder*). The destination folder itself is never held: it
 * is the user's, and its date should say it changed.
 *
 * A folder is addressed by its directory ID with ioFDirIndex = -1 (Inside
 * Macintosh: Files, PBGetCatInfo), which returns its parent and name; the
 * write goes back through that name and parent, the ordinary way.
 *
 * One function for both halves: DirMd(dir, 0) reads, DirMd(dir, md) puts
 * md back. 0 is "could not read" and "nothing to put", and dir 0 — which
 * no folder has — is how a caller says "the destination": nothing then. */
static unsigned long DirMd(short vol, long dir, unsigned long md,
                           unsigned short fl)
{
    CInfoPBRec pb;
    unsigned char nm[32];           /* a Str31: an HFS name is 31 at most */
    long z;
    if (!dir) return 0;
    for (z = 0; z < (long)sizeof pb; z++) ((char *)&pb)[z] = 0;
    pb.dirInfo.ioNamePtr = nm;
    pb.dirInfo.ioVRefNum = vol;
    pb.dirInfo.ioFDirIndex = -1;
    pb.dirInfo.ioDrDirID = dir;
    if (PBGetCatInfoSync(&pb) != noErr) return 0;
    if (md || fl) {
        if (md) pb.dirInfo.ioDrMdDat = md;
        pb.dirInfo.ioDrUsrWds.frFlags |= fl;
        pb.dirInfo.ioFDirIndex = 0;
        pb.dirInfo.ioDrDirID = pb.dirInfo.ioDrParID;
        PBSetCatInfoSync(&pb);
    }
    return pb.dirInfo.ioDrMdDat;
}

/* The one-entry cache over DirMd. Before a create or delete in `dir`, its
 * date is read and held, and the folder held before it is given its date
 * back first; so the three catalog calls are paid once per CHANGE of
 * folder, not per item, and entries of one folder normally arrive
 * together. Every folder but the held one has its date right at every
 * moment, which is what makes reading `dir`'s date here safe. The
 * destination is never held. DirFlush ends the hold: RunExtract calls it
 * once the engine returns, before anything outside the sink touches the
 * volume (ExtractOne's envelope-layer delete). Replaced a hold per item on
 * 2026-10-17, which cost up to 13.5 % at 1x to a floppy (DECISIONS.md,
 * *the date held once per folder*). */
static void DirFlush(MacSink *s)
{
    if (s->heldDir) DirMd(s->vRefNum, s->heldDir, s->heldMd, 0);
    s->heldDir = 0;
}

/* The held-back custom-icon bit, set: RunExtract calls it once the engine
 * returns, after DirFlush. Set as the folder was made, the Mac OS 9.2
 * Finder drew it generic on the Desktop before its "Icon\r" existed and
 * never looked again; set last, it drew the icon (emulated, DECISIONS.md
 * 2026-10-19, *the icon that came late*). */
static void IconFlush(MacSink *s)
{
    if (s->iconDir) DirMd(s->vRefNum, s->iconDir, 0, 0x0400);
    s->iconDir = 0;
}

static void DirHold(MacSink *s, long dir)
{
    if (dir == s->rootDirID || dir == s->heldDir) return;
    DirFlush(s);
    s->heldMd = DirMd(s->vRefNum, dir, 0, 0);
    if (s->heldMd) s->heldDir = dir;
}

/* Set where a create fails with dskFulErr as well as where a write does;
 * defined below, with the reason it is file-scope. */
static OSErr gLastWriteErr;

/* Under UNC_AT_TIMING only, the two entry points that do catalog work are
 * wrapped so their ticks are billed to the File Manager rather than to the
 * engine. The shipping build has no wrapper and no extra frame: the sink
 * runs inside a measured call-depth budget (FORMATS.md, *Stack*). */
#ifdef UNC_AT_TIMING
static int sink_begin_inner(void *ctx, const UncEntryInfo *info);
static int sink_begin(void *ctx, const UncEntryInfo *info)
{
    TK_T0;
    {
        int r = sink_begin_inner(ctx, info);
        TK_ADD(gTkMeta);
        return r;
    }
}
#define SINK_BEGIN sink_begin_inner
#else
#define SINK_BEGIN sink_begin
#endif

#define kTooBig 1        /* not an OSErr: see SINK_BEGIN's create loop */

static void StampCat(MacSink *s);

/* ------------------------------------------------------------------ */
/* The Macintosh's own zone, for the dates the engine marks as instants */
/* ------------------------------------------------------------------ */

/* The engine writes an instant (a Unix time, a FILETIME, AppleSingle's
 * GMT seconds) as the Macintosh date whose wall clock reads it in UTC,
 * and marks it (UNC_META_*_UTC, macextract.h). A Macintosh date is the
 * wall clock of its own zone, so this adds the machine's offset east of
 * GMT to each marked date, and leaves every other one alone. Where the
 * machine cannot say what its zone is, the offset is 0 and the date is
 * written in UTC, as before. That is a behaviour that differs by System,
 * decided by the maintainer as the exception to one behaviour on every
 * System (DECISIONS.md 2026-10-17, *dates in the Macintosh's own zone*).
 *
 * The offset is read once per launch, the first time an entry has a
 * marked date: mpack's method (reference/mpack/macmpack.c, rfc822_date),
 * each step with its own guard.
 *  1. A 128K ROM or later: the low-memory word ROM85 (0x028E) is
 *     positive, as mac/ovl_reloc.c's flush reads it; a 64K ROM has no
 *     trap table to ask the next question of.
 *  2. The Gestalt trap is implemented: its OS-trap address is not the
 *     Toolbox _Unimplemented's — mpack's TrapAvailable (reference/mpack/
 *     macninit.c), with Multiverse.h's GetOSTrapAddress (0xA346) and
 *     GetToolTrapAddress (0xA746). System 3.0 has no Gestalt, and a call
 *     to an unimplemented trap is a system error.
 *  3. Gestalt(gestaltScriptMgrVersion) answers noErr and at least 200,
 *     mpack's own comparison, decimal as it wrote it; ReadLocation was
 *     the Script Manager's (Inside Macintosh: Operating System
 *     Utilities, Table 4-4).
 *  4. ReadLocation's 12 bytes: latitude, longitude, then dlsDelta in the
 *     byte at 8 and gmtDelta, "seconds east of GMT", in the 3 bytes at 9,
 *     sign-extended from bit 23 (Inside Macintosh: Operating System
 *     Utilities, *The Geographic Location Record* and Listing 4-9). "If
 *     the geographic location record has never been set, all fields
 *     contain 0" (the same chapter): then the zone is unknown.
 * gmtDelta is taken whole and dlsDelta is not added: mpack labels a
 * gmtDelta of -4 h with dlsDelta's bit 7 set "EDT", Info-ZIP's MacZip
 * (unzip60/macos/source/mactime.c, GMTDelta) uses gmtDelta alone, and
 * Mini vMac fills the field from the host's tm_gmtoff, daylight saving
 * included (OSGLUXWN.c) — three readings that the current offset is
 * gmtDelta, none of them Apple's. Measured on Mac OS 9.2.2 on 2026-10-18,
 * Paris with automatic daylight saving, in summer time: a 22:51 UTC date
 * came out 0:51, so 9.2.2's gmtDelta includes the hour; 7.6.1 with Map
 * at Paris and daylight saving unticked gave +1 (DECISIONS.md). Only the
 * offset NOW is known, so a date from the other half of the year is a
 * daylight-saving hour out, as Info-ZIP's own caveat says of its port. */
#ifdef UNC_SINK_TEST
#define ZoneProbe() gMockZone          /* tests/mac_sink_test.c sets it */
#else
__attribute__((noinline)) static long ZoneProbe(void)
{
    unsigned char loc[12];
    long resp = 0, d;
    int k, any = 0;
    if (*(const short *)0x028EL <= 0) return 0;          /* ROM85 */
    if (GetOSTrapAddress(0xA1AD) == GetToolTrapAddress(_Unimplemented))
        return 0;
    if (Gestalt('scri', &resp) != noErr || resp < 200) return 0;
    {
        /* ReadLocation inline: the record's address in A0, then
         * MOVE.L #$000C00E4,D0 (12 bytes of extended parameter RAM from
         * 0xE4) and _ReadXPRam. Source: Universal Interfaces 3.4,
         * OSUtils.h (`#pragma parameter ReadLocation(__A0)`,
         * FOURWORDINLINE(0x203C, 0x000C, 0x00E4, 0xA051)), the same words
         * in OSUtils.p and as the _ReadLocation macro in OSUtils.a. */
        register unsigned char *a0 __asm__("a0") = loc;
        __asm__ volatile (".short 0x203C, 0x000C, 0x00E4, 0xA051"
                          : "+r" (a0)
                          :
                          : "d0", "d1", "d2", "a1", "cc", "memory");
    }
    for (k = 0; k < 12; k++) any |= loc[k];
    if (!any) return 0;                                   /* never set */
    d = ((long)loc[9] << 16) | ((long)loc[10] << 8) | loc[11];
    if (d & 0x00800000L) d |= (long)0xFF000000L;
    return d;
}
#endif

/* The offset, or kZoneUnread until the first marked date asks: no
 * gmtDelta reaches it, the field being 24 bits wide. */
#define kZoneUnread 0x7FFFFFFFL
static long gZone = kZoneUnread;

/* One marked date, moved into the machine's zone. A date the offset
 * would carry out of a Macintosh date's range, or to 0 ("not stated"),
 * stays in UTC. */
__attribute__((noinline)) static void ZoneMove(uint32_t *d)
{
    uint32_t t = *d, u = t + (uint32_t)gZone;
    if (t && u && (gZone > 0 ? u > t : u < t)) *d = u;
}

/* The marked dates of `e`, each moved (ZoneMove). */
static void ZoneShift(UncEntryInfo *e)
{
    uint8_t m = e->meta;
    if (!(m & (UNC_META_CR_UTC | UNC_META_MD_UTC | UNC_META_BK_UTC)))
        return;
    if (gZone == kZoneUnread) gZone = ZoneProbe();
    if (m & UNC_META_CR_UTC) ZoneMove(&e->create_date);
    if (m & UNC_META_MD_UTC) ZoneMove(&e->mod_date);
    if (m & UNC_META_BK_UTC) ZoneMove(&e->backup_date);
}

static int SINK_BEGIN(void *ctx, const UncEntryInfo *info)
{
    MacSink *s = (MacSink *)ctx;
    long dir = s->rootDirID;
    int start = 0, i, attempt;
    int leafStart = 0, leafLen = 0, leafChanged = 0, leafLost = 0;
    const uint8_t *nm;
    int nlen, comp_i = 0;
    uint32_t lost = 0;
    OSErr err;

    /* The decoder is set up: read ahead before the destination is
     * touched, a set as much of it as fits (SegFill), a plain archive its
     * first block, read by asking for one byte through the cache and
     * putting it back. Read at the decoder's next read instead, after this
     * entry's file was created, it cost one floppy drive two swaps:
     * archive, destination, archive, destination (the maintainer's Mac
     * Plus, 2026-12-12). A layer a Read lists writes nothing, so it has
     * no swap to save and no read-ahead: the block, all that is free but
     * kCacheKeep, left a 512 KB Mac's listing 184 entries of 4,000
     * (interactive.py --read, 2026-12-13). */
    if (!gCacheOn && !gLstOnly) {   /* a Read's listing writes nothing */
        gCacheOn = 1;
        if (gCacheHost && gCacheHost->fill)
            gCacheHost->fill(gCacheHost, gCachePart);
        else if (gCacheIO && gCacheIO->refNum) {
            uint8_t one;
            if (fio_read(gCacheIO, &one, 1) == 1) gCacheIO->pos--;
        }
    }
    s->cur = *info;
    ZoneShift(&s->cur);   /* before StampCat or a folder's held date */
    s->entries++;
    /* StuffIt 5's names are UTF-8; an HFS name is MacRoman bytes. The
     * fold happens once, here, and everything below sees one encoding
     * (Utf8ToMacRoman). It shortens in place, so `s->cur` — this
     * shell's own copy — is where it lands, and the report, the failure
     * lines and the folder hashes all read the folded bytes. */
    if (info->name_utf8) {
        s->cur.name_len = (uint16_t)Utf8ToMacRoman(s->cur.name,
                                                   (int)info->name_len, &lost);
        s->cur.name[s->cur.name_len] = 0;
    }
    /* A UTF-8 comment (a pax record's, or Mac OS X's Spotlight comment)
     * folds the same way, where the engine keeps it — macextract.h lets
     * a host shorten it in place — so that the Desktop Manager is handed
     * MacRoman. A character MacRoman lacks becomes '_' and nothing
     * reports it: the comment is worth less than the name. */
    if ((info->meta & UNC_META_CMT_UTF8) && s->cur.comment_len) {
        uint32_t clost;
        s->cur.comment_len = (uint16_t)Utf8ToMacRoman(
            (uint8_t *)s->cur.comment, (int)s->cur.comment_len, &clost);
    }
    nm = s->cur.name;
    nlen = (int)s->cur.name_len;
    /* A Read: the line, and on the last layer nothing else. */
    if (gRead) {
        LstAdd(&s->cur);
        if (gLstOnly) return 1;
    }
#if !defined(UNC_MAC_AUTOTEST) && !defined(UNC_SINK_TEST)
    if (!gSurState) {
        SurMake(s);
        dir = s->rootDirID;
    }
#endif
#ifndef UNC_MAC_STAGE_WRITES
    s->openRef = 0;
    s->openIsRsrc = 0;
    s->dataPos = s->rsrcPos = 0;
    s->dataSized = s->rsrcSized = 0;
    s->wrErr = 0;
#else
    s->dataBuf = s->rsrcBuf = NULL;
    s->dataLen = s->dataCap = s->rsrcLen = s->rsrcCap = 0;
    s->bufErr = 0;
#endif

    /* Walk the '/'-separated engine path, creating directories. */
    for (i = 0; i <= nlen; i++) {
        if (i == nlen || nm[i] == '/') {
            Str63 comp;
            int changed;
            /* A folder the previous entries already resolved: the same
             * bytes up to here, every component before this one having
             * matched too (the memo is only read in order). */
            if (i < nlen && comp_i < s->memoN && s->memoEnd[comp_i] == i) {
                int j = start;
                while (j < i && nm[j] == s->memoPath[j]) j++;
                if (j == i) {
                    dir = s->memoDir[comp_i];
                    comp_i++;
                    start = i + 1;
                    continue;
                }
            }
            changed = ComponentToStr63(nm + start, i - start, comp);
            int compLost = (lost >> (comp_i < 31 ? comp_i : 31)) & 1;
            comp_i++;
            if (i == nlen && !info->is_dir) {
                BlockMoveData(comp, s->curName, comp[0] + 1);
                s->curDirID = dir;
                leafStart = start;
                leafLen = i - start;
                leafChanged = changed;
                leafLost = compLost;
            } else {
                int isNew = 0, merged = 0, numbered = 0;
                long parent = dir;
                uint32_t h = DirHash(nm + start, i - start);
                err = EnsureDir(s, dir, comp, h,
                                dir == s->rootDirID, &dir,
                                &isNew, &merged, &numbered);
                /* Recorded for the next entry: component comp_i - 1 ends
                 * at i. What the memo held past it described another
                 * path, so it goes. */
                if (err == noErr && i < nlen && comp_i <= kMemoComps &&
                    i <= kMemoPath) {
                    int k = comp_i - 1;
                    BlockMoveData(nm + start, s->memoPath + start,
                                  i - start);
                    s->memoEnd[k] = (uint8_t)i;
                    s->memoDir[k] = dir;
                    s->memoN = k + 1;
                }
                if (err != noErr) {
                    /* Named either way: a full catalog stops the run
                     * here, before end_entry, which is where a failed
                     * write is named, and the alert says "Disk full." */
                    RepEntryFailed(nm + start, i - start,
                                   S_REP_DIR_FAILED);
                    s->errors++;
                    if (err == dskFulErr) {             /* the run is over */
                        gLastWriteErr = err;
                        return -1;
                    }
                    return 1;                           /* this entry only */
                }
                /* A folder is reported once, where it is made: the name
                 * the archive gave it and the name it is under on the
                 * disk, whether the cut to 31 characters changed it or
                 * the numbering did. `merged` is the one case left where
                 * two archive folders really are one on the disk — the
                 * numbers ran out — and it says so in different words,
                 * because what happened to the user's files is
                 * different: nothing is lost, but two folders are now
                 * one. */
                if (isNew) {
                    if (compLost)
                        RepLostChars(S_REP_FOLDER, comp);
                    else if (changed || numbered)
                        RepRenamed(S_REP_FOLDER, nm + start, i - start,
                                   comp, S_REP_RENAMED);
                    RepDirMemo(dir, h);
                } else if (merged) {
                    RepRenamedAt(1, S_REP_FOLDER, nm + start, i - start,
                                 comp, S_REP_COMBINED);
                }
                /* The folder's own entry: its Finder flags, which is where
                 * a folder says it has a custom icon (0x0400) — without
                 * them an icon collection comes out as plain folders
                 * (DECISIONS.md 2026-10-16, *the folders that lost their
                 * icons*). Not on a folder merged into another. */
                if (i == nlen) {
                    if (!merged) {
                        BlockMoveData(comp, s->curName, comp[0] + 1);
                        s->curDirID = parent;
                        StampCat(s);
                    }
                    return 1;                        /* dir entry done */
                }
            }
            start = i + 1;
        }
    }

    /* Create the file, bumping the name on collisions ("name~1"...). */
    {
        Str63 base;
        BlockMoveData(s->curName, base, s->curName[0] + 1);
        for (attempt = 0; ; attempt++) {
            /* A fork of 2 GB or more cannot be written here: the File
             * Manager's offsets are a signed long, so SetEOF took
             * 2,300,000,000 as negative and the run ended on "The disk is
             * full" with 110 GB free (Mac OS 9.2.2, HFS+, 2026-10-14). So it
             * fails here, as this entry alone, before the file is made: the
             * test is 0x80000000 up to, not including, UNC_SIZE_UNKNOWN, and
             * kTooBig is no OSErr — they are all negative (DECISIONS.md
             * 2026-10-14, *the file the disk was too full for*). */
            DirHold(s, s->curDirID);
            err = (info->data_size - 0x80000000UL < 0x7FFFFFFFUL ||
                   info->rsrc_size - 0x80000000UL < 0x7FFFFFFFUL)
                  ? kTooBig
                  : MyHCreate(s->vRefNum, s->curDirID, s->curName);
            if (err == noErr) {
                GetDateTime(&s->madeAt);
                break;
            }
            if (err != dupFNErr || attempt >= 99) {
                /* One entry's name, not the archive's run: until
                 * 2026-08-29 this returned -1, which the engine reads as
                 * "abort", so the eleventh file whose name shortened
                 * alike ended the extraction and everything after it was
                 * never written (BLOCKERS.md). */
                RepEntryFailed(nm + leafStart, leafLen,
                               err == dupFNErr
                               ? S_REP_NO_NAME
                               : err == kTooBig
                               ? S_REP_OVER_2GB
                               : S_REP_NOT_CREATED);
                s->errors++;
                if (err == dskFulErr) {          /* nothing else will fit */
                    gLastWriteErr = err;
                    return -1;
                }
                return 1;
            }
            BlockMoveData(base, s->curName, base[0] + 1);
            BumpName(s->curName, attempt + 1);
            leafChanged = 1;
        }
    }

    /* The line the user reads at the end. `name_truncated` is the
     * ENGINE's own cut — a path that summed past its 255-byte cap — and
     * it is reported even where this shell then left the leaf alone,
     * because the file is not where the archive said it was. */
    if (leafLost)
        RepLostChars("", s->curName);
    else if (leafChanged)
        RepRenamed("", nm + leafStart, leafLen, s->curName,
                   S_REP_RENAMED);
    else if (info->name_truncated && RepNew(0)) {
        RepCatP(s->curName);
        RepCat(S_REP_PATH_CUT);
    }
#ifndef UNC_MAC_STAGE_WRITES
    return 0;                        /* nothing to pre-allocate: we stream */
#else
    s->dropData = s->dropRsrc = 0;
    s->sharedBuf = 0;
    {
        int dgood = (info->data_size != UNC_SIZE_UNKNOWN && info->data_size);
        int rgood = (info->rsrc_size != UNC_SIZE_UNKNOWN && info->rsrc_size);
        /* The single-shared-block path is the real Mac path; UNC_SINK_TEST
         * normally uses per-fork blocks, but UNC_MAC_FORCE_SHAREBUF forces
         * the shared path so the mock can prove it byte-exact too. */
#if (!defined(UNC_SINK_TEST) || defined(UNC_MAC_FORCE_SHAREBUF)) && !defined(UNC_AT_SEPARATE_BLOCKS)
        /* Stage both forks of one file in ONE contiguous block (data region
         * then resource region). This is retained as marginally more
         * heap-friendly (one fewer non-relocatable block beside the archive
         * buffer), NOT because separate blocks fail: the old belief that two
         * separate NewPtr staging blocks bomb System 6's Memory Manager was a
         * confound of the period when every open silently failed (see
         * BLOCKERS.md). With that fixed, UNC_AT_SEPARATE_BLOCKS forces two
         * separate blocks and a two-fork file still extracts byte-exact on a
         * real Mac. Mock/Linux builds use per-fork blocks. */
        if (dgood && rgood) {
            long total = (long)info->data_size + (long)info->rsrc_size;
            Ptr block = NewPtr(total);
            if (!block) return -1;
            s->dataBuf = block;
            s->dataCap = info->data_size;
            s->rsrcBuf = block + info->data_size;
            s->rsrcCap = info->rsrc_size;
            s->sharedBuf = 1;
            return 0;
        }
        if (dgood && info->rsrc_size == UNC_SIZE_UNKNOWN) s->dropRsrc = 1;
        if (rgood && info->data_size == UNC_SIZE_UNKNOWN) s->dropData = 1;
#endif
        /* Pre-size each fork's staging buffer to its known size (avoids
         * grow-and-copy during decode). Failure fails the entry cleanly. */
        if (dgood && !s->dropData) {
            s->dataBuf = NewPtr((long)info->data_size);
            if (!s->dataBuf) return -1;
            s->dataCap = info->data_size;
        }
        if (rgood && !s->dropRsrc) {
            s->rsrcBuf = NewPtr((long)info->rsrc_size);
            if (!s->rsrcBuf) return -1;
            s->rsrcCap = info->rsrc_size;
        }
    }
    return 0;
#endif  /* !UNC_MAC_STAGE_WRITES */
}

/* Trap-free byte copy for the deep decode-callback depth. */
static void ByteCopy(const uint8_t *src, uint8_t *dst, uint32_t n)
{
    while (n--) *dst++ = *src++;
}

#ifndef UNC_MAC_STAGE_WRITES

/* Close the fork currently open, if any, and commit it. */
static OSErr StreamClose(MacSink *s)
{
    OSErr err = noErr;
    if (s->openRef) {
        err = FSClose(s->openRef);
        s->openRef = 0;
        /* No FlushVol here since 2026-11-22: one a fork was 0.7 s of a
         * 49-member tar and 5.5 s of a 312-entry StuffIt archive on a
         * Mac Plus, and the run's own FlushVol at the end commits it all
         * (DECISIONS.md 2026-11-22, *the folders looked up again*). The
         * maintainer's call: a crash part-way through can lose more of
         * what was already written. Restored on 2026-11-30 for a zeroed
         * catalog node that was the harness killing the emulator, and
         * removed again (DECISIONS.md 2026-11-30). */
    }
    return err;
}

/* Make <fork> the open one, positioned where its last write left off.
 *
 * Only one fork is ever open at a time. That is deliberate rather than
 * incidental: it keeps the File Manager's per-file state simple and matches
 * the way the staging path wrote its forks, one after the other. Remembering
 * each fork's position means the engine may interleave forks freely — the
 * fork is simply reopened and repositioned.
 *
 * Deep File Manager writes are safe here for a specific reason: the whole
 * archive has already been slurped into RAM (see the MemIO comment above),
 * so no File Manager READ is ever interleaved with these writes on the same
 * volume. Verified on a real 68000 Mac Plus under System 6.0.8 — the
 * 44-fixture sample is byte-exact at 4 MB and only the Arsenic
 * memory-budget refusals fail at 1 MB (tools/vmac/run.py). */
static OSErr StreamSelect(MacSink *s, int isRsrc)
{
    OSErr err;
    uint32_t pos;
    if (s->openRef && s->openIsRsrc == isRsrc) return noErr;
    err = StreamClose(s);
    if (err != noErr) return err;
    err = MyOpenFork(s->vRefNum, s->curDirID, s->curName, fsWrPerm,
                     isRsrc, &s->openRef);
    if (err != noErr) { s->openRef = 0; return err; }
    s->openIsRsrc = isRsrc;

    /* Ask for the whole fork at once, the first time it is opened.
     *
     * HFS allocates the extent (or as few as the volume's fragmentation
     * allows) ONCE, instead of extending the fork every 8 KB as this
     * streaming writer goes. Measured on a Mac Plus at 1x: a 303 KB fork
     * onto an empty floppy, 91 ticks against 94 without it (DECISIONS.md
     * 2026-11-07, *the size a damaged header asked the disk for*).
     *
     * Only when the size is known: UNC_SIZE_UNKNOWN is a real case (a
     * streamed gzip has no length until it ends), and those forks keep the
     * old grow-as-you-go behaviour. sink_end trims back to what was actually
     * written, so a short or failed entry leaves exactly the file it left
     * before. */
    {
        int *sized = isRsrc ? &s->rsrcSized : &s->dataSized;
        uint32_t want = isRsrc ? s->cur.rsrc_size : s->cur.data_size;
        if (!*sized) {
            *sized = 1;
            /* A refusal is not the end of the run: the size is the
             * archive's word, and a damaged header claiming 900 MB ended
             * the run on "Disk full." with 0 of 7 files out, on System
             * 6.0.8. The fork grows as it is written instead, and a disk
             * that really fills says so at FSWrite (DECISIONS.md
             * 2026-11-07, *the size a damaged header asked the disk
             * for*). */
            if (want != UNC_SIZE_UNKNOWN && want > 0)
                (void)SetEOF(s->openRef, (long)want);
        }
    }

    pos = isRsrc ? s->rsrcPos : s->dataPos;
    return SetFPos(s->openRef, fsFromStart, (long)pos);
}

/* The first write error of the RUN, not of the entry.
 *
 * Every extractor treats a sink failure as the end of the archive, so a
 * full destination volume already stops the run — what was missing is
 * that the OSErr was dropped at the `!= noErr` test, leaving "the disk is
 * full" indistinguishable from a media error. This carries it out to the
 * alert. File-scope because the sink is local to RunExtract and the alert
 * is in ExtractOne, and threading an out-parameter through five call
 * sites to move one OSErr is the worse trade. */
static OSErr gLastWriteErr = noErr;
/* Finder infos refused over the whole operation, every layer of it, so
 * that what to do about them is said once and not once a layer. */
static int gVetoed;

/* Trim a fork back to what was actually written.
 *
 * StreamSelect asks for the whole declared size at first open. A correct
 * archive then delivers exactly that, and this does nothing; a damaged one
 * can deliver less, and without this the file would keep the difference as
 * whatever HFS left in the blocks it had just allocated. Only reopens when
 * there is something to trim, which on the 67-fixture sample is never. */
static void StreamTrim(MacSink *s, int isRsrc)
{
    short ref;
    uint32_t pos  = isRsrc ? s->rsrcPos : s->dataPos;
    uint32_t want = isRsrc ? s->cur.rsrc_size : s->cur.data_size;
    int sized     = isRsrc ? s->rsrcSized : s->dataSized;

    if (!sized || want == UNC_SIZE_UNKNOWN || pos >= want) return;
    if (MyOpenFork(s->vRefNum, s->curDirID, s->curName, fsWrPerm,
                   isRsrc, &ref) != noErr) return;
    (void)SetEOF(ref, (long)pos);
    (void)FSClose(ref);
    FlushVol(NULL, s->vRefNum);
}

#endif  /* !UNC_MAC_STAGE_WRITES */

/* The progress window while ExtractOne runs, NULL otherwise. A click is
 * looked at on every write as well as at every progress callback, under
 * a gate of its own, so a decoder that spends seconds on 1 KB of input
 * still answers Cancel at its next write; the bar is still drawn at the
 * callbacks alone (DECISIONS.md 2026-12-11, *the click a write answers*). */
static Progress *gPr;

#ifdef UNC_AT_TICKGAP
/* The widest gap between two places a click is looked at, callbacks and
 * writes both, past the first callback; and how many writes there were. */
static long gOppLast, gOppMax, gOppWrites;
static long gGapCount;
/* Where that gap is: writes and callbacks before it, and what is either side,
 * 1 a write and 2 a callback, the one before in the tens. */
static long gOppAt[3], gOppKind;
static void GapOpp(int kind)
{
    long now = TickCount();
    if (gGapCount && now - gOppLast > gOppMax) {
        gOppMax = now - gOppLast;
        gOppAt[0] = gOppWrites;
        gOppAt[1] = gGapCount;
        gOppAt[2] = gOppKind * 10 + kind;
    }
    gOppLast = now;
    gOppKind = kind;
}
#endif

/* Deep decode callback: writes straight through to the File Manager. With
 * UNC_MAC_STAGE_WRITES it instead only copies into RAM (a plain memcpy, no
 * Toolbox call) and sink_end does the writing at shallow depth. */
static int sink_write(void *ctx, UncFork fork, const void *buf, int32_t len)
{
    StackSample();
    MacSink *s = (MacSink *)ctx;
#ifndef UNC_SINK_TEST   /* the sink test has no progress window */
    if (gPr) {
        long now = TickCount();
        gPr->wrote += (uint32_t)len;
#ifdef UNC_AT_TICKGAP
        GapOpp(1);
        gOppWrites++;
#endif
        if (now - gPr->pumpTicks >= 6) {
            gPr->pumpTicks = now;
            ProgressPump(gPr);
        }
        if (gPr->cancelled) return -1;   /* SINK_END calls it a Cancel */
    }
#endif
#ifndef UNC_MAC_STAGE_WRITES
    uint32_t *pos = fork == UNC_FORK_DATA ? &s->dataPos : &s->rsrcPos;
    uint32_t off = 0, todo = (uint32_t)len;

    if (len <= 0) return 0;
    if (s->wrErr) return -1;
    {
        OSErr serr;
        {
            TK_T0;
            serr = StreamSelect(s, fork == UNC_FORK_RSRC);
            TK_ADD(gTkMeta);
        }
        if (serr != noErr) {
            s->wrErr = 1;
            if (s->wrOSErr == noErr) s->wrOSErr = serr;
            gLastWriteErr = s->wrOSErr;
            return -1;
        }
    }
    /* Write in bounded pieces: FSWrite takes a byte count, and keeping it
     * small bounds how much the File Manager does per call in this deep,
     * cooperative context. */
    while (todo > 0) {
        long count = (long)(todo < 8192u ? todo : 8192u);
        long want = count;
        OSErr werr;
        {
            TK_T0;
            werr = FSWrite(s->openRef, &count,
                           (Ptr)((const char *)buf + off));
            TK_ADD(gTkWrite);
        }
        if (werr != noErr || count != want) {
            s->wrErr = 1;
            /* Keep the FIRST OSErr. The grid and the alert could not tell
             * dskFulErr from a media error before, so a full disk read as a
             * hundred unexplained entry failures. */
            if (s->wrOSErr == noErr) s->wrOSErr = (werr != noErr ? werr : ioErr);
            gLastWriteErr = s->wrOSErr;
            return -1;
        }
        off += (uint32_t)want;
        todo -= (uint32_t)want;
        *pos += (uint32_t)want;
    }
    return 0;
#else
    Ptr *fb      = fork == UNC_FORK_DATA ? &s->dataBuf : &s->rsrcBuf;
    uint32_t *fl = fork == UNC_FORK_DATA ? &s->dataLen : &s->rsrcLen;
    uint32_t *fc = fork == UNC_FORK_DATA ? &s->dataCap : &s->rsrcCap;

    if (len <= 0) return 0;
    if ((fork == UNC_FORK_DATA && s->dropData) ||
        (fork == UNC_FORK_RSRC && s->dropRsrc))
        return 0;                    /* fork dropped on this Mac */
    if (s->bufErr) return -1;
    if (*fl + (uint32_t)len > *fc) {
        /* A shared block is fixed-size (both fork regions are packed into
         * it) and must not grow (it would break the other region); a
         * known-size fork should never overrun, but fail cleanly if so. */
        uint32_t ncap = *fc ? *fc : 8192;
        Ptr nb;
        if (s->sharedBuf) { s->bufErr = 1; return -1; }
        /* Unknown-size fork (nothing pre-allocated): grow it. */
        while (ncap < *fl + (uint32_t)len) ncap *= 2;
        nb = NewPtr((long)ncap);
        if (!nb) { s->bufErr = 1; return -1; }
        if (*fb) { ByteCopy((uint8_t *)*fb, (uint8_t *)nb, *fl);
                   DisposePtr(*fb); }
        *fb = nb; *fc = ncap;
    }
    ByteCopy((const uint8_t *)buf, (uint8_t *)(*fb + *fl), (uint32_t)len);
    *fl += (uint32_t)len;
    return 0;
#endif  /* !UNC_MAC_STAGE_WRITES */
}

#ifdef UNC_MAC_STAGE_WRITES
/* Write one staged fork to disk (shallow depth, in sink_end). Resource
 * fork opens via HOpenRF; both open one at a time. */
static OSErr StageFlush(MacSink *s, UncFork fork)
{
    Ptr fb      = fork == UNC_FORK_DATA ? s->dataBuf : s->rsrcBuf;
    uint32_t fl = fork == UNC_FORK_DATA ? s->dataLen : s->rsrcLen;
    short ref = 0;
    long count;
    OSErr err;

    if (fl == 0) return noErr;
    err = MyOpenFork(s->vRefNum, s->curDirID, s->curName, fsWrPerm,
                     fork == UNC_FORK_RSRC, &ref);
    if (err != noErr) return err;
    SetEOF(ref, (long)fl);
    SetFPos(ref, fsFromStart, 0);
    {
        uint32_t off = 0;
        err = noErr;
        while (off < fl && err == noErr) {
            uint32_t n = fl - off < 8192u ? fl - off : 8192u;
            count = (long)n;
            err = FSWrite(ref, &count, fb + off);
            if (err == noErr && (uint32_t)count != n) err = ioErr;
            off += n;
        }
    }
    FSClose(ref);
    FlushVol(NULL, s->vRefNum);   /* commit this fork before the next opens */
    return err;
}
#endif  /* !UNC_MAC_STAGE_WRITES */

#ifdef UNC_AT_TIMING
static int sink_end_inner(void *ctx, int status);
static int sink_end(void *ctx, int status)
{
    TK_T0;
    {
        int r = sink_end_inner(ctx, status);
        TK_ADD(gTkMeta);
        return r;
    }
}
#define SINK_END sink_end_inner
#else
#define SINK_END sink_end
#endif

/* Register an application's bundle in the volume's Desktop Database, as
 * StuffIt Expander 4.0.2 does (its engine, `SEng` 1: PBDTAddAPPL, then
 * per FREF the six icons of its ICN# family through PBDTAddIcon, then the
 * list of the FREF types as icon type -1 under 'paul'), so the inited bit
 * and the position can be kept: the Finder registers only a bundle it has
 * not inited (DECISIONS.md 2026-10-18, *the icon Expander registers*).
 * `d` holds PBDTGetPath's answer and the file's name, volume and parent.
 * BNDL: owner (4), its id (2), type count - 1 (2), then per type the type
 * (4), count - 1 (2) and (local id, resource id) pairs; FREF: file type
 * (4), local icon id (2) (Inside Macintosh: Macintosh Toolbox Essentials,
 * 7-56..7-58). Any failure leaves the Finder to do what it would have. */
static unsigned short DTb16(const unsigned char *p)
{
    return (unsigned short)((p[0] << 8) | p[1]);
}
__attribute__((noinline)) static OSType DTb32(const unsigned char *p)
{
    return ((OSType)DTb16(p) << 16) | DTb16(p + 2);
}
/* 64K ROM: OpenRFPerm and the Get1/Count1 calls below are the 128K ROM's;
 * reached only once PBDTGetPath has answered noErr. On a 64K ROM with the
 * Hard Disk 20 file a file with the bundle bit extracted without a bomb
 * (2026-12-24, synth-as-meta.as), but whether this ran was not seen
 * (DECISIONS.md 2026-12-24, *the calls a 64K ROM lacks, grepped*). */
static void DTBundle(DTPBRec *d, OSType creator, OSType self, long dir)
{
    static const OSType kIcon[6] =
        { 'ICN#', 'icl4', 'icl8', 'ics#', 'ics4', 'ics8' };
    short cur = CurResFile(), rf, i, nb, nk = 0, v = d->ioVRefNum;
    OSType *kinds;
    WDPBRec w;
    d->ioFileCreator = creator;
    PBDTAddAPPLSync(d);
    /* The resource fork by name in a directory, on a System that has a
     * Desktop Manager but not HOpenResFile: AppleShare's Desktop Mgr INIT
     * of 1988 gives System 6.0.8 the former, and _HOpenResFile (0xA81A)
     * is System 7's — called on 6.0.8 it is "unimplemented trap", the
     * bomb of uzTools/MacExtract issue #1, reproduced 2026-10-21 on the
     * stock System 6 image, which carries that INIT. So a working
     * directory on the folder (PBOpenWD, _HFSDispatch 1, the 128K ROM)
     * and OpenRFPerm against it (0xA9C4, the 128K ROM), closed again
     * once the fork is. Source: Inside Macintosh IV, The File Manager,
     * PBOpenWD and PBCloseWD (ioVRefNum in, the working directory
     * reference number out; ioWDProcID marks whose it is), and The
     * Resource Manager, OpenRFPerm (IV-17). Every field zeroed first, as
     * every other block here.
     * Only below the top of the output, though. At the top (dir 0) the
     * file is in the directory v already names, and on System 7 PBOpenWD
     * on it handed back the working directory the Finder had given the
     * documents, which PBCloseWD then closed under the rest of the run and
     * the rest of the list (DECISIONS.md 2026-10-22, *the working
     * directory the bundle closed*). */
    if (dir) {
        for (i = 0; i < (short)sizeof w; i++) ((char *)&w)[i] = 0;
        w.ioVRefNum = v;
        w.ioWDProcID = 'MExt';
        w.ioWDDirID = d->ioDirID;
        if (PBOpenWDSync(&w) != noErr) return;
        v = w.ioVRefNum;
    }
    SetResLoad(false);
    rf = OpenRFPerm(d->ioNamePtr, v, fsRdPerm);
    SetResLoad(true);
    if (rf == -1) { if (dir) PBCloseWDSync(&w); return; }
    kinds = (OSType *)NewPtrClear(256);
    nb = Count1Resources('BNDL');
    for (i = 1; i <= nb; i++) {
        Handle b = Get1IndResource('BNDL', i);
        const unsigned char *p;
        long o = 8, icn = 0, frf = 0, sz, t, j, k;
        if (!b) continue;
        HLock(b);
        p = (const unsigned char *)*b;
        /* The archive's bytes: every read is held inside the handle. */
        sz = GetHandleSize(b);
        for (t = 0; o + 6 <= sz && t <= (long)DTb16(p + 6); t++) {
            OSType ty = DTb32(p + o);
            if (ty == 'ICN#') icn = o;
            if (ty == 'FREF') frf = o;
            o += 10 + 4 * (long)DTb16(p + o + 4);
        }
        for (j = 0; frf && frf + 10 + 4 * j <= sz &&
                    j <= (long)DTb16(p + frf + 4); j++) {
            Handle f = Get1Resource('FREF', (short)DTb16(p + frf + 8 + 4 * j));
            OSType ft;
            short local;
            if (!f) continue;
            if (GetHandleSize(f) < 6) { ReleaseResource(f); continue; }
            ft = DTb32((const unsigned char *)*f);
            local = (short)DTb16((const unsigned char *)*f + 4);
            ReleaseResource(f);
            for (k = 0; icn && icn + 10 + 4 * k <= sz &&
                        k <= (long)DTb16(p + icn + 4); k++)
                if ((short)DTb16(p + icn + 6 + 4 * k) == local) {
                    short id = (short)DTb16(p + icn + 8 + 4 * k), n;
                    for (n = 0; n < 6; n++) {    /* none without its ICN# */
                        Handle h = Get1Resource(kIcon[n], id);
                        if (!h) { if (!n) break; continue; }
                        HLock(h);
                        d->ioTagInfo = 0;
                        d->ioDTBuffer = *h;
                        d->ioDTReqCount = GetHandleSize(h);
                        d->ioIconType = (SignedByte)(n + 1);
                        d->ioFileType = ft;
                        PBDTAddIconSync(d);
                        ReleaseResource(h);
                    }
                    break;
                }
            if (kinds && ft != self && nk < 64) kinds[nk++] = ft;
        }
        ReleaseResource(b);
    }
    if (kinds) {
        d->ioTagInfo = 0;
        d->ioDTBuffer = (Ptr)kinds;
        d->ioDTReqCount = 256;
        d->ioIconType = -1;
        d->ioFileType = 'paul';
        PBDTAddIconSync(d);
        DisposePtr((Ptr)kinds);
    }
    CloseResFile(rf);
    UseResFile(cur);
    if (dir) PBCloseWDSync(&w);
}

/* Set type/creator, Finder flags and dates on s->curName in s->curDirID,
 * a file or a FOLDER: Inside Macintosh: Files lays HFileInfo and DirInfo
 * out so that ioFlFndrInfo.fdFlags and ioDrUsrWds.frFlags, the three
 * dates and the extended Finder info sit at the same offsets. A folder has
 * no type or creator, so those two words are left alone for it.
 *
 * Then the Get Info comment, through the Desktop Manager, on a volume that
 * has one. The calls are mpack's (reference/mpack/macfile.c): PBDTGetPath,
 * then PBDTSetComment by name and folder. mpack asks PBHGetVolParms first
 * (bHasDesktopMgr); this does not, because PBDTGetPath alone refuses every
 * volume without one, measured 2026-10-17 (tools/vmac/metarun.py): -50 on
 * System 3.0 and 6.0.8, where PBHGetVolParms is -50 too, and -123 on a
 * System 7.0.1 floppy, whose vMAttrib is 0xE0. The same calls on every
 * System; what differs is the VOLUME.
 * A System 6 or System 3.0 volume has no Desktop Manager of its own: its
 * Finder keeps comments as `FCMT` resources in its own Desktop file, keyed
 * by the id in FXInfo (measured, DECISIONS.md 2026-10-17), a file that
 * Finder holds open and that System 7 does not read. There the comment is
 * not written, and the report says so (DECISIONS.md 2026-12-31, *the comment
 * that did not reach the disk*). AppleShare's 1988 "Desktop Mgr" INIT
 * gives System 6 one, and PBDTGetPath then answers noErr there: so every
 * call under it must be one System 6 has (DECISIONS.md 2026-10-21, *the
 * Desktop Manager System 6 can have*).
 *
 * On the same volumes, before the comment, an application's bundle is
 * registered (DTBundle). Where there is no Desktop Manager it is not: a
 * System 6 Finder registers a kept-inited bundle from its Desktop file on
 * its own, and on a System 7 floppy neither it nor Expander's result is
 * registered until the desktop is rebuilt (DECISIONS.md 2026-10-18).
 *
 * Then, last, the lock: a locked file refuses every write above. Files
 * only — HFS has no locked folder, and the run writes inside a folder
 * after its entry. */
/* "<the entry's own name>: <what>", for an entry that did not fail and
 * still has something true to be said of it: an Optimizer left it
 * INEXACT (it is on the disk and it opens, so it is not a RepFailed), or
 * the File Manager refused its Finder info. One sentence each, because on
 * this target a literal is .rodata in the A5 world and resident for every
 * extraction (see RepFailed's UNC_ERR_MODULE arm). Not urgent, because
 * neither is a failure: an archive GateKeeper vetoed whole took every
 * line, the reserve too, and the one line saying what to do about it
 * was dropped (2026-10-25). */
static void RepEntry(MacSink *s, const char *what)
{
    int b = 0, k;
    for (k = 0; k < (int)s->cur.name_len; k++)
        if (s->cur.name[k] == '/') b = k + 1;
    if (!RepNew(0)) return;
    RepCatBytes(s->cur.name + b, (int)s->cur.name_len - b);
    RepMarkBreak();
    RepCat(what);
}

/* The longest comment the Desktop Manager keeps (StampCat). */
#define DT_COMMENT_MAX 199

static void StampCat(MacSink *s)
{
    /* One block for the three calls, which run one after another: three
     * blocks side by side were 300 B more of this frame, which sits under
     * sink_begin and sink_end in the engine's call chain (FORMATS.md,
     * *Stack*). */
    union { CInfoPBRec c; HParamBlockRec h; DTPBRec d; } u;
#define pb u.c
    Str63 name;
    long z, par = s->curDirID;
    OSType bndl = 0, self = 0;
    const char *said = NULL;
    BlockMoveData(s->curName, name, s->curName[0] + 1);
    pb.hFileInfo.ioNamePtr = name;
    pb.hFileInfo.ioVRefNum = s->vRefNum;
    pb.hFileInfo.ioDirID = s->curDirID;
    pb.hFileInfo.ioFDirIndex = 0;
    /* A file this run has just created has nothing in its record but
     * zeros and two dates, so it is built, not read back: the creation
     * date is when sink_begin made it, the modification date now, which
     * is what the close that wrote it left. A catalog read a file was
     * half of what StampCat cost a 49-member tar, 0.3 s of a Mac Plus's
     * 7.2 (DECISIONS.md 2026-11-22, *the folders looked up again*). A
     * folder is read: it may have been there before this run. So is a
     * file at the top of a destination named by a working directory
     * (curDirID 0), whose parent's real ID only the read gives. */
    if (!s->cur.is_dir && s->curDirID != 0) {
        unsigned long now;
        unsigned char *b = (unsigned char *)&pb.hFileInfo.ioFlAttrib;
        for (z = 0; z < (long)(sizeof pb.hFileInfo -
                               ((char *)b - (char *)&pb.hFileInfo)); z++)
            b[z] = 0;
        GetDateTime(&now);
        pb.hFileInfo.ioFlCrDat = s->madeAt;
        pb.hFileInfo.ioFlMdDat = now;
        pb.hFileInfo.ioFlParID = s->curDirID;
        z = noErr;
    } else {
        z = PBGetCatInfoSync(&pb);
    }
    if (z == noErr) {
        /* The parent's real directory ID, for the Desktop Manager below
         * (ioDrParID sits at the same offset). */
        par = pb.hFileInfo.ioFlParID;
        /* The rest of the Finder info, where the archive stated it: the
         * FInfo or DInfo and the FXInfo or DXInfo whole, as raw bytes,
         * which is the layout a 68000 holds them in. Then the fields
         * above them win where they overlap, as before. Three fields name
         * things on the volume the entry CAME from, and are cleared:
         * fdComment/frComment (+10), the id of an `FCMT` resource in that
         * volume's Desktop file (measured on System 3.0's own disk; the
         * comment itself travels as text, below); fdPutAway/frPutAway
         * (+12), a directory ID there; and a folder's frOpenChain (+4),
         * another (libhfs apple.h names all three). A file's +4..7 are
         * fdUnused and are kept. DECISIONS.md 2026-10-17. */
        if (s->cur.meta & UNC_META_FINFO)
            BlockMoveData(s->cur.finder_info, &pb.hFileInfo.ioFlFndrInfo, 16);
        if (s->cur.meta & UNC_META_FXINFO) {
            unsigned char *fx = (unsigned char *)&pb.hFileInfo.ioFlXFndrInfo;
            BlockMoveData(s->cur.finder_info + 16, fx, 16);
            for (z = 10; z < 16; z++) fx[z] = 0;
            if (s->cur.is_dir) fx[4] = fx[5] = fx[6] = fx[7] = 0;
        }
        if (s->cur.meta & UNC_META_BACKUP)
            pb.hFileInfo.ioFlBkDat = s->cur.backup_date;
        if (s->cur.type)    pb.hFileInfo.ioFlFndrInfo.fdType = s->cur.type;
        if (s->cur.creator) pb.hFileInfo.ioFlFndrInfo.fdCreator = s->cur.creator;
        /* Inited (0x0100) is the Finder's "this icon has its position":
         * cleared, the Finder places the icon itself and the stored one is
         * lost. It is kept wherever the archive stated the Finder info
         * whole, an application's too, as StuffIt Expander keeps it; the
         * Finder then never registers that bundle itself, so DTBundle,
         * below, does, as Expander does (DECISIONS.md 2026-10-18, *the
         * icon Expander registers*). */
        /* Where the Finder info is stated, ITS flags are the ones to
         * write (include/macextract.h): a reader may have masked them as
         * its format's own expander does, and finder_flags is then the
         * archive's raw word. Read as bytes, so the host-side sink test
         * sees what a 68000 does. */
        {
            unsigned short fl = (s->cur.meta & UNC_META_FINFO)
                ? (unsigned short)((s->cur.finder_info[8] << 8) |
                                   s->cur.finder_info[9])
                : s->cur.finder_flags;
            pb.hFileInfo.ioFlFndrInfo.fdFlags =
                (s->cur.meta & UNC_META_FINFO) ? fl : fl & ~0x0100;
        }
        /* Where an item lands: three rules, here for every format, and in
         * no reader (DECISIONS.md 2026-10-19, *the place outside the
         * archive*; 2026-11-06, *the desk no folder is put on*).
         * - On-desk (0x0001) is cleared on every item at every level.
         * - At the top of the output, (-1, -1): the item's place was in a
         *   window this run does not restore, and kept on the desktop it
         *   landed anywhere (Mac OS 9.2.2), so the Finder gives it the
         *   next free one. Not by clearing inited: a folder then lost its
         *   window's scroll too (System 7.6.1). In the folder made around
         *   an archive's loose items they keep their places, as they were
         *   beside each other (the maintainer, 2027-01-01); one alone moves
         *   out of it and loses its own then (SurEnd). (0, 0) is a header
         *   nobody filled, and would pile them up.
         * - A top folder whose window rectangle is not empty is inited
         *   whatever its flags say, so the Finder keeps its window. Not
         *   one whose rectangle is empty — a folder with no DInfo stated,
         *   or a zeroed one: inited would make that a window of size
         *   zero. */
        pb.hFileInfo.ioFlFndrInfo.fdFlags &= ~0x0001;
        if (s->curDirID == s->rootDirID) {
            Point *at = &pb.hFileInfo.ioFlFndrInfo.fdLocation;
#if !defined(UNC_MAC_AUTOTEST) && !defined(UNC_SINK_TEST)
            if (gSurState != 1 || !(at->h | at->v))
#endif
                at->h = at->v = -1;
            if (s->cur.is_dir) {
                /* frRect, top, left, bottom, right: read as bytes, as the
                 * flags above are. */
                const unsigned char *d =
                    (const unsigned char *)&pb.hFileInfo.ioFlFndrInfo;
                if ((short)(d[4] << 8 | d[5]) > (short)(d[0] << 8 | d[1]) &&
                    (short)(d[6] << 8 | d[7]) > (short)(d[2] << 8 | d[3]))
                    pb.hFileInfo.ioFlFndrInfo.fdFlags |= 0x0100;
            }
            /* A folder's custom-icon bit, held to the end of the run
             * (IconFlush): the first such folder only, so nothing more
             * runs under the sink's call chain. */
            if (s->cur.is_dir && !s->iconDir &&
                (pb.hFileInfo.ioFlFndrInfo.fdFlags & 0x0400)) {
                pb.hFileInfo.ioFlFndrInfo.fdFlags &= ~0x0400;
                s->iconDir = pb.hFileInfo.ioDirID;
            }
        }
        if (s->cur.create_date) pb.hFileInfo.ioFlCrDat = s->cur.create_date;
        if (s->cur.mod_date)    pb.hFileInfo.ioFlMdDat = s->cur.mod_date;
        /* A folder's own entry, for the folder whose date is held — in a
         * zip it can arrive after its files: the held date becomes the
         * archive's, or DirFlush would write the stale one back over it.
         * PBGetCatInfo left the folder's own ID in ioDirID. */
        if (s->cur.is_dir && s->cur.mod_date &&
            pb.hFileInfo.ioDirID == s->heldDir)
            s->heldMd = s->cur.mod_date;
        pb.hFileInfo.ioDirID = s->curDirID;  /* PBGetCatInfo clobbers it */
        /* Refused, the item keeps no type, creator, flags or dates, and
         * the run would still end "Extraction complete." with nothing
         * said: GateKeeper 1.3 vetoes this call for any program it has
         * not named (DECISIONS.md 2026-10-21, *the guard that vetoes the
         * Finder info*). Both forks are on the disk either way. */
        if (PBSetCatInfoSync(&pb) != noErr) {
            RepEntry(s, S_REP_FINFO_REFUSED);
            s->vetoed++;
        }
        else if (!s->cur.is_dir &&
                 (pb.hFileInfo.ioFlFndrInfo.fdFlags & 0x2000)) {
            bndl = pb.hFileInfo.ioFlFndrInfo.fdCreator;
            self = pb.hFileInfo.ioFlFndrInfo.fdType;
        }
    }
#ifdef UNC_AT_NODTREG
    bndl = 0;
#endif
    /* A comment that does not reach the disk is told of, whatever the reason:
     * the engine could not read it, or the volume has nowhere to keep it (the
     * maintainer, 2026-12-31). */
    if (s->cur.comment_len || (s->cur.meta & UNC_META_CMT_CUT))
        said = S_REP_CMT_LOST;
    if (bndl || s->cur.comment_len) {
        for (z = 0; z < (long)sizeof u; z++) ((char *)&u)[z] = 0;
        u.d.ioVRefNum = s->vRefNum;
        if (PBDTGetPath(&u.d) == noErr) {
            u.d.ioNamePtr = name;
            /* Not curDirID: at the top of the output that is 0, which the
             * calls above resolve through the working directory and
             * PBDTSetComment, given PBDTGetPath's volume, reads as the
             * root — measured with the comment lost in any folder but a
             * volume's root (DECISIONS.md 2026-10-18, *the comment the
             * root kept*). */
            u.d.ioDirID = par;
            if (bndl) DTBundle(&u.d, bndl, self, s->curDirID);
            if (s->cur.comment_len) {
                const char *cut = NULL;
                /* The Desktop Manager keeps the first 199 bytes of a
                 * longer comment: measured on System 6.0.8 with
                 * AppleShare's INIT, 7.0.1 and Mac OS 9.2 (DECISIONS.md
                 * 2026-11-07, *the comment the Desktop Manager cut*). The
                 * cut is made here, where it can be reported, and with
                 * the engine's own: MacRoman is a byte a character. */
                if (s->cur.comment_len > DT_COMMENT_MAX ||
                    (s->cur.meta & UNC_META_CMT_CUT)) {
                    if (s->cur.comment_len > DT_COMMENT_MAX)
                        s->cur.comment_len = DT_COMMENT_MAX;
                    cut = S_REP_CMT_CUT;
                }
                u.d.ioDTBuffer = (Ptr)s->cur.comment;
                u.d.ioDTReqCount = s->cur.comment_len;
                if (PBDTSetCommentSync(&u.d) == noErr) said = cut;
            }
            PBDTFlushSync(&u.d);
        }
    }
    if (said) RepEntry(s, said);
    if (s->cur.locked == UNC_LOCK_YES && !s->cur.is_dir) {
        for (z = 0; z < (long)sizeof u; z++) ((char *)&u)[z] = 0;
        u.h.ioParam.ioNamePtr = name;
        u.h.ioParam.ioVRefNum = s->vRefNum;
        u.h.fileParam.ioDirID = s->curDirID;
        PBHSetFLockSync(&u.h);
    }
#undef pb
}

static int SINK_END(void *ctx, int status)
{
    MacSink *s = (MacSink *)ctx;

#ifndef UNC_MAC_STAGE_WRITES
    /* Everything is already on disk; just close the fork left open. The
     * close must happen even on failure, or the refNum leaks and the next
     * entry's open can fail for want of file-control blocks. */
    if (StreamClose(s) != noErr && status == UNC_OK) status = UNC_ERR_SINK;
    if (s->wrErr && status == UNC_OK) status = UNC_ERR_SINK;
    if (status == UNC_OK && !s->cur.is_dir) {
        StreamTrim(s, 0);
        StreamTrim(s, 1);
    }
#else
    if (s->bufErr && status == UNC_OK) status = UNC_ERR_MEM;

    /* Flush the staged forks to disk, at shallow depth, one fork open at a
     * time (data fork, then resource fork). At most one fork is ever staged
     * for a two-fork file — see sink_begin. */
    if (status == UNC_OK && !s->cur.is_dir) {
        if (StageFlush(s, UNC_FORK_DATA) != noErr ||
            StageFlush(s, UNC_FORK_RSRC) != noErr)
            status = UNC_ERR_SINK;
        /* A dropped fork means the file came out incomplete: report it. */
        if (status == UNC_OK && (s->dropData || s->dropRsrc))
            status = UNC_ERR_SINK;
    }
    /* When sharedBuf is set, rsrcBuf points inside dataBuf's single block;
     * dispose that one block exactly once. */
    if (s->sharedBuf) {
        if (s->dataBuf) DisposePtr(s->dataBuf);
        s->dataBuf = s->rsrcBuf = NULL;
    } else {
        if (s->dataBuf) { DisposePtr(s->dataBuf); s->dataBuf = NULL; }
        if (s->rsrcBuf) { DisposePtr(s->rsrcBuf); s->rsrcBuf = NULL; }
    }
#endif

    if (status == UNC_OK && !s->cur.is_dir) {
        StampCat(s);
#ifdef UNC_MAC_AUTOTEST
        unc_at_record(s->vRefNum, s->curDirID, s->curName);   /* success only */
#endif
        if (!s->cur.is_dir) {
            BlockMoveData(s->curName, s->lastName, s->curName[0] + 1);
            s->lastDir = s->curDirID;
            s->lastType = s->cur.type;
        }
    } else if (!s->cur.is_dir) {
        /* Cancelled or failed: remove the empty/partial file this entry
         * created in sink_begin, so no incomplete output is left behind. */
        DirHold(s, s->curDirID);
        MyHDelete(s->vRefNum, s->curDirID, s->curName);
    }
    /* A Cancel taken at a write ends the entry as a failed write; it is
     * the user's Cancel all the same, and is not reported as a failure. */
    if (status == UNC_ERR_SINK && gPr && gPr->cancelled)
        status = UNC_ERR_ABORTED;
    if (status != UNC_OK) {
        s->errors++;
#ifdef UNC_AT_BUDGET
        /* The FIRST per-entry error code, kept for the probe. The grid
         * carries a COUNT and the alert a summary, so a failing entry says
         * how many and never which kind — which is exactly the question a
         * tier failure asks. */
        { extern short gFirstEntryErr;
          if (!gFirstEntryErr) gFirstEntryErr = (short)status; }
#endif
    }
    /* Every failure that does not stop the archive goes in the report,
     * named: "some entries could not be extracted" is what the user was
     * told before 2026-08-29, and it names neither the entry nor the
     * one thing to do about it. UNC_ERR_ABORTED is the user's own
     * Cancel and is the outcome line's business, not a failure. */
    if (status != UNC_OK && status != UNC_ERR_ABORTED) {
        int b = 0, k;
        for (k = 0; k < (int)s->cur.name_len; k++)
            if (s->cur.name[k] == '/') b = k + 1;
        RepFailed(s->cur.name + b, (int)s->cur.name_len - b, status);
    }
    /* Kept apart from the rest: an entry this build cannot read YET is
     * the one failure whose answer is the file itself, and the alert
     * says so rather than "some entries could not be extracted". */
    if (status == UNC_ERR_UNSUPPORTED) s->unsupported++;
    /* Not a failure, and told anyway: `MacPaint 1` throws a painting's
     * header and its resource fork away, and what this engine puts back
     * is a valid document rather than the user's file (macextract.h,
     * module_restored). Saying nothing would leave a file under the
     * archive's name that differs from the one that was archived. */
    if (status == UNC_OK && s->cur.module_restored == 2) {
        RepEntry(s, S_REP_INEXACT);
        s->inexact++;
    }
    if (status == UNC_OK && s->cur.linked) RepEntry(s, S_REP_LINK);
    s->fileCount++;
    return 0;
}

/* The archive's OWN comment (Compact Pro's Note, or a zip's
 * end-of-central-directory comment). It belongs to no entry, so it
 * cannot arrive as one: it is written beside the extracted items — a
 * TeachText document named "Comments" in the destination folder,
 * holding the comment's bytes, which are already MacRoman and already
 * CR-separated because a Mac wrote them.
 *
 * Called before the first entry, so an archive that ALSO holds a file
 * called "Comments" takes the collision suffix sink_begin already
 * applies to it ("Comments~1"); the comment keeps the plain name.
 *
 * Never fails the archive: a comment that could not be written is worth
 * less than the files that can be, so every error returns 0 and the
 * walk goes on. It is not counted in fileCount either — that count is
 * what ExtractOne reads to decide whether a layer was an envelope. */
/* The Finder info a format read after the data (UncSink.set_info:
 * uuencode's .finfo section). Only what StampCat and the lock read at
 * sink_end: the FInfo's 16 bytes, not finder_flags, which StampCat reads
 * only without them; the rest of `cur` is begin_entry's. Cut to this so
 * the all-resident control kept derived-PuzzleGetter_0.8.sit at 512 KB
 * (DECISIONS.md 2026-11-20, *the character uuencode touched five times*). */
static int sink_set_info(void *ctx, const UncEntryInfo *info)
{
    MacSink *s = (MacSink *)ctx;
    s->cur.type = info->type;
    s->cur.creator = info->creator;
    BlockMoveData(info->finder_info, s->cur.finder_info, 16);
    s->cur.meta |= (uint8_t)(info->meta & UNC_META_FINFO);
    s->cur.locked = info->locked;
    return 0;
}

/* The archive's own note is not an entry, so nothing counted it and
 * nothing said so when it could not be written: it was dropped in
 * silence, which is the one thing this report exists to stop. It still
 * does not fail the archive — it is worth less than the files — but it
 * is now something that did not come out, and it is listed and counted
 * like anything else that did not (2026-08-29). */
static void RepCommentLost(MacSink *s)
{
    if (RepNew(1))
        RepCat(S_REP_NOTE_LOST);
    s->errors++;
}

static int sink_comment(void *ctx, const uint8_t *buf, uint16_t len)
{
    MacSink *s = (MacSink *)ctx;
    static const char kName[] = S_FILE_COMMENTS;
    Str63 name, base;
    short ref = 0;
    long count = (long)len;
    int i, attempt;
    OSErr err;

    if (gLstOnly) return 0;      /* a Read writes nothing, this either */
    if (len == 0) {              /* there is one, and it was not read */
        RepCommentLost(s);
        return 0;
    }
    if (len >= 3 && buf[0] == 0xEF && buf[1] == 0xBB && buf[2] == 0xBF) {
        uint32_t lost = 0;
        buf += 3;                /* the engine's mark: UTF-8 */
        count = Utf8ToMacRoman((uint8_t *)buf, (int)len - 3, &lost);
        len = (uint16_t)count;
    }
    for (i = 0; kName[i]; i++) name[i + 1] = (unsigned char)kName[i];
    name[0] = (unsigned char)i;
    BlockMoveData(name, base, name[0] + 1);

    for (attempt = 0; ; attempt++) {
        err = MyHCreate(s->vRefNum, s->rootDirID, name);
        if (err == noErr) break;
        if (err != dupFNErr || attempt >= 9) {
            RepCommentLost(s);
            return 0;
        }
        BlockMoveData(base, name, base[0] + 1);
        BumpName(name, attempt + 1);
    }

    if (MyOpenFork(s->vRefNum, s->rootDirID, name, fsWrPerm, 0,
                   &ref) != noErr) {
        MyHDelete(s->vRefNum, s->rootDirID, name);
        RepCommentLost(s);
        return 0;
    }
    if (len && (FSWrite(ref, &count, (Ptr)buf) != noErr ||
                count != (long)len)) {
        FSClose(ref);
        MyHDelete(s->vRefNum, s->rootDirID, name);
        RepCommentLost(s);
        return 0;
    }
    FSClose(ref);
    FlushVol(NULL, s->vRefNum);

    /* Said once it is on the disk, under the name it ended with. It was
     * said at the first collision until 2026-10-15, and so named
     * `Comments~1` for a note written as `Comments~2`, or as being written
     * one line above the line saying it could not be. */
    if (attempt > 0 && RepNew(0)) {
        RepCat(S_REP_COMMENT);
        RepMarkBreak();
        RepCatP(name);
    }

    /* 'TEXT'/'ttxt': a document TeachText and SimpleText open, on every
     * system this application runs on. Spelled numerically because the
     * mock build compiles as C99, where a multi-character constant is
     * implementation-defined. */
    {
        CInfoPBRec pb;
        Str63 nm;
        BlockMoveData(name, nm, name[0] + 1);
        pb.hFileInfo.ioNamePtr = nm;
        pb.hFileInfo.ioVRefNum = s->vRefNum;
        pb.hFileInfo.ioDirID = s->rootDirID;
        pb.hFileInfo.ioFDirIndex = 0;
        if (PBGetCatInfoSync(&pb) == noErr) {
            pb.hFileInfo.ioFlFndrInfo.fdType = 0x54455854L;      /* TEXT */
            pb.hFileInfo.ioFlFndrInfo.fdCreator = 0x74747874L;   /* ttxt */
            pb.hFileInfo.ioDirID = s->rootDirID;   /* PBGetCatInfo clobbers */
            PBSetCatInfoSync(&pb);
        }
    }
#ifdef UNC_MAC_AUTOTEST
    unc_at_record(s->vRefNum, s->rootDirID, name);
#endif
    return 0;
}

/* ------------------------------------------------------------------ */
/* Extraction driver                                                  */
/* ------------------------------------------------------------------ */

#ifndef UNC_SINK_TEST
/* ------------------------------------------------------------------ */
/* Segmented archives: finding the parts                              */
/*                                                                    */
/* A part is recognized by its header, never by its name, so the       */
/* search is the same wherever the file came from: read the first 100  */
/* bytes and ask the engine whether they belong to this set.           */
/*                                                                    */
/* Order of attack, cheapest first:                                    */
/*   1. the folder the opened part is in — the usual case, silent;     */
/*   2. the "locate part N" alert, which offers Standard File. Its     */
/*      Drive/Eject buttons reach any mounted volume, so a part on     */
/*      another disk is found the same way as one in another folder.   */
/*                                                                    */
/* One part is open at a time (seg_release before the next seg_need),  */
/* because a Mac Plus with one floppy drive cannot mount two and       */
/* System 6 counts its FCBs.                                           */
/* ------------------------------------------------------------------ */

static void ShowNote(short alrtID, const unsigned char *msg);
static Boolean WaitForFront(void);
#ifdef UNC_AT_HEAPLOG
static void HeapLog(const char *tag);
static void HeapLogFlush(void);
static short gHeapLogN;
#endif


/* Length of `nm` up to its LAST '.', or 0 if it has none. That is the
 * stem a family shares: "Archive.zip" and "Archive.z01" share
 * "Archive", and "Set.001" and "Set.002" share "Set". */
static short PStemLen(ConstStr255Param nm)
{
    short i, dot = 0;
    for (i = 1; i <= (short)nm[0]; i++)
        if (nm[i] == '.') dot = i;
    return dot ? (short)(dot - 1) : 0;
}


/* Standard File's Open lists invisible items when given no type list
 * (Desktop DB, Move&Rename; measured on Mac OS 9.2), where its Save dialog,
 * our destination picker, does not. A folder's frFlags sit where a file's
 * fdFlags do, so one test hides both, wherever the filter is called. */
#ifndef UNC_MAC_AUTOTEST
static pascal Boolean HideInvisible(CInfoPBPtr pb)
{
    return (pb->hFileInfo.ioFlFndrInfo.fdFlags & fInvisible) != 0;
}
#endif

#ifdef UNC_SHELL_IMAGES
/* The set code is an image (ovl_segrun.c), kept by a set when the bundle
 * is given back; this is what it calls back. */
#ifdef UNC_MAC_AUTOTEST
#define SEG_INTERACTIVE(f) NULL
#else
#define SEG_INTERACTIVE(f) f
#endif
int32_t ovl_call(int32_t id, int32_t which, void *a, void *b); /* ovl_shim.c */
static const SegRunFns gSegRunFns = {
    MyOpenFork, MyHCreate, MyHDelete, PStrCat, PStrCatNum,
    SEG_INTERACTIVE(ShowNote), SEG_INTERACTIVE(WaitForFront),
    SEG_INTERACTIVE(HideInvisible),
    unc_segment_describe_as, unc_segment_first_end, unc_segment_match,
    unc_segment_name_part, fio_read, fio_seek, fio_tell, fio_size,
#ifdef UNC_AT_STACK
    StackSample,
#else
    NULL,
#endif
    &gSegShort, &gBackground,
    unc_run, unc_read_at, unc_io_size32,
    ovl_call, cache_part, &gC
};

/* Its functions, for this set; NULL if the image is not there. SX(f)
 * reaches them in ExtractOne, through `x`. */
static const SegRunExports *SegRun(void)
{
    OverlayEntry e = ovl_image(OVL_ID_SEGRUN);
    return e ? (const SegRunExports *)e(NULL, OVL_SEGRUN_INIT, NULL,
                                        (void *)&gSegRunFns) : NULL;
}
#define SX(f) (x->f)

/* The setup is an image (ovl_segsetup.c); this is what it calls back. */
static const SegSetupFns gSegSetupFns = {
    MyOpenFork, MyHDelete,
    unc_sniff_envelope, unc_format_is_envelope, unc_extract_as,
    unc_segment_describe, unc_segment_match,
    fio_read, fio_seek, fio_tell, fio_size,
    Utf8ToMacRoman, ComponentToStr63, EnsureDir
};

/* A file written before this one, read back (UncSink.reopen): for RAR 5's
 * links, and in its method's image (tools/overlay/ovl_twin.c), which their
 * listing keeps. */
static int sink_reopen(void *ctx, const UncEntryInfo *of, UncIO *io)
{
    OvlTwinArgs t;
    t.sink = (MacSink *)ctx;
    t.f = &t.sink->again;
    t.vol = t.sink->vRefNum;
    t.root = t.sink->rootDirID;
    t.of = of;
    t.io = io;
    return (int)ovl_call(OVL_ID_RAR5, OVL_RAR5_REOPEN, &t,
                         (void *)&gSegSetupFns);
}
#else
#include "seg_run.inc.c"
#define SS(f) f
#define SX(f) f
#ifdef UNC_MAC_AUTOTEST
#define SegAskUser ((int (*)(SegHost *, int))0)
#endif
#include "seg_setup.inc.c"
#endif


static long gPeakUsage;   /* engine heap high-water mark from the last RunExtract */
#if defined(UNC_AT_BUDGET) && !defined(UNC_AT_RESERVE)
static long gFreeAtStart;  /* FreeMem() before the reserve is taken off */
#endif
#ifdef UNC_AT_BUDGET
/* The result grid reports what the engine USED and never what it was
 * ALLOWED, so a budget refusal and a genuine shortage look identical on
 * screen. These two make the difference visible. See tools/vmac/README.md. */
#endif

/* Core extraction: open the archive at (inVol,inDir,name) and extract into
 * (outVol,outDir). The interactive app passes the same volume/folder for
 * both (extract next to the archive); the autotest uses a separate output
 * volume. Returns the unc_extract status; fills *entries and *errors from the
 * sink, and gPeakUsage with the engine's peak heap use. prog may be NULL.
 * Shared by the interactive app and the on-Mac autotest. */
/* `out` is filled with where a single-file extraction landed, so the
 * caller can take the next envelope off it; pass NULL not to care. */
typedef struct {
    int       fileCount;
    Str63     name;
    long      dirID;
    UncFormat fmt;        /* what this layer turned out to be */
    OSType    type;       /* the file it left, when it is one */
} ExtractShape;

/* ------------------------------------------------------------------ */
/* Asking for a password                                              */
/*                                                                    */
/* The engine calls this when an entry turns out to need one, and     */
/* again — with a rising `attempt` — when the archive refuses what it */
/* was given. Asking at that moment rather than up front is the whole */
/* reason the engine takes a callback: most archives never need one,  */
/* and the ones that do only say so partway through.                  */
/*                                                                    */
/* What is typed goes into gPassBuf and the field shows bullets. That */
/* is done by swapping the character inside the filter, on its way to */
/* the Dialog Manager — the same trick every Mac application used     */
/* before there was a password field to ask for. A click in the field */
/* or an arrow key would let the two diverge, so both are swallowed:  */
/* the caret stays at the end and the buffer stays the truth.         */
/* ------------------------------------------------------------------ */

#ifndef UNC_MAC_AUTOTEST

#define kPassDLOG       132
#define kPassOKItem     1
#define kPassCancelItem 2
#define kPassTextItem   3
#define kPassMsgItem    4
#define kPassBullet     0xA5   /* MacRoman bullet */

/* gPassBuf, what was actually typed, is declared with gSegShort. */

static pascal Boolean PassFilter(DialogPtr dlg, EventRecord *ev, short *item)
{
    StackSample();   /* inside ModalDialog: the Toolbox's frames are below us */
    char ch;
    (void)dlg;
    if (ev->what == mouseDown) {
        /* Inside the field is the one click that could move the caret
         * away from the end; everything else (the buttons) goes on. */
        Point p = ev->where;
        GrafPtr save;
        short kind;
        Handle h;
        Rect box;
        GetPort(&save);
        SetPort((GrafPtr)dlg);
        GlobalToLocal(&p);
        SetPort(save);
        GetDialogItem(dlg, kPassTextItem, &kind, &h, &box);
        if (PtInRect(p, &box)) return true;      /* swallowed */
        return false;
    }
    if (ev->what != keyDown && ev->what != autoKey) return false;
    ch = (char)(ev->message & charCodeMask);
    if ((ev->modifiers & cmdKey) != 0) return false;
    if (ch == '\r' || ch == 3) { *item = kPassOKItem; return true; }
    if (ch == 27) { *item = kPassCancelItem; return true; }
    if (ch == 8) {                                /* backspace */
        if (gPassBuf[0] > 0) gPassBuf[0]--;
        return false;                             /* let the field shrink */
    }
    if (ch == 28 || ch == 29 || ch == 30 || ch == 31) return true; /* arrows */
    if ((unsigned char)ch < 32) return false;
    if (gPassBuf[0] >= UNC_PASSWORD_MAX) return true;   /* full: ignore */
    gPassBuf[++gPassBuf[0]] = (unsigned char)ch;
    /* Show a bullet instead of what was typed. */
    ev->message = (ev->message & ~(long)charCodeMask) | kPassBullet;
    return false;
}

typedef struct {
    Str63       name;      /* the archive, for the message */
    WindowPtr   hide;      /* the progress dialog, out of the way */
} PassHost;

static int MacAskPassword(void *ctx, uint8_t *buf, uint16_t cap,
                          uint16_t *len, int attempt)
{
    PassHost *ph = (PassHost *)ctx;
    DialogPtr dlg;
    Str255 msg;
    short hit, kind, i;
    Handle h;
    Rect box;
    ModalFilterUPP filter;

    /* The request on every ask; the refusal under it, on its own line,
     * once a password has been refused (DITL 132). */
    msg[0] = 0;
    PStrCat(msg, S_PASS_ENTER);
    for (i = 0; i < (short)ph->name[0] && msg[0] < 180; i++)
        msg[++msg[0]] = ph->name[i + 1];
    PStrCat(msg, S_PASS_ENTER_END);
    ParamText(msg, attempt > 0 ? "\p" S_PASS_REFUSED : "\p", "\p", "\p");

    if (WaitForFront()) return 0;
    if (ph->hide) HideWindow(ph->hide);
    ContigSample();
    dlg = GetNewDialog(kPassDLOG, NULL, (WindowPtr)-1);
    if (!dlg) {
        if (ph->hide) ShowWindow(ph->hide);
        return 0;
    }
    gPassBuf[0] = 0;
    GetDialogItem(dlg, kPassTextItem, &kind, &h, &box);
    SelectDialogItemText(dlg, kPassTextItem, 0, 0);
    /* The OK button is the default one; draw its ring. */
    GetDialogItem(dlg, kPassOKItem, &kind, &h, &box);
    InsetRect(&box, -4, -4);
    SetPort((GrafPtr)dlg);
    PenSize(3, 3);
    FrameRoundRect(&box, 16, 16);
    PenSize(1, 1);

    filter = NewModalFilterUPP(PassFilter);
    do {
        ModalDialog(filter, &hit);
    } while (hit != kPassOKItem && hit != kPassCancelItem);
    DisposeDialog(dlg);
    if (ph->hide) ShowWindow(ph->hide);

    /* Only Cancel declines. OK on an empty field is an empty password,
     * refused like any wrong one, so the dialog comes back saying so; it
     * was taken for Cancel until 2026-10-16 and skipped every encrypted
     * entry (DECISIONS.md 2026-10-16, *the empty password*). */
    if (hit != kPassOKItem) {
        gPassBuf[0] = 0;
        return 0;
    }
    *len = gPassBuf[0] > cap ? cap : gPassBuf[0];
    for (i = 0; i < (short)*len; i++) buf[i] = gPassBuf[i + 1];
    gPassBuf[0] = 0;               /* do not leave it in the data segment */
    return 1;
}

/* StuffIt classic keeps the block that verifies a password in the
 * ARCHIVE's resource fork ('MKey' 0). Read it here, as plain bytes
 * rather than through the Resource Manager: this is somebody else's
 * file and its map may be anything, and unc_resfork_find bounds-checks
 * every field it follows. A fork bigger than the cap is not read at
 * all — that is a self-extracting archive, and an encrypted one of
 * those is a thing Compact Pro cannot even create. Returns 1 if eight
 * bytes were found. */
#define kMKeyForkMax 32768L

static int LoadMKey(short vol, long dir, ConstStr255Param name,
                    uint8_t out[8])
{
    short refNum;
    long size = 0, got;
    Ptr buf;
    uint32_t off = 0, len = 0;
    int ok = 0;

    if (MyOpenFork(vol, dir, name, fsRdPerm, 1, &refNum) != noErr) return 0;
    GetEOF(refNum, &size);
    if (size <= 0 || size > kMKeyForkMax) { FSClose(refNum); return 0; }
    buf = NewPtr(size);
    if (!buf) { FSClose(refNum); return 0; }
    got = size;
    if (FSRead(refNum, &got, buf) == noErr && got == size &&
        unc_resfork_find((const uint8_t *)buf, (uint32_t)size,
                         0x4D4B6579UL /* 'MKey' */, 0, &off, &len) == UNC_OK &&
        len == 8) {
        long i;
        for (i = 0; i < 8; i++) out[i] = ((unsigned char *)buf)[off + i];
        ok = 1;
    }
    DisposePtr(buf);
    FSClose(refNum);
    return ok;
}

#endif /* !UNC_MAC_AUTOTEST */

/* The System's own script, the first word of its 'itlc' (Source: Inside
 * Macintosh V, `itlcSystem`): read 0 in System 6.0.8 and 7.0.1, 1 in KanjiTalk
 * 6.0.7 and 7.5, and System 3.0, which is Roman, has none. */
static uint8_t MacScript(void)
{
    Handle h = GetResource('itlc', 0);
    return h && *h && **(short **)h ? UNC_SCRIPT_OTHER : UNC_SCRIPT_ROMAN;
}

/* What the disk says of the archive's own file, or NULL: a block the run
 * gives back. */
__attribute__((noinline)) static UncOwn *OwnInfo(short vol, long dir,
                                                 ConstStr255Param name)
{
    union { CInfoPBRec c; DTPBRec d; } u;
    UncOwn *w = (UncOwn *)NewPtr((long)sizeof *w);
    long z;
    if (!w) return NULL;
    for (z = 0; z < (long)sizeof u; z++) ((char *)&u)[z] = 0;
    u.c.hFileInfo.ioNamePtr = (StringPtr)name;
    u.c.hFileInfo.ioVRefNum = vol;
    u.c.hFileInfo.ioDirID = dir;
    if (PBGetCatInfoSync(&u.c) != noErr) {
        DisposePtr((Ptr)w);
        return NULL;
    }
    w->made = u.c.hFileInfo.ioFlCrDat;
    w->changed = u.c.hFileInfo.ioFlMdDat;
    w->backup = u.c.hFileInfo.ioFlBkDat;
    w->flags = u.c.hFileInfo.ioFlFndrInfo.fdFlags;
    w->locked = u.c.hFileInfo.ioFlAttrib & 1 ? UNC_LOCK_YES : UNC_LOCK_NO;
    BlockMoveData(&u.c.hFileInfo.ioFlXFndrInfo, w->fx, 16);
    /* The comment, where the volume has a Desktop Manager (StampCat). */
    w->comment_len = 0;
    for (z = 0; z < (long)sizeof u; z++) ((char *)&u)[z] = 0;
    u.d.ioVRefNum = vol;
    if (PBDTGetPath(&u.d) == noErr) {
        u.d.ioNamePtr = (StringPtr)name;
        u.d.ioDirID = dir;
        u.d.ioDTBuffer = (Ptr)w->comment;
        u.d.ioDTReqCount = sizeof w->comment;
        if (PBDTGetCommentSync(&u.d) == noErr)
            w->comment_len = (uint8_t)u.d.ioDTActCount;
    }
    return w;
}

/* `origVol`/`origDir` is the folder the USER's file came from, which is
 * not where this layer's file is once an envelope has been taken off —
 * and it is where the other parts of a wrapped set are still sitting.
 * Pass the same as inVol/inDir when there is no chain. */
#ifndef UNC_MAC_AUTOTEST
/* Where should the files go: asked by RunExtract once the format is known,
 * for the first layer of a file only (gAskDest), and after it the progress
 * window opens (ProgOpen). Cancel goes back to the Open dialog when the
 * archive was chosen there, and ends the launch when the Finder handed it
 * over (gDestCancel, read by main). */
static Boolean gAskDest;
static Boolean gDestCancel;
static short gDestVol;
static Point gDestWhere;
static void ProgOpen(Progress *pr, ConstStr255Param name);

#ifdef UNC_SHELL_IMAGES
/* The destination dialog, with a New Folder button on every System, is
 * the image OVL_ID_DESTDLG (tools/overlay/ovl_destdlg.c), run from the
 * bundle and given back with it, so none of it is resident while the engine
 * extracts. The bundle is kept until after the dialog. */
static void DestCall(int32_t which)
{
    OverlayEntry e = ovl_image(OVL_ID_DESTDLG);
    if (e) e(NULL, which, NULL, NULL);
}
/* The New button's folder icon, and Standard File's pieces held until the
 * dialog (ovl_destdlg.c, HoldSF). */
#define DestIconLoad() DestCall(OVL_DEST_LOADICON)
#endif


/* `kind`, `f`, `refNum`, `fileSize`, `avol`: the archive the dialog
 * counts (OvlDestArgs). */
static int AskDest(short *vol, int kind, UncFormat f, short refNum,
                   long fileSize, short avol)
{
    SFReply dest;
    /* Where should the files go? Standard File keeps ONE current
     * folder across SFGetFile and SFPutFile, so this opens in the
     * folder the archive was just chosen from: pressing Return
     * extracts beside the archive, which is what this application
     * did before it asked at all. Navigating elsewhere is the
     * point — a set of floppies cannot write its output to the
     * disk it is about to ask you to eject.
     *
     * SFPutFile is the classic way to pick a FOLDER (there is no
     * folder picker before System 7's CustomGetFile hooks, and
     * this binary must run on System 6). Only the location of the
     * reply is used; the name in the box is inert.
     *
     * THE DEFAULT NAME MUST NOT NAME A FILE THAT IS THERE. It was
     * `reply.fName` for a day, which is the archive's own name in
     * the archive's own folder, so Save always hit Standard File's
     * "Replace existing "archive.sit"?" — on the DEFAULT path, the
     * one that means "beside the archive". Nothing is written under
     * this name whichever button is pressed, but the alert asks the
     * user to overwrite the file they just opened. A constant is
     * used instead: the box is inert, so it may as well say what
     * the button does.
     *
     * KEEP THE PROMPT SHORT. Standard File's prompt is a single
     * static text item about 200 points wide and it does not wrap:
     * "Extract the files into this folder:" was photographed on
     * System 6 rendering as "Extract the files into this", with
     * the word that carried the meaning cut off. */
#ifdef UNC_SHELL_IMAGES
    {
        OverlayEntry e = ovl_image(OVL_ID_DESTDLG);
        if (e) {
            OvlDestArgs a;
            a.v = gDestWhere.v;
            a.h = gDestWhere.h;
            a.kind = (uint8_t)kind;
            a.fmt = (int32_t)f;
            a.ref = refNum;
            a.size = (int32_t)fileSize;
            a.avol = avol;
            a.fns = &gSegSetupFns;
            a.alloc = mal_alloc;
            a.free = mal_free;
            a.shortBy = &gShortBy;
            a.cut = &gOvlCut;
            if (!e(NULL, OVL_DEST_ASK, &a, NULL)) return 0;
            *vol = a.vol;
            gRead = a.read;
            return 1;
        }
    }
    /* No image (the bundle could not be read): the dialog without New. */
#endif
    (void)kind; (void)f; (void)refNum; (void)fileSize; (void)avol;
    SFPutFile(gDestWhere, "\p" S_SF_DEST_PROMPT,
              "\p" S_SF_DEST_NAME, NULL, &dest);
    if (!dest.good) return 0;
    /* Both refNums are working directories on System 7 and later and
     * plain volume refNums on System 6; dirID 0 is correct for either
     * (FORMATS.md, the working-directory row). */
    *vol = dest.vRefNum;
    return 1;
}
#endif

#ifdef UNC_AT_TICKGAP
/* Where the wait before the first callback goes: TickCount() after the
 * open, the sniff with the set check, the set's setup (nothing for a
 * single file), and the overlay release (the envelope peek is inside it).
 * The rest of `head` is the engine's own start. */
static long gGapMark[4];
#define GAP_MARK(i) (gGapMark[i] = TickCount())
#else
#define GAP_MARK(i) ((void)0)
#endif

/* Which fork RunExtract reads: 0 the data fork, or the resource fork when
 * the data fork is empty, and RunExtract then says so with 1; 2 the
 * resource fork as a Tome's parts, without a sniff — a Tome's own
 * resource fork, read after its data fork (src/fmt_tome.c, *Parts*). */
static short gFork;

/* The fork gFork names, and its length: for 0, the data fork, or the
 * resource fork when the data fork is empty — an 'ircp' file's archive,
 * whose parts the sniff recognises (DECISIONS.md 2026-11-11, *the parts
 * the Installer expands*) — and gFork is then 1. */
static OSErr OpenArchiveFork(short vol, long dir, ConstStr255Param name,
                             short *ref, long *eof)
{
    OSErr err;
    for (;;) {
        err = MyOpenFork(vol, dir, name, fsRdPerm, gFork != 0, ref);
        *eof = 0;
        if (err != noErr) return err;
        GetEOF(*ref, eof);
        if (*eof > 0 || gFork != 0) return noErr;
        FSClose(*ref);
        gFork = 1;
    }
}

/* A format whose output is another layer's input: an envelope, or a set
 * joined into the file it was cut from. */
static int IsLayer(UncFormat f)
{
    switch (f) {
    case UNC_FORMAT_SITSEG: case UNC_FORMAT_DDSEG:
    case UNC_FORMAT_YENCSEG: case UNC_FORMAT_SPLIT:
    case UNC_FORMAT_ASDGSEG: case UNC_FORMAT_FRAGSEG:
    case UNC_FORMAT_SVSEG:
        return 1;
    default:
        return unc_format_is_envelope(f);
    }
}

static int RunExtract(short inVol, long inDir, ConstStr255Param name,
                      short outVol, long outDir,
                      short origVol, long origDir,
                      UncProgress *prog, int *entries, int *errors,
                      ExtractShape *shape)
{
    UncIO io;
    MemIO mem;
    FileIO fio;
    MacAlloc ma;
    UncAlloc al;
    MacSink sink;
    UncSink sk;
    UncOptions opt;
    short refNum;
    long fileSize;
    Ptr archiveBuf;
    OSErr err;
    int ret;
    SegHost *sh = NULL;         /* non-NULL: this file is one part of a set */
    short inDrive = 0;          /* a set's part's drive, before the destination */
#ifdef UNC_SHELL_IMAGES
    const SegRunExports *x = NULL;  /* and its code, in an image */
#endif
    Ptr segScratch = NULL;
    unsigned char famStem[64];      /* the last byte: its parts are ship's */
    short famStemLen = 0;
    int famSplit = 0, famZip = 0;
    UncFormat extractedAs = UNC_FORMAT_UNKNOWN;
    FileIO rsrcFio;
    UncIO rsrcIO;
    short rsrcRef;
#ifndef UNC_MAC_AUTOTEST
    UncPasswordSource passSrc;
    PassHost passHost;
    uint8_t mkeyBuf[8];
    int haveMKey = 0;
#endif

    *entries = *errors = 0;

    /* --- Open the archive and read from it as the engine asks. The file
     *     stays open for the whole extraction, including while output files
     *     are created on the same volume; UNC_AT_INTERLEAVE established that
     *     this is safe (see FileIO above). --- */
    if (gFork == 1) gFork = 0;
    err = OpenArchiveFork(inVol, inDir, name, &refNum, &fileSize);
    if (err != noErr) return UNC_ERR_IO;
    if (fileSize <= 0) { FSClose(refNum); return UNC_ERR_FORMAT; }
    GAP_MARK(0);

    /* --- Is this one part of a segmented set? Decided from the header,
     *     before any of the whole-archive machinery below, because a
     *     segmented archive is not read through `io` at all: the parts
     *     are opened one at a time by the volume source. --- */
    {
        FileIO probe;
        UncIO pio;
        UncSegmentDesc desc;
        int segOK;
        FioSet(&pio, &probe, refNum, fileSize);
        /* This runs on EVERY archive the app opens, so it looks once:
         * the name, then one sniff, then the set check as the scheme the
         * sniff names (below). */
        {
            /* Decided by NAME first, and deliberately before the header
             * has a say: part 1 of a split .sit begins with "SIT!" and
             * would be read as the truncated archive it is a slice of.
             * The Linux CLI makes the same choice for the same reason
             * (DECISIONS.md 2026-08-10). A family of one is not a set,
             * so a lone Archive.001 falls through to the ordinary
             * reader. */
            short stemlen = PStemLen(name);
            famStem[63] = 0;
            if (stemlen > 0 && stemlen <= 63) {
                short i;
                for (i = 0; i < stemlen; i++) famStem[i] = name[i + 1];
                famStemLen = stemlen;
                famSplit = unc_segment_name_part(UNC_FORMAT_SPLIT,
                        famStem, (uint32_t)stemlen, name + 1, name[0]) >= 1;
                famZip = famSplit ? 0 : unc_segment_name_part(
                        UNC_FORMAT_ZIPSEG, famStem, (uint32_t)stemlen,
                        name + 1, name[0]);
            }
        }
        /* The sniff first, and the set check only as the scheme the sniff
         * names. Both walk a file's last 64 KB backwards for a zip end
         * record when nothing at its front answers, so run one after the
         * other, as until 2026-11-08, they made that scan twice: 1.0 s
         * and then 1.9 s of a BinHex mail's 3.8 s open on a Mac Plus
         * (DECISIONS.md 2026-11-08, *the scan made twice*). Over 7,276
         * files the two give every set part the same descriptor, byte
         * for byte. On a set, extractedAs is not read again. */
        /* A Tome's resource fork, read after its data fork, is not
         * sniffed: the sniffer went with the release, and the Tome's
         * reader that was kept answers for the parts, or says there are
         * none. */
        if (gFork == 2) {
            extractedAs = UNC_FORMAT_TOME;
            segOK = 0;
            famSplit = famZip = 0;
        } else {
            extractedAs = unc_sniff(&pio);
            /* ship's own parts, part0001 and on, say they are ship's and
             * not which they are: a split by name, whose joined file is one
             * ship file. */
            if (extractedAs == UNC_FORMAT_SHIP && !famSplit && name[0] > 4 &&
                unc_segment_name_part(UNC_FORMAT_SHIP, name + 1,
                        (uint32_t)(name[0] - 4), name + 1, name[0]) >= 1) {
                famStemLen = (short)(name[0] - 4);
                BlockMoveData(name + 1, famStem, famStemLen);
                famStem[63] = famSplit = 1;
            }
            segOK = unc_segment_describe_as(&pio, extractedAs, &desc) ==
                    UNC_OK;
        }
        GAP_MARK(1);
        /* ...unless the file proves otherwise. A DiskDoubler `SPLT`
         * part carries its own index, count and identity, so a set
         * named Archive.dd.001 is joined as the scheme it declares:
         * the name rule above is for parts that declare nothing, and
         * folding 94-byte headers into a file would be silent and
         * wrong. Split & Join's pieces are NAME.001 too. The Linux CLI makes the same choice. */
        if (segOK && (desc.scheme == UNC_FORMAT_DDSEG ||
                      desc.scheme == UNC_FORMAT_RARSEG ||
                      desc.scheme == UNC_FORMAT_ASDGSEG)) {
            famSplit = 0;
            famZip = 0;
        }
        /* And a ".zip" is a set only if it SAYS so. The name makes it the
         * LAST member of a family, which is where a spanned zip keeps its
         * part count — but every ordinary zip is called that too, and its
         * end record says "disk 0". Taken on the name alone, every plain
         * .zip opened here failed as "This archive has more parts" from
         * 2026-08-14 to 2026-10-11, and no emulated tier could see it: the
         * harness always named the archive "archive.sit". Found on an
         * LC475 (DECISIONS.md 2026-10-11, *the zip that was a set of
         * one*). A ".zNN" is still placed by name: nothing in it can say. */
        if (famZip == UNC_SEG_NAME_LAST &&
            !(segOK && desc.scheme == UNC_FORMAT_ZIPSEG))
            famZip = 0;
        /* A set's part is closed before the destination is asked for,
         * which may eject its disk: open, it stays mounted offline and
         * its close asks for the disk back in the System's own alert
         * (measured, 6.0.8). Every part is opened again by the join. The
         * drive it is in says afterwards whether that disk went out
         * (SegSetup leaves an ejected disk alone, DECISIONS.md
         * 2026-12-01, *the set read ahead whole*). */
        if (famSplit || famZip || segOK) {
#ifdef UNC_SHELL_IMAGES
            x = SegRun();
            if (x)
#endif
                inDrive = SX(SegDriveOf)(inVol);
#ifndef UNC_MAC_SLURP_ARCHIVE
            FSClose(refNum);
            refNum = 0;
#endif
        }
#ifndef UNC_MAC_AUTOTEST
        /* Read before the destination is asked for, which may eject this
         * file's disk: the resource fork opened after it asked for that
         * disk back in the System's own alert (the walk, 2026-11-17). */
        haveMKey = LoadMKey(inVol, inDir, name, mkeyBuf);
        /* The destination is asked only of a file something here will
         * extract: any other goes on to fail as it always did, writing
         * nothing, and is told so without the question (the maintainer,
         * 2026-10-18). On Cancel the archive is the one file open, and
         * nothing is allocated or released yet: the decoders go after the
         * dialog (ovl_release_if_unwanted), so the Open dialog can come
         * back without reading anything from the disk. */
        if (gAskDest && (famSplit || famZip || segOK ||
                         unc_format_extractable(extractedAs))) {
            /* What the dialog counts: nothing for a set or a zip's
             * family (OvlDestArgs). */
            int kind = !(famSplit || famZip || segOK);
            int go;
#ifdef UNC_AT_OVERLAY
            ovl_lend();
#endif
            go = AskDest(&outVol, kind, extractedAs, refNum, fileSize, inVol);
#ifdef UNC_AT_OVERLAY
            /* Cancelled, what was lent stays so for the Open dialog. */
            if (go) go = ovl_back(0);
#ifdef UNC_SHELL_IMAGES
            if (go && x) x = SegRun();
#endif
#endif
            if (!go) {
                if (refNum) FSClose(refNum);
                gDestCancel = true;
                return UNC_ERR_ABORTED;
            }
            outDir = 0;
            gDestVol = outVol;
            ProgOpen((Progress *)prog->ctx, name);
        }
#ifdef UNC_SHELL_IMAGES
        /* Not asked: what was held for the dialog goes back. */
        else if (gAskDest) DestCall(OVL_DEST_RELEASE);
#endif
        gAskDest = false;
        /* Each layer counts its own bytes from zero, so the rate is timed
         * from where that layer starts, and the first from its progress
         * window, not from the destination dialog before it (the
         * maintainer, 2026-12-02). Waits after it are prog_tick's. */
        {
            Progress *p = (Progress *)prog->ctx;
            p->startTicks = p->callTicks = TickCount();
            p->stall = 0;
        }
#endif
        if (famSplit || famZip || segOK) {
            sh = (SegHost *)NewPtr((Size)sizeof(SegHost));
            segScratch = NewPtr((Size)unc_segment_scratch_size());
#ifdef UNC_SHELL_IMAGES
            if (sh == NULL || segScratch == NULL || x == NULL) {
#else
            if (sh == NULL || segScratch == NULL) {
#endif
                if (sh) DisposePtr((Ptr)sh);
                if (segScratch) DisposePtr(segScratch);
                if (refNum) FSClose(refNum);
                return UNC_ERR_MEM;
            }
            { long z; for (z = 0; z < (long)sizeof(SegHost); z++)
                          ((char *)sh)[z] = 0; }
            { short i; for (i = 0; i <= (short)name[0] && i < 64; i++)
                           sh->opened[i] = name[i]; }
            {   SegSetupArgs sa;
                int r;
                sa.sh = sh;
                sa.desc = &desc;
                sa.name = name;
                sa.famStem = famStem;
                sa.famStemLen = famStemLen;
                sa.famSplit = famSplit;
                sa.famZip = famZip;
                sa.inVol = inVol;
                sa.inDir = inDir;
                sa.origVol = origVol;
                sa.origDir = origDir;
                sa.outVol = outVol;
                sa.outDir = outDir;
                sa.size = fileSize;
                sa.inDrive = inDrive;
#ifdef UNC_SHELL_IMAGES
                sa.x = x;
#else
                sa.x = NULL;
#endif
#ifdef UNC_SHELL_IMAGES
                /* The setup is read from the bundle at launch and given
                 * back with it before the budget (ovl_segsetup.c). */
                r = (int)ovl_call(OVL_ID_SEGSETUP, OVL_SEGSETUP_RUN, &sa,
                                  (void *)&gSegSetupFns);
#else
                r = SegSetup(&sa);
#endif
#ifndef UNC_MAC_AUTOTEST
                /* The progress window names the set, as the part dialog
                 * does, not the part that was opened. */
                if (r == UNC_OK && ((Progress *)prog->ctx)->dlg)
                    SX(SegShowSetName)(sh, ((Progress *)prog->ctx)->dlg);
#endif
                if (r != UNC_OK) {
                    DisposePtr((Ptr)sh);
                    DisposePtr(segScratch);
#ifdef UNC_MAC_SLURP_ARCHIVE
                    FSClose(refNum);
#endif
                    return r;
                }
            }
        }
    }

#ifdef UNC_MAC_SLURP_ARCHIVE
    archiveBuf = NewPtr(fileSize);
    if (archiveBuf == NULL) { FSClose(refNum); return UNC_ERR_MEM; }

    SetFPos(refNum, fsFromStart, 0);
    {
        long remaining = fileSize;
        Ptr p = archiveBuf;
        OSErr rerr = noErr;
        while (remaining > 0) {
            long chunk = remaining;
            rerr = FSRead(refNum, &chunk, p);
            if (chunk > 0) { p += chunk; remaining -= chunk; }
            if (rerr != noErr) break;      /* eofErr or a real error */
        }
        FSClose(refNum);
        if (remaining != 0) { DisposePtr(archiveBuf); return UNC_ERR_IO; }
    }

    mem.data = (const uint8_t *)archiveBuf;
    mem.size = (uint32_t)fileSize;
    mem.pos = 0;
    io.ctx = &mem;
    io.read = xio_read;
    io.seek = xio_seek;
    io.tell = xio_tell;
    io.size = xio_size;
#else
    archiveBuf = NULL;
    FioSet(&io, &fio, refNum, fileSize);
    gCacheIO = &fio;
    gCacheOn = 0;
    gCacheOfs = 0;      /* a set's last held part left its offset here */
#endif

    /* Budget the engine against the free heap — DEFERRED to the first
     * allocation, see mal_take_budget. With the archive read straight off
     * disk there is no buffer to subtract first, so on the floor target the
     * engine gets the archive's size back — which is what decided which
     * StuffIt 5 entries it could afford. */
    ma.budget = 0;
    ma.initial = 0;
    ma.lowmark = 0;
    ma.taken = 0;
    al.ctx = &ma;
    al.alloc = mal_alloc;
    al.free = mal_free;
    gMal = &ma;                 /* the report's growth is charged to it */

    sink.vRefNum = outVol;
    sink.rootDirID = outDir;
#if !defined(UNC_MAC_AUTOTEST) && !defined(UNC_SINK_TEST)
    if (gFork != 2)
        gSurState = 0;                 /* a new layer, a new folder */
    else if (gSurState == 1)
        sink.rootDirID = gSurDir;      /* a Tome's parts: the same one */
#endif
    sink.entries = sink.errors = sink.unsupported = sink.vetoed = 0;
    gUnsupported = 0;
    sink.fileCount = 0;
    sink.lastName[0] = 0;
    sink.lastType = 0;
    sink.lastDir = 0;
    sink.heldDir = 0;
    sink.iconDir = 0;
    sink.memoN = 0;
    sink.pr = NULL;
    sink.wrOSErr = noErr;
    /* gLastWriteErr, gShortBy and gShortPiece are NOT reset here. They
     * describe the whole operation the user asked for, and ExtractOne
     * calls this once per ENVELOPE LAYER — so a reset here would let the
     * last layer wipe what an earlier one recorded. ExtractOne clears
     * them once, before its loop. */
    sk.ctx = &sink;
    sk.begin_entry = sink_begin;
    sk.write = sink_write;
    sk.end_entry = sink_end;
    sk.comment = sink_comment;
    sk.set_info = sink_set_info;
#ifdef UNC_SHELL_IMAGES
    sk.reopen = sink_reopen;
#else
    sk.reopen = NULL;
#endif

    /* Zero the WHOLE struct first, and only then say what this host has
     * to say. Until 2026-09-04 it was filled field by field, and two
     * fields that joined UncOptions on 2026-08-27 — `long_name` and
     * `long_name_cap` — were never among them, so the engine read this
     * frame's stack garbage as a buffer it was welcome to write into.
     * The folder-path walker (unc_path_push) writes EVERY component
     * through that pointer whenever it is non-NULL, and exactly three
     * formats walk a tree with it — DiskDoubler, SuperDisk! and Now
     * Compress — which is why those bombed on Mac OS 9 and nothing else
     * did, and why every instrument that touched the stack made it
     * vanish (DECISIONS.md 2026-09-04, *the field nobody assigned*). */
    { long z; for (z = 0; z < (long)sizeof opt; z++) ((char *)&opt)[z] = 0; }
    /* A Read lists the layer that is an archive; one that yields a file
     * for the next layer to read (an envelope, or a set joined into the
     * file it was cut from) is decoded as for an extraction. Each layer's
     * lines replace the last's, but for a Tome's resource fork, whose
     * parts are listed after its data fork's. */
    {
        UncFormat lf = sh ? sh->desc.scheme : extractedAs;
        gLstOnly = gRead && !IsLayer(lf);
        opt.list_only = gLstOnly;
        /* A Read's report starts again with each layer too: what an
         * earlier layer said was of a file now deleted. */
        if (gRead && gFork != 2) {
            gRepTextLen = gRepLines = gRepN = gRepMore = 0;
            gRepCur = -1;
        }
        if (gFork != 2) {
            gLstFiles = gLstDirs = gLstMore = 0;
            gLstBytes = 0;
        }
    }
    /* SpaceSaver's preset dictionary is Aladdin's and this application
     * does not carry one, so entries whose stream reaches into it fail
     * cleanly rather than decoding to something wrong (OPEN_ITEMS.md). */
    opt.preset = NULL;
    opt.preset_len = 0;
    /* Encrypted entries. The password is asked for when one turns up,
     * not before — see MacAskPassword — and the 'MKey' resource is the
     * key material a StuffIt classic archive keeps outside its stream. */
    opt.password = NULL;
    opt.password_len = 0;
    opt.ask = NULL;
    opt.mkey = NULL;
    opt.script = MacScript();
    opt.own = NULL;
    if (!sh && (extractedAs == UNC_FORMAT_SPACESAVER ||
                extractedAs == UNC_FORMAT_DISKDOUBLER ||
                extractedAs == UNC_FORMAT_GZIP ||
                extractedAs == UNC_FORMAT_BZIP2))
        opt.own = OwnInfo(inVol, inDir, name);
    /* A `.Z` MacCompress wrote has the file's resource fork for its own. */
    opt.rsrc = NULL;
    rsrcRef = 0;
    if (extractedAs == UNC_FORMAT_COMPRESS_Z && !sh &&
        MyOpenFork(inVol, inDir, name, fsRdPerm, 1, &rsrcRef) == noErr) {
        long n = 0;
        GetEOF(rsrcRef, &n);
        FioSet(&rsrcIO, &rsrcFio, rsrcRef, n);
        opt.rsrc = &rsrcIO;
    }
#if defined(UNC_MAC_AUTOTEST) && defined(UNC_AT_PASSWORD)
    opt.password = (const uint8_t *)"secret";
    opt.password_len = 6;
#endif
#ifndef UNC_MAC_AUTOTEST
    {
        short i;
        passHost.hide = prog ? (WindowPtr)((Progress *)prog->ctx)->dlg : NULL;
        passHost.name[0] = name[0] > 63 ? 63 : name[0];
        for (i = 0; i < (short)passHost.name[0]; i++)
            passHost.name[i + 1] = name[i + 1];
        passSrc.ctx = &passHost;
        passSrc.ask = MacAskPassword;
        opt.ask = &passSrc;
        if (haveMKey) opt.mkey = mkeyBuf;
    }
#endif
    /* Fallback name for formats that store none (gzip, .Z). The contract in
     * macextract.h is "the archive filename minus its LAST extension", which
     * is what unar does and what cli/main.c passes; this used to pass the
     * whole name, so opening `foo.gz` on a Mac wrote a file called `foo.gz`
     * — colliding with the archive itself, hence `foo.gz~1` — where every
     * other implementation writes `foo`. Found 2026-08-02 by the Mac OS 9
     * harness, which compares output NAMES; the Mini vMac harness compares
     * CRCs and counts and so could not see it.
     *
     * A leading dot is not an extension (`.foo` stays `.foo`), matching the
     * `dot != base` test in the CLI. */
    opt.name_hint = name + 1;            /* Pascal string body */
    opt.name_hint_len = name[0];
    {
        int i;
        for (i = (int)name[0]; i > 1; i--) {
            if (name[i] == '.') { opt.name_hint_len = (uint16_t)(i - 1); break; }
        }
    }

    if (sh) {
        UncVolumeSource vs;
        /* Nothing else may hold the archive open: the parts are opened
         * one at a time, and this file is one of them. */
#ifdef UNC_MAC_SLURP_ARCHIVE
        DisposePtr(archiveBuf);
        archiveBuf = NULL;
        refNum = 0;
#endif                    /* otherwise closed before the setup, above */
#ifndef UNC_MAC_AUTOTEST
        /* Only the interactive app puts a Progress behind prog->ctx; the
         * autotest's tick carries something else entirely. */
        sh->hide = prog ? ((Progress *)prog->ctx)->dlg : NULL;
#endif
        /* Optional members are the NULL ones, so this must start
         * zeroed (macextract.h). `size` stays NULL deliberately: this
         * host reads floppies, and answering it would mean sending the
         * user after disks to put a denominator on a progress bar. */
        {
            long z;
            for (z = 0; z < (long)sizeof vs; z++) ((char *)&vs)[z] = 0;
        }
        vs.ctx = sh;
#ifdef UNC_AT_OVERLAY
        /* The other release site. A segmented set never came through here
         * until 2026-09-02, so the bundle was read at launch and held for the
         * whole run — measured at 631,300 B of budget against 650,548 B with
         * no overlays at all, which made this branch WORSE than not having
         * the mechanism for one shape of input (BRANCH_NOTES.md).
         *
         * The SCHEME is what is known here, not the format inside, and the
         * two are not interchangeable: a Compact Pro or spanned-zip set is
         * read by that format's own reader, while a StuffIt set, a `SPLT`
         * and a plain .NNN split all join to a FILE that a later layer
         * sniffs. The shim keeps everything for those, exactly as it does
         * for an envelope. */
        { extern void ovl_release_if_unwanted(UncFormat, UncIO *);
          ovl_release_if_unwanted(sh->desc.scheme, &io); }
#endif
#ifdef UNC_SHELL_IMAGES
        /* The release packs what it keeps to the bottom of the bundle's
         * block, which moves the set code's image: asked for again. */
        x = SegRun();
        /* NULL where the release had to read the bundle again and could
         * not, which its own alert has said. The clean-up is in the image
         * that did not come back: only the file held open on the
         * destination is closed here, and a part's temporary file stays
         * (DECISIONS.md 2026-12-27, *the reload nobody checked*). */
        if (!x) {
            if (sh->holdRef) FSClose(sh->holdRef);
            ret = UNC_ERR_MEM;
        } else
#endif
        {
            vs.need = SX(seg_need);
            vs.release = SX(seg_release);
            vs.size = SX(seg_part_size);
            ret = SX(unc_extract_segments)(&sh->desc, &vs, segScratch, &sk,
                                           &al, prog, &opt);
            SX(seg_release)(sh, NULL);
            SX(SegPeelClean)(sh);
        }
        extractedAs = sh->desc.scheme;      /* read below, once sh is gone */
        gCacheHost = NULL;   /* before sh goes; its block goes below */
        DisposePtr((Ptr)sh);
        DisposePtr(segScratch);
    } else {
        /* Sniff and dispatch rather than calling unc_extract, which does
         * exactly this internally: same work, and the caller learns what
         * the layer was — which is what decides whether there is another
         * one under it. */
        GAP_MARK(2);
#ifdef UNC_AT_OVERLAY
        /* Before the engine's first allocation, always: the budget is taken
         * there (mal_take_budget), so what this frees is simply part of the
         * heap the engine is then measured against. Nothing has to be
         * credited back, and a credit path would be code no run executes. */
        { extern void ovl_release_if_unwanted(UncFormat, UncIO *);
          ovl_release_if_unwanted(extractedAs, &io); }
#ifdef UNC_AT_HEAPLOG
        { char t[4] = "A0"; t[1] = (char)('1' + gHeapLogN++); HeapLog(t); }
#endif
#endif
        /* SpaceSaver is the exception to the strip above: it compresses a
         * file IN PLACE and adds no extension, so the whole name is the
         * name and stripping one eats a real ".txt". cli/main.c has said
         * so since SpaceSaver went in; this shell had the unconditional
         * strip until 2026-08-28, when the Mac OS 9 tier was pointed at a
         * SpaceSaver specimen for the first time. The sniff has to come
         * first, which is why this is here rather than beside the strip. */
        if (extractedAs == UNC_FORMAT_SPACESAVER)
            opt.name_hint_len = name[0];
        GAP_MARK(3);
        ret = unc_extract_as(extractedAs, &io, &sk, &al, prog, &opt);
    }
    gMal = NULL;
    gPeakUsage = ma.initial - ma.lowmark;   /* engine heap high-water mark */
    cache_drop();
    gCacheIO = NULL;
    gCacheHost = NULL;
    DirFlush(&sink);           /* the held folder's date, before anything else */
    IconFlush(&sink);          /* the top folder's custom-icon bit, last */

#ifdef UNC_MAC_SLURP_ARCHIVE
    if (archiveBuf) DisposePtr(archiveBuf);
#else
    if (refNum) FSClose(refNum);   /* held open for the whole extraction */
#endif
    if (rsrcRef) FSClose(rsrcRef);
    if (opt.own) DisposePtr((Ptr)opt.own);
    FlushVol(NULL, outVol);    /* persist all output before returning */
    FlushVol(NULL, outVol);
    *entries = sink.entries;
    *errors = sink.errors;
    gUnsupported = sink.unsupported;
    gVetoed += sink.vetoed;    /* ExtractOne says what to do, once */
    if (shape) {
        shape->fileCount = sink.fileCount;
        shape->dirID = sink.lastDir;
        shape->type = sink.lastType;
        shape->fmt = extractedAs;
        BlockMoveData(sink.lastName, shape->name, sink.lastName[0] + 1);
    }
    return ret;
}
#endif

/* ================================================================== */
/* On-Mac autotest driver: no SFGetFile, no alerts. Finds the "Test"  */
/* floppy, extracts archive.sit into its root, and records the        */
/* outcome in a RESULT text file. The Linux harness then mounts the   */
/* image and diffs the extracted forks against the oracle manifest —  */
/* deterministic, no screenshots. Build with -DUNC_MAC_AUTOTEST.      */
/* ================================================================== */
#if !defined(UNC_SINK_TEST) && defined(UNC_MAC_AUTOTEST)

#define fsRtDirID 2L
#define nsvErr    (-35)

/* How many volumes the last FindVol walk saw. Reported in the failure grid:
 * "1" means only the boot disk ever mounted, which is a harness problem
 * (disk set, insertion), whereas "3" would mean the disks are all there and
 * the names are wrong. Without it the two look identical from the host. */
static int gATnvols;

/* Locate a mounted volume by name; return its real vRefNum. */
static OSErr FindVol(ConstStr255Param want, short *vref)
{
    HParamBlockRec pb;
    Str63 nm;
    short idx;
    for (idx = 1; idx < 128; idx++) {
        pb.volumeParam.ioCompletion = NULL;
        pb.volumeParam.ioNamePtr = nm;
        pb.volumeParam.ioVRefNum = 0;
        pb.volumeParam.ioVolIndex = idx;
        if (PBHGetVInfoSync(&pb) != noErr) { gATnvols = idx - 1; return nsvErr; }
        if (EqualString(nm, want, false, false)) {
            *vref = pb.volumeParam.ioVRefNum;
            return noErr;
        }
    }
    gATnvols = idx - 1;
    return nsvErr;
}

/* Mount whatever is sitting in the floppy drives.
 *
 * This application replaces the Finder as the boot shell, and that turns out
 * to matter: a disk inserted after startup is announced with a disk-inserted
 * event, but the volume is only mounted when SOMEBODY asks, and normally that
 * somebody is the Finder. With the Finder gone, the emulator's In and Out
 * images stay unmounted forever — measured, not assumed: the volume walk saw
 * exactly one volume (the boot disk) after 30 seconds of waiting.
 *
 * So ask, by drive number. Errors are ignored on purpose: an empty drive
 * answers nsDrvErr and an already-mounted one volOnLinErr, and neither is a
 * problem. */
static void MountAllDrives(void)
{
    ParamBlockRec pb;
    short drv;
    long z;
    for (drv = 1; drv <= 8; drv++) {
        for (z = 0; z < (long)sizeof pb; z++) ((char *)&pb)[z] = 0;
        pb.volumeParam.ioVRefNum = drv;      /* drive number, not a vRefNum */
        (void)PBMountVol(&pb);
    }
}

/* As FindVol, but mounts the drives first and waits for the volume to turn up.
 *
 * The wait is still needed on top of the mount: the application is the boot
 * shell, so it starts the instant the System is up, which can be before the
 * emulator has finished inserting all its images. */
#define kVolWaitTicks 1800L   /* 30 s of Mac time, i.e. many boots' worth */

static OSErr FindVolWait(ConstStr255Param want, short *vref)
{
    long deadline = TickCount() + kVolWaitTicks;
    for (;;) {
        MountAllDrives();
        if (FindVol(want, vref) == noErr) return noErr;
        if ((long)(TickCount() - deadline) >= 0) return nsvErr;
        SystemTask();
    }
}

/* CRC-32 (IEEE, reflected — the zlib/PNG polynomial), computed on the Mac
 * by reading a fork back through the File Manager. Comparing this against a
 * host-side CRC of the same fork tells whether a mismatch is the decoder
 * writing wrong bytes (on-Mac CRC already wrong) or the harness ferrying
 * them wrong (on-Mac CRC right, host CRC wrong).
 *
 * Table-driven, the table built bit at a time on first use from the same
 * polynomial. Bit at a time over every byte was 47.7 s of a 52 s MacBinary
 * run at 7 MHz, where the archive itself is 1.5 s (FORMATS.md, *Measured on
 * a 7 MHz Mac Plus*). The table is the harness's own, not the engine's
 * unc_crc32, so the check stays independent of the code it is checking. */
static uint32_t at_crc32_update(uint32_t crc, const uint8_t *p, long n)
{
    static uint32_t tab[256];
    static Boolean built;
    long i;
    if (!built) {
        int b, k;
        for (b = 0; b < 256; b++) {
            uint32_t c = (uint32_t)b;
            for (k = 0; k < 8; k++)
                c = (c >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(c & 1)));
            tab[b] = c;
        }
        built = true;
    }
    crc = ~crc;
    for (i = 0; i < n; i++)
        crc = tab[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

/* CRC-32 one fork of a file, reading it back through the File Manager.
 *
 * For the resource fork, bytes 16..127 are ZEROED before CRCing. That range
 * is the 112-byte "reserved for system use" area of the 256-byte resource
 * FILE header (Inside Macintosh: More Macintosh Toolbox, Resource Manager):
 *
 *     0..3     offset to resource data      12..15   length of resource map
 *     4..7     offset to resource map       16..127  reserved, SYSTEM     <-- masked
 *     8..11    length of resource data      128..255 reserved, APPLICATION
 *
 * The System 6 Resource Manager stamps session scratch into the system area
 * and no off-Mac tool reproduces it, so an unmasked CRC would make every
 * resource fork mismatch spuriously. Masking is safe because nothing points
 * into that range — resources are reached only via the offsets in bytes
 * 0..15 and the map. The application area at 128..255 is NOT masked: it
 * holds real content (THINK C's copyright notice, for one) and must still
 * match byte-exact. tools/vmac_check.py masks exactly the same range on the
 * host side. Returns 0 and sets *crc/*len; -1 on open failure. */
#define kRsrcSysReservedBeg  16    /* first byte of the system-reserved area */
#define kRsrcSysReservedEnd  128   /* one past its last byte (112 bytes)     */

static int at_fork_crc(short vol, long dir, ConstStr255Param name,
                       int rsrc, uint32_t *crc, long *len)
{
    short ref;
    OSErr err;
    static char buf[4096];
    uint32_t c = 0;
    long total = 0;

    err = MyOpenFork(vol, dir, name, fsRdPerm, rsrc, &ref);
    if (err != noErr) return -1;
    SetFPos(ref, fsFromStart, 0);
    for (;;) {
        long cnt = (long)sizeof buf;
        OSErr rerr = FSRead(ref, &cnt, buf);
        if (cnt > 0) {
            if (rsrc && total < kRsrcSysReservedEnd) {
                long i;
                for (i = 0; i < cnt; i++) {
                    long off = total + i;
                    if (off >= kRsrcSysReservedBeg && off < kRsrcSysReservedEnd)
                        buf[i] = 0;
                }
            }
            c = at_crc32_update(c, (const uint8_t *)buf, cnt);
            total += cnt;
        }
        if (rerr != noErr || cnt <= 0) break;   /* eofErr ends it */
    }
    FSClose(ref);
    *crc = c;
    *len = total;
    return 0;
}

/* ---- On-screen result channel -------------------------------------------
 * Mini vMac's write-back of a mounted disk image to its host backing file is
 * lazy and PARTIAL — it reliably commits neither both forks of a file nor
 * small trailing files, so the host cannot read results off the Out volume.
 * The screen, being the framebuffer, is captured EXACTLY by a screenshot.
 * So the app paints its results as a black/white bit grid the host decodes.
 * Three solid calibration squares at known screen positions let the host map
 * Mac-screen coords to screenshot pixels regardless of the emulator window
 * offset/scale. Bit order: 16-bit sync 0xA55A (MSB first), then each 32-bit
 * value MSB first, row-major across AT_GRID_COLS columns. */
#define AT_GRID_COLS  16
#define AT_CELL_X0    96     /* Mac-screen px of the grid's first cell */
#define AT_CELL_Y0    72
#define AT_CELL_PITCH 14
#define AT_CELL_FILL  10

/* Fill a screen rect black(1) or white(0) by poking the framebuffer bits
 * directly. Mac 1bpp bitmap: bit set = black. No QuickDraw, no allocation. */
static void at_fill(Ptr base, long rb, int x0, int y0, int x1, int y1, int black)
{
    int x, y;
    for (y = y0; y < y1; y++) {
        unsigned char *row = (unsigned char *)base + (long)y * rb;
        for (x = x0; x < x1; x++) {
            unsigned char m = (unsigned char)(0x80 >> (x & 7));
            if (black) row[x >> 3] |= m;
            else       row[x >> 3] &= (unsigned char)~m;
        }
    }
}

static void at_cell(Ptr base, long rb, int idx, int bit)
{
    int col = idx % AT_GRID_COLS, row = idx / AT_GRID_COLS;
    int x = AT_CELL_X0 + col * AT_CELL_PITCH;
    int y = AT_CELL_Y0 + row * AT_CELL_PITCH;
    if (bit) at_fill(base, rb, x, y, x + AT_CELL_FILL, y + AT_CELL_FILL, 1);
}

static void at_report(const uint32_t *vals, int nvals)
{
    /* Write STRAIGHT to the screen framebuffer: it needs zero allocation,
     * cannot fail, and keeps reporting when the machine is in a state where
     * the Toolbox cannot be trusted — which is exactly when the harness most
     * needs an answer.
     *
     * This used to say QuickDraw "reliably bombs when called after the File
     * Manager has run". That was never reduced to a reproduction, and it is
     * WRONG: tools/quickdraw-repro/ runs NewWindow/EraseRect/DrawString,
     * GetNewDialog and an EraseRect on the WMgr port immediately after 64 KB
     * of File Manager writes, on System 6.0.8 / Mac Plus, in twelve
     * configurations, and every call succeeds with MemError() == 0. */
    Ptr base = qd.screenBits.baseAddr;
    long rb = (long)(qd.screenBits.rowBytes & 0x3FFF);
    long h = qd.screenBits.bounds.bottom - qd.screenBits.bounds.top;
    long k, n;
    int i, b, idx = 0;

#ifndef UNC_AT_NOHIDECURSOR
    HideCursor();      /* stop the cursor's save/restore from stamping its old
                          (desktop-pattern) background back over the grid.
                          UNC_AT_NOHIDECURSOR builds without it so the claim
                          can be tested instead of inherited. */
#endif
    n = h * rb;                                 /* erase whole screen to white */
    for (k = 0; k < n; k++) ((unsigned char *)base)[k] = 0;

    at_fill(base, rb, 24, 32, 48, 56, 1);       /* calibration TL (36,44)  */
    at_fill(base, rb, 464, 32, 488, 56, 1);     /* calibration TR (476,44) */
    at_fill(base, rb, 24, 288, 48, 312, 1);     /* calibration BL (36,300) */

    /* Values first, sync word LAST — same layout, deliberate order.
     *
     * The sync word is the only thing that tells the host a grid is
     * complete, and painting it first meant a HALF-painted grid decoded
     * cleanly: the screen is erased to white above, so cells not yet
     * reached read as zero, and the host saw a valid sync, a plausible
     * ret and a truncated tail. That is the false FAIL of 2026-08-28 —
     * derived-PackIt.pit reported totalRsrcLen 0x00008000 where the
     * truth is 0x0000DB05, which is exactly that value with painting
     * stopped after its 17th bit, and peakBytes 0 because painting
     * never reached it.
     *
     * Painted last, the sync is a completion certificate: a screenshot
     * taken mid-paint has no sync, decode_grid.py rejects it, and the
     * host simply looks again. */
    idx = 16;
    for (i = 0; i < nvals; i++)
        for (b = 31; b >= 0; b--)
            at_cell(base, rb, idx++, (int)((vals[i] >> b) & 1u));
    idx = 0;
    for (b = 15; b >= 0; b--) at_cell(base, rb, idx++, (0xA55A >> b) & 1);
}

/* Idle so the host can screenshot the framebuffer, then kill the emulator. */
static void at_idle(void)
{
    for (;;) {
        EventRecord ev;
        if (gHasWNE) WaitNextEvent(everyEvent, &ev, 60, NULL);
        else SystemTask();
    }
}

/* Statuses that are NOT engine results, reported in vals[1] where a finished
 * run reports the engine's return code. They sit far outside the engine's
 * UNC_ERR_* range — a handful of small negatives — so the host can never
 * mistake one for the other.
 *
 * kAtRunning is painted before any work starts, and matters more than it
 * looks: without it a host screenshot showing no grid is ambiguous between
 * "the application never launched", "it bombed" and "it is still decoding",
 * and the harness can only report a timeout and leave the reader guessing.
 * With it, a decodable grid means the app is alive. */
#define kAtRunning   (-1000)   /* alive, extraction not finished yet */
#define kAtNoInVol   (-1001)   /* no volume named "In" is mounted    */
#define kAtNoOutVol  (-1002)   /* no volume named "Out" is mounted   */

/* ---- the same report, as a FILE ------------------------------------
 *
 * at_report() paints 1bpp pixels straight at the framebuffer. On a Mac Plus
 * that is the best channel there is — no allocation, cannot fail, works when
 * the Toolbox cannot be trusted. On Mac OS 9 it is useless: the screen is
 * 32-bit colour, so the bits land as noise and the host has nothing to
 * decode. That is the reason HFS+ stayed untested long after the application
 * itself ran there — the output volume can be anything, but the ANSWER had to
 * come back through a screen the host could read.
 *
 * So the same values also go to a file, on a volume chosen by the caller —
 * in practice the plain-HFS input volume, which the host can read with
 * hfsutils however exotic the OUTPUT volume is.
 *
 * The file carries the output NAMES as well as the aggregate, because the
 * aggregate is exactly what cannot answer a question about names, and names
 * are most of what changes on HFS+ (see TESTING.md on what each layer is
 * blind to).
 *
 * Format — big-endian, written and read byte-wise, nothing aligned:
 *
 *     0   4   'UNCR'
 *     4   4   version, 1
 *     8   4   nvals
 *     12  4*n the values at_report would paint
 *     ..  4   number of recorded output files
 *     ..      per file: 4 dirID, 1 name length, that many MacRoman bytes
 */
static short gATreportVol;         /* 0 = no file report wanted */

static void at_put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static void at_wr(short refNum, const void *p, long n)
{
    long count = n;
    (void)FSWrite(refNum, &count, p);
}

static void at_report_file(const uint32_t *vals, int nvals)
{
    unsigned char w[4];
    short refNum;
    int i;

    if (gATreportVol == 0) return;
    /* Written in small pieces rather than built in one buffer: 128 records of
     * a Str63 is over 8 KB, and this application runs inside a 4 KB call-depth
     * budget — see kStackBump, which raises the stack to 32 KB, and
     * FORMATS.md's `Stack` for what the engine actually reaches. */
    (void)MyHDelete(gATreportVol, fsRtDirID, "\preport");
    if (MyHCreate(gATreportVol, fsRtDirID, "\preport") != noErr) return;
    if (MyOpenFork(gATreportVol, fsRtDirID, "\preport", fsWrPerm, 0,
                   &refNum) != noErr) return;

    at_put32(w, 0x554E4352UL); at_wr(refNum, w, 4);       /* 'UNCR' */
    at_put32(w, 1UL);          at_wr(refNum, w, 4);
    at_put32(w, (uint32_t)nvals); at_wr(refNum, w, 4);
    for (i = 0; i < nvals; i++) {
        at_put32(w, vals[i]);
        at_wr(refNum, w, 4);
    }
    at_put32(w, (uint32_t)gATnrec);
    at_wr(refNum, w, 4);
    for (i = 0; i < gATnrec; i++) {
        at_put32(w, (uint32_t)gATrec[i].dir);
        at_wr(refNum, w, 4);
        at_wr(refNum, gATrec[i].name, (long)gATrec[i].name[0] + 1);
    }
#ifdef UNC_AT_DTCOMMENT
    /* 'DTCM', GetVolParms' result and vMAttrib, DTGetPath's result, then
     * per record GetComment's result, a length byte and the bytes. */
    {
        HParamBlockRec vb;
        DTPBRec dt;
        unsigned char vp[32], cm[256];
        long z;
        OSErr e1, e2;
        for (z = 0; z < (long)sizeof vb; z++) ((char *)&vb)[z] = 0;
        for (z = 0; z < 32; z++) vp[z] = 0;
        vb.ioParam.ioVRefNum = gATrecVol;
        vb.ioParam.ioBuffer = (Ptr)vp;
        vb.ioParam.ioReqCount = sizeof vp;
        e1 = PBHGetVolParmsSync(&vb);
        for (z = 0; z < (long)sizeof dt; z++) ((char *)&dt)[z] = 0;
        dt.ioVRefNum = gATrecVol;
        /* Asked whatever the volume says, which StampCat never does: this
         * is how what PBDTGetPath answers WITHOUT a Desktop Manager is
         * measured. */
        e2 = PBDTGetPath(&dt);
        at_put32(w, 0x4454434DUL); at_wr(refNum, w, 4);       /* 'DTCM' */
        at_put32(w, (uint32_t)(long)e1); at_wr(refNum, w, 4);
        at_wr(refNum, vp + 2, 4);                            /* vMAttrib */
        at_put32(w, (uint32_t)(long)e2); at_wr(refNum, w, 4);
        for (i = 0; i < gATnrec; i++) {
            OSErr e3 = -1;
            unsigned char n = 0;
            if (e2 == noErr) {
                dt.ioNamePtr = gATrec[i].name;
                dt.ioDirID = gATrec[i].dir;
                dt.ioDTBuffer = (Ptr)cm;
                dt.ioDTReqCount = 255;
                dt.ioDTActCount = 0;
                e3 = PBDTGetCommentSync(&dt);
                if (e3 == noErr) n = (unsigned char)dt.ioDTActCount;
            }
            at_put32(w, (uint32_t)(long)e3); at_wr(refNum, w, 4);
            at_wr(refNum, &n, 1);
            if (n) at_wr(refNum, cm, n);
        }
    }
#endif
    FSClose(refNum);
    FlushVol(NULL, gATreportVol);      /* the host reads this off the image */
}

static void at_status(int code)
{
    uint32_t vals[8];
    int i;
    for (i = 0; i < 8; i++) vals[i] = 0;
    vals[1] = (uint32_t)code;
    at_report(vals, 8);
}

#ifdef UNC_AT_CANCEL
/* Abort as soon as ONE entry has completed, so the cancel lands inside a
 * later entry — the case that matters now that writes stream straight to
 * disk, because the in-flight file already exists and already has bytes in
 * it. (Aborting before any data arrives was the only shape the old
 * stage-then-write path could produce, and it proves much less.) */
static int at_cancel_tick(void *ctx, uint32_t done, uint32_t total)
{
    (void)ctx; (void)done; (void)total;
    return gATnrec >= 1 ? 0 : 1;      /* 0 = stop */
}

#endif  /* UNC_AT_CANCEL */

#if defined(UNC_AT_CANCEL) || defined(UNC_AT_WD)
/* Count the items directly in one directory. `dirs` matters as a guard: this
 * walks one level only, so a non-zero directory count means the file count is
 * partial and the host must not draw conclusions from it. */
static void at_count_dir(short vol, long dir, int *files, int *dirs)
{
    CInfoPBRec pb;
    Str63 nm;
    short idx;
    long z;
    *files = *dirs = 0;
    for (idx = 1; idx < 512; idx++) {
        for (z = 0; z < (long)sizeof pb; z++) ((char *)&pb)[z] = 0;
        pb.hFileInfo.ioNamePtr = nm;
        pb.hFileInfo.ioVRefNum = vol;
        pb.hFileInfo.ioDirID = dir;
        pb.hFileInfo.ioFDirIndex = idx;
        if (PBGetCatInfoSync(&pb) != noErr) return;   /* past the last item */
        if (pb.hFileInfo.ioFlAttrib & ioDirMask) (*dirs)++;
        else                                     (*files)++;
    }
}
#endif

#ifdef UNC_AT_PROGRESS
/* Paint the engine's progress into the result grid as it goes, so a run that
 * never finishes can still be interrogated: screenshot it at intervals and
 * see whether `done` is advancing, crawling, or stopped, and at what byte.
 *
 * This exists for one fixture. macburger-helper.hqx (306 KB BinHex) has never
 * completed at 1x, on an idle host, with the CRC read-back disabled — while a
 * 304 KB MacBinary and a 278 KB StuffIt both extract fine, and the same
 * archive is among the CHEAPEST fixtures per byte off-Mac. Two confident
 * explanations for it have already been wrong (host contention, then the
 * read-back), so this measures instead of guessing: the callback already fires
 * every 1-8 KB of input, which is all the resolution needed to tell "slow"
 * from "stuck". */
/* THE INSTRUMENT MUST NOT PERTURB THE MEASUREMENT. at_report erases the whole
 * 21,888-byte framebuffer a byte at a time and repaints 272 cells, which costs
 * about 57 ms on a 7 MHz 68000. That was invisible while the engine ticked
 * every 8 KB of INPUT — `derived-a2basic.dmg.sit` reported 41 times in a whole
 * run. On 2026-08-07 Arsenic started reporting every 256 bytes of OUTPUT so
 * the Mac's progress bar and Cancel button would work, which took the same run
 * to 801 reports and made this harness 8.6% slower: the 4 MB 1x figure went
 * 537 s -> 583 s with no change to the decoder at all.
 *
 * So the autotest grid is rate-limited here rather than at the source. Five
 * seconds is far finer than run.py's 5 s poll needs and keeps the overhead
 * near 1%. The engine's own tick rate is left alone: it is what makes the
 * shipped UI responsive, and the shipped UI redraws a small bar, not this. */
#define kAtReportTicks 300      /* 60ths of a second */

static long gATlastReport;      /* TickCount of the last progress grid */

static int at_prog_tick(void *ctx, uint32_t done, uint32_t total)
{
    StackSample();
    uint32_t vals[8];
    int i;
    long now = TickCount();
    (void)ctx;
    if (gATlastReport != 0 && now - gATlastReport < kAtReportTicks) return 1;
    gATlastReport = now;
    for (i = 0; i < 8; i++) vals[i] = 0;
    vals[0] = done;                      /* input bytes consumed so far   */
    vals[1] = (uint32_t)kAtRunning;      /* still working — not a result  */
    vals[2] = total;                     /* input bytes expected          */
    vals[7] = (uint32_t)gPeakUsage;
    at_report(vals, 8);
    return 1;                            /* keep going */
}
#endif

#ifdef UNC_AT_TICKGAP
/* How long the user waits for the application to look at a click. The
 * shipped shell pumps events from the engine's progress callback and
 * from sink_write, and run_ticks.py bounds the gap between two callbacks
 * in INPUT BYTES, which says nothing about seconds. This records the
 * widest gap between two callbacks in TICKS, File Manager time included,
 * with the input position either side of it, and GapOpp the widest
 * counting the writes too, which is the wait; the gap before the first
 * callback and after the last are kept apart, since the first includes
 * the decoders' load and the last the final close.
 *
 * Each callback then runs the SHIPPED one, prog_tick, with no dialog,
 * and each write the shipped pump: the 10 Hz gate, SystemTask and
 * GetNextEvent, so what the pump costs is in the extraction's time. The
 * bar's redraw is not. */
static long gGapLast, gGapMax, gGapHead, gGapRun;
static uint32_t gGapDone, gGapFrom, gGapTo;
static Progress gGapPr;

static int at_gap_tick(void *ctx, uint32_t done, uint32_t total)
{
    StackSample();     /* with UNC_AT_STACK: how deep the pump would sit */
    long now = TickCount();
    (void)ctx; (void)total;
    GapOpp(2);
    if (gGapCount == 0) gGapHead = now - gGapLast;
    else if (now - gGapLast > gGapMax) {
        gGapMax = now - gGapLast;
        gGapFrom = gGapDone;
        gGapTo = done;
    }
    gGapLast = now;
    gGapDone = done;
    gGapCount++;
    return prog_tick(&gGapPr, done, total);
}
#endif

/* The archive's NAME on the "In" volume: the first file in its root
 * called "archive.<something>", or "archive.sit" when there is none.
 * Until 2026-10-11 it was always "archive.sit", and that hid a whole
 * class of defect: the shell dispatches on the name's extension before
 * it reads a byte (a ".zip" is tried as the last part of a spanned set),
 * so every zip the emulator ran went in as a ".sit" and the path a real
 * user's "Reduce.zip" takes had never executed. run.py --as picks the
 * name. */
static Str63 gATName = "\parchive.sit";

static void at_pick_archive(short vol)
{
    CInfoPBRec pb;
    Str63 nm;
    short idx, i;
    long z;

    for (idx = 1; idx < 512; idx++) {
        for (z = 0; z < (long)sizeof pb; z++) ((char *)&pb)[z] = 0;
        nm[0] = 0;
        pb.hFileInfo.ioNamePtr = nm;
        pb.hFileInfo.ioVRefNum = vol;
        pb.hFileInfo.ioDirID = fsRtDirID;
        pb.hFileInfo.ioFDirIndex = idx;
        if (PBGetCatInfoSync(&pb) != noErr) return;
        if (pb.hFileInfo.ioFlAttrib & 0x10) continue;          /* a folder */
        if (nm[0] < 9 || nm[1] != 'a' || nm[2] != 'r' || nm[3] != 'c' ||
            nm[4] != 'h' || nm[5] != 'i' || nm[6] != 'v' || nm[7] != 'e' ||
            nm[8] != '.')
            continue;
        for (i = 0; i <= (short)nm[0]; i++) gATName[i] = nm[i];
        return;
    }
}

static void at_fail(int code)
{
    uint32_t vals[8];
    int i;
    for (i = 0; i < 8; i++) vals[i] = 0;
    vals[0] = (uint32_t)gATnvols;    /* how many volumes were actually mounted */
    vals[1] = (uint32_t)code;
    at_report(vals, 8);
    at_report_file(vals, 8);
    at_idle();
}

int main(void)
{
    short inVol, outVol;
    int ret, entries, errors;

    SetApplLimit((Ptr)((long)LMGetApplLimit() - kStackBump));
    GrowApplZone();
    { int i; for (i = 0; i < 12; i++) MoreMasters(); }
    StackPaint();
    StackMark(&gStkSelf);

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    FlushEvents(everyEvent, 0);
    /* Not on a 64K ROM: with the Hard Disk 20 file loaded, TrapAvailable
     * calls WaitNextEvent present there, and at_idle's first wait bombed
     * (measured 2026-11-07, tools/vmac/sys30.py --rom64). ROM85, as
     * GrowApplZone reads it. */
    gHasWNE = *(const short *)0x028EL > 0 && TrapAvailable(_WaitNextEvent);
#ifdef UNC_AT_OVERLAY
    { extern void ovl_preload(void); ovl_preload(); }   /* while the boot disk is in */
    ovl_back(1);                /* no dialog here: the sniffer, if it is in pieces */
#endif
    StackMark(&gStkInit);

    at_status(kAtRunning);   /* "I am alive" — see the kAt* codes above */

    /* Input archive is on the "In" volume; extract onto a SEPARATE "Out"
     * volume. A missing volume used to spin here forever, which on the host
     * side is indistinguishable from a slow extraction or a bombed app — the
     * harness would just time out and blame the engine. Report it instead:
     * the grid is the only channel off this machine, so a setup failure has
     * to travel down it too. */
    if (FindVolWait("\pIn", &inVol) != noErr)   at_fail(kAtNoInVol);
    at_pick_archive(inVol);

    /* The file report goes to the INPUT volume, deliberately. It is the one
     * the harness built, so the harness knows it can read it; the output
     * volume is whatever is under test, and on the Mac OS 9 HFS+ run that is
     * a volume no tool on the host can open. Set before "Out" is looked up,
     * so a missing output volume reports itself down this channel too. */
    gATreportVol = inVol;

    if (FindVolWait("\pOut", &outVol) != noErr) at_fail(kAtNoOutVol);

#ifdef UNC_AT_SAMEVOL
    /* Extract onto the volume the archive is ON, which is what the
     * interactive application actually does — it writes next to the archive —
     * and what no autotest run has ever done, because this harness has always
     * had a separate "Out" volume. That difference is exactly where the
     * withdrawn "interleaving reads with writes on ONE volume corrupts the
     * read" claim lived, so with the archive now read from the file rather
     * than slurped into RAM, the same-volume case has to be shown byte-exact
     * rather than assumed. Everything else — the read-back CRC of both forks,
     * the grid — is unchanged. */
    outVol = inVol;
#endif

    gATrecVol = outVol;   /* sink records each output file here (see below) */

#ifdef UNC_AT_OWNCOMMENT
    /* The archive's own Get Info comment, for OwnInfo to find. */
    {
        DTPBRec dt;
        long z;
        for (z = 0; z < (long)sizeof dt; z++) ((char *)&dt)[z] = 0;
        dt.ioVRefNum = inVol;
        if (PBDTGetPath(&dt) == noErr) {
            dt.ioNamePtr = gATName;
            dt.ioDirID = fsRtDirID;
            dt.ioDTBuffer = (Ptr)"The packed file's own.";
            dt.ioDTReqCount = 22;
            PBDTSetCommentSync(&dt);
        }
    }
#endif

#ifdef UNC_AT_CANCEL
    /* Cancel-cleanup mode: abort the extraction and check that the entry that
     * was in flight left NOTHING behind on the volume. See at_cancel_tick. */
    {
        UncProgress prog;
        int files = 0, dirs = 0;
        uint32_t vals[8];
        int i;
        prog.ctx = NULL;
        prog.tick = at_cancel_tick;
        ret = RunExtract(inVol, fsRtDirID, gATName,
                         outVol, fsRtDirID, inVol, fsRtDirID,
                         &prog, &entries, &errors, NULL);
        at_count_dir(outVol, fsRtDirID, &files, &dirs);
        for (i = 0; i < 8; i++) vals[i] = 0;
        vals[0] = (uint32_t)gATnrec;   /* entries that completed successfully */
        vals[1] = (uint32_t)ret;       /* expect UNC_ERR_ABORTED (-8)         */
        vals[2] = (uint32_t)files;     /* files actually on the Out volume    */
        vals[3] = (uint32_t)dirs;      /* must be 0, or the count is partial  */
        vals[7] = (uint32_t)gPeakUsage;
        at_report(vals, 8);
        at_report_file(vals, 8);
        at_idle();
    }
#endif

#ifdef UNC_AT_INTERLEAVE
    /* Does reading a file while CREATING files on the same volume corrupt the
     * read?
     *
     * DECISIONS.md has claimed since M10 that it does — "interleaving File
     * Manager reads of the input with writes to output files on the same
     * volume makes the input reads return zeros" — and that claim is why
     * RunExtract() slurps the entire archive into RAM with one NewPtr before
     * the engine is given any budget at all. On the 1 MB floor target that
     * buffer is subtracted from the engine's budget first, which is why which
     * StuffIt 5 fixtures fail there depends on how big the ARCHIVE is rather
     * than on what it contains.
     *
     * It has never been reduced to a reproduction, and it is suspect for a
     * specific reason: the bullet immediately after it in the same list —
     * "deep writes from the decode callback corrupt the HFS volume" — comes
     * from the same investigation and has already been WITHDRAWN, because it
     * dates from the period when every File Manager open was silently failing
     * (BLOCKERS.md) and did not survive re-testing. "Reads start returning
     * zeros" is exactly what that confound looks like.
     *
     * So: read the same file twice on the same volume and compare.
     *
     *   pass A   read it end to end, nothing else happening   -> crcA
     *   pass B   read it in chunks, creating and writing a NEW
     *            file on that same volume between every chunk  -> crcB
     *
     * crcA == crcB and the same byte count means the interleave is harmless
     * and the RAM slurp is buying nothing. Different means the claim is real
     * and finally has a repro. Either way it stops being a hypothesis. */
    {
        static char rbuf[4096];
        uint32_t crcA = 0, crcB = 0, crcC = 0;
        long lenA = 0, lenB = 0, lenC = 0;
        int rounds = 0;
        OSErr rerrA = noErr, rerrB = noErr, werr = noErr;
        short ref;
        uint32_t vals[8];
        int i;

        for (i = 0; i < 8; i++) vals[i] = 0;

        /* Pass A: the control. Nothing touches the volume while it runs. */
        if (MyOpenFork(inVol, fsRtDirID, gATName, fsRdPerm, 0,
                       &ref) == noErr) {
            for (;;) {
                long cnt = (long)sizeof rbuf;
                rerrA = FSRead(ref, &cnt, rbuf);
                if (cnt > 0) {
                    crcA = at_crc32_update(crcA, (const uint8_t *)rbuf, cnt);
                    lenA += cnt;
                }
                if (rerrA != noErr || cnt <= 0) break;
            }
            FSClose(ref);
        }

        /* Pass B: the same read, with catalog-changing writes in between.
         * A fresh file every round, on the volume being read from — the
         * shape an extraction has when output lands beside the archive. */
        if (MyOpenFork(inVol, fsRtDirID, gATName, fsRdPerm, 0,
                       &ref) == noErr) {
            for (;;) {
                long cnt = (long)sizeof rbuf;
                Str63 nm;
                short oref;
                rerrB = FSRead(ref, &cnt, rbuf);
                if (cnt > 0) {
                    crcB = at_crc32_update(crcB, (const uint8_t *)rbuf, cnt);
                    lenB += cnt;
                }
                if (rerrB != noErr || cnt <= 0) break;

                nm[0] = 5;
                nm[1] = 'i'; nm[2] = 'l';
                nm[3] = (unsigned char)('0' + (rounds / 100) % 10);
                nm[4] = (unsigned char)('0' + (rounds / 10) % 10);
                nm[5] = (unsigned char)('0' + rounds % 10);
                (void)MyHDelete(inVol, fsRtDirID, nm);
                if (MyHCreate(inVol, fsRtDirID, nm) == noErr &&
                    MyOpenFork(inVol, fsRtDirID, nm, fsWrPerm, 0,
                               &oref) == noErr) {
                    long wn = 512;
                    OSErr e2 = FSWrite(oref, &wn, rbuf);
                    if (e2 != noErr && werr == noErr) werr = e2;
                    FSClose(oref);
                } else if (werr == noErr) {
                    werr = ioErr;
                }
                rounds++;
            }
            FSClose(ref);
        }

        /* Pass C: the shape a replacement would actually have. A file-backed
         * UncIO does not read sequentially — it seeks, because the engine
         * walks indexes and forks in whatever order the container demands. So
         * position explicitly with SetFPos before every read, still creating
         * files on the same volume in between. If a "file mark" were what the
         * interleave disturbs, this is the case that would either suffer from
         * it or be immune to it, and either answer is worth having before
         * writing the replacement. */
        if (MyOpenFork(inVol, fsRtDirID, gATName, fsRdPerm, 0,
                       &ref) == noErr) {
            long pos = 0;
            for (;;) {
                long cnt = (long)sizeof rbuf;
                Str63 nm;
                short oref;
                if (SetFPos(ref, fsFromStart, pos) != noErr) break;
                if (FSRead(ref, &cnt, rbuf) != noErr && cnt <= 0) break;
                if (cnt <= 0) break;
                crcC = at_crc32_update(crcC, (const uint8_t *)rbuf, cnt);
                lenC += cnt;
                pos += cnt;

                nm[0] = 5;
                nm[1] = 's'; nm[2] = 'k';
                nm[3] = (unsigned char)('0' + (lenC / 40960) % 10);
                nm[4] = (unsigned char)('0' + (lenC / 4096) % 10);
                nm[5] = (unsigned char)('0' + (lenC / 409) % 10);
                (void)MyHDelete(inVol, fsRtDirID, nm);
                if (MyHCreate(inVol, fsRtDirID, nm) == noErr &&
                    MyOpenFork(inVol, fsRtDirID, nm, fsWrPerm, 0,
                               &oref) == noErr) {
                    long wn = 512;
                    (void)FSWrite(oref, &wn, rbuf);
                    FSClose(oref);
                }
            }
            FSClose(ref);
        }

        vals[0] = (uint32_t)lenA;        /* bytes read with nothing else going on */
        vals[1] = 0;                     /* not an engine run; keep out of AT_* range */
        vals[2] = (uint32_t)lenB;        /* bytes read while writing the same volume */
        vals[3] = crcA;
        vals[4] = crcB;
        vals[5] = (uint32_t)(((uint32_t)(uint16_t)werr << 16) |
                             (uint32_t)(rounds & 0xFFFF));
        vals[6] = crcC;                  /* same, but seeking before every read */
        vals[7] = (uint32_t)lenC;
        (void)rerrA; (void)rerrB;
        at_report(vals, 8);
        at_report_file(vals, 8);
        at_idle();
    }
#endif

#ifdef UNC_AT_WD
    /* Where does the output land when the caller passes a WORKING DIRECTORY?
     *
     * This is the shape the interactive application actually uses: SFGetFile
     * hands back `SFReply.vRefNum`, which on System 7 and later is a working
     * directory reference rather than a plain volume refNum, and the app
     * passes it to the File Manager with dirID 0. OPEN_ITEMS.md has carried
     * that as untested code since M10, and it could not be tested by any
     * earlier harness here: every one of them extracted into a volume ROOT,
     * where the working directory and the root are the same directory and a
     * mistake has nowhere to show itself.
     *
     * So make a real working directory over a real subfolder with PBOpenWD —
     * no Finder, no Standard File, no screen coordinates — extract through it,
     * and count what landed where. The files belong in the folder; the root
     * must hold nothing but the folder itself. */
    {
        WDPBRec wpb;
        Str63 folder;
        long z, dirID = 0;
        short wdRef = 0;
        OSErr derr, werr;
        int rootFiles = 0, rootDirs = 0, subFiles = 0, subDirs = 0;
        uint32_t vals[8];
        int i;

        for (i = 0; i < 8; i++) vals[i] = 0;
        folder[0] = 6;
        folder[1] = 'W'; folder[2] = 'D'; folder[3] = 'T';
        folder[4] = 'e'; folder[5] = 's'; folder[6] = 't';
        derr = MyDirCreate(outVol, fsRtDirID, folder, &dirID);

        for (z = 0; z < (long)sizeof wpb; z++) ((char *)&wpb)[z] = 0;
        wpb.ioNamePtr  = NULL;
        wpb.ioVRefNum  = outVol;
        wpb.ioWDDirID  = dirID;
        wpb.ioWDProcID = 0x756E6331L;         /* 'unc1', any distinct signature */
        werr = PBOpenWDSync(&wpb);
        wdRef = wpb.ioVRefNum;                /* the WD refNum, as SFGetFile returns */

        /* dirID 0 with a working-directory refNum: exactly ExtractOne(). */
        ret = RunExtract(inVol, fsRtDirID, gATName,
                         wdRef, 0, inVol, fsRtDirID,
                         NULL, &entries, &errors, NULL);

        at_count_dir(outVol, fsRtDirID, &rootFiles, &rootDirs);
        at_count_dir(outVol, dirID, &subFiles, &subDirs);

        vals[0] = (uint32_t)entries;      /* entries the sink reported      */
        vals[1] = (uint32_t)ret;
        vals[2] = (uint32_t)errors;
        vals[3] = (uint32_t)rootFiles;    /* MUST be 0 — output is not here */
        vals[4] = (uint32_t)subFiles;     /* MUST equal entries             */
        vals[5] = (uint32_t)(short)wdRef;
        vals[6] = (uint32_t)((derr << 16) | (werr & 0xFFFF));
        vals[7] = (uint32_t)gPeakUsage;
        at_report(vals, 8);
        at_report_file(vals, 8);
        at_idle();
    }
#endif

#ifdef UNC_AT_PROGRESS
    {
        UncProgress prog;
        prog.ctx = NULL;
        prog.tick = at_prog_tick;
        ret = RunExtract(inVol, fsRtDirID, gATName,
                         outVol, fsRtDirID, inVol, fsRtDirID,
                         &prog, &entries, &errors, NULL);
    }
#else
    {
        TK_T0;
#ifdef UNC_AT_TICKGAP
        UncProgress gprog;
        gprog.ctx = NULL;
        gprog.tick = at_gap_tick;
        long gapStart;
        gGapPr.startTicks = gGapPr.callTicks = gGapRun = gGapLast = gapStart = TickCount();
        gOppLast = gapStart;
        gPr = &gGapPr;
        ret = RunExtract(inVol, fsRtDirID, gATName,
                         outVol, fsRtDirID, inVol, fsRtDirID,
                         &gprog, &entries, &errors, NULL);
        { int k; for (k = 0; k < 4; k++)
            gGapMark[k] = gGapMark[k] ? gGapMark[k] - gapStart : -1; }
        gGapLast = TickCount() - gGapLast;   /* now the tail */
        gGapRun = TickCount() - gGapRun;     /* the whole extraction */
#else
        ret = RunExtract(inVol, fsRtDirID, gATName,
                         outVol, fsRtDirID, inVol, fsRtDirID,
                         NULL, &entries, &errors, NULL);
#endif
#ifdef UNC_AT_TWICE
        /* The same archive again, into the same folder, as a user does
         * who opens it twice: what the second run makes of the first
         * run's folders. A probe, not a grade — the grid counts both
         * runs' files and FAILs by construction; read the Out disk
         * (run.py --keep-disks). RepReset is what ExtractOne does
         * before every archive. */
        RepReset();
        ret = RunExtract(inVol, fsRtDirID, gATName,
                         outVol, fsRtDirID, inVol, fsRtDirID,
                         NULL, &entries, &errors, NULL);
#endif
        TK_ADD(gTkRun);
    }
#endif

    /* Read every extracted file's forks back through the real File Manager,
     * CRC-32 each, and aggregate into an ORDER-INDEPENDENT summary: file
     * count, summed data-fork CRC + total bytes, summed resource-fork CRC
     * (reserved header masked) + total bytes, and the engine's peak heap.
     * The host recomputes the same eight numbers from the oracle and
     * compares. Summing per-file CRCs scales to any file count within one
     * fixed-size on-screen grid; a single file makes the sums its own CRCs. */
    {
        uint32_t sumDataCRC = 0, sumRsrcCRC = 0;
        long totalDataLen = 0, totalRsrcLen = 0;
        uint32_t vals[8];
        int e;
        TK_T0;
        for (e = 0; e < gATnrec; e++) {
            uint32_t dc = 0, rc = 0; long dl = 0, rl = 0;
#ifndef UNC_AT_NOCRC   /* skip the read-back to isolate write vs read crashes */
            at_fork_crc(outVol, gATrec[e].dir, gATrec[e].name, 0, &dc, &dl);
            at_fork_crc(outVol, gATrec[e].dir, gATrec[e].name, 1, &rc, &rl);
#endif
            sumDataCRC += dc; totalDataLen += dl;
            sumRsrcCRC += rc; totalRsrcLen += rl;
        }
        TK_ADD(gTkBack);   /* the harness's own read-back, not the archive */
        vals[0] = (uint32_t)gATnrec;
        vals[1] = (uint32_t)ret;
        vals[2] = (uint32_t)errors;
        vals[3] = sumDataCRC;
        vals[4] = (uint32_t)totalDataLen;
        vals[5] = sumRsrcCRC;
        vals[6] = (uint32_t)totalRsrcLen;
        vals[7] = (uint32_t)gPeakUsage;
#ifdef UNC_AT_STACK
        /* Overwrite three slots, the way UNC_AT_BUDGET and UNC_AT_TIMING do:
         * the grid is the channel the Mini vMac harness reads, and a probe
         * build is not graded on its CRCs. The count and the error count are
         * left alone, so a run that measured nothing still says so. */
        StackRead();
        vals[0] = (uint32_t)gStkFirstVal;    /* what the lowest dirty long HOLDS */
        vals[6] = (uint32_t)(gStkTop - gStkLimit);        /* the whole stack  */
        vals[1] = (uint32_t)gStkFirst[0];    /* lowest dirty offset           */
        /* The last unknown: WHO writes down there. If the application zone's
         * bkLim is above ApplLimit, the heap overlaps the region this probe
         * calls "the stack" and every paint figure is heap, not stack. */
        vals[2] = (uint32_t)(long)(ApplicationZone()->bkLim);
        vals[3] = (uint32_t)gStkLimit;       /* ApplLimit, for comparison     */
        /* The two instruments, side by side, which is the only way either is
         * worth reading: PAINT is the deepest byte anything WROTE, a lower
         * bound polluted by whatever else writes down there; SAMPLE is the
         * deepest the stack POINTER was seen, exact at the pump, the sink and
         * the allocator, and blind between them. */
        vals[4] = (uint32_t)(gStkTop - gStkLimit - gStkMark);   /* PAINT  */
        vals[5] = (uint32_t)(gStkTop - gStkMinSP);              /* SAMPLE */
#endif
#ifdef UNC_AT_BUDGET
        /* Overwrite the two length slots — same trick UNC_AT_META uses.
         * vals[7] still carries peak, so the three numbers that decide a
         * refusal (free, allowed, used) are on screen together. */
        vals[0] = (uint32_t)gSnapAddr[0];  /* largest live block, by address */
        /* How much more the budget would have had to be for the first
         * refused request to succeed — the question "what would it take to
         * extract this archive on this machine" answered as a number rather
         * than as a verdict. Takes the second block address's slot; one
         * address is enough to see fragmentation. */
        vals[1] = (uint32_t)gShortBy;
        /* Nothing refused: the largest free block the budget was taken
         * beside instead. */
        vals[2] = (uint32_t)(gRefusedMaxBlk ? gRefusedMaxBlk : gMaxBlk0);
        vals[4] = (uint32_t)gZoneLo;       /* application zone bottom */
        vals[5] = (uint32_t)gRefusedWhy;
        vals[6] = (uint32_t)gZoneHi;       /* ApplLimit                */
        /* The two numbers this probe is named for. They used to be written
         * into slots 4 and 6 and then overwritten by gZoneLo and gZoneHi two
         * lines later, so the BUDGET — the thing the switch exists to report
         * — never reached the grid at all, and reading it meant editing this
         * block by hand. They now have slots of their own, taken from the
         * third and fourth largest block addresses: two addresses are enough
         * to see fragmentation, and the budget is what every figure in
         * FORMATS.md's *Budget* rests on. */
        vals[3] = (uint32_t)gFreeAtStart;  /* FreeMem() before the reserve */
        vals[7] = (uint32_t)gBudget;       /* what the engine was given    */
#ifdef UNC_AT_HANDLES
        vals[4] = (uint32_t)gMoveBefore;   /* MaxBlock before MoveHHi */
        vals[6] = (uint32_t)gMoveAfter;    /* MaxBlock after  MoveHHi */
#endif
#endif
#ifdef UNC_AT_META
        /* E2E "launches by double-click" check: overwrite errors/CRC slots with
         * the first file's on-Mac Finder info — should be the archive's
         * type/creator with the inited bit (0x0100) CLEARED, which is exactly
         * what makes the Finder treat an extracted APPL as launchable.
         * "First" is the first file the sink WROTE, so for an archive that
         * carries a comment that is the 'TEXT'/'ttxt' Comments document and
         * not an entry at all. No fixture used with UNC_AT_META has one; if
         * one ever does, this reads the wrong file rather than failing. */
        if (gATnrec > 0) {
            CInfoPBRec pb; Str63 nm;
            BlockMoveData(gATrec[0].name, nm, gATrec[0].name[0] + 1);
            pb.hFileInfo.ioNamePtr = nm;
            pb.hFileInfo.ioVRefNum = outVol;
            pb.hFileInfo.ioDirID = gATrec[0].dir;
            pb.hFileInfo.ioFDirIndex = 0;
            if (PBGetCatInfoSync(&pb) == noErr) {
                vals[2] = (uint32_t)pb.hFileInfo.ioFlFndrInfo.fdType;
                vals[3] = (uint32_t)pb.hFileInfo.ioFlFndrInfo.fdCreator;
                vals[4] = (uint32_t)(uint16_t)pb.hFileInfo.ioFlFndrInfo.fdFlags;
            }
        }
#endif
#ifdef UNC_AT_TIMING
        /* Overwrite five of the eight slots, the way UNC_AT_BUDGET and
         * UNC_AT_META do: the GRID is the channel the Mini vMac harness
         * reads, and a probe build is not graded on its CRCs. Ticks, 60 Hz.
         * Slot 7 is the read-back below RunExtract, which the wall clock
         * includes and gTkRun does not; the file report keeps all thirteen. */
        {
            uint32_t tv[13];
            int k;
            for (k = 0; k < 8; k++) tv[k] = vals[k];
            tv[8]  = (uint32_t)gTkRun;     /* the whole extraction        */
            tv[9]  = (uint32_t)gTkRead;    /* SetFPos + FSRead, archive   */
            tv[10] = (uint32_t)gTkWrite;   /* FSWrite, both forks         */
            tv[11] = (uint32_t)gTkMeta;    /* create, SetEOF, close,      */
                                           /* FlushVol, catalog           */
            tv[12] = (uint32_t)gTkBack;    /* the read-back + CRC above   */
            vals[3] = tv[8];
            vals[4] = tv[9];
            vals[5] = tv[10];
            vals[6] = tv[11];
            vals[7] = tv[12];              /* peak heap stays in the file */
            at_report(vals, 8);
            at_report_file(tv, 13);
        }
#elif defined(UNC_AT_BUDGET) && defined(UNC_AT_OVERLAY)
        /* The six fields the completion alert carries and the grid has no
         * slot for — e1, then wa kf rf fc fn (mac/ovl_load.h) — go in the
         * FILE only, after the eight grid values. Without them a sweep is
         * read by its tally alone; run.py and sys30.py print them. */
        {
            extern short gFirstEntryErr;
            extern short gWantedAfterRelease, gKeepFail, gRelFmt;
            extern short gFlushHas, gFlushCalls;
            uint32_t bv[14];
            int k;
            for (k = 0; k < 8; k++) bv[k] = vals[k];
            bv[8]  = (uint32_t)(long)gFirstEntryErr;
            bv[9]  = (uint32_t)(long)gWantedAfterRelease;
            bv[10] = (uint32_t)(long)gKeepFail;
            bv[11] = (uint32_t)(long)gRelFmt;
            bv[12] = (uint32_t)(long)gFlushHas;
            bv[13] = (uint32_t)(long)gFlushCalls;
            /* File first, then eject In, then the grid: the host kills
             * the emulator once the grid shows, and Mini vMac flushes its
             * buffered writes to an image on eject and not before — without
             * it the report reached in.dsk on System 7.0.1 and on neither
             * System 3.0 nor 6.0.8 (2026-10-10; tools/vmac/README.md, *A
             * run that drives the FINDER*). */
            at_report_file(bv, 14);
            (void)Eject(NULL, gATreportVol);
            at_report(vals, 8);
        }
#elif defined(UNC_AT_TICKGAP)
        /* The grid is left alone, so the run still grades its bytes; the
         * gaps go in the FILE, which run.py prints. Ticks, 60 Hz. */
        {
            uint32_t gv[24];
            int k;
            for (k = 0; k < 8; k++) gv[k] = vals[k];
            gv[8]  = (uint32_t)gGapMax;    /* widest gap between two ticks */
            gv[9]  = gGapFrom;             /* input position before it     */
            gv[10] = gGapTo;               /* ... and after it             */
            gv[11] = (uint32_t)gGapHead;   /* start to the first tick      */
            gv[12] = (uint32_t)gGapLast;   /* last tick to return          */
            gv[13] = (uint32_t)gGapCount;
            gv[14] = (uint32_t)gGapRun;    /* RunExtract, read-back apart  */
            for (k = 0; k < 4; k++)        /* open, sniff, setup and       */
                gv[15 + k] = (uint32_t)gGapMark[k]; /* release, from start */
            gv[19] = (uint32_t)gOppMax;    /* ... counting writes as well */
            gv[20] = (uint32_t)gOppWrites;
            for (k = 0; k < 3; k++) gv[21 + k] = (uint32_t)gOppAt[k];
            at_report_file(gv, 24);        /* file, eject, grid: see above */
            (void)Eject(NULL, gATreportVol);
            at_report(vals, 8);
        }
#elif defined(UNC_AT_DTCOMMENT)
        /* File, eject In, grid — the budget probe's order and for its
         * reason: Mini vMac writes an image's buffered changes out on eject
         * and not before, and the host stops the machine at the grid. */
        at_report_file(vals, 8);
        (void)Eject(NULL, gATreportVol);
        at_report(vals, 8);
#else
#ifndef UNC_AT_SAMEVOL
        /* Out ejected before the grid is up. The host stops the machine at
         * the grid, and Mini vMac writes an image's last changes out on
         * eject (tools/vmac/README.md); a set's leftover "MacExtract part N"
         * was read back as left behind where this eject makes it gone
         * (measured, segcheck wrapped-3; that the delete is the write the
         * stop loses is the reading, not measured). */
        (void)Eject(NULL, outVol);
#endif
        at_report(vals, 8);
        at_report_file(vals, 8);
#endif
    }
    (void)entries;

    /* Idle forever. The host reads the result off the SCREEN (a screenshot),
     * not the disk — no write-back needed, so the emulator can just be
     * killed once the grid has been captured. */
    at_idle();
    return 0;
}

#endif /* UNC_MAC_AUTOTEST */

/* ================================================================== */

/* Interactive app: SFGetFile loop + progress dialog + result alerts. */
/* ================================================================== */
#if !defined(UNC_SINK_TEST) && !defined(UNC_MAC_AUTOTEST)

/* Before a dialog that needs the user: if this application is in the
 * background, a notification (a mark in the Application menu, the alert
 * sound, and the System's alert saying so) and nothing else until the
 * user brings it forward. Apple's rule for a background application
 * (Inside Macintosh: Processes, Notification Manager). qType 8 is nmType,
 * the one value NMInstall accepts. If it cannot be posted, the dialog
 * comes up anyway, as it always did.
 *
 * Returns whether the user has cancelled: a click on the progress window's
 * Cancel, or Cmd-., waiting since the last progress pump is read here and
 * was dropped until 2026-12-27, so a Cancel during a long read of a set's
 * parts was answered by the dialog asking for the next one (DECISIONS.md,
 * *the Cancel a dialog threw away*). */
static Boolean WaitForFront(void)
{
    NMRec nm;
    EventRecord ev;
    long z;
    Boolean posted = false;

    /* The events waiting are read first, until none is left: a click in
     * the Finder since the last progress pump becomes the suspend event
     * here, never after the dialog has opened behind it (measured on Mac
     * OS 9.2: a dialog opened in the background stays blank and deaf even
     * once brought forward). Applications switch only inside an event
     * call, so none can happen between this loop and the dialog's own. */
    for (;;) {
        SystemTask();
        if (GetNextEvent(everyEvent, &ev)) {
            if (ev.what == osEvt &&
                (ev.message & 0xFF000000) == SUSPENDRESUMEBITS)
                gBackground = (ev.message & RESUME) == 0;
            else if (ev.what == keyDown && (ev.modifiers & cmdKey) &&
                     (char)(ev.message & charCodeMask) == '.') {
                if (gPr) gPr->cancelled = true;
            }
            else if (IsDialogEvent(&ev)) {  /* the progress window's */
                DialogPtr d;
                short i;
                if (DialogSelect(&ev, &d, &i) && i == kCancelItem && gPr)
                    gPr->cancelled = true;
            }
            continue;
        }
        if (!gBackground) break;
        if (!posted) {
            for (z = 0; z < (long)sizeof nm; z++) ((char *)&nm)[z] = 0;
            nm.qType = 8;
            nm.nmMark = 1;
            nm.nmSound = (Handle)-1;
            nm.nmStr = (StringPtr)"\p" S_NM_ATTENTION;
            if (NMInstall(&nm) != noErr) break;
            posted = true;
        }
    }
    if (posted) NMRemove(&nm);
    return gPr && gPr->cancelled;
}

static void ShowNote(short alrtID, const unsigned char *msg)
{
    WaitForFront();
    ParamText(msg, "\p", "\p", "\p");
    ContigSample();
    NoteAlert(alrtID, NULL);
}

/* ------------------------------------------------------------------ */
/* The end-of-run report                                              */
/*                                                                    */
/* A run that had something to say about individual entries ends in   */
/* this box instead of the one-line alert: the names that changed and */
/* the entries that failed, one line each, and the outcome LAST — so  */
/* "Extraction complete" still has the last word, with what it cost   */
/* above it rather than lost.                                         */
/*                                                                    */
/* A run with nothing to report still ends in the alert. A list box   */
/* holding one line, behind a button the user must find before the    */
/* familiar one, would be a worse answer to the common case.          */
/*                                                                    */
/* The list is drawn rather than built out of TextEdit: the lines are */
/* already packed in one block, nothing here is editable             */
/* or selectable, and a TERec would put a second copy of the text in  */
/* a heap the engine has just finished stretching.                    */
/* ------------------------------------------------------------------ */

#define kReportDLOG   133
#define kRepOKItem    1
#define kRepSaveItem  2
#define kRepListItem  3
#define kRepRingItem  4
#define kRepBarWidth  16        /* one scroll bar, drawn beside the list */

#define kRepLineH     11        /* Geneva 9 on 11: 20 rows in the box */
#define kRepVisible   20
/* The last two rows are the blank and the outcome, held there whenever
 * the list is longer than the box. */
#define kRepScroll    (kRepVisible - 2)
#define kRepIndent    14        /* a wrapped line's continuation rows */

/* A name goes into the report whole, so a line is as long as the two
 * names in it and the box wraps it over as many rows as that takes.
 * The rows are worked out once, when the box opens, because measuring
 * text is a Toolbox call and scrolling must not pay for it. They are in
 * the heap, as many as the text makes: a Read's listing has no ceiling
 * but memory, and the run is over by then. */
typedef struct {
    long  off;      /* the row's first byte in gRepText */
    short len;      /* its bytes; negative, a wrapped line's continuation */
} RepRow;
#define kRepRowCap    0x7F00   /* rows a scroll bar's short can reach */

static Handle gRows;
static short  gRowN;

static Str255        gRepOutcome;   /* the run's result: the last line */
static short         gRepTop;       /* index of the first row shown */
static ControlHandle gRepBar;
static DialogPtr     gRepDlg;       /* the scroll action proc's only route */

/* Rows, not lines: the "and N more" line is one of them. */
static short RepRows(void)
{
    return (short)(gRowN + (gRepMore || gLstMore ? 1 : 0));
}

static void RepMoreLine(Str255 out)
{
    out[0] = 0;
    PStrCat(out, S_REP_MORE);
    PStrCatNum(out, gRepMore + gLstMore);
    PStrCat(out, S_REP_MORE_END);
}

/* How many of `len` bytes fit in `width`, broken at a space where there
 * is one to break at. The first guess is proportional, so the loops
 * that follow it run a few times rather than once per character — this
 * is a 68000 and TextWidth is a trap. */
static short RepFit(const unsigned char *p, short len, short width)
{
    short n, w, sp;
    if (len <= 0) return 0;
    w = TextWidth((Ptr)p, 0, len);
    if (w <= width) return len;
    n = (short)((long)len * width / (w > 0 ? w : 1));
    if (n < 1) n = 1;
    if (n > len) n = len;
    while (n > 1 && TextWidth((Ptr)p, 0, n) > width) n--;
    while (n < len && TextWidth((Ptr)p, 0, (short)(n + 1)) <= width) n++;
    for (sp = n; sp > n / 2; sp--)
        if (p[sp - 1] == ' ') return sp;
    return n;
}

/* Wrap every line into rows. The port's font must already be the list's
 * (TextWidth measures in it), so this is called from ShowReport after
 * the dialog is up. */
static void RepBuildRows(short width)
{
    long at = 0, cap = 0;
    gRowN = 0;
    while (at < gRepTextLen && gRowN < kRepRowCap) {
        /* gRepText is locked; TextWidth may move memory. */
        const unsigned char *p = (const unsigned char *)*gRepText + at;
        short len = (short)((p[0] << 8) | p[1]);
        short brk = (short)((p[2] << 8) | p[3]), off = 0;
        short first = gRowN;
        p += 4;
        do {
            short avail = (short)(off ? width - kRepIndent : width);
            short fit = RepFit(p + off, (short)(len - off), avail);
            RepRow *r;
            if (fit <= 0) fit = 1;
            /* A line that has to wrap wraps after the name, when the
             * name itself fits a row: "<what the archive calls it>" and
             * then "renamed to <what is on the disk>". */
            if (off == 0 && fit < len && brk > 0 && brk <= fit)
                fit = brk;
            if (gRowN >= cap) {
                cap += 64;
                SetHandleSize(gRows, cap * (long)sizeof(RepRow));
                if (MemError() != noErr) {
                    /* No room for its rows: the text ends before this
                     * line and the rest are counted, so that the box and
                     * Save as Text say the same. */
                    long end = gRepTextLen;
                    gRowN = first;
                    gRepTextLen = at;
                    while (at < end) {
                        const unsigned char *q =
                            (const unsigned char *)*gRepText + at;
                        at += 4 + ((q[0] << 8) | q[1]);
                        gLstMore++;
                    }
                    return;
                }
            }
            r = (RepRow *)*gRows + gRowN++;
            r->off = at + 4 + off;
            r->len = off ? (short)-fit : fit;
            off = (short)(off + fit);
            while (off < len && p[off] == ' ') off++;   /* the break ate it */
        } while (off < len && gRowN < kRepRowCap);
        at += 4 + len;
    }
}

static void RepListDraw(DialogPtr dlg)
{
    Rect box, clip;
    short kind, i, rows, total, fits;
    Handle h;
    GrafPtr save;
    RgnHandle saveClip;

    GetPort(&save);
    SetPort((GrafPtr)dlg);
    GetDialogItem(dlg, kRepListItem, &kind, &h, &box);
    EraseRect(&box);
    FrameRect(&box);
    clip = box;
    InsetRect(&clip, 1, 1);
    saveClip = NewRgn();
    if (saveClip) GetClip(saveClip);
    ClipRect(&clip);
    /* Geneva 9: this is a list of names, not a message. Chicago 12 fits
     * about 60 characters across the box and a rename line wants 80. */
    TextFont(3);
    TextSize(9);
    total = RepRows();
    /* Everything fits: the outcome follows the last row and a blank one,
     * where a reader ends up anyway. It does not: the rows scroll under
     * a blank row and the outcome, which stay on the bottom two — the
     * one thing here that must not be somewhere the reader has to go
     * and find. */
    fits = (short)(total + 2 <= kRepVisible);
    rows = fits ? total : (short)kRepScroll;
    for (i = 0; i < rows && gRepTop + i < total; i++) {
        short r = (short)(gRepTop + i);
        MoveTo(box.left + 5, box.top + 2 + (i + 1) * kRepLineH);
        if (r >= gRowN) {                      /* the "and N more" row */
            Str255 more;
            RepMoreLine(more);
            DrawString(more);
            continue;
        }
        {
            long off = ((RepRow *)*gRows)[r].off;
            short len = ((RepRow *)*gRows)[r].len;
            if (len < 0) {                     /* a wrapped continuation */
                Move(kRepIndent, 0);
                len = (short)-len;
            }
            DrawText(*gRepText + off, 0, len);
        }
    }
    TextFace(bold);              /* the verdict, in the document's font */
    MoveTo(box.left + 5,
           box.top + 2 + (short)((fits ? total + 2 : kRepVisible) * kRepLineH));
    DrawString(gRepOutcome);
    TextFace(normal);
    TextFont(0);
    TextSize(12);
    if (saveClip) { SetClip(saveClip); DisposeRgn(saveClip); }
    /* The bar is not a dialog item (macextract.r), so nothing else
     * repaints it when the list under it is redrawn. */
    if (gRepBar) {
        /* Draw1Control is the 128K ROM's (Inside Macintosh IV-53); on a
         * 64K ROM it bombed ID = 12 here, so there every control in the
         * dialog is drawn (DECISIONS.md 2026-12-24, *the calls a 64K ROM
         * lacks, grepped*). */
        if (*(const short *)0x028EL > 0) Draw1Control(gRepBar);
        else DrawControls((WindowPtr)dlg);
    }
    SetPort(save);
}

static pascal void RepListItemProc(WindowPtr w, short item)
{
    StackSample();   /* inside ModalDialog: the Toolbox's frames are below us */
    (void)item;
    RepListDraw((DialogPtr)w);
}

/* The default button's ring, as an item of its own so that it is redrawn
 * with everything else after Standard File has been over the box. */
static pascal void RepRingItemProc(WindowPtr w, short item)
{
    short kind;
    Handle h;
    Rect box;
    GetDialogItem((DialogPtr)w, kRepOKItem, &kind, &h, &box);
    InsetRect(&box, -4, -4);
    PenSize(3, 3);
    FrameRoundRect(&box, 16, 16);
    PenSize(1, 1);
}

static void RepSetTop(short top)
{
    short max = (short)(RepRows() - kRepScroll);
    if (max < 0) max = 0;
    if (top > max) top = max;
    if (top < 0) top = 0;
    if (top == gRepTop) return;
    gRepTop = top;
    if (gRepBar) SetControlValue(gRepBar, top);
    if (gRepDlg) RepListDraw(gRepDlg);
}

/* Live tracking for the arrows and the page regions. TrackControl calls
 * this repeatedly while the button is held, which is the whole reason
 * the scroll bar is not left to ModalDialog. */
static pascal void RepScrollAction(ControlHandle c, short part)
{
    StackSample();   /* inside ModalDialog: the Toolbox's frames are below us */
    if (c != gRepBar) return;
    switch (part) {
    case inUpButton:   RepSetTop((short)(gRepTop - 1)); break;
    case inDownButton: RepSetTop((short)(gRepTop + 1)); break;
    case inPageUp:     RepSetTop((short)(gRepTop - kRepScroll)); break;
    case inPageDown:   RepSetTop((short)(gRepTop + kRepScroll)); break;
    default: break;
    }
}

static ControlActionUPP gRepActionUPP;

/* The same lines, as a document: whole, unwrapped, and ending in the
 * outcome. A Macintosh screen has no scrollback and this list can be
 * long, so the run that is worth acting on later can be filed —
 * TEXT/ttxt, CR-separated, opened by TeachText and SimpleText on every
 * system this application runs on. */
static void RepSaveAsText(void)
{
    Point where;
    SFReply reply;
    short ref = 0, i;
    long at = 0;
    char cr = '\r';

    where.h = 100;
    where.v = 100;
    SFPutFile(where, "\p" S_SF_REPORT_PROMPT, "\p" S_SF_REPORT_NAME,
              NULL, &reply);
    if (!reply.good) return;

    /* Standard File has already asked about replacing it. */
    MyHDelete(reply.vRefNum, 0, reply.fName);
    if (MyHCreate(reply.vRefNum, 0, reply.fName) != noErr) return;
    if (MyOpenFork(reply.vRefNum, 0, reply.fName, fsWrPerm, 0,
                   &ref) != noErr) {
        MyHDelete(reply.vRefNum, 0, reply.fName);
        return;
    }
    /* The text's lines, then "and N more" if there is one, a blank line
     * and the outcome: i counts the three after the text. */
    for (i = (gRepMore || gLstMore) ? 0 : 1; i < 3; ) {
        Str255 line;
        const unsigned char *p;
        long count;
        if (at < gRepTextLen) {
            p = (const unsigned char *)*gRepText + at;  /* locked */
            count = (p[0] << 8) | p[1];
            at += 4 + count;
            p += 4;
        } else if (i == 0) {
            RepMoreLine(line);
            p = line + 1;
            count = line[0];
            i++;
        } else if (i == 1) {
            p = line;                     /* the blank line */
            count = 0;
            i++;
        } else {
            p = gRepOutcome + 1;
            count = gRepOutcome[0];
            i++;
        }
        if (count && FSWrite(ref, &count, (Ptr)p) != noErr) break;
        count = 1;
        if (FSWrite(ref, &count, (Ptr)&cr) != noErr) break;
    }
    FSClose(ref);
    FlushVol(NULL, reply.vRefNum);
    {
        CInfoPBRec pb;
        Str63 nm;
        BlockMoveData(reply.fName, nm, reply.fName[0] + 1);
        pb.hFileInfo.ioNamePtr = nm;
        pb.hFileInfo.ioVRefNum = reply.vRefNum;
        pb.hFileInfo.ioDirID = 0;
        pb.hFileInfo.ioFDirIndex = 0;
        if (PBGetCatInfoSync(&pb) == noErr) {
            pb.hFileInfo.ioFlFndrInfo.fdType = 0x54455854L;      /* TEXT */
            pb.hFileInfo.ioFlFndrInfo.fdCreator = 0x74747874L;   /* ttxt */
            pb.hFileInfo.ioDirID = 0;    /* PBGetCatInfo clobbers it */
            PBSetCatInfoSync(&pb);
        }
    }
}

static pascal Boolean RepFilter(DialogPtr dlg, EventRecord *ev, short *item)
{
    StackSample();   /* inside ModalDialog: the Toolbox's frames are below us */
    char ch;

    if (ev->what == mouseDown) {
        Point p = ev->where;
        ControlHandle c = NULL;
        short part;
        GrafPtr save;
        if (!gRepBar) return false;
        GetPort(&save);
        SetPort((GrafPtr)dlg);
        GlobalToLocal(&p);
        SetPort(save);
        part = FindControl(p, (WindowPtr)dlg, &c);
        if (c != gRepBar || part == 0) return false;   /* a button: go on */
        if (part == inThumb) {
            if (TrackControl(c, p, NULL))
                RepSetTop(GetControlValue(c));
        } else {
            TrackControl(c, p, gRepActionUPP);
        }
        return true;
    }
    if (ev->what != keyDown && ev->what != autoKey) return false;
    ch = (char)(ev->message & charCodeMask);
    if ((ev->modifiers & cmdKey) != 0) return false;
    if (ch == '\r' || ch == 3) { *item = kRepOKItem; return true; }
    switch (ch) {
    case 30: RepSetTop((short)(gRepTop - 1)); return true;             /* up */
    case 31: RepSetTop((short)(gRepTop + 1)); return true;           /* down */
    case 11: RepSetTop((short)(gRepTop - kRepScroll)); return true;  /* PgUp */
    case 12: RepSetTop((short)(gRepTop + kRepScroll)); return true;  /* PgDn */
    case 1:  RepSetTop(0); return true;                              /* Home */
    case 4:  RepSetTop(RepRows()); return true;                       /* End */
    default: break;
    }
    return false;
}

/* `outcome` is the line the alert would have carried on its own. */
static void ShowReport(const unsigned char *outcome)
{
    DialogPtr dlg;
    short hit, kind, max;
    Handle h;
    Rect box;
    ModalFilterUPP filter;

    BlockMoveData(outcome, gRepOutcome, outcome[0] + 1);
    if (!gRepText) gRepText = NewHandle(0);
    gRows = NewHandle(0);
    WaitForFront();
    ContigSample();
    dlg = (gRepText && gRows) ? GetNewDialog(kReportDLOG, NULL, (WindowPtr)-1)
                              : NULL;
    if (!dlg) {                       /* no room for it: the line still gets said */
        if (gRows) DisposeHandle(gRows);
        gRows = NULL;
        ShowNote(kDoneALRT, outcome);
        return;
    }
    HLock(gRepText);
    gRepDlg = dlg;
    gRepTop = 0;
    SetPort((GrafPtr)dlg);

    GetDialogItem(dlg, kRepListItem, &kind, &h, &box);
    SetDialogItem(dlg, kRepListItem, kind,
                  (Handle)NewUserItemUPP(RepListItemProc), &box);
    /* Wrap the lines to the box, in the font they are drawn in. */
    TextFont(3);
    TextSize(9);
    RepBuildRows((short)(box.right - box.left - 12));
    TextFont(0);
    TextSize(12);
    max = (short)(RepRows() - kRepScroll);
    if (max < 0) max = 0;
    {
        Rect bar;
        bar.top = box.top;
        bar.bottom = box.bottom;
        bar.left = box.right;
        bar.right = (short)(box.right + kRepBarWidth);
        gRepBar = NewControl((WindowPtr)dlg, &bar, "\p", true, 0, 0, max,
                             scrollBarProc, 0);
        if (gRepBar && max == 0)
            HiliteControl(gRepBar, 255);             /* nothing to scroll */
    }
    if (!gRepActionUPP) gRepActionUPP = NewControlActionUPP(RepScrollAction);

    GetDialogItem(dlg, kRepRingItem, &kind, &h, &box);
    SetDialogItem(dlg, kRepRingItem, kind,
                  (Handle)NewUserItemUPP(RepRingItemProc), &box);
    DrawDialog(dlg);

    filter = NewModalFilterUPP(RepFilter);
    do {
        ModalDialog(filter, &hit);
        if (hit == kRepSaveItem) RepSaveAsText();
    } while (hit != kRepOKItem);
    DisposeDialog(dlg);
    gRepBar = NULL;
    gRepDlg = NULL;
    DisposeHandle(gRows);
    gRows = NULL;
    HUnlock(gRepText);
}

/* The progress window, opened once the destination is known. */
static void ProgOpen(Progress *pr, ConstStr255Param name)
{
    pr->dlg = GetNewDialog(kProgressDLOG, NULL, (WindowPtr)-1);
    if (pr->dlg) {
        Str255 s;
        Handle h;
        short kind;
        Rect box;

        /* The bar is a userItem, so nothing draws it until it has a proc. */
        GetDialogItem(pr->dlg, kBarItem, &kind, &h, &box);
        SetDialogItem(pr->dlg, kBarItem, kind,
                      (Handle)NewUserItemUPP(BarUserItem), &box);

        s[0] = 0;
        { short i; for (i = 1; i <= (short)name[0] && s[0] < 255; i++)
                       s[++s[0]] = name[i]; }
        GetDialogItem(pr->dlg, kStatusItem, &kind, &h, &box);
        if (h) SetDialogItemText(h, s);

        GetDialogItem(pr->dlg, kDetailItem, &kind, &h, &box);
        if (h) SetDialogItemText(h, "\p" S_PROG_START);

        SetPort((GrafPtr)pr->dlg);
        DrawDialog(pr->dlg);
    }
}

#if !defined(UNC_MAC_AUTOTEST) && !defined(UNC_SINK_TEST)
/* After a layer: a folder holding one item gives it up, to the folder it
 * was made in, and goes; so does an empty one. If that item's name is
 * taken there, the folder stays. Called after the layer before has been
 * deleted, so `Tekton Plus` inside `Tekton Plus` moves out under its own
 * name: the folder holds that name in the parent itself, so it steps
 * aside under a numbered one first, and stays if it cannot. */
static void SurEnd(short vol, ExtractShape *sh)
{
    CInfoPBRec pb;
    CMovePBRec mv;
    Str63 fn, nm;
    long parent, z;

    if (gSurState != 1) return;
    gSurState = 2;
    for (z = 0; z < (long)sizeof pb; z++) ((char *)&pb)[z] = 0;
    pb.dirInfo.ioNamePtr = fn;
    pb.dirInfo.ioVRefNum = vol;
    pb.dirInfo.ioFDirIndex = -1;           /* the folder itself */
    pb.dirInfo.ioDrDirID = gSurDir;
    if (PBGetCatInfoSync(&pb) != noErr) return;
    parent = pb.dirInfo.ioDrParID;
    if (pb.dirInfo.ioDrNmFls > 1) {
        /* It stays, under the first name that is free now: numbered because
         * the layer before had its name, it has it once that layer is
         * deleted; numbered for the user's own folder, it stays so. */
        pb.dirInfo.ioDrDirID = parent;
        ((HParmBlkPtr)&pb)->ioParam.ioMisc = (Ptr)nm;
        for (z = 0; z < 99; z++) {
            BlockMoveData(gArcName, nm, gSurLen + 1);
            nm[0] = (unsigned char)gSurLen;
            if (z) BumpName(nm, (int)z);
            if (EqualString(nm, fn, false, true) ||
                PBHRenameSync((HParmBlkPtr)&pb) == noErr) break;
        }
        return;
    }
    if (pb.dirInfo.ioDrNmFls) {
        pb.hFileInfo.ioNamePtr = nm;
        pb.hFileInfo.ioFDirIndex = 1;
        pb.hFileInfo.ioDirID = gSurDir;
        if (PBGetCatInfoSync(&pb) != noErr) return;
        /* Alone, it has no place: that was in a window, and this is the
         * user's own folder. */
        pb.hFileInfo.ioDirID = gSurDir;
        pb.hFileInfo.ioFlFndrInfo.fdLocation.h =
            pb.hFileInfo.ioFlFndrInfo.fdLocation.v = -1;
        PBSetCatInfoSync(&pb);
        if (EqualString(nm, fn, false, true)) {
            /* pb still names nm on vol; nm is the folder's name too. */
            BumpName(fn, 99);
            pb.hFileInfo.ioDirID = parent;
            ((HParmBlkPtr)&pb)->ioParam.ioMisc = (Ptr)fn;
            if (PBHRenameSync((HParmBlkPtr)&pb) != noErr) return;
        }
        mv.ioCompletion = NULL;
        mv.ioNamePtr = nm;
        mv.ioVRefNum = vol;
        mv.ioNewName = NULL;
        mv.ioNewDirID = parent;
        mv.ioDirID = gSurDir;
        if (PBCatMoveSync(&mv) != noErr) return;
        if (sh->dirID == gSurDir) sh->dirID = parent;
    }
    MyHDelete(vol, parent, fn);
}
#endif

static void ExtractOne(short vRefNum, long dirID, ConstStr255Param name,
                       short outVol, long outDir)
{
    Progress pr;
    UncProgress prog;
    int ret, entries, errors;
    Str255 outcome;
    short alrt;
    ExtractShape shape;  /* the last layer's, which the outcome reads too */

    RepReset();          /* this file's report, not the last one's */
#if !defined(UNC_MAC_AUTOTEST) && !defined(UNC_SINK_TEST)
    gArcName = name;
#endif
    gRead = false;       /* until the destination dialog says otherwise */
    ContigSample();
    pr.dlg = NULL;       /* opened by RunExtract, after the destination */
    pr.cancelled = false;
    pr.lastTicks = pr.pumpTicks = 0;
    gPr = &pr;
    pr.wrote = 0;
    pr.shownPct = -1;      /* forces the first tick to draw */
    pr.shownRem = -2;
    gBarPct = 0;
    prog.ctx = &pr;
    prog.tick = prog_tick;

    /* The archive is read from where it was opened; output goes wherever
     * the destination dialog left us, which defaults to that same folder.
     *
     * Then the envelope layers come off, one at a time. A real download
     * is chained — Archive.sit.hqx, Archive.cpt.bin, Archive.tar.Z —
     * and until 2026-08-14 this application took exactly ONE layer off
     * and stopped, leaving the user to open the result again by hand.
     * README.md has promised the other behaviour since it was written;
     * the Linux CLI has always done it. The autotest keeps the
     * single-layer semantics, because every manifest it is graded
     * against describes one layer (tools/vmac_check.py).
     *
     * The test is the same one the CLI uses: exactly one file is what
     * an envelope yields, and the file is then sniffed rather than
     * trusted by name. */
    {
        short curVol = vRefNum;
        long curDir = dirID;
        Str63 curName;
        short delVol = 0;
        long delDir = 0;
        Boolean delSur = false;
        Str63 delName;
        int depth;

        BlockMoveData(name, curName, name[0] + 1);
        delName[0] = 0;
        shape.fmt = UNC_FORMAT_UNKNOWN;

        /* Once per operation, not once per layer: these three are what
         * the alert at the end is built from, and an envelope chain runs
         * the loop below several times. Not measured against a chained
         * fixture that runs out of memory mid-chain — no such specimen
         * here — but the single-layer wording is verified on screen
         * (BLOCKERS.md, tier results). */
        gLastWriteErr = noErr;
        gVetoed = 0;
        gShortBy = 0;
        gShortPiece = 0;
        gSegShort = false;

        for (depth = 0; depth < 8; depth++) {
#ifdef UNC_MAC_AUTOTEST
            /* RunExtract starts the clock, past the destination dialog
             * these builds do not have. */
            pr.startTicks = pr.callTicks = TickCount();
            pr.stall = 0;
#endif
            /* A Tome read from its data fork may hold parts in its
             * resource fork — System 7.5.5's fonts are in Installation
             * Tome 3's — and they come out beside its files, by a second
             * pass over the same file; none is no error. One call site,
             * so that RunExtract stays inlined here (two cost 440 B). */
            gFork = 0;
            for (;;) {
                int e2, x2, r2;
                r2 = RunExtract(curVol, curDir, curName, outVol, outDir,
                                vRefNum, dirID, &prog, &e2, &x2,
                                gFork == 2 ? NULL : &shape);
#ifndef UNC_MAC_AUTOTEST
                if (gDestCancel) { gPr = NULL; return; }   /* no window yet */
#endif
                if (gFork == 2) {
                    if (r2 != UNC_ERR_FORMAT) {
                        ret = r2;
                        entries += e2;
                        errors += x2;
                    }
                    break;
                }
                ret = r2;
                entries = e2;
                errors = x2;
                if (depth == 0) outVol = gDestVol;
                if (ret != UNC_OK || errors || pr.cancelled || gFork != 0 ||
                    shape.fmt != UNC_FORMAT_TOME)
                    break;
                gFork = 2;
            }
            /* This layer worked, so the envelope it came out of is
             * litter now. Removed before the next layer runs, so a
             * chain does not leave a trail of intermediates. */
            if ((gRead || (ret == UNC_OK && !errors)) && delName[0]) {
                /* A layer the archive locked (an AppleSingle's entry 10)
                 * refuses to be deleted until it is unlocked. */
                MyHUnlock(delVol, delDir, delName);
                MyHDelete(delVol, delDir, delName);
                /* And the folder this program made for it, where it could
                 * not leave that (SurEnd), a name of the user's being in its
                 * way. No other folder: an empty one may be the user's. */
                if (delSur) MyHDelete(delVol, delDir, NULL);
                delName[0] = 0;
                /* RunExtract flushed the volume before it returned, so
                 * this delete is on the far side of the last flush and
                 * would sit in the cache until something else forced
                 * it. The harness kills the emulator where a user would
                 * quit, and the intermediate survived on the volume for
                 * exactly that reason. */
                FlushVol(NULL, delVol);
            }
#if !defined(UNC_MAC_AUTOTEST) && !defined(UNC_SINK_TEST)
            SurEnd(outVol, &shape);
#endif
            if (ret != UNC_OK || errors || pr.cancelled) break;
            if (shape.fileCount != 1 || !shape.name[0]) break;
            /* Only an envelope — or a segmented set, which yields the
             * file it was cut from — has another layer under it. */
            if (!IsLayer(shape.fmt)) break;
            /* An application is where the chain stops, whatever its data
             * fork holds: an installer or a self-extracting archive is run,
             * and what it installs is not what its data fork extracts to
             * (DECISIONS.md 2026-10-16, *the installer that was a layer*).
             * StuffIt Expander and unar stop there too. */
            if (shape.type == 'APPL') break;
            {
                short ref;
                FileIO fio2;
                UncIO io2;
                long eof = 0;
                UncFormat inner;

                gFork = 0;
                if (OpenArchiveFork(outVol, shape.dirID, shape.name, &ref,
                                    &eof) != noErr) break;
                FioSet(&io2, &fio2, ref, eof);
                inner = unc_sniff(&io2);
                FSClose(ref);
                if (!unc_format_extractable(inner)) break;
            }
            /* Go round on what was just written, and remember it as the
             * layer to delete once the next one succeeds. */
            delVol = outVol;
            delDir = shape.dirID;
#if !defined(UNC_MAC_AUTOTEST) && !defined(UNC_SINK_TEST)
            delSur = gSurDir && shape.dirID == gSurDir;
#endif
            BlockMoveData(shape.name, delName, shape.name[0] + 1);
            curVol = outVol;
            curDir = shape.dirID;
            BlockMoveData(shape.name, curName, shape.name[0] + 1);
        }
        /* A Read that stopped on a layer it decoded — an envelope whose
         * file is no archive, or one that failed — leaves nothing behind
         * either. */
        if (gRead && !gLstOnly && shape.fileCount == 1 && shape.name[0]) {
            MyHUnlock(outVol, shape.dirID, shape.name);
            MyHDelete(outVol, shape.dirID, shape.name);
            FlushVol(NULL, outVol);
        }
    }

    gPr = NULL;
    if (pr.dlg) DisposeDialog(pr.dlg);

    /* What to do about "Finder info refused", said once for the run and
     * not on every line it follows, nor once per envelope layer. */
    if (gVetoed && RepNew(1)) RepCat(S_REP_FINFO_WHY);

    /* One line says how the run ENDED. Where entries have something of
     * their own to report — a name that had to change, a failure that
     * did not stop the archive — that line is the last of a list rather
     * than an alert of its own (ShowReport). The wording is the same
     * either way, and so is the order these are tested in: the most
     * specific answer wins, because it is the one the user can act on. */
    outcome[0] = 0;
    alrt = kErrorALRT;
    if (gLastWriteErr == dskFulErr)
        /* The engine has already stopped the run — every extractor treats a
         * sink failure as the end of the archive — so all that was missing
         * was being able to say WHICH failure. Before this the OSErr was
         * dropped at the `!= noErr` test and a full disk read as "this file
         * could not be extracted". */
        PStrCat(outcome, S_OUT_DISK_FULL);
    else if (pr.cancelled || ret == UNC_ERR_ABORTED) {
        PStrCat(outcome, S_OUT_CANCELLED);
        alrt = kDoneALRT;
    }
    else if (ret == UNC_ERR_SEGMENTED
             || (gSegShort && (ret != UNC_OK || errors > 0))
             )
        /* A part of a segmented set was never located. Whatever the parts
         * on hand did decode has been written and is worth saying so. */
        PStrCat(outcome, S_OUT_MORE_PARTS);
    else if (ret == UNC_ERR_IO && entries == 0)
        PStrCat(outcome, S_OUT_CANNOT_OPEN);
    else if (gShortBy > 0 && (errors > 0 || ret != UNC_OK)) {
        /* Ahead of the two generic messages, and covering both of them: a
         * memory shortfall is the same answer whether one entry failed or
         * the whole archive did, and it is the only failure here the user
         * can actually do something about. The number is what turns "it
         * did not work" into one thing to go and do. Rounded UP to the
         * next 8K, so it is round enough to type.
         *
         * "AT LEAST", since 2026-09-01, and the word is load-bearing:
         * gShortBy is ONE request's shortfall, not the entry's demand.
         * A decoder that allocates incrementally is refused at the first
         * request that crosses the line — DiskDoubler method 5 takes
         * 1,536 B per distinct context byte, so on a 512 KB Macintosh
         * `synth-dd-m5.dd` is short by about a kilobyte on an entry that
         * needs another 200 (BLOCKERS.md, *Withdrawn claims*). The old
         * wording called the figure "never short", which is true of one
         * allocation and false of a run.
         *
         * GATED ON SOMETHING ACTUALLY HAVING FAILED, since 2026-08-31, and
         * that is the whole point of the test: gShortBy is set by the
         * allocator on EVERY over-budget request, and the engine makes
         * requests it is perfectly happy to be refused. StuffIt 5's inverse
         * BWT asks for numbytes*4 and builds a sampled occurrence index
         * instead when that is declined — slower, byte-identical, and the
         * designed behaviour that makes the format fit on a 1 MB machine at
         * all. Before this test, `derived-Troi-ClipSave-Plug-in1.1.sit`
         * extracted COMPLETELY on a 1 MB Mac Plus and said "Needs 48K more
         * memory" (BLOCKERS.md, *Withdrawn claims*). The allocator cannot
         * know which requests are optional; the outcome can, because a
         * request that mattered leaves an errored entry behind. */
        PStrCat(outcome, S_OUT_NEEDS);
        PStrCatNum(outcome, (gShortBy + 8191L) / 8192L * 8L);
        /* WHICH advice, from whether there is a partition to grow at all. */
        if (HasPartition())
            PStrCat(outcome, S_OUT_NEEDS_GROW);
        else
            PStrCat(outcome, S_OUT_NEEDS_FREE);
    }
    else if (gShortPiece || ret == UNC_ERR_MEM)
        /* The budget had room and the Memory Manager still could not find
         * one piece that big, so a bigger memory size need not help. Or
         * the shell's own memory said no outside the budget — a set's
         * part table, or an image the release could not keep, which said
         * "Archive damaged." of a `.tar.Z` on a 512Ke until 2026-11-11
         * (DECISIONS.md, *the copies that moved down*). */
        PStrCat(outcome, S_OUT_FRAGMENTED);
    else if (ret != UNC_OK && entries > 0)
        /* The archive stopped being readable part way down, and what
         * was read is on the disk: "this file could not be extracted"
         * is what the user was told until 2026-08-29, about a file that
         * had just given them entries. What is NOT listed here is
         * whatever lay beyond the point where the walk stopped — the
         * engine never saw those entries either, so nothing can name
         * them (FORMATS.md, *Name limits*). */
        PStrCat(outcome, S_OUT_STOPPED);
    else if (ret != UNC_OK)
        /* The last layer's sniff (RunExtract): a file no reader claims
         * is not a damaged one. */
        PStrCat(outcome, shape.fmt == UNC_FORMAT_UNKNOWN ? S_OUT_UNKNOWN
                                                         : S_OUT_DAMAGED);
    /* A run that finished with something behind it. WHERE THE LIST IS
     * BEING SHOWN the verdict says only that — every entry that failed
     * is named a row above it, with what is wrong with it, and a
     * sentence that repeats the list in the vaguest possible terms is
     * worth less than the word that distinguishes this from a clean
     * run. Without the list those sentences are all the user gets, so
     * they stay: two lines, because the alert wraps between 32 and 36
     * characters and a third sits level with the OK button
     * (tools/vmac/README.md). */
    else if (gUnsupported)
        PStrCat(outcome, gRepN ? S_OUT_FINISHED : S_OUT_SOME_UNSUPP);
    else if (errors)
        PStrCat(outcome, gRepN ? S_OUT_FINISHED : S_OUT_SOME_FAILED);
    else if (gRead) {
        /* "12 files, 3 folders, 1.2 MB." */
        if (!gLstFiles && !gLstDirs)
            PStrCat(outcome, S_OUT_READ_NONE);
        else {
            PStrCatNum(outcome, gLstFiles);
            PStrCat(outcome, gLstFiles == 1 ? S_OUT_READ_FILE
                                            : S_OUT_READ_FILES);
            if (gLstDirs) {
                PStrCat(outcome, ", ");
                PStrCatNum(outcome, gLstDirs);
                PStrCat(outcome, gLstDirs == 1 ? S_OUT_READ_FOLDER
                                               : S_OUT_READ_FOLDERS);
            }
            PStrCat(outcome, ", ");
            LstSize(outcome, gLstBytes);
            PStrCat(outcome, ".");
        }
    }
    else {
        PStrCat(outcome, S_OUT_COMPLETE);
        alrt = kDoneALRT;
        /* A run with nothing to report says nothing. The report
         * window, with its listing, still ends any run that has a line in
         * it; only the plain "Extraction complete." alert goes. */
#ifndef UNC_AT_BUDGET   /* the probe's fields are on this alert */
        if (!gRepN) return;
#endif
    }

#ifdef UNC_AT_STACK
    {   /* Prepended for the same reason UNC_AT_RESERVE is: the report window
         * clips a long line at its right edge. "su" is the watermark — the
         * deepest the stack went — and "sd" is how many bytes inside that it
         * actually wrote. The gap between them is frames holding buffers
         * nothing filled. */
        unsigned char n[32], tmp[256];
        short i, b;
        StackRead();
        tmp[0] = 0;
        PStrCat(tmp, "sp=");
        NumToString(gStkTop - gStkMinSP, n);   /* SAMPLE: the pointer itself */
        for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        PStrCat(tmp, " pt=");
        NumToString(gStkTop - gStkLimit - gStkMark, n);    /* PAINT         */
        for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        PStrCat(tmp, "/");
        NumToString(gStkTop - gStkLimit, n);              /* of this much  */
        for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        PStrCat(tmp, " lo=");
        for (b = 0; b < 4; b++) {                 /* the four lowest dirty */
            if (b) PStrCat(tmp, ",");
            NumToString(gStkFirst[b], n);
            for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        }
        PStrCat(tmp, " ");
        for (i = 1; i <= outcome[0]; i++) tmp[++tmp[0]] = outcome[i];
        for (i = 0; i <= tmp[0]; i++) outcome[i] = tmp[i];
    }
#endif
#ifdef UNC_AT_BUDGET
    {   /* "bg" is the budget the engine was actually given, and "pk" the most
         * it held. In the AUTOTEST build these travel in grid slots; the
         * interactive build had no way to report them at all, which is why
         * the overlay branches' envelope path could not be measured — the
         * chaining that opens an unwrapped file as a new layer lives in
         * ExtractOne, and only the interactive main() calls it
         * (BRANCH_NOTES.md). Prepended, like the probes above, because the
         * report window clips a long line at its right edge. */
        unsigned char n[32], tmp[256];
        short i;
        tmp[0] = 0;
        { extern short gFirstEntryErr;
          unsigned char q[32]; short k2;
          PStrCat(tmp, "e1=");
          NumToString(gFirstEntryErr, q);
          for (k2 = 1; k2 <= q[0]; k2++) tmp[++tmp[0]] = q[k2];
          PStrCat(tmp, " "); }
#if defined(UNC_AT_OVERLAY)
        { extern short gWantedAfterRelease, gKeepFail, gRelFmt;
          extern short gFlushHas, gFlushCalls;
          unsigned char w[32]; short k;
          PStrCat(tmp, "wa=");
          NumToString(gWantedAfterRelease, w);
          for (k = 1; k <= w[0]; k++) tmp[++tmp[0]] = w[k];
          PStrCat(tmp, " kf=");
          NumToString(gKeepFail, w);
          for (k = 1; k <= w[0]; k++) tmp[++tmp[0]] = w[k];
          PStrCat(tmp, " rf=");
          NumToString(gRelFmt, w);
          for (k = 1; k <= w[0]; k++) tmp[++tmp[0]] = w[k];
          PStrCat(tmp, " fc=");
          NumToString(gFlushHas, w);
          for (k = 1; k <= w[0]; k++) tmp[++tmp[0]] = w[k];
          PStrCat(tmp, " fn=");
          NumToString(gFlushCalls, w);
          for (k = 1; k <= w[0]; k++) tmp[++tmp[0]] = w[k];
          PStrCat(tmp, " "); }
#endif
        PStrCat(tmp, "bg=");
        NumToString(gBudget, n);
        for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        PStrCat(tmp, " mb0=");
        NumToString(gMaxBlk0, n);
        for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        PStrCat(tmp, " pk=");
        NumToString(gPeakUsage, n);
        for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        PStrCat(tmp, " ");
        for (i = 1; i <= outcome[0]; i++) tmp[++tmp[0]] = outcome[i];
        for (i = 0; i <= tmp[0]; i++) outcome[i] = tmp[i];
    }
#endif
#ifdef UNC_AT_CONTIG
    {   /* "mb" is the smallest contiguous block available at any moment a
         * dialog or alert was created, and "n" is how many were created.
         * Prepended, because the report window clips at its right edge. */
        unsigned char n[32], tmp[256];
        short i;
        tmp[0] = 0;
        PStrCat(tmp, "mb=");
        NumToString(gMinContig, n);
        for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        PStrCat(tmp, " n=");
        NumToString(gContigN, n);
        for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        PStrCat(tmp, " ");
        for (i = 1; i <= outcome[0]; i++) tmp[++tmp[0]] = outcome[i];
        for (i = 0; i <= tmp[0]; i++) outcome[i] = tmp[i];
    }
#endif
#ifdef UNC_AT_RESERVE
    {   /* On EVERY outcome: a run that ends in the report never reaches the
         * completion alert. Prepended, because the report window clips. */
        unsigned char n[32], tmp[256];
        short i;
        /* SHELL appetite, which is what the reserve actually has to cover:
         * total heap used at the tightest moment, less what the engine held
         * then. Readable only on a run where the engine reaches its cap — on
         * a small archive this says nothing. */
        NumToString(gFreeAtStart - gMinFree - gPeakUsage, n);
        tmp[0] = 0;
        PStrCat(tmp, "shell=");
        for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        PStrCat(tmp, " eng=");
        NumToString(gPeakUsage, n);
        for (i = 1; i <= n[0]; i++) tmp[++tmp[0]] = n[i];
        PStrCat(tmp, " ");
        for (i = 1; i <= outcome[0]; i++) tmp[++tmp[0]] = outcome[i];
        for (i = 0; i <= tmp[0]; i++) outcome[i] = tmp[i];
    }
#endif
    if (gRepN || gRead) ShowReport(outcome);
    else ShowNote(alrt, outcome);
    TextDrop();
}

/* ---------------------------------------------------------------- */
/* Documents handed over by the Finder                               */
/* ---------------------------------------------------------------- */

/* Dropping an archive on the application's icon, or double-clicking one
 * whose creator is ours, launches the application with the Finder's list
 * of documents in AppParmHandle. There is no Apple event in it: this
 * binary is `notHighLevelEventAware` in its 'SIZE', so even Mac OS 9's
 * Finder uses the mechanism the 128K ROM had.
 *
 * Source: Inside Macintosh: Macintosh Toolbox Essentials, Finder
 * Interface — "the Finder launches your application with a request to
 * open that document"; and Segment Loader, which lays the handle out as
 *
 *     message   INTEGER    0 = appOpen, 1 = appPrint
 *     count     INTEGER    how many documents follow
 *     then per document:
 *     vRefNum   INTEGER    volume, or a working directory on HFS
 *     fType     OSType     what the Finder matched against our 'FREF's
 *     versNum   INTEGER
 *     fName     Str255     the leaf name, the record padded to even
 *
 * Read here rather than through CountAppFiles/GetAppFiles because those
 * are glue in the Multiversal libraries rather than traps, and cost 216
 * bytes of code more than this does — on a 512 KB machine that is 216
 * bytes off the engine's budget, for a feature that machine's Finder
 * does not have (DECISIONS.md 2026-08-31, *the drop the Finder does not
 * make*). ClrAppFiles is not called for the same reason it is not
 * needed: nothing reads the list twice.
 *
 * fType is deliberately IGNORED. The Finder matched it to decide whether
 * to offer the drop; what the file actually holds is unc_sniff's
 * business, and the whole point of the '****' file reference is to be
 * handed files whose type is wrong. */
/* The next record as an OFFSET into the handle, not a pointer: the list
 * is a relocatable block, an extraction can move it, and the list is read
 * again after one since the reload (ovl_reload). */
static long gDropOff;                    /* the next record, or 0    */
static short gDropLeft;                  /* records not yet taken    */

static void DropInit(void)
{
    Handle h = LMGetAppParmHandle();
    const unsigned char *q;
    if (!h || !*h) return;
#ifdef UNC_AT_PARMSLACK
    {   /* PROBE: slack after the records, which QueueAsk must not append
         * behind (mac/CMakeLists.txt). */
        long sz = GetHandleSize(h), k;
        HUnlock(h);
        SetHandleSize(h, sz + 16);
        for (k = 0; k < 16; k++) (*h)[sz + k] = 0;
    }
#endif
    q = (const unsigned char *)*h;
    if (q[0] || q[1]) return;                     /* appPrint: not ours */
    gDropLeft = (short)((q[2] << 8) | q[3]);
    if (gDropLeft > 0) gDropOff = 4;
}

/* The next document, into the two fields SFGetFile would have filled.
 * Returns 0 when the list is exhausted. */
static int DropNext(short *vol, Str63 name)
{
    Handle h = LMGetAppParmHandle();
    const unsigned char *q;
    short len;
    if (gDropLeft <= 0 || !gDropOff || !h || !*h) return 0;
    q = (const unsigned char *)*h + gDropOff;
    *vol = (short)((q[0] << 8) | q[1]);
    len = (short)q[8];
    BlockMoveData(q + 8, name, (long)len + 1);
    gDropOff += (8 + 1 + len + 1) & ~1;
    gDropLeft--;
    return 1;
}

/* File > Open... during an extraction: the archive chosen joins the
 * Finder's own list, a record in its format appended to AppParmHandle,
 * so the main loop takes it after the current one exactly as it takes a
 * second document of one Finder selection. System 6's MultiFinder opens a
 * document in a running application by choosing this item and answering
 * SFGetFile itself (Technical Note OV17, *MultiFinder Revisited: The 6.0
 * System*, "Open Document and Quit"), and System 7 and Mac OS 9 do the
 * same for an application not aware of Apple events (measured,
 * DECISIONS.md 2026-11-01, *the Open item MultiFinder looks for*). */
static void QueueAsk(void)
{
    SFReply reply;
    Handle h = LMGetAppParmHandle();
    long end, rec, i;
    unsigned char *q;
    short n;
#ifdef UNC_AT_STACK
    /* Probe builds: sample inside Standard File's loop, which here runs on
     * top of a decoder's frames (FORMATS.md, *Stack*). */
    SFPGetFile(gDestWhere, "\p", NULL, -1, NULL, NewDlgHookProc(SFHook),
               &reply, getDlgID, NULL);
#else
    SFGetFile(gDestWhere, "\p", NULL, -1, NULL, NULL, &reply);
#endif
    if (!reply.good || !h) return;
    /* After the last RECORD, which DropNext reaches by walking, and not at
     * the handle's size: the records still to be taken are walked from the
     * next one, and with none left the next one is where they ended. */
    end = gDropOff ? gDropOff : 4;
    q = (unsigned char *)*h;
    for (n = gDropLeft; n > 0; n--) end += (q[end + 8] + 10) & ~1;
    rec = (reply.fName[0] + 10) & ~1;
    HUnlock(h);                         /* the Segment Loader's may be locked */
    SetHandleSize(h, end + rec);
    if (MemError()) return;
    q = (unsigned char *)*h;
    if (!++q[3]) q[2]++;                /* the list's own count */
    q += end;
    for (i = 0; i < rec; i++) q[i] = 0; /* fType, versNum, the pad */
    q[0] = (unsigned char)(reply.vRefNum >> 8);
    q[1] = (unsigned char)reply.vRefNum;
    BlockMoveData(reply.fName, q + 8, reply.fName[0] + 1);
    if (gDropLeft <= 0) gDropOff = end;
    gDropLeft++;
}

#ifdef UNC_AT_HEAPLOG
/* PROBE: one line per call appended to "Heap Log" beside the application —
 * FreeMem, MaxBlock, and every block that cannot move: non-relocatable, or
 * a locked handle. The walk is of the 24-bit Memory Manager's heap, from
 * memory of Inside Macintosh II, Memory Manager, "Structure of Blocks" — an
 * 8-byte header whose top two tag bits are 00 free, 01 non-relocatable, 10
 * relocatable, whose low 24 bits are the block's whole physical size, and
 * whose second long is, for a relocatable block, its master pointer's
 * offset from the zone. Not a source in this repository; the line's own
 * free total, summed by the walk, is checked against FreeMem() so a wrong
 * reading shows itself. Zone layout: Multiverse.h's `Zone`, blocks from
 * `heapData` to `bkLim`. */
static void HL_num(unsigned char *b, short *n, long v)
{
    char t[12];
    short k = 0;
    if (v < 0) { b[(*n)++] = '-'; v = -v; }
    do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v && k < 11);
    while (k) b[(*n)++] = (unsigned char)t[--k];
}

static void HL_str(unsigned char *b, short *n, const char *s)
{
    while (*s && *n < 1000) b[(*n)++] = (unsigned char)*s++;
}

/* Lines collect here and are written by HeapLogFlush BETWEEN archives:
 * writing the file from inside an extraction hung the machine at 0% on the
 * 512Ke, every time, with the heap walk taken out as well (2026-10-12). */
static unsigned char gHeapLogBuf[2048];
static short gHeapLogLen;
static void HeapLog(const char *tag)
{
    unsigned char *b = gHeapLogBuf + gHeapLogLen;
    short n = 0, fixed = 0;
    THz z = ApplicationZone();
    unsigned char *p = (unsigned char *)&z->heapData;
    unsigned char *end = (unsigned char *)z->bkLim;
    long freeSum = 0;
    FCBPBRec fcb;
    Str63 nm;
    short ref;
    long len;

    if (gHeapLogLen > 2048 - 1024) return;
    HL_str(b, &n, tag);
    HL_str(b, &n, " free="); HL_num(b, &n, FreeMem());
    HL_str(b, &n, " maxblk="); HL_num(b, &n, MaxBlock());
    HL_str(b, &n, " fixed:");
    while (p < end && n < 960) {
        unsigned long hdr = ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16)
                          | ((unsigned long)p[2] << 8) | p[3];
        unsigned long size = hdr & 0x00FFFFFFUL;
        short tagbits = (short)(p[0] >> 6);
        if (size < 8) { HL_str(b, &n, " BADSIZE"); break; }
        if (tagbits == 0) freeSum += (long)size;
        else {
            int show = (tagbits == 1);
            if (tagbits == 2) {
                long rel = ((long)p[4] << 24) | ((long)p[5] << 16) | ((long)p[6] << 8) | p[7];
                Handle h = (Handle)((unsigned char *)z + rel);
                if (HGetState(h) & 0x80) show = 2;   /* 64K ROM: UNC_AT_HEAPLOG only */
            }
            if (show && fixed < 40) {
                HL_str(b, &n, show == 1 ? " N@" : " L@");
                HL_num(b, &n, (long)(p - (unsigned char *)z));
                HL_str(b, &n, "+");
                HL_num(b, &n, (long)size);
                fixed++;
            }
        }
        p += size;
    }
    HL_str(b, &n, " walkfree="); HL_num(b, &n, freeSum);
    b[n++] = '\r';
    gHeapLogLen += n;
}

static void HeapLogFlush(void)
{
    /* Parameter-block traps only. The high-level HCreate/HOpen/FSWrite are
     * Multiversal GLUE rather than traps, and with them this hung the 512Ke
     * between archives as well as inside one (2026-10-12) — the same
     * library whose GetAppFiles loops for ever (DECISIONS.md 2026-08-31). */
    FCBPBRec fcb;
    HParamBlockRec hp;
    ParamBlockRec pb;
    Str63 nm;
    short vol, ref;
    long dir;
    if (gHeapLogLen == 0) return;
    fcb.ioCompletion = NULL; fcb.ioNamePtr = nm; fcb.ioVRefNum = 0;
    fcb.ioRefNum = LMGetCurApRefNum(); fcb.ioFCBIndx = 0;
    if (PBGetFCBInfoSync(&fcb)) return;
    vol = fcb.ioFCBVRefNum;
    dir = fcb.ioFCBParID;

    hp.fileParam.ioCompletion = NULL;
    hp.fileParam.ioNamePtr = (StringPtr)"\pHeap Log";
    hp.fileParam.ioVRefNum = vol;
    hp.fileParam.ioFVersNum = 0;
    hp.fileParam.ioDirID = dir;
    PBHCreateSync(&hp);                       /* dupFNErr is fine */

    hp.ioParam.ioCompletion = NULL;
    hp.ioParam.ioNamePtr = (StringPtr)"\pHeap Log";
    hp.ioParam.ioVRefNum = vol;
    hp.ioParam.ioVersNum = 0;
    hp.ioParam.ioPermssn = fsWrPerm;
    hp.ioParam.ioMisc = NULL;
    hp.fileParam.ioDirID = dir;
    if (PBHOpenSync(&hp)) return;
    ref = hp.ioParam.ioRefNum;

    pb.ioParam.ioCompletion = NULL;
    pb.ioParam.ioRefNum = ref;
    pb.ioParam.ioPosMode = fsFromLEOF;
    pb.ioParam.ioPosOffset = 0;
    PBSetFPosSync(&pb);
    pb.ioParam.ioBuffer = (Ptr)gHeapLogBuf;
    pb.ioParam.ioReqCount = gHeapLogLen;
    pb.ioParam.ioPosMode = fsAtMark;
    pb.ioParam.ioPosOffset = 0;
    PBWriteSync(&pb);
    PBCloseSync(&pb);
    gHeapLogLen = 0;
}

/* PROBE: the Finder's document list as handed over — the handle's size
 * against the end of its records, walked as DropNext walks them. Anything
 * between the two is slack a record appended at the handle's size would
 * land past (DECISIONS.md 2026-11-05, *the list the Finder did not pad*). */
static void HeapLogParm(void)
{
    Handle h = LMGetAppParmHandle();
    unsigned char *b = gHeapLogBuf + gHeapLogLen;
    const unsigned char *q;
    short n = 0, k, cnt;
    long end = 4;
    if (!h || !*h) return;
    q = (const unsigned char *)*h;
    cnt = (short)((q[2] << 8) | q[3]);
    for (k = 0; k < cnt; k++) end += (8 + 1 + q[end + 8] + 1) & ~1;
    HL_str(b, &n, "parm msg="); HL_num(b, &n, (long)((q[0] << 8) | q[1]));
    HL_str(b, &n, " count="); HL_num(b, &n, cnt);
    HL_str(b, &n, " size="); HL_num(b, &n, GetHandleSize(h));
    HL_str(b, &n, " end="); HL_num(b, &n, end);
    b[n++] = '\r';
    gHeapLogLen += n;
}
#endif

int main(void)
{
    Point where;

    /* LMGetApplLimit: the GetApplLimit glue is absent from the
     * Multiversal import libraries; the low-memory accessor is the
     * documented equivalent (ApplLimit at 0x0130). */
    SetApplLimit((Ptr)((long)LMGetApplLimit() - kStackBump));
    GrowApplZone();
    /* Master pointers up front, so that no block of them is made between the
     * engine's own, which cannot move. 3 blocks are 192 handles; the heap
     * holds 46 relocatable blocks when the Open dialog comes up, and the
     * Memory Manager makes a fourth by itself if it has to. It was 12, and on
     * a 512Ke, where the whole bundle is held until the destination dialog
     * has been answered, the other 9 were more than that dialog had left
     * (DECISIONS.md 2026-12-28, *the 1,224 bytes a 512Ke had left*). The autotest's main
     * keeps 12: its budgets were measured so. */
    {
        int i;
        for (i = 0; i < 3; i++) MoreMasters();
    }
    StackPaint();

#ifdef UNC_AT_OVERLAY
    /* The overlay bundle, read ONCE, here, BEFORE the Toolbox is initialised, while the
     * application's own disk is certainly in (a one-drive Mac asks for the
     * System disk during InitFonts..DrawMenuBar and never gets this disk
     * back without a prompt; GetResource needs nothing of the Toolbox) — which is this branch's entire argument.
     *
     * It was called from the AUTOTEST main() and not from this one until
     * 2026-09-02, so the build a user runs never preloaded at all: the shim
     * fetched the bundle lazily on first use instead, which is a disk access
     * after the archive has been chosen and is exactly what this branch
     * exists to avoid. The autotest could not see it, because the autotest
     * is the main() that had the call. Same shape as the ballast that was
     * referenced from only one main() (FORMATS.md, *What the application
     * costs the engine*) — on this target, "which main()?" is a question
     * worth asking of every launch-time call. */
    { extern void ovl_preload(void); ovl_preload(); }
    ovl_lend();                 /* to the Toolbox's start too */
#endif

    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(NULL);
    InitCursor();
    InsertMenu(GetMenu(kAppleMENU), 0);     /* resources of our own, */
    InsertMenu(GetMenu(kFileMENU), 0);      /* read into a fresh heap */
    DrawMenuBar();

#ifdef UNC_SHELL_IMAGES
    DestIconLoad();             /* the Finder file is on the startup disk */
#endif
    FlushEvents(everyEvent, 0);

    DropInit();
#ifdef UNC_AT_HEAPLOG
    HeapLogParm();
#endif

    where.h = 82;
    where.v = 90;

    /* The destination dialog opens where the file-open one does. It was
     * placed 30 points down and right while the two were near-identical
     * Standard File boxes, so that it visibly moved; it is a dialog of its
     * own now, with New and the size line, and needs no such cue. */
    gDestWhere = where;

    for (;;) {
        SFReply reply;
        /* The prompt stays empty because SFGetFile ignores it.
         * Source: Inside Macintosh: Files, Standard File Package —
         * the `prompt` parameter of SFGetFile and SFPGetFile is
         * documented "Ignored". Confirmed on System 6.0.8 before that
         * was found: passing "Open an archive:" produced a frame
         * pixel-for-pixel identical to this one. DITL -4000 does carry
         * an empty statText (item 10), but parked at t=1044, a
         * thousand points below a 348x200 dialog, and reaching it needs
         * a customized dialog template. Only SFPutFile's dialog has a
         * usable prompt item, which is why the two are told apart by
         * POSITION below. DECISIONS.md, 2026-08-09. */
        /* A document the Finder handed over takes the place of the
         * Open dialog, one per pass, and the loop falls back to Standard
         * File when the list runs out. The shipped (eager) build reloads
         * its decoders between archives of one list and quits after an
         * archive chosen in Standard File, below. */
        Boolean fromSF = !DropNext(&reply.vRefNum, reply.fName);
#ifdef UNC_AT_OVERLAY
        ovl_lend();
#endif
        if (fromSF) {
#ifdef UNC_AT_STACK
            SFPGetFile(where, "\p", NULL, -1, NULL, NewDlgHookProc(SFHook),
                       &reply, getDlgID, NULL);
#else
            SFGetFile(where, "\p", NewFileFilterUPP(HideInvisible), -1, NULL,
                      NULL, &reply);
#endif
            if (!reply.good) break;
        }
#ifdef UNC_AT_OVERLAY
        /* No decoders, and no room for them: said, where the next dialog
         * would have bombed. What they took is free for the alert. */
        if (!ovl_back(1)) {
    noMemory:
            StopAlert(kNoMemoryALRT, NULL);
            break;
        }
#endif

        /* Both refNums are working directories on System 7 and later
         * and plain volume refNums on System 6; dirID 0 is correct for
         * either (FORMATS.md, the working-directory row). */
        /* The destination is asked inside RunExtract, once the format is
         * known (AskDest): a file nothing here can extract is told so
         * without the question, and Cancel there quits (the maintainer,
         * 2026-10-18). */
        gAskDest = true;
        ExtractOne(reply.vRefNum, 0, reply.fName, 0, 0);
        /* Cancel in the destination dialog: chosen in the Open dialog, it
         * comes back; handed over by the Finder, back to the Finder. */
        if (gDestCancel) {
            gDestCancel = false;
#ifdef UNC_AT_OVERLAY
            { extern int ovl_spent(void);
              if (ovl_spent()) goto noMemory; }  /* ExtractOne's ovl_back */
#endif
            if (fromSF) continue;
            break;
        }
#ifdef UNC_AT_OVERLAY
        /* The decoders this archive did not need are gone, and reading
         * them again is a disk access the bundle exists to avoid.
         * Offering Standard File again offered what could not be done:
         * on an LC475 a .sit opened after a .cpt failed. So the
         * application quits, and the next archive starts a fresh launch
         * (DECISIONS.md 2026-10-11, *one archive per launch*). */
        { extern int ovl_spent(void);
          if (ovl_spent()) {
              /* Archives still in the Finder's list: read the decoders
               * again rather than drop them, and say so if that cannot be
               * done (DECISIONS.md 2026-10-12, *the reload that the list
               * needs*). One chosen in Standard File still quits. */
              if (gDropLeft > 0) {
                  extern int ovl_reload(void);
#ifdef UNC_AT_HEAPLOG
                  HeapLog("before-reload");
                  HeapLogFlush();
#endif
                  if (ovl_reload()) {
#ifdef UNC_AT_HEAPLOG
                      HeapLog("after-reload");
#endif
#ifdef UNC_SHELL_IMAGES
                      DestIconLoad();     /* the reload started it afresh */
#endif
                      continue;
                  }
                  StopAlert(kNoReloadALRT, NULL);
              }
              break;
          } }
#endif
        /* Whatever became of it — extracted, refused, not an archive —
         * one file chosen in Standard File ends the launch, in every
         * build; a list the Finder handed over goes on to its next
         * document (DECISIONS.md 2026-10-16, *the format that ends the
         * launch*). */
        if (gDropLeft <= 0) break;
    }
#ifdef UNC_AT_HEAPLOG
    HeapLogFlush();
#endif
    return 0;
}

#endif /* interactive app */
