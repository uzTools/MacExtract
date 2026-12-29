/* ovlbox.c — a Memory Manager and a Resource Manager the overlay loaders can
 * run against off the Macintosh.
 *
 * WHY THIS EXISTS. The application ships fifteen 'OVLY' images and until
 * 2026-09-26 no automated test reached one: the images exist only in a
 * Retro68 build, so every Linux suite exercises the decoders as ordinary
 * linked code, and whether an image is found, relocated, kept, released or
 * re-read was answered by emulator tiers, by hand, at minutes per fixture
 * (DECISIONS.md 2026-09-26, *the loader that could be run after all*). Three
 * defects have lived there.
 *
 * So the real loaders — mac/ovl_load_eager.c, mac/ovl_load_lazy.c,
 * mac/ovl_reloc.c, mac/ovl_shim.c, unmodified — are compiled against the stub
 * Toolbox headers beside this file and run here.
 *
 * WHAT THIS MOCK DOES THAT A MACINTOSH DOES NOT, deliberately:
 *
 *   - every unlocked block MOVES on every allocation. The Memory Manager
 *     compacts only when it has to, so a loader that dereferences an unlocked
 *     handle works there most of the time and fails on a full heap;
 *   - every block gets a GUARD PAGE immediately after its last byte, so a
 *     relocation offset or a copy past the image end faults at the write
 *     rather than corrupting a neighbour. The trailer's own guard
 *     (`off + 4 > table`) is what this is aimed at;
 *   - a released resource is really gone, and the next GetResource is COUNTED
 *     as a fresh read. That count is how the two lifetimes are told apart.
 *
 * WHAT IT CANNOT SEE, and the reason the emulator tiers stay:
 *
 *   - no instruction cache, on either host. The flush is counted, never
 *     needed. MANUAL_TESTS.md is the only instrument for whether it works;
 *   - no Resource Manager, so a real GetResource's purging, its resource map
 *     and the file it reads from are all absent;
 *   - no FRAGMENTATION model. The mock always finds room; a Macintosh's
 *     "Memory is too broken up" is tools/run_tiers.py's blind spot too.
 *     So the reload's ReserveMem is checked for being ASKED, with the
 *     bundle's size, and what it does to the heap only on the Macintosh
 *     (tools/vmac/relaunch.py with -D UNC_AT_HEAPLOG);
 *   - not the Retro68 toolchain's code generation. The images here are built
 *     by m68k-linux-gnu-gcc from the same sources with the same flags, which
 *     is the same COMPILER FAMILY and not the same compiler;
 *   - nothing about the interface: no alert, no grid, no report.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>

#include "ovlbox.h"
#include "toolbox/OSUtils.h"
#include "toolbox/Files.h"
#include "toolbox/Dialogs.h"

long ovlbox_reads, ovlbox_flushes, ovlbox_moves, ovlbox_handles;
Zone ovlbox_zone;
long ovlbox_reserves, ovlbox_reserved;

static int gShuffle = 1;
static int gFlushRoute = 1;
static short gROM85 = 1;          /* >0: a 128K ROM, so a trap can exist */

#define MAX_BLK   64
#define MAX_RES   64

/* One mapping per block, with the block's last byte flush against a guard
 * page. `cell` is the master pointer; a Handle is its address, which is why
 * these live in a static array and are never moved themselves. */
typedef struct Blk {
    Ptr    cell;
    void  *map;
    size_t maplen;
    Size   size, cap;             /* cap: what it can grow to in place */
    int    inuse, locked;
    short  resid;                 /* -1 if not a resource */
} Blk;

static Blk gBlk[MAX_BLK];
static long gLive, gPeak;

typedef struct Res {
    short  id;
    void  *bytes;
    size_t len;
    Blk   *open;                  /* the handle this resource is loaded in */
    int    used;
} Res;

static Res gRes[MAX_RES];

static size_t pagesize(void)
{
    static size_t ps;
    if (!ps) ps = (size_t)sysconf(_SC_PAGESIZE);
    return ps;
}

/* PROT_EXEC because an image IS code: the m68k lane calls its entry point
 * through the handle, exactly as the application does. */
static void *map_block(size_t size, size_t *maplen_out, void **data_out)
{
    size_t ps = pagesize();
    size_t body = ((size + ps - 1) / ps) * ps;
    size_t maplen = body + ps;
    void *m = mmap(NULL, maplen, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (m == MAP_FAILED) return NULL;
    if (mprotect((char *)m + body, ps, PROT_NONE) != 0) {
        munmap(m, maplen);
        return NULL;
    }
    *maplen_out = maplen;
    *data_out = (char *)m + body - size;   /* last byte abuts the guard */
    return m;
}

/* Move every unlocked block. Called from each allocation, which is where a
 * Macintosh would compact. */
static void shuffle(void)
{
    int i;
    if (!gShuffle) return;
    for (i = 0; i < MAX_BLK; i++) {
        Blk *b = &gBlk[i];
        void *m, *data;
        size_t maplen;
        if (!b->inuse || b->locked) continue;
        m = map_block((size_t)b->size, &maplen, &data);
        if (m == NULL) continue;          /* out of room: leave it be */
        b->cap = b->size;
        memcpy(data, b->cell, (size_t)b->size);
        munmap(b->map, b->maplen);
        b->map = m; b->maplen = maplen; b->cell = (Ptr)data;
        ovlbox_moves++;
    }
}

static Blk *blk_new(Size n, Size cap, short resid)
{
    int i;
    shuffle();
    for (i = 0; i < MAX_BLK; i++) {
        Blk *b = &gBlk[i];
        void *m, *data;
        size_t maplen;
        if (b->inuse) continue;
        m = map_block((size_t)cap, &maplen, &data);
        if (m == NULL) return NULL;
        b->cap = cap;
        b->map = m; b->maplen = maplen; b->cell = (Ptr)data;
        b->size = n; b->inuse = 1; b->locked = 0; b->resid = resid;
        gLive += (long)n;
        if (gLive > gPeak) gPeak = gLive;
        ovlbox_handles++;
        return b;
    }
    return NULL;
}

static Blk *blk_of(Handle h)
{
    int i;
    for (i = 0; i < MAX_BLK; i++)
        if (gBlk[i].inuse && (Handle)&gBlk[i].cell == h) return &gBlk[i];
    return NULL;
}

static void blk_free(Blk *b)
{
    int i;
    if (b == NULL || !b->inuse) return;
    for (i = 0; i < MAX_RES; i++)
        if (gRes[i].used && gRes[i].open == b) gRes[i].open = NULL;
    munmap(b->map, b->maplen);
    gLive -= (long)b->size;
    ovlbox_handles--;
    memset(b, 0, sizeof *b);
}

/* ---- Memory Manager ------------------------------------------------- */

long ovlbox_above, ovlbox_free = 1L << 20;
long ovlbox_freemem(void) { return ovlbox_free > gLive ? ovlbox_free - gLive : 0; }
Handle NewHandle(Size n)
{
    Blk *b = blk_new(n, n + (Size)ovlbox_above, -1);
    return b ? (Handle)&b->cell : NULL;
}

void DisposeHandle(Handle h) { blk_free(blk_of(h)); }

/* Nothing free to lend: the shell's archive cache (fio_read) never forms
 * here, and the overlay lanes see the reads they always did. */
long MaxBlock(void) { return 0; }

Size GetHandleSize(Handle h)
{
    Blk *b = blk_of(h);
    return b ? b->size : 0;
}

/* In place, as a Macintosh does with a locked block: shrunk, the bytes cut off
 * are overwritten, so a kept image that was not moved below the cut is garbage
 * here; grown, only as far as the block once reached or ovlbox_above lets it. */
void SetHandleSize(Handle h, Size n)
{
    Blk *b = blk_of(h);
    if (b == NULL || n > b->cap) return;     /* said nowhere, as on a 64K ROM */
    if (n > b->size && (long)(n - b->size) > ovlbox_freemem()) return;
    if (n > b->size) { gLive += (long)(n - b->size); b->size = n; return; }
    memset(b->cell + n, 0xA5, (size_t)(b->size - n));
    gLive -= (long)(b->size - n);
    b->size = n;
}

void HLock(Handle h)   { Blk *b = blk_of(h); if (b) b->locked = 1; }
void HUnlock(Handle h) { Blk *b = blk_of(h); if (b) b->locked = 0; }
signed char HGetState(Handle h)
{
    Blk *b = blk_of(h);
    return (signed char)(b && b->locked ? 0x80 : 0);
}
void HNoPurge(Handle h) { (void)h; }
void HPurge(Handle h) { (void)h; }
short HomeResFile(Handle h) { (void)h; return OVLBOX_APP_REF; }

/* A Macintosh moves the block as high in the heap as it can; what matters to
 * a loader is that it MOVES, and that it must not be locked when it does.
 * A locked block is left where it is here, exactly as there. */
void MoveHHi(Handle h)
{
    Blk *b = blk_of(h);
    void *m, *data;
    size_t maplen;
    if (b == NULL || b->locked) return;
    m = map_block((size_t)b->size, &maplen, &data);
    if (m == NULL) return;
    b->cap = b->size;
    memcpy(data, b->cell, (size_t)b->size);
    munmap(b->map, b->maplen);
    b->map = m; b->maplen = maplen; b->cell = (Ptr)data;
    ovlbox_moves++;
}

OSErr MemError(void) { return 0; }

/* Where a block lands is not modelled here — a mapping per block has no
 * "low" — so this records the ask, and the test checks the loader asked for
 * the bundle's size before reading it again. What the reservation DOES is
 * measured on the Macintosh (DECISIONS.md 2026-10-12, *the reload that the
 * list needs*). */
void ReserveMem(Size n) { ovlbox_reserves++; ovlbox_reserved = (long)n; }

/* The loader's one alert (Dialogs.h); counted, never shown. */
long ovlbox_alerts;
short StopAlert(short alertID, void *filterProc)
{
    (void)alertID; (void)filterProc;
    ovlbox_alerts++;
    return 1;
}

/* ---- Resource Manager ----------------------------------------------- */

int ovlbox_add_resource(short id, const void *bytes, size_t len)
{
    int i;
    for (i = 0; i < MAX_RES; i++) {
        if (gRes[i].used) continue;
        gRes[i].bytes = malloc(len ? len : 1);
        if (gRes[i].bytes == NULL) return 0;
        memcpy(gRes[i].bytes, bytes, len);
        gRes[i].len = len; gRes[i].id = id; gRes[i].used = 1;
        gRes[i].open = NULL;
        return 1;
    }
    return 0;
}

/* The images a build just wrote, by resource id. The manifest is written by
 * the harness from tools/overlay/images.py's inventory, which is read out of
 * mac/CMakeLists.txt — so what is registered here is what the Macintosh
 * loads, and a fifteenth image cannot appear in the build and be missing
 * from this lane without images.py failing first. */
int ovlbox_load_manifest(const char *path)
{
    char line[1024];
    FILE *f;
    int n = 0;
    if (path == NULL || *path == 0) return -1;
    f = fopen(path, "r");
    if (f == NULL) return -1;
    while (fgets(line, sizeof line, f) != NULL) {
        char file[900];
        int id;
        FILE *g;
        long len;
        void *buf;
        if (sscanf(line, "%d %899s", &id, file) != 2) continue;
        g = fopen(file, "rb");
        if (g == NULL) { fclose(f); return -1; }
        fseek(g, 0, SEEK_END);
        len = ftell(g);
        fseek(g, 0, SEEK_SET);
        buf = malloc((size_t)(len ? len : 1));
        if (buf == NULL || fread(buf, 1, (size_t)len, g) != (size_t)len) {
            free(buf); fclose(g); fclose(f); return -1;
        }
        fclose(g);
        if (!ovlbox_add_resource((short)id, buf, (size_t)len)) {
            free(buf); fclose(f); return -1;
        }
        free(buf);
        n++;
    }
    fclose(f);
    return n;
}

/* SetResLoad(false): GetResource answers a handle whose master pointer is
 * NIL and reads nothing, as the Resource Manager does — enough to ask the
 * resource's size. One such handle at a time is all a loader makes. */
static int   gResLoad = 1;
static Ptr   gUnloadedCell;
static short gUnloadedId = -1;

void SetResLoad(Boolean load) { gResLoad = load != 0; }

long ovlbox_resource_len(short id)
{
    int i;
    for (i = 0; i < MAX_RES; i++)
        if (gRes[i].used && gRes[i].id == id) return (long)gRes[i].len;
    return -1;
}

long GetResourceSizeOnDisk(Handle h)
{
    Blk *b;
    if (h == &gUnloadedCell) return ovlbox_resource_len(gUnloadedId);
    b = blk_of(h);
    return b ? ovlbox_resource_len(b->resid) : -1;
}

int ovlbox_no_room;

Handle GetResource(ResType type, short id)
{
    int i;
    if (type != 0x4F564C59UL /* 'OVLY' */) return NULL;
    for (i = 0; i < MAX_RES; i++) {
        Res *r = &gRes[i];
        Blk *b;
        if (!r->used || r->id != id) continue;
        if (r->open) return (Handle)&r->open->cell;   /* already in memory */
        if (!gResLoad) {
            gUnloadedCell = NULL;
            gUnloadedId = id;
            return (Handle)&gUnloadedCell;
        }
        if (ovlbox_no_room == 1 || (ovlbox_no_room && id == 128)) return NULL;
        b = blk_new((Size)r->len, (Size)(r->len + ovlbox_above), id);
        if (b == NULL) return NULL;
        memcpy(b->cell, r->bytes, r->len);
        r->open = b;
        ovlbox_reads++;               /* the disk access a Mac would pay */
        return (Handle)&b->cell;
    }
    return NULL;
}

/* The application's resource fork, as the Rez of the build would lay it out:
 * a type and an 'OVLY' of another id before the bundle's, so that finding it
 * is a walk (mac/ovl_part.inc.c, part_where).
 * Source: Inside Macintosh I, The Resource Manager, *Format of a Resource
 * File*. */
#define FILE_DATA 256
long ovlbox_filereads;
static unsigned char *gFile;
static long gFileLen;
static unsigned char *put(unsigned char *p, unsigned long v, int n)
{
    while (n-- > 0) *p++ = (unsigned char)(v >> (8 * n));
    return p;
}
static void file_make(void)
{
    long len = ovlbox_resource_len(128), map;
    unsigned char *p;
    int i;
    if (gFile != NULL || len < 0) return;
    map = FILE_DATA + 4 + 6 + 4 + 2 + 4 + len;
    gFileLen = map + 28 + 2 + 2 * 8 + 3 * 12;
    gFile = (unsigned char *)calloc(1, (size_t)gFileLen);
    p = put(gFile, FILE_DATA, 4); p = put(p, (unsigned long)map, 4);
    p = put(p, (unsigned long)(map - FILE_DATA), 4);
    put(p, (unsigned long)(gFileLen - map), 4);
    p = put(gFile + FILE_DATA, 6, 4) + 6;        /* 'CODE' 0 */
    p = put(p, 2, 4) + 2;                        /* 'OVLY' 127 */
    p = put(p, (unsigned long)len, 4);
    for (i = 0; i < MAX_RES; i++)
        if (gRes[i].used && gRes[i].id == 128)
            memcpy(p, gRes[i].bytes, (size_t)len);
    p = put(gFile + map + 24, 28, 2); put(p, 28 + 2 + 16 + 36, 2);
    p = put(gFile + map + 28, 1, 2);
    p = put(p, 0x434F4445UL, 4); p = put(p, 0, 2); p = put(p, 18, 2);
    p = put(p, 0x4F564C59UL, 4); p = put(p, 1, 2); p = put(p, 30, 2);
    p = put(p, 0, 2); p = put(p, 0xFFFF, 2); p = put(p, 0, 4); p = put(p, 0, 4);
    p = put(p, 127, 2); p = put(p, 0xFFFF, 2); p = put(p, 0x20UL << 24 | 10, 4);
    p = put(p, 0, 4);
    p = put(p, 128, 2); p = put(p, 0xFFFF, 2); put(p, 0x20UL << 24 | 16, 4);
}
OSErr PBReadSync(ParamBlockRec *pb)
{
    long at = pb->ioParam.ioPosOffset, n = pb->ioParam.ioReqCount;
    file_make();
    if (pb->ioParam.ioRefNum != OVLBOX_APP_REF ||
        pb->ioParam.ioPosMode != fsFromStart || at < 0 || n < 0 ||
        at + n > gFileLen) return -39;
    memcpy(pb->ioParam.ioBuffer, gFile + at, (size_t)n);
    if (n > 96) ovlbox_filereads++;
    return 0;
}

void ReleaseResource(Handle h) { blk_free(blk_of(h)); }

void DetachResource(Handle h)
{
    Blk *b = blk_of(h);
    int i;
    if (b == NULL) return;
    for (i = 0; i < MAX_RES; i++)
        if (gRes[i].used && gRes[i].open == b) gRes[i].open = NULL;
    b->resid = -1;
}

short ResError(void) { return 0; }

/* ---- Traps and the low-memory global -------------------------------- */

static long gTrapSlot[3];

void *GetOSTrapAddress(unsigned short trap)
{
    if (trap == _Unimplemented) return &gTrapSlot[0];
    if (trap == _HWPriv)   return gFlushRoute == 1 ? &gTrapSlot[1] : &gTrapSlot[0];
    if (trap == 0xA0BD)    return gFlushRoute == 2 ? &gTrapSlot[2] : &gTrapSlot[0];
    return &gTrapSlot[0];
}

void HWPriv(short selector, long arg)
{
    (void)selector; (void)arg;
    ovlbox_flushes++;
}

void FlushCodeCache(void) { ovlbox_flushes++; }

const void *ovlbox_rom85(void) { return &gROM85; }

void ovlbox_set_flush_route(int route)
{
    gFlushRoute = route;
    gROM85 = route ? 1 : -1;       /* route 0 is a 64K ROM: neither trap */
}

void ovlbox_set_rom85(short v) { gROM85 = v; }

void ovlbox_set_shuffle(int on) { gShuffle = on; }

void ovlbox_stats(long *live, long *peak)
{
    if (live) *live = gLive;
    if (peak) *peak = gPeak;
}
