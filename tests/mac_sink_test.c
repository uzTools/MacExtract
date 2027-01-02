/*
 * mac_sink_test.c — run the ACTUAL Mac sink/allocator/io code
 * (mac/macextract_mac.c) against the real engine on Linux, using a
 * Linux-backed mock Toolbox. Purpose: catch memory bugs in the Mac
 * glue deterministically, especially on big-endian m68k (qemu-m68k),
 * which the real Linux CLI sink never exercises.
 *
 * Build (native ASan): see tests/run_mac_sink.sh
 * Build (big-endian m68k): m68k-linux-gnu-gcc ... then qemu-m68k
 *
 * SPDX-License-Identifier: 0BSD
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define _GNU_SOURCE 1
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <errno.h>

#include "../mac/mac_mocks.h"
#include "macextract.h"
#include "unc_internal.h"   /* UNC_PROGRESS_STEP, for --eta */

#ifdef UNC_AT_OVERLAY
/* The overlay lane, tests/run_overlay_host.sh. The decoders are not linked in
 * this build: they are the m68k 'OVLY' images the Retro68 build ships, built
 * here by the same script with the m68k-linux toolchain, loaded by the REAL
 * loader through the mock Resource Manager in tests/ovlbox/ovlbox.c, and
 * CALLED. Everything below is unchanged, so the same fixtures and the same
 * oracle manifests grade both configurations (DECISIONS.md 2026-09-26,
 * *the loader that could be run after all*). */
#include "ovlbox.h"
extern void ovl_preload(void);
extern void ovl_release_if_unwanted(UncFormat fmt, UncIO *io);
/* What the one sniff answered. The shell dispatches on it (unc_extract_as)
 * rather than calling unc_extract, which would sniff AGAIN — and since
 * 2026-10-21 the sniffer's image is released with the rest, so a second
 * sniff after the release answers UNKNOWN and raises the loader's alarm
 * (DECISIONS.md 2026-10-21, *the probes that left with the bundle*). This
 * harness does the same, for the same reason. */
static UncFormat gSniffed;
#endif

/* ------------------------------------------------------------------ */
/* Mock Toolbox: a tiny open-file table backed by Linux fds.          */
/* ------------------------------------------------------------------ */

#define MAX_OPEN 32
static struct { int fd; int used; } gFiles[MAX_OPEN];
static char gOutDir[512];

/* Directory id -> path map (id 0 = gOutDir; PBDirCreateSync adds more)
 * so the mock reproduces the archive's folder tree on disk. */
#define MAX_DIRS 512
static char gDirs[MAX_DIRS][700];
static int  gNumDirs = 1;   /* [0] filled in main() */
/* The output folder's OWN directory ID. The shell addresses it as 0, the
 * working directory SFPutFile answers, which the File Manager resolves;
 * the Desktop Manager does not, and reads 0 as the volume's root. The
 * catalog reports this ID as the parent of what sits at the top, as the
 * real one reports the folder's (DECISIONS.md 2026-10-18, *the comment
 * the root kept*). */
#define OUT_REAL_ID 1000

/* Sanitize a Pascal Str63 into a C name (': ' path handling not needed
 * — sink already produced a leaf component). */
static void pstr(ConstStr255Param p, char *out, size_t cap)
{
    size_t n = p[0], i;
    if (n >= cap) n = cap - 1;
    for (i = 0; i < n; i++) out[i] = (char)p[1 + i];
    out[n] = 0;
}

static int alloc_slot(int fd)
{
    int i;
    for (i = 2; i < MAX_OPEN; i++)   /* refNums start at 2 */
        if (!gFiles[i].used) { gFiles[i].used = 1; gFiles[i].fd = fd; return i; }
    return -1;
}

Ptr NewPtr(Size n)      { return (Ptr)malloc((size_t)n); }
Ptr NewPtrClear(Size n) { return (Ptr)calloc(1, (size_t)n); }
void DisposePtr(Ptr p)  { free(p); }
/* 3.8 MB; lowered by the report's reserve test, so that the report's
 * text cannot grow past the block RepReset takes. */
static long gMockFree = 3800L * 1024;
long FreeMem(void)       { return gMockFree; }
#ifndef UNC_AT_OVERLAY   /* tests/ovlbox/ovlbox.c has its own */
/* The archive cache takes MaxBlock() less 36 KB (kCacheKeep): this leaves
 * it 5,000 B, so an archive longer than that is read through refills. */
long MaxBlock(void)      { return 20L * 1024 + 16L * 1024 + 5000; }
static OSErr gMemErr;
Handle NewHandle(Size n)
{
    Handle h = malloc(sizeof(Ptr));
    if (h && !(*h = malloc((size_t)n))) { free(h); h = NULL; }
    gMemErr = h ? 0 : -108;                          /* memFullErr */
    return h;
}
void SetHandleSize(Handle h, Size n)
{
    Ptr p = realloc(*h, (size_t)n);
    gMemErr = p ? 0 : -108;
    if (p) *h = p;
}
OSErr MemError(void)         { return gMemErr; }
void DisposeHandle(Handle h) { if (h) { free(*h); free(h); } }
void MoveHHi(Handle h)       { (void)h; }
#endif
/* Nothing purgeable in the mock heap, so PurgeSpace agrees with FreeMem —
 * which is what it does on a single-segment build anyway. */
void PurgeSpace(Size *total, Size *contig)
{ if (total) *total = FreeMem(); if (contig) *contig = FreeMem(); }
void BlockMoveData(const void *s, void *d, Size n) { memmove(d, s, (size_t)n); }
void NumToString(long v, StringPtr s)
{
    char b[24]; int n; snprintf(b, sizeof b, "%ld", v); n = (int)strlen(b);
    s[0] = (unsigned char)n; memcpy(s + 1, b, (size_t)n);
}

/* The mock stands in for HFS, where a resource fork is part of the file and
 * two entries named "X" and "X.rsrc" have nothing to do with each other. A
 * ".rsrc" SUFFIX encoding invents a collision the File Manager does not have,
 * so the sidecar is written as a "._" PREFIX — the same convention the host
 * comparison uses. DECISIONS.md, 2026-08-08. */
static void full_path(long dir, ConstStr255Param name, int rsrc,
                      char *out, size_t cap)
{
    char leaf[64];
    const char *base = (dir >= 0 && dir < gNumDirs) ? gDirs[dir] : gOutDir;
    if (dir == OUT_REAL_ID) base = gOutDir;
    pstr(name, leaf, sizeof leaf);
    snprintf(out, cap, "%s/%s%s", base, rsrc ? "._" : "", leaf);
}

OSErr HCreate(short vref, long dir, ConstStr255Param name, OSType cr, OSType ty)
{
    char path[800]; int fd;
    (void)vref; (void)cr; (void)ty;
    full_path(dir, name, 0, path, sizeof path);
    fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0644);
    if (fd < 0) return dupFNErr;
    close(fd);
    return noErr;
}

static OSErr do_open(long dir, ConstStr255Param name, int rsrc, short *ref)
{
    char path[800]; int fd, slot;
    full_path(dir, name, rsrc, path, sizeof path);
    fd = open(path, O_CREAT | O_RDWR, 0644);
    if (fd < 0) return fnfErr;
    slot = alloc_slot(fd);
    if (slot < 0) { close(fd); return -1; }
    *ref = (short)slot;
    return noErr;
}
OSErr HOpen(short v, long d, ConstStr255Param n, SignedByte p, short *ref)
{ (void)v; (void)p; return do_open(d, n, 0, ref); }
OSErr HOpenRF(short v, long d, ConstStr255Param n, SignedByte p, short *ref)
{ (void)v; (void)p; return do_open(d, n, 1, ref); }

/* A catalog of what the shell set, per path: the mock stands in for the
 * File Manager's catalog, so a test can ask what a file or folder came out
 * with. Creating or deleting an item stamps its folder's modification date
 * with "now", which is what the File Manager does and what the shell has
 * to undo for folders whose date the archive states. */
#define MAX_CAT 1024
typedef struct {
    char     path[800];
    int      used;
    uint8_t  finfo[16], fxinfo[16];
    uint32_t cr, md, bk;
    int      locked;
    uint8_t  comment[256];
    int      clen;
} CatRec;
static CatRec gCat[MAX_CAT];
static uint32_t gNow = 0xD0000000u;    /* the mock's clock, one per change */
/* Controls: a set bit makes the mock DROP that write, so a check that
 * still passes under it was not testing the write. */
#define DROP_FINFO   0x01
#define DROP_FXINFO  0x02
#define DROP_BACKUP  0x04
#define DROP_LOCK    0x08
#define DROP_COMMENT 0x10
#define DROP_DIRMD   0x20
#define DROP_DTREG   0x40
static int gDrop;
static long gMockZone;   /* the machine's offset east of GMT (ZoneProbe) */
static int gHasDT = 1;                 /* the volume has a Desktop Manager */
static int gDTSetCalls;
static OSErr gSetCatErr;               /* PBSetCatInfo refuses with it */
/* UNC_MOCK_FORK_MAX: the most bytes one fork may hold before SetEOF and
 * FSWrite say dskFulErr, as a volume with that much free would. One fork
 * at a time, not the volume's sum: it stands in for a disk the fork
 * alone could fill, which is what the pre-size asks about (DECISIONS.md
 * 2026-11-07, *the size a damaged header asked the disk for*). */
static long gForkMax;

static CatRec *cat_rec(const char *path, int make)
{
    int i, fr = -1;
    for (i = 0; i < MAX_CAT; i++) {
        if (gCat[i].used && strcmp(gCat[i].path, path) == 0) return &gCat[i];
        if (!gCat[i].used && fr < 0) fr = i;
    }
    if (!make || fr < 0) return NULL;
    memset(&gCat[fr], 0, sizeof gCat[fr]);
    gCat[fr].used = 1;
    snprintf(gCat[fr].path, sizeof gCat[fr].path, "%s", path);
    return &gCat[fr];
}

static void cat_touch_dir(long dir)
{
    const char *dp = (dir >= 0 && dir < gNumDirs) ? gDirs[dir] : gOutDir;
    CatRec *r = cat_rec(dp, 1);
    r->md = gNow++;
}

/* Param-block File Manager calls — the real Mac shell uses these (the H-glue
 * is broken on System 6); the mock exercises the same code path. */
/* _Open is the Device Manager's before it is the File Manager's: "All
 * drivers, exclusive of desk accessories, must have a name that begins with
 * a period; otherwise, the Open call is passed on to the File Manager"
 * (Inside Macintosh IV, The Device Manager), so on a Macintosh a file named
 * `.Sony` or `.AOut` opens that driver. The mock has no drivers and cannot
 * know which names are one: it refuses every data-fork open of a name that
 * begins with a period and counts it (--dotname reads the count). A leading
 * colon makes the name a partial pathname (IV, The File Manager), the File
 * Manager's alone: it comes off here. _OpenRF never reaches a driver. */
static int gDriverOpens;
OSErr PBHOpenSync(HParamBlockRec *pb)
{
    short ref = 0;
    const unsigned char *n = pb->ioParam.ioNamePtr;
    unsigned char part[64];
    OSErr e;
    if (n[0] && n[1] == '.') {
        gDriverOpens++;
        return fnfErr;
    }
    if (n[0] > 1 && n[0] <= 64 && n[1] == ':') {
        part[0] = (unsigned char)(n[0] - 1);
        memcpy(part + 1, n + 2, part[0]);
        n = part;
    }
    e = do_open(pb->fileParam.ioDirID, n, 0, &ref);
    pb->ioParam.ioRefNum = ref;
    return e;
}
OSErr PBHOpenRFSync(HParamBlockRec *pb)
{
    short ref = 0;
    OSErr e = do_open(pb->fileParam.ioDirID, pb->ioParam.ioNamePtr, 1, &ref);
    pb->ioParam.ioRefNum = ref;
    return e;
}
OSErr PBHCreateSync(HParamBlockRec *pb)
{
    char path[800]; int fd;
    full_path(pb->fileParam.ioDirID, pb->ioParam.ioNamePtr, 0, path,
              sizeof path);
    fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0644);
    if (fd < 0) return dupFNErr;
    close(fd);
    { CatRec *r = cat_rec(path, 1); memset(r->finfo, 0, 16); r->cr = r->md = gNow; }
    cat_touch_dir(pb->fileParam.ioDirID);
    return noErr;
}
OSErr PBHDeleteSync(HParamBlockRec *pb)
{
    char path[800], rpath[820];
    CatRec *r;
    full_path(pb->fileParam.ioDirID, pb->ioParam.ioNamePtr, 0, path,
              sizeof path);
    full_path(pb->fileParam.ioDirID, pb->ioParam.ioNamePtr, 1, rpath,
              sizeof rpath);
    r = cat_rec(path, 0);
    if (r && r->locked) return fLckdErr;   /* as the File Manager does */
    unlink(rpath);                     /* resource-fork sidecar, if any */
    if (unlink(path) != 0) return fnfErr;
    if (r) r->used = 0;
    cat_touch_dir(pb->fileParam.ioDirID);
    return noErr;
}
static OSErr set_lock(HParamBlockRec *pb, int lock)
{
    char path[800];
    CatRec *r;
    full_path(pb->fileParam.ioDirID, pb->ioParam.ioNamePtr, 0, path,
              sizeof path);
    r = cat_rec(path, 0);
    if (!r) return fnfErr;
    if (!(lock && (gDrop & DROP_LOCK))) r->locked = lock;
    return noErr;
}
OSErr PBHSetFLockSync(HParamBlockRec *pb) { return set_lock(pb, 1); }
OSErr PBHRstFLockSync(HParamBlockRec *pb) { return set_lock(pb, 0); }
/* PBHGetVolParms: vMVersion, then vMAttrib, big-endian, with bit 12
 * (bHasDesktopMgr) set when the mock volume has a Desktop Manager. */
OSErr PBHGetVolParmsSync(HParamBlockRec *pb)
{
    uint8_t *b = (uint8_t *)pb->ioParam.ioBuffer;
    if (pb->ioParam.ioReqCount < 6) return paramErr;
    memset(b, 0, 6);
    b[1] = 2;
    if (gHasDT) b[4] = 0x10;
    return noErr;
}
OSErr PBDTGetPath(DTPBRec *pb)
{
    if (!gHasDT) return paramErr;
    pb->ioDTRefNum = 99;
    return noErr;
}
OSErr PBDTSetCommentSync(DTPBRec *pb)
{
    char path[800];
    CatRec *r;
    gDTSetCalls++;
    if (pb->ioDTRefNum != 99) return paramErr;
    if (gHasDT == 2) return ioErr;              /* it is there, and will not */
    if (pb->ioDirID == 0) return fnfErr;       /* the root: not the output */
    full_path(pb->ioDirID, pb->ioNamePtr, 0, path, sizeof path);
    r = cat_rec(path, 0);
    if (!r) return fnfErr;
    if (gDrop & DROP_COMMENT) return noErr;
    r->clen = pb->ioDTReqCount > 255 ? 255 : (int)pb->ioDTReqCount;
    memcpy(r->comment, pb->ioDTBuffer, (size_t)r->clen);
    return noErr;
}
OSErr PBDTFlushSync(DTPBRec *pb) { (void)pb; return noErr; }

/* The Desktop Database registrations DTBundle makes, recorded: the
 * application (creator, name, parent) and each icon (type, creator, file
 * type, its bytes' first word and length). DROP_DTREG throws them away. */
#define MAX_DTREG 32
static struct { int icon; unsigned char itype; OSType cr, ft; long len;
                uint8_t first[4]; char name[64]; long dir; } gDTReg[MAX_DTREG];
static int gDTRegN;
static void dt_record(DTPBRec *pb, int icon)
{
    if (gDrop & DROP_DTREG || gDTRegN >= MAX_DTREG) return;
    memset(&gDTReg[gDTRegN], 0, sizeof gDTReg[0]);
    gDTReg[gDTRegN].icon = icon;
    gDTReg[gDTRegN].cr = pb->ioFileCreator;
    gDTReg[gDTRegN].dir = pb->ioDirID;
    if (icon) {
        gDTReg[gDTRegN].itype = (unsigned char)pb->ioIconType;
        gDTReg[gDTRegN].ft = pb->ioFileType;
        gDTReg[gDTRegN].len = pb->ioDTReqCount;
        memcpy(gDTReg[gDTRegN].first, pb->ioDTBuffer, 4);
    } else
        pstr(pb->ioNamePtr, gDTReg[gDTRegN].name, sizeof gDTReg[0].name);
    gDTRegN++;
}
OSErr PBDTAddAPPLSync(DTPBRec *pb)
{ if (pb->ioDTRefNum != 99) return paramErr; dt_record(pb, 0); return noErr; }
OSErr PBDTAddIconSync(DTPBRec *pb)
{ if (pb->ioDTRefNum != 99) return paramErr; dt_record(pb, 1); return noErr; }

/* One resource file at a time: the fork read whole and its map walked
 * (Inside Macintosh: More Macintosh Toolbox, 1-121). Handles are malloc'd
 * pointer cells that ReleaseResource frees; gResOpen counts what is still
 * open, so a file left open fails the test. */
static uint8_t *gRes; static long gResLen; static int gResOpen;
static short gCurRes = 1;
static int gResLive;
static uint32_t rb32(const uint8_t *p)
{ return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static unsigned rb16(const uint8_t *p) { return (unsigned)(p[0] << 8 | p[1]); }
short CurResFile(void) { return gCurRes; }
void UseResFile(short ref) { gCurRes = ref; }
#ifndef UNC_AT_OVERLAY
/* The overlay lane links tests/ovlbox/ovlbox.c, whose own Memory and
 * Resource Manager stubs serve the loader; there no application fork is
 * opened, so these are never reached, and the bundle is not registered. */
void SetResLoad(Boolean load) { (void)load; }
#endif
/* Working directories, as the shell opens one to reach a fork by name in a
 * folder on a System without HOpenResFile (uzTools/MacExtract issue #1):
 * four slots, a refNum each, the directory behind it; gWDOpen counts what
 * is still open, and the registration checks fail on one left open.
 * gWDMade counts every one opened: the top of the output opens none, since
 * on System 7 the one it got was the Finder's own (DECISIONS.md
 * 2026-10-22, *the working directory the bundle closed*). */
#define MAX_WD 4
static long gWDDir[MAX_WD]; static int gWDUsed[MAX_WD]; static int gWDOpen;
static int gWDMade;
OSErr PBOpenWDSync(WDPBRec *pb)
{
    int i;
    for (i = 0; i < MAX_WD; i++)
        if (!gWDUsed[i]) {
            gWDUsed[i] = 1; gWDDir[i] = pb->ioWDDirID; gWDOpen++; gWDMade++;
            pb->ioVRefNum = (short)(-32000 - i);
            return noErr;
        }
    return paramErr;
}
OSErr PBCloseWDSync(WDPBRec *pb)
{
    int i = -32000 - pb->ioVRefNum;
    if (i < 0 || i >= MAX_WD || !gWDUsed[i]) return paramErr;
    gWDUsed[i] = 0; gWDOpen--;
    return noErr;
}
short OpenRFPerm(ConstStr255Param name, short vref, SignedByte perm)
{
    char path[800]; FILE *f; long dir;
    int i = -32000 - vref;
    (void)perm;
#ifdef UNC_AT_OVERLAY
    (void)name; (void)path; (void)f; (void)dir; (void)i;
    return -1;
#endif
    if (vref == 1) dir = 0;     /* the sink's own refNum: the directory it names */
    else if (i < 0 || i >= MAX_WD || !gWDUsed[i]) return -1;   /* no such WD */
    else dir = gWDDir[i];
    if (gRes) return -1;
    full_path(dir, name, 1, path, sizeof path);
    if (!(f = fopen(path, "rb"))) return -1;
    fseek(f, 0, SEEK_END);
    gResLen = ftell(f);
    fseek(f, 0, SEEK_SET);
    gRes = malloc(gResLen > 16 ? (size_t)gResLen : 16);
    gResLen = (long)fread(gRes, 1, (size_t)gResLen, f);
    fclose(f);
    /* a fork whose header points outside it is no resource file: -1, as
     * the Resource Manager answers one it cannot read */
    if (gResLen < 16 || rb32(gRes + 4) + 30 > (uint32_t)gResLen ||
        rb32(gRes) > (uint32_t)gResLen) {
        free(gRes); gRes = NULL; return -1;
    }
    gResOpen = 1; gCurRes = 7;
    return 7;
}
void CloseResFile(short ref)
{ if (ref == 7) { free(gRes); gRes = NULL; gResOpen = 0; gCurRes = 1; } }
/* The type list entry for `type`, or NULL. */
static const uint8_t *res_type(OSType type, const uint8_t **map)
{
    const uint8_t *m, *tl; unsigned i, n;
    if (!gRes || gCurRes != 7) return NULL;
    m = gRes + rb32(gRes + 4);
    tl = m + rb16(m + 24);
    /* The type count is stored less one: an empty resource file holds
     * 0xFFFF there, no types (reference/XADMaster, XADResourceFork.m, reads
     * it as a signed word plus one). */
    n = (rb16(tl) + 1u) & 0xFFFFu;
    for (i = 0; i < n; i++)
        if (rb32(tl + 2 + 8 * i) == type) { *map = m; return tl + 2 + 8 * i; }
    return NULL;
}
static Handle res_load(const uint8_t *ref)
{
    long off = rb32(gRes) + (long)(rb32(ref + 4) & 0xFFFFFF);
    long len = (long)rb32(gRes + off);
    Handle h = malloc(sizeof(Ptr) + sizeof(long));
    *h = malloc((size_t)len + sizeof(long));
    memcpy(*h + sizeof(long), gRes + off + 4, (size_t)len);
    memcpy(*h, &len, sizeof(long));
    *h += sizeof(long);
    gResLive++;
    return h;
}
short Count1Resources(OSType type)
{
    const uint8_t *m, *t = res_type(type, &m);
    return t ? (short)(rb16(t + 4) + 1) : 0;
}
Handle Get1IndResource(OSType type, short index)
{
    const uint8_t *m, *t = res_type(type, &m);
    if (!t || index < 1 || index > (short)(rb16(t + 4) + 1)) return NULL;
    return res_load(m + rb16(m + 24) + rb16(t + 6) + 12 * (index - 1));
}
Handle Get1Resource(OSType type, short id)
{
    const uint8_t *m, *t = res_type(type, &m), *r;
    unsigned i;
    if (!t) return NULL;
    r = m + rb16(m + 24) + rb16(t + 6);
    for (i = 0; i <= rb16(t + 4); i++, r += 12)
        if ((short)rb16(r) == id) return res_load(r);
    return NULL;
}
#ifndef UNC_AT_OVERLAY
void ReleaseResource(Handle h)
{ if (h) { free(*h - sizeof(long)); free(h); gResLive--; } }
void HLock(Handle h) { (void)h; }
Size GetHandleSize(Handle h) { long n; memcpy(&n, *h - sizeof(long), sizeof n); return n; }
#endif

/* Read failures for --ioerr. After gReadsOk more good FSReads, every
 * FSRead answers gFailRead having delivered at most gFailCnt bytes; every
 * SetFPos answers gFailFPos. 0 is the File Manager behaving. */
static OSErr gFailRead, gFailFPos;
static long  gFailCnt, gReadsOk;

OSErr FSRead(short ref, long *count, void *buf)
{
    ssize_t r;
    if (ref < 0 || ref >= MAX_OPEN || !gFiles[ref].used) return -1;
    if (gFailRead && gReadsOk-- <= 0) {
        if (*count > gFailCnt) *count = gFailCnt;
        r = *count ? read(gFiles[ref].fd, buf, (size_t)*count) : 0;
        *count = r < 0 ? 0 : (long)r;
        return gFailRead;
    }
    r = read(gFiles[ref].fd, buf, (size_t)*count);
    if (r < 0) return -1;
    if (r == 0) { *count = 0; return eofErr; }
    *count = (long)r;
    return noErr;
}
OSErr FSWrite(short ref, long *count, const void *buf)
{
    ssize_t w;
    if (ref < 0 || ref >= MAX_OPEN || !gFiles[ref].used) return -1;
    if (gForkMax && lseek(gFiles[ref].fd, 0, SEEK_CUR) + *count > gForkMax)
        { *count = 0; return dskFulErr; }
    w = write(gFiles[ref].fd, buf, (size_t)*count);
    if (w < 0) return -1;
    *count = (long)w;
    return noErr;
}
OSErr FSClose(short ref)
{
    if (ref < 0 || ref >= MAX_OPEN || !gFiles[ref].used) return -1;
    close(gFiles[ref].fd);
    gFiles[ref].used = 0;
    return noErr;
}
OSErr SetFPos(short ref, short mode, long off)
{
    off_t end;
    if (ref < 0 || ref >= MAX_OPEN || !gFiles[ref].used) return -1;
    if (gFailFPos) return gFailFPos;
    end = lseek(gFiles[ref].fd, 0, SEEK_END);
    if (mode == fsFromLEOF) {                 /* seek relative to EOF (append) */
        return lseek(gFiles[ref].fd, end + off, SEEK_SET) < 0 ? -1 : noErr;
    }
    /* fsFromStart: replicate the real File Manager — seeking past EOF returns
     * eofErr (but still positions at EOF), exercising the sink's handling. */
    if (off > end) { return eofErr; }
    return lseek(gFiles[ref].fd, off, SEEK_SET) < 0 ? -1 : noErr;
}
OSErr GetFPos(short ref, long *pos)
{
    if (ref < 0 || ref >= MAX_OPEN || !gFiles[ref].used) return -1;
    *pos = (long)lseek(gFiles[ref].fd, 0, SEEK_CUR);
    return noErr;
}
OSErr GetEOF(short ref, long *eof)
{
    off_t cur;
    if (ref < 0 || ref >= MAX_OPEN || !gFiles[ref].used) return -1;
    cur = lseek(gFiles[ref].fd, 0, SEEK_CUR);
    *eof = (long)lseek(gFiles[ref].fd, 0, SEEK_END);
    lseek(gFiles[ref].fd, cur, SEEK_SET);
    return noErr;
}
OSErr SetEOF(short ref, long eof)
{
    if (ref < 0 || ref >= MAX_OPEN || !gFiles[ref].used) return -1;
    if (gForkMax && eof > gForkMax) return dskFulErr;
    return ftruncate(gFiles[ref].fd, eof) < 0 ? -1 : noErr;
}
OSErr FlushVol(ConstStringPtr v, short r) { (void)v; (void)r; return noErr; }
/* The id this mock knows for `path`, registering it if it is new. */
static int dir_id_for(const char *path)
{
    int i;
    for (i = 0; i < gNumDirs; i++)
        if (strcmp(gDirs[i], path) == 0) return i;
    if (gNumDirs >= MAX_DIRS) return 0;
    snprintf(gDirs[gNumDirs], sizeof gDirs[0], "%s", path);
    return gNumDirs++;
}

/* Enough of PBGetCatInfo for what the shell asks it: does this name
 * exist, and is it a FOLDER? EnsureDir asks exactly that, of a name
 * PBDirCreateSync has just refused, and until 2026-08-29 this returned
 * noErr over an untouched param block — so the shell read a dir bit and
 * a directory id out of stack garbage on the one path the real File
 * Manager takes whenever a folder is already there. */
/* The clock a new file's record is built with (StampCat): the mock's
 * own, which is what it stamps a new record with. */
void GetDateTime(unsigned long *secs) { *secs = gNow; }

OSErr PBGetCatInfoSync(CInfoPBRec *pb)
{
    char path[800];
    struct stat st;
    CatRec *r;
    if (pb->dirInfo.ioFDirIndex < 0) {
        /* The directory whose ID is ioDrDirID: its name and its parent. */
        long id = pb->dirInfo.ioDrDirID;
        char *slash;
        if (id < 0 || id >= gNumDirs) return fnfErr;
        snprintf(path, sizeof path, "%s", gDirs[id]);
        slash = strrchr(path, '/');
        if (pb->dirInfo.ioNamePtr && slash) {
            size_t n = strlen(slash + 1);
            pb->dirInfo.ioNamePtr[0] = (unsigned char)n;
            memcpy(pb->dirInfo.ioNamePtr + 1, slash + 1, n);
        }
        if (slash) {
            *slash = 0;
            pb->dirInfo.ioDrParID = dir_id_for(path);
            *slash = '/';
        }
    } else {
        char *slash;
        int par;
        full_path(pb->dirInfo.ioDrDirID, pb->dirInfo.ioNamePtr, 0, path,
                  sizeof path);
        slash = strrchr(path, '/');
        if (slash) {
            *slash = 0;
            par = dir_id_for(path);
            *slash = '/';
            pb->hFileInfo.ioFlParID = par ? par : OUT_REAL_ID;
        }
    }
    if (stat(path, &st) != 0) return fnfErr;
    r = cat_rec(path, 1);
    memcpy(&pb->hFileInfo.ioFlFndrInfo, r->finfo, 16);
    memcpy(&pb->hFileInfo.ioFlXFndrInfo, r->fxinfo, 16);
    pb->hFileInfo.ioFlCrDat = r->cr;
    pb->hFileInfo.ioFlMdDat = r->md;
    pb->hFileInfo.ioFlBkDat = r->bk;
    if (S_ISDIR(st.st_mode)) {
        pb->dirInfo.ioFlAttrib = 0x10;             /* ioDirMask */
        pb->dirInfo.ioDrDirID = dir_id_for(path);
    } else {
        pb->hFileInfo.ioFlAttrib = (SignedByte)(r->locked ? 0x01 : 0);
    }
    return noErr;
}
OSErr PBSetCatInfoSync(CInfoPBRec *pb)
{
    char path[800];
    struct stat st;
    CatRec *r;
    full_path(pb->hFileInfo.ioDirID, pb->hFileInfo.ioNamePtr, 0, path,
              sizeof path);
    if (stat(path, &st) != 0) return fnfErr;
    if (gSetCatErr) return gSetCatErr;      /* GateKeeper's veto, say */
    r = cat_rec(path, 1);
    if (!(gDrop & DROP_FINFO)) memcpy(r->finfo, &pb->hFileInfo.ioFlFndrInfo, 16);
    else memcpy(r->finfo, &pb->hFileInfo.ioFlFndrInfo, 10);  /* type..flags */
    if (!(gDrop & DROP_FXINFO))
        memcpy(r->fxinfo, &pb->hFileInfo.ioFlXFndrInfo, 16);
    r->cr = pb->hFileInfo.ioFlCrDat;
    if (!(S_ISDIR(st.st_mode) && (gDrop & DROP_DIRMD)))
        r->md = pb->hFileInfo.ioFlMdDat;
    if (!(gDrop & DROP_BACKUP)) r->bk = pb->hFileInfo.ioFlBkDat;
    return noErr;
}
OSErr PBDirCreateSync(HParamBlockRec *pb)
{
    char path[800];
    full_path(pb->fileParam.ioDirID, pb->fileParam.ioNamePtr, 0, path,
              sizeof path);
    /* dupFNErr for a name that is already taken, as the File Manager
     * does: that is what tells the shell a folder was MERGED into one
     * that was already there rather than created. */
    if (mkdir(path, 0755) != 0) {
        if (errno == EEXIST) return dupFNErr;
        return ioErr;
    }
    { CatRec *r = cat_rec(path, 1); r->cr = r->md = gNow; }
    cat_touch_dir(pb->fileParam.ioDirID);
    pb->fileParam.ioDirID = dir_id_for(path);      /* the new dir id */
    return noErr;
}

/* Pull in the actual sink/allocator/io code under test. */
#define UNC_SINK_TEST
#include "../mac/macextract_mac.c"

/* ------------------------------------------------------------------ */
/* Drive the engine through the Mac sink on a real archive.           */
/* ------------------------------------------------------------------ */

/* A resource fork holding `n` resources (type, id, bytes), laid out as
 * Inside Macintosh: More Macintosh Toolbox, 1-121 gives it, one type
 * list entry per run of equal types. Returns its length. */
typedef struct { OSType type; short id; const uint8_t *b; unsigned len; } MockRes;
static unsigned build_fork(uint8_t *o, const MockRes *r, unsigned n)
{
    unsigned i, d = 0, nt = 0, t, mo, tl, rl;
    uint8_t *m;
    memset(o, 0, 4096);
    for (i = 0; i < n; i++) {                    /* the data, after 256 B */
        o[258 + d] = (uint8_t)(r[i].len >> 8); o[259 + d] = (uint8_t)r[i].len;
        memcpy(o + 260 + d, r[i].b, r[i].len);
        d += 4 + r[i].len;
    }
    for (i = 0; i < n; i++) if (!i || r[i].type != r[i - 1].type) nt++;
    mo = 256 + d;
    m = o + mo;
    tl = 28; rl = tl + 2 + 8 * nt;
    m[25] = (uint8_t)tl;
    m[tl] = (uint8_t)((nt - 1) >> 8); m[tl + 1] = (uint8_t)(nt - 1);
    for (i = 0, t = 0, d = 0; i < n; i++) {
        uint8_t *e = m + rl + 12 * i;
        if (!i || r[i].type != r[i - 1].type) {
            unsigned c = 0, j;
            uint8_t *te = m + tl + 2 + 8 * t++;
            for (j = i; j < n && r[j].type == r[i].type; j++) c++;
            te[0] = (uint8_t)(r[i].type >> 24); te[1] = (uint8_t)(r[i].type >> 16);
            te[2] = (uint8_t)(r[i].type >> 8);  te[3] = (uint8_t)r[i].type;
            te[4] = (uint8_t)((c - 1) >> 8); te[5] = (uint8_t)(c - 1);
            te[6] = (uint8_t)((rl - tl + 12 * i) >> 8);
            te[7] = (uint8_t)(rl - tl + 12 * i);
        }
        e[0] = (uint8_t)(r[i].id >> 8); e[1] = (uint8_t)r[i].id;
        e[2] = 0xFF; e[3] = 0xFF;
        e[5] = (uint8_t)(d >> 16); e[6] = (uint8_t)(d >> 8); e[7] = (uint8_t)d;
        d += 4 + r[i].len;
    }
    o[2] = 1;                                    /* data at 256 */
    o[4] = (uint8_t)(mo >> 24); o[5] = (uint8_t)(mo >> 16);
    o[6] = (uint8_t)(mo >> 8);  o[7] = (uint8_t)mo;
    return mo + rl + 12 * n;
}

int main(int argc, char **argv)
{
    FileIO fio;
    UncIO io;
    MacAlloc ma;
    UncAlloc al;
    MacSink sink;
    UncSink sk = {0};
    UncOptions opt;
    int srcfd, srcslot;
    struct stat st;
    int ret;

    if (argc >= 2 && strcmp(argv[1], "--cancel") == 0) {
        /* Cmd-. / per-entry error cleanup: an entry creates its file in
         * sink_begin (before decoding); on a cancel or failure sink_end must
         * delete it, so no empty or partial output is left behind.
         *
         * Two cases, and the SECOND is the one that matters. Aborting before
         * any data arrives was the only case the default write path could
         * produce back when whole forks were staged in RAM and written in
         * sink_end. Now that writes stream straight through, a cancel
         * normally lands with bytes ALREADY on disk and a fork still open —
         * sink_end has to close it before it can delete the file. Testing
         * only the no-data case would leave that entirely uncovered. */
        static const struct { const char *what; int bytes; } cases[] = {
            { "abort before any data",  0    },
            { "abort mid-write",        4100 },   /* > one 4 KB write chunk */
        };
        char path[900];
        size_t c;
        int ok = 1;
        snprintf(gOutDir, sizeof gOutDir, "%s", argc >= 3 ? argv[2] : "/tmp/cancel_out");
        mkdir(gOutDir, 0755);
        snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
        for (c = 0; c < sizeof cases / sizeof cases[0]; c++) {
            MacSink s; UncEntryInfo info;
            int made, wrote = 1, gone;
            static char chunk[4100];
            memset(&s, 0, sizeof s); s.vRefNum = 1; s.rootDirID = 0;
            memset(&info, 0, sizeof info);
            memcpy(info.name, "canceltest", 10); info.name_len = 10;
            info.data_size = 100; info.rsrc_size = 0; info.is_dir = 0;
            sink_begin(&s, &info);
            snprintf(path, sizeof path, "%s/canceltest", gOutDir);
            made = (access(path, F_OK) == 0);
            if (cases[c].bytes) {
                memset(chunk, 0xA5, sizeof chunk);
                /* Both forks: the resource fork is opened separately, so a
                 * cancel can find either one of them open. */
                wrote = sink_write(&s, UNC_FORK_DATA, chunk, cases[c].bytes) == 0
                     && sink_write(&s, UNC_FORK_RSRC, chunk, 64) == 0;
            }
            sink_end(&s, UNC_ERR_ABORTED);
            gone = (access(path, F_OK) != 0);
            fprintf(stderr, "cancel-cleanup [%s]: created=%d wrote=%d removed=%d\n",
                    cases[c].what, made, wrote, gone);
            if (!(made && wrote && gone)) ok = 0;
        }
        return ok ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "--dotname") == 0) {
        /* A file whose name begins with a period, which is a driver's name
         * to _Open (the mock's PBHOpenSync says how it stands in for that):
         * both forks written, both read back under the name the archive
         * gave, and no data-fork open handed to the Device Manager. Until
         * 2026-12-24 the shell opened `.Sony` as it opens any name, and on
         * System 6.0.8 that was the disk driver (tools/vmac/README.md).
         * WHAT IT CANNOT SEE: a Macintosh's own answer to the partial
         * pathname the shell now opens, which the emulator tiers give. */
        static const char *const names[] = { ".Sony", ".AOut", "dir/.profile" };
        char path[900], got[8];
        size_t c;
        int ok = 1;
        snprintf(gOutDir, sizeof gOutDir, "%s",
                 argc >= 3 ? argv[2] : "/tmp/dotname_out");
        mkdir(gOutDir, 0755);
        snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
        RepReset();
        for (c = 0; c < sizeof names / sizeof names[0]; c++) {
            MacSink s; UncEntryInfo info;
            int wrote, fd, n = 0, rn = 0;
            memset(&s, 0, sizeof s); s.vRefNum = 1; s.rootDirID = 0;
            memset(&info, 0, sizeof info);
            info.name_len = (uint16_t)strlen(names[c]);
            memcpy(info.name, names[c], info.name_len);
            info.data_size = 4; info.rsrc_size = 3;
            if (sink_begin(&s, &info) != 0) { ok = 0; continue; }
            wrote = sink_write(&s, UNC_FORK_DATA, "data", 4) == 0
                 && sink_write(&s, UNC_FORK_RSRC, "rsr", 3) == 0;
            sink_end(&s, wrote ? UNC_OK : UNC_ERR_SINK);
            snprintf(path, sizeof path, "%s/%s", gOutDir, names[c]);
            if ((fd = open(path, O_RDONLY)) >= 0) {
                n = (int)read(fd, got, sizeof got);
                close(fd);
            }
            if (n != 4 || memcmp(got, "data", 4) != 0) ok = 0;
            {   /* the resource fork, at the mock's "._" beside the leaf */
                const char *leaf = strrchr(names[c], '/');
                leaf = leaf ? leaf + 1 : names[c];
                snprintf(path, sizeof path, "%s/%.*s._%s", gOutDir,
                         (int)(leaf - names[c]), names[c], leaf);
            }
            if ((fd = open(path, O_RDONLY)) >= 0) {
                rn = (int)read(fd, got, sizeof got);
                close(fd);
            }
            if (rn != 3 || memcmp(got, "rsr", 3) != 0) ok = 0;
            fprintf(stderr, "dotname [%s]: wrote=%d data=%d rsrc=%d\n",
                    names[c], wrote, n, rn);
            if (!wrote) ok = 0;
        }
        fprintf(stderr, "dotname: %d open(s) of a period-first name reached "
                        "the Device Manager\n", gDriverOpens);
        return ok && gDriverOpens == 0 ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "--meta") == 0) {
        /* Every field of UncEntryInfo's metadata, written by the shell and
         * read back off the mock catalog: a folder's DInfo, DXInfo, three
         * dates and comment; a file's FInfo, FXInfo, backup date, comment
         * and lock; and the folder's modification date surviving the two
         * files then created inside it. Then the same run once per DROP_*
         * control, in which the mock throws that one write away: the check
         * for it must FAIL there, or it was not testing the write.
         *
         * Driven through sink_begin/sink_end, as --cancel is: the engine's
         * half (which reader delivers which field) is graded against lsar
         * by tools/run_meta.py. Cannot see: the real File Manager's or
         * Desktop Manager's answers, which tools/vmac/hfs_cat.py reads off
         * an emulated Mac's disk instead. */
        static const uint8_t dinfo[16] = {        /* frRect, frFlags 0x0400,
                                                     frLocation, frView */
            0x00,0x28, 0x00,0x14, 0x01,0x2c, 0x01,0xf4, 0x04,0x00,
            0x00,0x50, 0x00,0x60, 0x01,0x07 };
        static const uint8_t dxinfo[16] = {       /* frScroll, frOpenChain
                                                     0x33, frUnused,
                                                     frComment 0x1234,
                                                     frPutAway 7 */
            0xff,0xfc, 0xff,0xfe, 0,0,0,0x33, 0,0, 0x12,0x34, 0,0,0,7 };
        static const uint8_t finfo[16] = {        /* TEXT ttxt, flags 0x0100
                                                     (inited, KEPT: the
                                                     position is stated),
                                                     location (0x30,0x40),
                                                     fdFldr -3 */
            'T','E','X','T', 't','t','x','t', 0x01,0x00,
            0x00,0x30, 0x00,0x40, 0xff,0xfd };
        static const uint8_t fxinfo[16] = {       /* fdIconID 0x0102,
                                                     fdUnused 0x55 0x66 (kept),
                                                     script 0x81, fdComment
                                                     0x5389, fdPutAway 0x22 */
            0x01,0x02, 0,0,0x55,0x66,0,0x81, 0,0, 0x53,0x89, 0,0,0,0x22 };
        static const uint8_t zero6[6] = { 0 };
        static const char fcmt[] = "a folder's comment";
        static const char cmt[] = "Get Info says: keep this";
        static const struct { int bit; const char *what; } controls[] = {
            { 0,            "none" },
            { DROP_FINFO,   "FInfo/DInfo" },
            { DROP_FXINFO,  "FXInfo/DXInfo" },
            { DROP_BACKUP,  "backup date" },
            { DROP_LOCK,    "lock" },
            { DROP_COMMENT, "comment" },
            { DROP_DIRMD,   "folder date" },
            { DROP_DTREG,   "bundle registration" },
        };
        size_t k;
        int ok = 1;
        const char *base = argc >= 3 ? argv[2] : "/tmp/meta_out";
        for (k = 0; k < sizeof controls / sizeof controls[0]; k++) {
            MacSink sk2; UncEntryInfo info;
            char dir[600], path[900];
            CatRec *rf, *rd, *rp;
            unsigned bad = 0;
            FInfo fi;
            snprintf(dir, sizeof dir, "%s/c%u", base, (unsigned)k);
            mkdir(base, 0755);
            mkdir(dir, 0755);
            snprintf(gOutDir, sizeof gOutDir, "%s", dir);
            snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
            gNumDirs = 1;
            memset(gCat, 0, sizeof gCat);
            gDrop = controls[k].bit;
            RepReset();
            memset(&sk2, 0, sizeof sk2); sk2.vRefNum = 1; sk2.rootDirID = 0;

            memset(&info, 0, sizeof info);
            memcpy(info.name, "Fold", 4); info.name_len = 4; info.is_dir = 1;
            info.finder_flags = 0x0400;
            info.create_date = 0xA0000001u; info.mod_date = 0xA0000002u;
            info.backup_date = 0xA0000003u;
            memcpy(info.finder_info, dinfo, 16);
            /* Stated inited (0x0100) on the top of the output: kept, and
             * the location made (-1, -1), so the Finder gives it the next
             * free place (DECISIONS.md 2026-10-19, *the place outside the
             * archive*). */
            info.finder_info[8] = 0x05;
            /* On-desk (0x0001) stated on every item below: cleared on
             * each, at every level (DECISIONS.md 2026-11-06, *the desk no
             * folder is put on*). */
            info.finder_info[9] = 0x01;
            memcpy(info.finder_info + 16, dxinfo, 16);
            info.meta = UNC_META_FINFO | UNC_META_FXINFO | UNC_META_BACKUP;
            info.comment = (const uint8_t *)fcmt;
            info.comment_len = (uint16_t)strlen(fcmt);
            sink_begin(&sk2, &info);

            memset(&info, 0, sizeof info);
            memcpy(info.name, "Fold/Doc", 8); info.name_len = 8;
            info.type = 0x54455854u; info.creator = 0x74747874u;
            /* The archive's raw word differs from the stated FInfo's
             * flags (a reader that masks 0x0001 as its expander does,
             * StuffIt classic): the STATED ones are written. */
            info.finder_flags = 0x0101;
            info.create_date = 0xA0000011u; info.mod_date = 0xA0000012u;
            info.backup_date = 0xA0000013u;
            memcpy(info.finder_info, finfo, 16);
            info.finder_info[9] = 0x01;
            memcpy(info.finder_info + 16, fxinfo, 16);
            info.meta = UNC_META_FINFO | UNC_META_FXINFO | UNC_META_BACKUP;
            info.comment = (const uint8_t *)cmt;
            info.comment_len = (uint16_t)strlen(cmt);
            info.locked = UNC_LOCK_YES;
            info.data_size = 5; info.rsrc_size = 0;
            if (sink_begin(&sk2, &info) == 0) {
                sink_write(&sk2, UNC_FORK_DATA, "hello", 5);
                sink_end(&sk2, UNC_OK);
            }

            /* An application: a bundle (0x2000), its inited bit KEPT
             * with its position, as StuffIt Expander keeps it, and its
             * bundle registered in the Desktop Database as Expander
             * registers it: the application, the icons of each FREF's
             * ICN# family, and the FREF types under 'paul'. */
            {
                static const uint8_t bndl[] = { 'M','E','x','t', 0,0, 0,1,
                    'I','C','N','#', 0,1, 0,0, 0,128, 0,1, 0,129,
                    'F','R','E','F', 0,1, 0,0, 0,128, 0,1, 0,129 };
                static const uint8_t fr0[] = { 'A','P','P','L', 0,0, 0 };
                static const uint8_t fr1[] = { 'T','E','X','T', 0,1, 0 };
                static uint8_t icn0[256], icn1[256], ics0[64], fork[4096];
                const MockRes res[] = {
                    { 0x424E444Cu, 128, bndl, sizeof bndl },
                    { 0x46524546u, 128, fr0, sizeof fr0 },
                    { 0x46524546u, 129, fr1, sizeof fr1 },
                    { 0x49434E23u, 128, icn0, 256 },
                    { 0x49434E23u, 129, icn1, 256 },
                    { 0x69637323u, 128, ics0, 64 } };
                unsigned flen;
                icn0[0] = 0xA0; icn1[0] = 0xA1; ics0[0] = 0xA2;
                flen = build_fork(fork, res, 6);
                memset(&info, 0, sizeof info);
                memcpy(info.name, "Fold/App", 8); info.name_len = 8;
                info.type = 0x4150504Cu; info.creator = 0x4D457874u;
                info.finder_flags = 0x2100;
                memcpy(info.finder_info, finfo, 16);
                info.finder_info[8] = 0x21;      /* the stated flags too */
                info.finder_info[9] = 0x01;
                info.meta = UNC_META_FINFO;
                info.data_size = 0; info.rsrc_size = flen;
                gDTRegN = 0;
                if (sink_begin(&sk2, &info) == 0) {
                    sink_write(&sk2, UNC_FORK_RSRC, fork, flen);
                    sink_end(&sk2, UNC_OK);
                }
            }

            /* A FOLDER whose stated flags carry 0x2000, garbage for a
             * folder: its inited bit stays, with its position (the bundle
             * exception is a file's; at the merge of meta-sitclassic). */
            memset(&info, 0, sizeof info);
            memcpy(info.name, "Fold/Sub", 8); info.name_len = 8;
            info.is_dir = 1;
            info.finder_flags = 0x2100;
            memcpy(info.finder_info, dinfo, 16);
            info.finder_info[8] = 0x21; info.finder_info[9] = 0x01;
            info.meta = UNC_META_FINFO;
            sink_begin(&sk2, &info);

            /* Three more top folders: one whose stated DInfo has inited
             * clear, written inited; one with no DInfo and one with a
             * zeroed DInfo, both left alone: an empty rectangle is no
             * window (*the desk no folder is put on*). */
            memset(&info, 0, sizeof info);
            memcpy(info.name, "Bare", 4); info.name_len = 4;
            info.is_dir = 1;
            memcpy(info.finder_info, dinfo, 16);
            info.finder_info[8] = 0x00; info.finder_info[9] = 0x01;
            info.meta = UNC_META_FINFO;
            sink_begin(&sk2, &info);
            memset(&info, 0, sizeof info);
            memcpy(info.name, "Nofo", 4); info.name_len = 4;
            info.is_dir = 1;
            sink_begin(&sk2, &info);
            memset(&info, 0, sizeof info);
            memcpy(info.name, "Zero", 4); info.name_len = 4;
            info.is_dir = 1;
            info.meta = UNC_META_FINFO;            /* 16 zero bytes */
            sink_begin(&sk2, &info);

            memset(&info, 0, sizeof info);
            memcpy(info.name, "Fold/Plain", 10); info.name_len = 10;
            info.locked = UNC_LOCK_NO;
            info.data_size = 0; info.rsrc_size = 0;
            if (sink_begin(&sk2, &info) == 0) sink_end(&sk2, UNC_OK);
            DirFlush(&sk2);                  /* as RunExtract does */
            IconFlush(&sk2);   /* as RunExtract does */

            snprintf(path, sizeof path, "%s/Fold", dir);
            rd = cat_rec(path, 0);
            snprintf(path, sizeof path, "%s/Fold/Doc", dir);
            rf = cat_rec(path, 0);
            snprintf(path, sizeof path, "%s/Fold/Plain", dir);
            rp = cat_rec(path, 0);
            if (!rd || !rf || !rp) {
                fprintf(stderr, "meta [%s]: an entry is missing\n",
                        controls[k].what);
                ok = 0;
                continue;
            }
            memcpy(&fi, rf->finfo, 16);
            /* Each check is one bit of `bad`. */
            {
                uint16_t ff;
                memcpy(&ff, rd->finfo + 8, 2);   /* host order, as below */
                static const uint8_t noplace[4] = { 0xff,0xff,0xff,0xff };
                if (memcmp(rd->finfo, dinfo, 8) ||
                    memcmp(rd->finfo + 10, noplace, 4) ||
                    memcmp(rd->finfo + 14, dinfo + 14, 2) || ff != 0x0500)
                    bad |= DROP_FINFO;
            }
            if (memcmp(rf->finfo + 10, finfo + 10, 6) ||
                fi.fdType != 0x54455854u || fi.fdCreator != 0x74747874u ||
                fi.fdFlags != 0x0100)
                bad |= DROP_FINFO;
            snprintf(path, sizeof path, "%s/Fold/App", dir);
            {
                CatRec *ra = cat_rec(path, 0);
                FInfo fa;
                if (!ra) bad |= DROP_FINFO;
                else {
                    memcpy(&fa, ra->finfo, 16);
                    if (fa.fdFlags != 0x2100 ||
                        memcmp(ra->finfo + 10, finfo + 10, 6))
                        bad |= DROP_FINFO;
                }
            }
            /* What Expander's engine registers, in its order, and the
             * application's fork closed and the resource chain put back. */
            {
                static const struct { int icon; unsigned char it;
                                      OSType ft; long len; uint8_t b0; } want[] = {
                    { 0, 0, 0, 0, 0 },
                    { 1, 1, 0x4150504Cu, 256, 0xA0 },
                    { 1, 4, 0x4150504Cu, 64, 0xA2 },
                    { 1, 1, 0x54455854u, 256, 0xA1 },
                    { 1, 0xFF, 0x7061756Cu, 256, 'T' } };
                size_t w;
                if (gDTRegN != (int)(sizeof want / sizeof want[0]) || gRes ||
                    gCurRes != 1 || gWDOpen)
                    bad |= DROP_DTREG;
                else for (w = 0; w < sizeof want / sizeof want[0]; w++)
                    if (gDTReg[w].icon != want[w].icon ||
                        gDTReg[w].cr != 0x4D457874u ||
                        (!want[w].icon && strcmp(gDTReg[w].name, "App")) ||
                        (want[w].icon && (gDTReg[w].itype != want[w].it ||
                         gDTReg[w].ft != want[w].ft ||
                         gDTReg[w].len != want[w].len ||
                         gDTReg[w].first[0] != want[w].b0)))
                        bad |= DROP_DTREG;
            }
            {
                const char *top[3] = { "Bare", "Nofo", "Zero" };
                const uint16_t want[3] = { 0x0100, 0x0000, 0x0000 };
                int t;
                for (t = 0; t < 3; t++) {
                    CatRec *rt;
                    uint16_t ff = 0xFFFF;
                    snprintf(path, sizeof path, "%s/%s", dir, top[t]);
                    rt = cat_rec(path, 0);
                    if (rt) memcpy(&ff, rt->finfo + 8, 2);
                    if (!rt || ff != want[t]) bad |= DROP_FINFO;
                }
            }
            snprintf(path, sizeof path, "%s/Fold/Sub", dir);
            {
                CatRec *rs = cat_rec(path, 0);
                uint16_t ff = 0;
                /* the mock keeps the record in host order, as fi above */
                if (rs) memcpy(&ff, rs->finfo + 8, 2);
                if (!rs || ff != 0x2100) bad |= DROP_FINFO;
            }
            /* As the shell writes them: the source volume's comment id,
             * put-away folder and (a folder's) open chain cleared, the
             * rest — a file's fdUnused included — as the archive held. */
            if (memcmp(rd->fxinfo, dxinfo, 4) || memcmp(rd->fxinfo + 4, zero6, 4) ||
                memcmp(rd->fxinfo + 8, dxinfo + 8, 2) ||
                memcmp(rd->fxinfo + 10, zero6, 6) ||
                memcmp(rf->fxinfo, fxinfo, 10) ||
                memcmp(rf->fxinfo + 10, zero6, 6))
                bad |= DROP_FXINFO;
            if (rd->bk != 0xA0000003u || rf->bk != 0xA0000013u)
                bad |= DROP_BACKUP;
            if (!rf->locked || rp->locked)
                bad |= DROP_LOCK;
            if (rf->clen != (int)strlen(cmt) || memcmp(rf->comment, cmt, strlen(cmt)) ||
                rd->clen != (int)strlen(fcmt) || memcmp(rd->comment, fcmt, strlen(fcmt)) ||
                rp->clen)
                bad |= DROP_COMMENT;
            if (rd->cr != 0xA0000001u || rd->md != 0xA0000002u ||
                rf->cr != 0xA0000011u || rf->md != 0xA0000012u)
                bad |= DROP_DIRMD;
            fprintf(stderr, "meta [drop %s]: failing checks 0x%02x\n",
                    controls[k].what, bad);
            if (controls[k].bit == 0 ? bad != 0 : !(bad & (unsigned)controls[k].bit)) {
                fprintf(stderr, "meta [drop %s]: %s\n", controls[k].what,
                        controls[k].bit ? "the check PASSED without the write"
                                        : "FAILED");
                ok = 0;
            }
        }
        gDrop = 0;
        /* A bundle whose counts run past its handle — the archive's bytes,
         * so anything: the application is registered, nothing is read
         * outside the BNDL (ASan says so if it is), the fork is closed. */
        {
            static const uint8_t bad[] = { 'M','E','x','t', 0,0, 0,0,
                'F','R','E','F', 0,3, 0,0, 0,128 };   /* 4 pairs, 1 here */
            static uint8_t fork[4096];
            const MockRes res[] = { { 0x424E444Cu, 128, bad, sizeof bad } };
            MacSink sk2; UncEntryInfo info;
            char dir[600];
            unsigned flen = build_fork(fork, res, 1);
            snprintf(dir, sizeof dir, "%s/badbndl", base);
            mkdir(dir, 0755);
            snprintf(gOutDir, sizeof gOutDir, "%s", dir);
            snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
            gNumDirs = 1;
            memset(gCat, 0, sizeof gCat);
            RepReset();
            memset(&sk2, 0, sizeof sk2); sk2.vRefNum = 1; sk2.rootDirID = 0;
            memset(&info, 0, sizeof info);
            memcpy(info.name, "App", 3); info.name_len = 3;
            info.type = 0x4150504Cu; info.creator = 0x4D457874u;
            info.finder_flags = 0x2100;
            info.rsrc_size = flen;
            gDTRegN = 0;
            gWDMade = 0;
            if (sink_begin(&sk2, &info) == 0) {
                sink_write(&sk2, UNC_FORK_RSRC, fork, flen);
                sink_end(&sk2, UNC_OK);
            }
            /* the application, and the empty type list: no icon; and at
             * the top of the output, through no working directory */
            if (gDTRegN != 2 || gDTReg[0].icon || !gDTReg[1].icon ||
                gDTReg[1].itype != 0xFF || gRes || gCurRes != 1 || gWDOpen ||
                gWDMade) {
                fprintf(stderr, "meta [BNDL past its handle]: %d "
                        "registration(s)\n", gDTRegN);
                ok = 0;
            } else
                fprintf(stderr, "meta [BNDL past its handle]: the "
                        "application and an empty type list, nothing else, "
                        "no working directory\n");
        }
        /* No Desktop Manager on the volume — a System 6 disk: the comment
         * is not written, nothing else changes, and one line says so (the
         * maintainer, 2026-12-31; until then nothing did). */
        {
            MacSink sk2; UncEntryInfo info;
            char dir[600];
            snprintf(dir, sizeof dir, "%s/nodt", base);
            mkdir(dir, 0755);
            snprintf(gOutDir, sizeof gOutDir, "%s", dir);
            snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
            gNumDirs = 1;
            gHasDT = 0; gDTSetCalls = 0;
            RepReset();
            memset(&sk2, 0, sizeof sk2); sk2.vRefNum = 1; sk2.rootDirID = 0;
            memset(&info, 0, sizeof info);
            memcpy(info.name, "Doc", 3); info.name_len = 3;
            info.comment = (const uint8_t *)cmt;
            info.comment_len = (uint16_t)strlen(cmt);
            if (sink_begin(&sk2, &info) == 0) sink_end(&sk2, UNC_OK);
            if (gDTSetCalls || gRepN != 1 || sk2.errors ||
                strcmp(RepFirstLine(), "Doc" S_REP_CMT_LOST) != 0) {
                fprintf(stderr, "meta [no Desktop Manager]: %d SetComment "
                        "call(s), %d report line(s), %d error(s)\n",
                        gDTSetCalls, (int)gRepN, sk2.errors);
                ok = 0;
            } else
                fprintf(stderr, "meta [no Desktop Manager]: no comment "
                        "written, and the report says so\n");
            gHasDT = 1;
        }
        /* PBSetCatInfo refused, as GateKeeper 1.3 vetoes it: the file is
         * there and the report must say its Finder info was not set,
         * named, rather than end in "Extraction complete." alone
         * (DECISIONS.md 2026-10-21, *the guard that vetoes the Finder
         * info*). */
        {
            MacSink sk2; UncEntryInfo info;
            char dir[600];
            snprintf(dir, sizeof dir, "%s/veto", base);
            mkdir(dir, 0755);
            snprintf(gOutDir, sizeof gOutDir, "%s", dir);
            snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
            gNumDirs = 1;
            RepReset();
            gSetCatErr = paramErr;
            memset(&sk2, 0, sizeof sk2); sk2.vRefNum = 1; sk2.rootDirID = 0;
            memset(&info, 0, sizeof info);
            memcpy(info.name, "App", 3); info.name_len = 3;
            info.type = 0x4150504C;         /* 'APPL' */
            if (sink_begin(&sk2, &info) == 0) sink_end(&sk2, UNC_OK);
            gSetCatErr = 0;
            if (sk2.vetoed != 1) {
                fprintf(stderr, "meta [Finder info refused]: %d refusal(s) "
                        "counted, not 1\n", sk2.vetoed);
                ok = 0;
            }
            if (gRepN != 1 ||
                strcmp(RepFirstLine(),
                       "App" S_REP_FINFO_REFUSED) != 0) {
                fprintf(stderr, "meta [Finder info refused]: %d report "
                        "line(s), first \"%s\"\n", (int)gRepN,
                        gRepN ? RepFirstLine() : "");
                ok = 0;
            } else
                fprintf(stderr, "meta [Finder info refused]: \"%s\"\n",
                        RepFirstLine());
            /* Refused on every entry of a big archive, the lines must
             * leave the reserve alone: the one that says what to do
             * comes after them, and was dropped at 64 entries. */
            {
                int k;
                RepReset();
                gMockFree = 20L * 1024;   /* kMemReserveMax: no growth */
                gSetCatErr = paramErr;
                for (k = 0; k < 70; k++) {
                    memset(&sk2, 0, sizeof sk2);
                    sk2.vRefNum = 1; sk2.rootDirID = 0;
                    memset(&info, 0, sizeof info);
                    info.name[0] = 'a' + (k % 26); info.name[1] = 'a' + k / 26;
                    info.name_len = 2;
                    info.type = 0x4150504C;
                    if (sink_begin(&sk2, &info) == 0) sink_end(&sk2, UNC_OK);
                }
                gSetCatErr = 0;
                gMockFree = 3800L * 1024;
                if (!gRepMore) {
                    fprintf(stderr, "meta [Finder info refused]: 70 refusals "
                            "all fitted in %d B: the reserve is not tested\n",
                            (int)gRepTextCap);
                    ok = 0;
                }
                gMockFree = 20L * 1024;
                if (!RepNew(1)) {
                    fprintf(stderr, "meta [Finder info refused]: 70 refusals "
                            "took the reserve (%d lines)\n", (int)gRepN);
                    ok = 0;
                } else
                    fprintf(stderr, "meta [Finder info refused]: 70 refusals "
                            "leave the reserve, %d lines\n", (int)gRepN);
                gMockFree = 3800L * 1024;
                RepReset();
            }
        }
        /* A mail part nested past the MIME walk's depth fails as
         * UNC_ERR_NESTED, and the report names it with the engine's own
         * sentence after a colon, as every other failure. */
        {
            MacSink sk2; UncEntryInfo info;
            RepReset();
            memset(&sk2, 0, sizeof sk2); sk2.vRefNum = 1; sk2.rootDirID = 0;
            memset(&info, 0, sizeof info);
            memcpy(info.name, "part3", 5); info.name_len = 5;
            if (sink_begin(&sk2, &info) == 0) sink_end(&sk2, UNC_ERR_NESTED);
            if (gRepN != 1 ||
                strcmp(RepFirstLine(),
                       "part3: nested too deep to open") != 0) {
                fprintf(stderr, "meta [nested too deep]: %d report "
                        "line(s), first \"%s\"\n", (int)gRepN,
                        gRepN ? RepFirstLine() : "");
                ok = 0;
            } else
                fprintf(stderr, "meta [nested too deep]: \"%s\"\n",
                        RepFirstLine());
        }
        /* A comment the engine marks as UTF-8 (UNC_META_CMT_UTF8): the
         * Desktop Manager is handed it folded into MacRoman — e-acute,
         * u-umlaut and the copyright sign by their MacRoman bytes, a
         * character MacRoman lacks as '_' — and folded in the engine's
         * buffer, which macextract.h lets a host shorten. The same bytes
         * unmarked are the control: they must reach the Desktop Manager
         * as they are, or the check could not tell the fold happened. */
        {
            static const uint8_t u8[] = "Caf\xc3\xa9 M\xc3\xbcller \xc2\xa9 "
                                        "\xe6\x97\xa5\xf0\x9f\x98\x80";
            static const uint8_t mr[] = "Caf\x8e M\x9fller \xa9 __";
            int pass;
            for (pass = 0; pass < 2; pass++) {
                MacSink sk2; UncEntryInfo info;
                char dir[600], path[900];
                uint8_t buf[sizeof u8];
                CatRec *r;
                size_t want = pass ? sizeof u8 - 1 : sizeof mr - 1;
                const uint8_t *wb = pass ? u8 : mr;
                snprintf(dir, sizeof dir, "%s/utf8c%d", base, pass);
                mkdir(dir, 0755);
                snprintf(gOutDir, sizeof gOutDir, "%s", dir);
                snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
                gNumDirs = 1;
                memset(gCat, 0, sizeof gCat);
                RepReset();
                memset(&sk2, 0, sizeof sk2); sk2.vRefNum = 1; sk2.rootDirID = 0;
                memset(&info, 0, sizeof info);
                memcpy(info.name, "Doc", 3); info.name_len = 3;
                memcpy(buf, u8, sizeof u8 - 1);
                info.comment = buf;
                info.comment_len = (uint16_t)(sizeof u8 - 1);
                info.meta = pass ? 0 : UNC_META_CMT_UTF8;
                if (sink_begin(&sk2, &info) == 0) sink_end(&sk2, UNC_OK);
                snprintf(path, sizeof path, "%s/Doc", dir);
                r = cat_rec(path, 0);
                if (!r || r->clen != (int)want || memcmp(r->comment, wb, want)) {
                    fprintf(stderr, "meta [UTF-8 comment, %s]: the Desktop "
                            "Manager got %d byte(s), wanted %d\n",
                            pass ? "unmarked control" : "marked",
                            r ? r->clen : -1, (int)want);
                    ok = 0;
                } else
                    fprintf(stderr, "meta [UTF-8 comment, %s]: %d byte(s), "
                            "as wanted\n", pass ? "unmarked control"
                            : "marked, folded", (int)want);
            }
        }
        /* The Desktop Manager keeps 199 bytes of a comment (StampCat;
         * DECISIONS.md 2026-11-07, *the comment the Desktop Manager
         * cut*): a longer one is handed over cut to 199, and the report
         * says so; one the engine marks as cut (UNC_META_CMT_CUT) is
         * reported at any length. One that does not reach the disk is
         * reported whatever the reason: no Desktop Manager on the volume,
         * one that refuses, or none of it read (marked, and no bytes).
         * 199 bytes, an unmarked short comment and no comment at all are
         * the controls, which must say nothing. `line` is 1 for "comment
         * shortened", 2 for "could not be saved". This
         * mock keeps up to 255 bytes, so it sees what the shell hands
         * over, not what a Desktop Manager keeps. */
        {
            static const struct { int len, meta, dt, want, line; } cs[] = {
                { 255, 0, 1, 199, 1 },
                { 199, 0, 1, 199, 0 },
                {  40, UNC_META_CMT_UTF8 | UNC_META_CMT_CUT, 1, 40, 1 },
                {  40, UNC_META_CMT_UTF8, 1, 40, 0 },
                { 255, 0, 0, 0, 2 },
                {  40, 0, 0, 0, 2 },
                {  40, 0, 2, 0, 2 },
                {   0, UNC_META_CMT_CUT, 1, 0, 2 },
                {   0, UNC_META_CMT_CUT, 0, 0, 2 },
                {   0, 0, 0, 0, 0 },
                {   0, 0, 1, 0, 0 },
            };
            int i, hadDT = gHasDT;
            for (i = 0; i < (int)(sizeof cs / sizeof cs[0]); i++) {
                MacSink sk2; UncEntryInfo info;
                char dir[600], path[900];
                uint8_t buf[255];
                CatRec *r;
                int got, line;
                snprintf(dir, sizeof dir, "%s/cmtcut%d", base, i);
                mkdir(dir, 0755);
                snprintf(gOutDir, sizeof gOutDir, "%s", dir);
                snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
                gNumDirs = 1;
                memset(gCat, 0, sizeof gCat);
                RepReset();
                gHasDT = cs[i].dt;
                memset(&sk2, 0, sizeof sk2); sk2.vRefNum = 1; sk2.rootDirID = 0;
                memset(&info, 0, sizeof info);
                memcpy(info.name, "Doc", 3); info.name_len = 3;
                memset(buf, 'a', sizeof buf);
                info.comment = buf;
                info.comment_len = (uint16_t)cs[i].len;
                info.meta = (uint8_t)cs[i].meta;
                if (sink_begin(&sk2, &info) == 0) sink_end(&sk2, UNC_OK);
                snprintf(path, sizeof path, "%s/Doc", dir);
                r = cat_rec(path, 0);
                got = r ? r->clen : -1;
                line = gRepN != 1 ? 0
                       : strcmp(RepFirstLine(), "Doc" S_REP_CMT_CUT) == 0 ? 1
                       : strcmp(RepFirstLine(), "Doc" S_REP_CMT_LOST) == 0 ? 2
                       : -1;
                if (got != cs[i].want || line != cs[i].line ||
                    (int)gRepN != (cs[i].line != 0)) {
                    fprintf(stderr, "meta [comment cut, %d B, case %d]: the "
                            "Desktop Manager got %d byte(s), wanted %d; %d "
                            "report line(s), wanted %d (\"%.*s\")\n", cs[i].len,
                            i, got, cs[i].want, (int)gRepN, cs[i].line,
                            (int)strlen(RepFirstLine()),
                            gRepN ? RepFirstLine() : "");
                    ok = 0;
                } else
                    fprintf(stderr, "meta [comment cut, %d B, case %d]: %d "
                            "byte(s), %s\n", cs[i].len, i, got,
                            line ? RepFirstLine() : "no line");
            }
            gHasDT = hadDT;
        }
        fprintf(stderr, "meta: %s\n", ok ? "every field written, every "
                "control caught" : "FAILED");
        return ok ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "--zone") == 0) {
        /* The dates the engine marks as instants (UNC_META_*_UTC) are
         * moved into the machine's zone, and no other date is (ZoneShift;
         * DECISIONS.md 2026-10-17, *dates in the Macintosh's own zone*).
         * A folder with both dates marked, whose modification date is held
         * across a file written inside it; a file with a wall-clock
         * creation date and marked modification and backup dates; a file
         * with nothing marked. Run at three offsets, west, east and none,
         * each read back off the mock catalog. Then two controls, each of
         * which must FAIL: the shift expected where the mock machine has
         * no zone (the check sees a shift), and every date expected moved
         * (the check sees the dates that must not move). Cannot see: what
         * ReadLocation answers on a real Macintosh, which ZoneProbe asks
         * and this mock does not — that is the emulator run's
         * (tools/vmac/README.md, *Dates in the Macintosh's zone*). */
        static const struct { long run, want; int all; const char *what; }
            runs[] = {
            { -18000L, -18000L, 0, "west 5 h" },
            {   3600L,   3600L, 0, "east 1 h" },
            {      0L,      0L, 0, "no zone" },
            {      0L,   3600L, 0, "control: a shift wanted, none made" },
            {   3600L,   3600L, 1, "control: every date wanted moved" },
        };
        const char *base = argc >= 3 ? argv[2] : "/tmp/zone_out";
        size_t k;
        int ok = 1;
        for (k = 0; k < sizeof runs / sizeof runs[0]; k++) {
            MacSink sk2; UncEntryInfo info;
            char dir[600], path[900];
            CatRec *rd, *rf, *rw;
            uint32_t z = (uint32_t)runs[k].want;
            uint32_t zm = runs[k].all ? z : 0;     /* what an unmarked gets */
            int bad;
            snprintf(dir, sizeof dir, "%s/z%u", base, (unsigned)k);
            mkdir(base, 0755);
            mkdir(dir, 0755);
            snprintf(gOutDir, sizeof gOutDir, "%s", dir);
            snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
            gNumDirs = 1;
            memset(gCat, 0, sizeof gCat);
            RepReset();
            gMockZone = runs[k].run;
            gZone = kZoneUnread;            /* a new launch, as it were */
            memset(&sk2, 0, sizeof sk2); sk2.vRefNum = 1; sk2.rootDirID = 0;

            memset(&info, 0, sizeof info);
            memcpy(info.name, "Fold", 4); info.name_len = 4; info.is_dir = 1;
            info.create_date = 0xA0000001u; info.mod_date = 0xA0000002u;
            info.meta = UNC_META_CR_UTC | UNC_META_MD_UTC;
            sink_begin(&sk2, &info);

            memset(&info, 0, sizeof info);
            memcpy(info.name, "Fold/Doc", 8); info.name_len = 8;
            info.create_date = 0xA0000011u; info.mod_date = 0xA0000012u;
            info.backup_date = 0xA0000013u;
            info.meta = UNC_META_BACKUP | UNC_META_MD_UTC | UNC_META_BK_UTC;
            info.data_size = 5; info.rsrc_size = 0;
            if (sink_begin(&sk2, &info) == 0) {
                sink_write(&sk2, UNC_FORK_DATA, "hello", 5);
                sink_end(&sk2, UNC_OK);
            }

            memset(&info, 0, sizeof info);
            memcpy(info.name, "Fold/Wall", 9); info.name_len = 9;
            info.create_date = 0xA0000021u; info.mod_date = 0xA0000022u;
            info.backup_date = 0xA0000023u;
            info.meta = UNC_META_BACKUP;
            info.data_size = 0; info.rsrc_size = 0;
            if (sink_begin(&sk2, &info) == 0) sink_end(&sk2, UNC_OK);
            DirFlush(&sk2);
            IconFlush(&sk2);   /* as RunExtract does */

            snprintf(path, sizeof path, "%s/Fold", dir);
            rd = cat_rec(path, 0);
            snprintf(path, sizeof path, "%s/Fold/Doc", dir);
            rf = cat_rec(path, 0);
            snprintf(path, sizeof path, "%s/Fold/Wall", dir);
            rw = cat_rec(path, 0);
            bad = !rd || !rf || !rw ||
                  rd->cr != 0xA0000001u + z || rd->md != 0xA0000002u + z ||
                  rf->cr != 0xA0000011u + zm || rf->md != 0xA0000012u + z ||
                  rf->bk != 0xA0000013u + z ||
                  rw->cr != 0xA0000021u + zm || rw->md != 0xA0000022u + zm ||
                  rw->bk != 0xA0000023u + zm;
            fprintf(stderr, "zone [%s]: %s\n", runs[k].what,
                    bad ? "dates differ" : "dates as wanted");
            if (bad != (strncmp(runs[k].what, "control", 7) == 0)) {
                fprintf(stderr, "zone [%s]: %s\n", runs[k].what,
                        bad ? "FAILED" : "the check PASSED a wrong date");
                ok = 0;
            }
        }
        gMockZone = 0; gZone = kZoneUnread;
        fprintf(stderr, "zone: %s\n", ok ? "marked dates moved, wall clocks "
                "kept, both controls caught" : "FAILED");
        return ok ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "--dirdates") == 0) {
        /* The folder dates the one-entry cache keeps (DirHold, DirFlush),
         * in the three orders the review named:
         *   A   files written into a folder after one of its subfolders
         *       (A/x, A/B/y, A/z);
         *   Z   a folder entry that arrives after its files, as a zip can;
         *   F   a failed entry's delete inside a folder with a date.
         * Each folder's date must be the archive's after the run's flush.
         * The mock stamps a folder with "now" on every create or delete
         * inside it, as the File Manager does. Controls are scratch copies
         * of the shell with one mechanism removed (DECISIONS.md
         * 2026-10-17, *the date held once per folder*). */
        static const struct { const char *name; int dir; int fail;
                              uint32_t md; } seq[] = {
            { "A",       1, 0, 0xB0000001u },
            { "A/x",     0, 0, 0 },
            { "A/B",     1, 0, 0xB0000002u },
            { "A/B/y",   0, 0, 0 },
            { "A/z",     0, 0, 0 },
            { "F",       1, 0, 0xB0000004u },
            { "F/ok",    0, 0, 0 },
            { "F/bad",   0, 1, 0 },
            { "Z/p",     0, 0, 0 },
            { "Z/q",     0, 0, 0 },
            { "Z",       1, 0, 0xB0000003u },
        };
        static const struct { const char *path; uint32_t md; char tag; }
            want[] = { { "A", 0xB0000001u, 'A' }, { "A/B", 0xB0000002u, 'A' },
                       { "F", 0xB0000004u, 'F' }, { "Z", 0xB0000003u, 'Z' } };
        MacSink sk2; UncEntryInfo info;
        char dir[600], path[900];
        size_t k;
        int ok = 1;
        snprintf(dir, sizeof dir, "%s", argc >= 3 ? argv[2] : "/tmp/dirdates");
        mkdir(dir, 0755);
        snprintf(gOutDir, sizeof gOutDir, "%s", dir);
        snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
        gNumDirs = 1;
        memset(gCat, 0, sizeof gCat);
        RepReset();
        memset(&sk2, 0, sizeof sk2); sk2.vRefNum = 1; sk2.rootDirID = 0;
        for (k = 0; k < sizeof seq / sizeof seq[0]; k++) {
            memset(&info, 0, sizeof info);
            info.name_len = (uint16_t)strlen(seq[k].name);
            memcpy(info.name, seq[k].name, info.name_len);
            info.is_dir = (uint8_t)seq[k].dir;
            info.create_date = seq[k].md ? seq[k].md - 0x100u : 0;
            info.mod_date = seq[k].md;
            info.data_size = 0; info.rsrc_size = 0;
            if (sink_begin(&sk2, &info) == 0)
                sink_end(&sk2, seq[k].fail ? UNC_ERR_CRC : UNC_OK);
        }
        DirFlush(&sk2);                      /* as RunExtract does */
        IconFlush(&sk2);   /* as RunExtract does */
        for (k = 0; k < sizeof want / sizeof want[0]; k++) {
            CatRec *r;
            snprintf(path, sizeof path, "%s/%s", dir, want[k].path);
            r = cat_rec(path, 0);
            if (!r || r->md != want[k].md) {
                fprintf(stderr, "dirdates [%c]: %s has %08lx, wanted %08lx\n",
                        want[k].tag, want[k].path,
                        r ? (unsigned long)r->md : 0ul,
                        (unsigned long)want[k].md);
                ok = 0;
            }
        }
        snprintf(path, sizeof path, "%s/F/bad", dir);
        if (access(path, F_OK) == 0) {
            fprintf(stderr, "dirdates [F]: the failed entry was not deleted\n");
            ok = 0;
        }
        fprintf(stderr, "dirdates: %s\n", ok ? "every folder kept its date"
                                             : "FAILED");
        return ok ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "--utf8") == 0) {
        /* The fold a UTF-8 name goes through before it can be an HFS
         * name (Utf8ToMacRoman in mac/macextract_mac.c).
         *
         * Driven through sink_begin directly, the way --cancel is,
         * because the only format that sets `name_utf8` is StuffIt 5
         * and nothing here writes one: a synthetic archive would have
         * to be invented, and what is under test is the SHELL. That
         * the engine sets the flag at all is what the differential
         * suite grades, over the corpus's own StuffIt 5 archives.
         *
         * Every name is written as escapes so this file stays ASCII.
         * What each one is: see tools/run_macnames.py, which asserts
         * on the files and on the report lines printed below. */
        static const struct { const char *name; int utf8; } cases[] = {
            /* U+0192 'f with hook' — MacRoman 0xC4, the folder mark a
             * Mac user types. Folds, and loses nothing. */
            { "Cool Tools \xc6\x92/Cool Tools doc",              1 },
            /* Three Japanese characters MacRoman has no byte for. */
            { "\xe8\xaa\xad\xe3\x82\x93\xe3\x81\xa7.rtf", 1 },
            /* A folder that loses characters, holding a file that does
             * not: one line, about the folder. */
            { "\xe3\x81\x82\xe3\x81\x84/plain",              1 },
            /* 16 x U+00E9: 32 bytes of UTF-8, 16 of MacRoman, so the
             * 31-character cut must happen AFTER the fold. */
            { "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"
              "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9"
              "\xc3\xa9\xc3\xa9\xc3\xa9\xc3\xa9",          1 },
            /* Another unwritable character: same disk name as case 2's
             * sibling below, so the collision numbering acts. */
            { "\xe3\x81\x82.txt",                               1 },
            { "\xe3\x81\x84.txt",                               1 },
            /* The same bytes with the flag CLEAR — StuffIt classic —
             * pass through untouched. */
            { "\xc6\x92 classic",                                0 }
        };
        size_t c;
        snprintf(gOutDir, sizeof gOutDir, "%s",
                 argc >= 3 ? argv[2] : "/tmp/utf8_out");
        mkdir(gOutDir, 0755);
        snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
        RepReset();
        for (c = 0; c < sizeof cases / sizeof cases[0]; c++) {
            MacSink s; UncEntryInfo info;
            memset(&s, 0, sizeof s); s.vRefNum = 1; s.rootDirID = 0;
            memset(&info, 0, sizeof info);
            info.name_len = (uint16_t)strlen(cases[c].name);
            memcpy(info.name, cases[c].name, info.name_len);
            info.name_utf8 = (uint8_t)cases[c].utf8;
            info.data_size = 0; info.rsrc_size = 0; info.is_dir = 0;
            if (sink_begin(&s, &info) == 0) sink_end(&s, UNC_OK);
        }
        {
            long i;
            int n;
            for (i = 0; i < gRepN; i++) {
                const char *l = RepLineAt(i, &n);
                fprintf(stderr, "report: %.*s\n", n, l);
            }
        }
        return 0;
    }
    if (argc >= 2 && strcmp(argv[1], "--ioerr") == 0) {
        /* fio_read, the shell's archive reader, against a File Manager
         * that fails: <0 for an error with nothing read (UncIO's contract,
         * include/macextract.h), a short count for eofErr or for an error
         * after some bytes arrived. Then a whole run whose reads start
         * failing part way, which must end on the I/O error and not on
         * "archive incomplete": until 2026-11-07 fio_read answered every
         * failure as end of file. */
        static const struct {
            const char *what; OSErr fpos, rd; long cnt; int32_t want;
        } cases[] = {
            { "clean read",               0,     0,      0,   512 },
            { "SetFPos fails",            ioErr, 0,      0,   -1  },
            { "FSRead fails, 0 bytes",    0,     ioErr,  0,   -1  },
            { "FSRead eofErr, 100 bytes", 0,     eofErr, 100, 100 },
            { "FSRead eofErr, 0 bytes",   0,     eofErr, 0,   0   },
            { "FSRead fails, 100 bytes",  0,     ioErr,  100, 100 },
        };
        static uint8_t buf[512];
        FileIO f;
        size_t c;
        int ok = 1, i, sawIO = 0, sawTrunc = 0;
        if (argc < 4) { fprintf(stderr, "usage: --ioerr <archive> <outdir>\n"); return 2; }
        srcfd = open(argv[2], O_RDONLY);
        if (srcfd < 0) { perror("open source"); return 1; }
        fstat(srcfd, &st);
        f.refNum = (short)alloc_slot(srcfd);
        f.size = (uint32_t)st.st_size;
        for (c = 0; c < sizeof cases / sizeof cases[0]; c++) {
            int32_t got;
            f.pos = 0;
            gFailFPos = cases[c].fpos; gFailRead = cases[c].rd;
            gFailCnt = cases[c].cnt; gReadsOk = 0;
            got = fio_read(&f, buf, (int32_t)sizeof buf);
            gFailFPos = gFailRead = 0;
            fprintf(stderr, "ioerr [%s]: %ld, wanted %s%ld\n", cases[c].what,
                    (long)got, cases[c].want < 0 ? "<0, " : "",
                    (long)cases[c].want);
            if (cases[c].want < 0 ? got >= 0 : got != cases[c].want) ok = 0;
            if (f.pos != (uint32_t)(got > 0 ? got : 0)) {
                fprintf(stderr, "ioerr [%s]: position %lu after %ld\n",
                        cases[c].what, (unsigned long)f.pos, (long)got);
                ok = 0;
            }
        }
        snprintf(gOutDir, sizeof gOutDir, "%s", argv[3]);
        mkdir(gOutDir, 0755);
        snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);
        f.pos = 0;
        io.ctx = &f; io.read = fio_read; io.seek = fio_seek;
        io.tell = fio_tell; io.size = fio_size;
        ma.budget = ma.initial = ma.lowmark = 4L * 1024 * 1024;
        ma.taken = 1;
        al.ctx = &ma; al.alloc = mal_alloc; al.free = mal_free;
        memset(&sink, 0, sizeof sink);
        sink.vRefNum = 1; sink.rootDirID = 0;
        memset(&sk, 0, sizeof sk);
        sk.ctx = &sink; sk.begin_entry = sink_begin;
        sk.write = sink_write; sk.end_entry = sink_end;
        memset(&opt, 0, sizeof opt);
        gFailRead = ioErr; gFailCnt = 0; gReadsOk = 3;
        ret = unc_extract(&io, &sk, &al, NULL, &opt);
        gFailRead = 0;
        DirFlush(&sink);
        IconFlush(&sink);
        for (i = 0; i < gRepN; i++) {
            int n;
            const char *l = RepLineAt(i, &n);
            fprintf(stderr, "ioerr report: %.*s\n", n, l);
            if (memmem(l, (size_t)n, S_REP_IO, strlen(S_REP_IO))) sawIO = 1;
            if (memmem(l, (size_t)n, S_REP_TRUNCATED,
                       strlen(S_REP_TRUNCATED))) sawTrunc = 1;
        }
        fprintf(stderr, "ioerr run: unc_extract -> %d (%s), entries=%d\n",
                ret, unc_strerror(ret), sink.entries);
        if (!(ret == UNC_ERR_IO || sawIO) || sawTrunc || ret == UNC_ERR_TRUNCATED)
            ok = 0;
        fprintf(stderr, "ioerr: %s\n", ok ? "ok" : "FAILED");
        return ok ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "--shortfall") == 0) {
        /* The number the low-memory alert quotes.
         *
         * mal_alloc records the LARGEST amount by which a request exceeded
         * the remaining budget, and the Mac shell turns that into "Needs
         * NNNK more memory" — the one thing a user can act on. The alert
         * itself is UI and is not compiled here, but the arithmetic behind
         * it is, and it is the half that can silently go wrong.
         *
         * Deliberately exact rather than "greater than zero": a shortfall
         * that is merely non-zero would still pass if the sign, the +16
         * header or the choice of largest-so-far were wrong. */
        MacAlloc a;
        long want = 100000L;
        int ok = 1;
        a.budget = a.initial = 40000L;
        a.lowmark = a.budget;
        a.taken = 1;      /* an imposed budget: see mal_take_budget */
        gShortBy = 0;
        if (mal_alloc(&a, (uint32_t)want) != NULL) {
            fprintf(stderr, "shortfall: the over-budget request was ALLOWED\n");
            ok = 0;
        }
        if (gShortBy != want + 16 - 40000L) {
            fprintf(stderr, "shortfall: got %ld, wanted %ld\n",
                    gShortBy, want + 16 - 40000L);
            ok = 0;
        }
        /* A second, smaller shortfall must not displace the larger one. */
        if (mal_alloc(&a, (uint32_t)50000L) == NULL && gShortBy != want + 16 - 40000L) {
            fprintf(stderr, "shortfall: a smaller refusal overwrote the largest\n");
            ok = 0;
        }
        fprintf(stderr, "shortfall: %ld bytes reported for a %ld request "
                        "against a %ld budget\n", gShortBy, want, 40000L);
        return ok ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "--allocwrap") == 0) {
        /* A request within 16 bytes of 2 GB or more. With a 32-bit long,
         * which is the Macintosh's and this file's under qemu-m68k,
         * `(long)size + 16` went negative from 0x7FFFFFF0 and passed the
         * budget test, and from 0xFFFFFFF0 it wrapped to a few bytes that
         * NewPtr granted. Each must be refused by the BUDGET — never reach
         * NewPtr — and record no shortfall: no memory size covers it.
         * Natively a long is 64 bits: the old test refused all four there
         * but recorded a shortfall of 2 GB and more, which is all this lane
         * can fail on; the grants show only under qemu-m68k (DECISIONS.md
         * 2026-11-07, *the request a signed long could not hold*). */
        static const uint32_t big[] = { 0x7FFFFFF0UL, 0x80000000UL,
                                        0xFFFFFFF0UL, 0xFFFFFFFFUL };
        MacAlloc a;
        unsigned k;
        int ok = 1;
        a.budget = a.initial = 40000L;
        a.lowmark = a.budget;
        a.taken = 1;
        for (k = 0; k < sizeof big / sizeof big[0]; k++) {
            void *p;
            gShortBy = 0;
            gShortPiece = 0;
            p = mal_alloc(&a, big[k]);
            if (p != NULL || gShortPiece || a.budget != 40000L || gShortBy) {
                fprintf(stderr, "allocwrap: %#lx was %s, budget %ld, "
                        "shortfall %ld\n", (unsigned long)big[k],
                        p ? "GRANTED" : gShortPiece ? "passed to NewPtr"
                                                    : "refused",
                        a.budget, gShortBy);
                ok = 0;
            }
        }
        /* The control: the test above must not refuse everything. */
        {
            void *p = mal_alloc(&a, 1000);
            if (p == NULL || a.budget != 40000L - 1016) {
                fprintf(stderr, "allocwrap: a 1,000-byte request failed\n");
                ok = 0;
            }
            if (p) mal_free(&a, p);
        }
        fprintf(stderr, "allocwrap: %s\n", ok ? "all four refused" : "FAILED");
        return ok ? 0 : 1;
    }
    if (argc >= 2 && strcmp(argv[1], "--eta") == 0) {
        /* The time left must not go back up on a run whose rate never
         * changes. Replays an extraction exactly linear in time at the
         * engine's real cadence: done moves in UNC_PROGRESS_STEP and the
         * dialog reads it at most every 6 ticks, through ProgressReading
         * and ProgressShown as prog_tick does. Run on qemu-m68k too, where
         * a long is the target's 32 bits. Graded on what the window SHOWS,
         * any rise at all: the percentage-based formula this replaced
         * rose by up to 65 minutes here (DECISIONS.md 2026-10-16, *the
         * estimate that went back up*), and with a 1 KB step and no hold
         * the shown minute rose 547 times in the 4-hour 400 MB case
         * (2026-11-06, *the step a click waits for*). Cannot see a rate
         * that really changes, where a rise is the right answer. */
        static const long mins[] = { 2, 16, 60, 240 };
        static const uint32_t totals[] = { 40000UL, 3000000UL, 40000000UL,
                                           400000000UL };
        int ok = 1;
        unsigned i, j;
        for (i = 0; i < sizeof mins / sizeof mins[0]; i++)
            for (j = 0; j < sizeof totals / sizeof totals[0]; j++) {
                long ticks = mins[i] * 3600L, lastNow = -6;
                long rises = 0, worst = 0, shownRem = -1;
                short shownPct = -1;
                uint32_t total = totals[j], done;
                for (done = UNC_PROGRESS_STEP; done <= total;
                     done += UNC_PROGRESS_STEP) {
                    long now = (long)((long long)ticks * done / total);
                    long rem;
                    short pct;
                    if (now - lastNow < 6) continue;
                    lastNow = now;
                    pct = ProgressReading(now, done, total, &rem);
                    rem = ProgressShown(rem, pct, shownPct, shownRem);
                    if (rem >= 0 && shownRem >= 0 && rem > shownRem) {
                        rises++;
                        if (rem - shownRem > worst) worst = rem - shownRem;
                    }
                    shownPct = pct;
                    shownRem = rem;
                }
                if (rises) {
                    fprintf(stderr, "eta: %ld min, %lu bytes: the time left "
                            "went up %ld times, by up to %ld s\n", mins[i],
                            (unsigned long)total, rises, worst);
                    ok = 0;
                }
            }
        fprintf(stderr, "eta: %s\n", ok ? "never goes up on a linear run"
                                        : "FAILED");
        return ok ? 0 : 1;
    }
    if (argc < 3) { fprintf(stderr, "usage: %s <archive> <outdir>\n", argv[0]); return 2; }
#ifdef UNC_AT_OVERLAY
    if (ovlbox_load_manifest(getenv("OVLBOX_IMAGES")) <= 0) {
        fprintf(stderr, "overlay lane: no images registered — $OVLBOX_IMAGES "
                        "is %s\n", getenv("OVLBOX_IMAGES") ? getenv("OVLBOX_IMAGES")
                                                           : "unset");
        return 2;
    }
    /* $OVLBOX_PIECES: no room for the bundle but a heap of that many bytes,
     * and each image read out of the file as the archive wants it. */
    if (getenv("OVLBOX_PIECES")) {
        ovlbox_no_room = 2;
        ovlbox_free = atol(getenv("OVLBOX_PIECES"));
        ovlbox_above = 1L << 20;
    }
    ovl_preload();
    { extern int ovl_back(int);
      if (!ovl_back(1)) { fprintf(stderr, "overlay lane: no sniffer\n"); return 2; } }
#endif
    if (getenv("UNC_MOCK_FORK_MAX"))
        gForkMax = atol(getenv("UNC_MOCK_FORK_MAX"));
    snprintf(gOutDir, sizeof gOutDir, "%s", argv[2]);
    mkdir(gOutDir, 0755);
    snprintf(gDirs[0], sizeof gDirs[0], "%s", gOutDir);   /* dir id 0 */

    srcfd = open(argv[1], O_RDONLY);
    if (srcfd < 0) { perror("open source"); return 1; }
    fstat(srcfd, &st);
    srcslot = alloc_slot(srcfd);
    fio.refNum = (short)srcslot;
    fio.size = (uint32_t)st.st_size;
    fio.pos = 0;

    /* Default: the file-backed fio_* IO RunExtract and seg_need use. Until
     * 2026-11-07 this lane read through mio_*, which nothing in the
     * application calls. If argv[3]=="ram", exercise the RAM-slurp + xio_*
     * path of an UNC_MAC_SLURP_ARCHIVE build instead. */
    {
        static MemIO mem;   /* static so it stays valid through the call */
        if (argc >= 4 && strcmp(argv[3], "ram") == 0) {
            Ptr abuf = NewPtr((long)st.st_size);
            long remaining = (long)st.st_size, off = 0;
            long c;
            while (remaining > 0) {
                c = remaining;
                if (FSRead(fio.refNum, &c, abuf + off) != noErr && c <= 0) break;
                off += c; remaining -= c;
            }
            mem.data = (const uint8_t *)abuf;
            mem.size = (uint32_t)st.st_size;
            mem.pos = 0;
            io.ctx = &mem; io.read = xio_read; io.seek = xio_seek;
            io.tell = xio_tell; io.size = xio_size;
        } else {
            io.ctx = &fio; io.read = fio_read; io.seek = fio_seek;
            io.tell = fio_tell; io.size = fio_size;
        }
    }

    /* The same rule the shell uses: a quarter of free, clamped. See the
     * kMemReserve comment in mac/macextract_mac.c for why it is not a
     * constant any more. */
    {
        long reserve = FreeMem() / 4;
        if (reserve > kMemReserveMax) reserve = kMemReserveMax;
        if (reserve < kMemReserveMin) reserve = kMemReserveMin;
        ma.budget = FreeMem() - reserve;
        ma.initial = ma.budget;
        ma.lowmark = ma.budget;
        /* This test imposes its own budget, so mal_alloc must not go and take
         * one at the first allocation (mal_take_budget). */
        ma.taken = 1;
    }
    al.ctx = &ma; al.alloc = mal_alloc; al.free = mal_free;

    memset(&sink, 0, sizeof sink);
    sink.vRefNum = 1; sink.rootDirID = 0;
    sk.ctx = &sink; sk.begin_entry = sink_begin;
    sk.write = sink_write; sk.end_entry = sink_end;
    /* The Mac shell's own comment writer, mock Toolbox and all: an
     * archive comment lands as a "Comments" file in the destination
     * folder, and tools/check_mac_sink.py compares it with what the
     * oracle read out of the same archive. */
    sk.comment = sink_comment;

    memset(&opt, 0, sizeof opt);
    opt.script = getenv("UNC_SINK_SCRIPT") ? (uint8_t)atoi(getenv("UNC_SINK_SCRIPT"))
                                           : UNC_SCRIPT_ROMAN;
    /* $MACSINK_PASSWORD answers every ask (an encrypted archive from
     * tools/synth_crypt.py: tests/run_overlay_host.sh, the ciphers' images). */
    if (getenv("MACSINK_PASSWORD")) {
        opt.password = (const uint8_t *)getenv("MACSINK_PASSWORD");
        opt.password_len = (uint16_t)strlen(getenv("MACSINK_PASSWORD"));
    }

#ifdef UNC_AT_OVERLAY
    /* The two calls mac/macextract_mac.c makes, in its order: preload while
     * the boot disk is certainly in, then release what the sniffed format
     * cannot want, before the engine's first allocation. An overlay build that
     * skipped the release would pass every byte-exactness test and lose the
     * whole mechanism, which is what happened on the branch for a week
     * (DECISIONS.md 2026-09-25, *the flush nobody wrote*). */
    gSniffed = unc_sniff(&io);
    ovl_release_if_unwanted(gSniffed, &io);
    fprintf(stderr, "overlay: %ld read(s), %ld flush(es) so far\n",
            ovlbox_reads, ovlbox_flushes);
    ret = unc_extract_as(gSniffed, &io, &sk, &al, NULL, &opt);
#else
    ret = unc_extract(&io, &sk, &al, NULL, &opt);
#endif
    DirFlush(&sink);                     /* as RunExtract does */
    IconFlush(&sink);   /* as RunExtract does */
    fprintf(stderr, "unc_extract -> %d, entries=%d errors=%d\n",
            ret, sink.entries, sink.errors);
    /* The run report, exactly as the Macintosh box would list it: what
     * this shell renamed and what failed per entry. The box itself
     * cannot be tested here — its lines can, and they are the half that
     * says something wrong (tools/run_macnames.py). */
    {
        long i;
        int n;
        for (i = 0; i < gRepN; i++) {
            const char *l = RepLineAt(i, &n);
            fprintf(stderr, "report: %.*s\n", n, l);
        }
        if (gRepMore)
            fprintf(stderr, "report-more: %ld\n", gRepMore);
    }
    return ret == UNC_OK && sink.errors == 0 ? 0 : 1;
}
