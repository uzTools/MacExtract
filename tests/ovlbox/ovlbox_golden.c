/* ovlbox_golden.c — the release plan's answers over its whole input space,
 * graded against a committed table (tests/ovlbox/plan_golden.txt).
 *
 * The plan (mac/release_plan.inc.c, driven by src/unc_images.h) decides which
 * images the eager release keeps, and a wrong mask in it compiles and shows
 * only as a per-entry "not enough memory" on the one archive that needs the
 * image. This enumerates what the plan reads — every format, every
 * subset of each method group's bits (and the unfinished count, -1), every
 * encryption answer, every format an envelope's peek can name, and the layer
 * release's every StuffIt method set — and compares the answers with the
 * table, which was dumped from the plan as it stood before the method images
 * became a table (13544a36).
 *
 * The bit sets below are written out here on purpose: they are the oracle's
 * knowledge of which bits a format's methods use, not read from the table
 * they grade.
 *
 *   ovlbox_golden dump            writes the table to stdout
 *   ovlbox_golden check FILE      exits 1 on the first line that differs
 *
 * It also holds every plan it makes to the loader's buffer (OVL_PLAN_MAX,
 * mac/ovl_load.h): release_plan writes through a pointer with no bound, and
 * the loader's `plan[]` is on the stack of a Macintosh.
 *
 * WHAT IT CANNOT SEE: the sniffer, the destination dialog's count and the
 * engine's listing, which are stand-ins here (ovlbox_plan.c, g_sniff,
 * g_extract); a bit the table's author never listed here is not enumerated.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "ovl_load.h"

/* ROM85 for the plan's walk_alloc (mac/release_plan.inc.c): a 128K ROM.
 * The loader lanes get theirs from tests/ovlbox/ovlbox.c, not linked here. */
const void *ovlbox_rom85(void) { static const short r = 1; return &r; }

int ovlbox_golden_specs(void);
int ovlbox_golden_plan(UncFormat fmt, int sniff, int peek_as, int peek_enc,
                       int arch_enc, int32_t zip, int32_t dest, int spec,
                       UncIO *io, unsigned char *out);
int32_t ovlbox_golden_layer(UncIO *io, unsigned char *dir, short drop, int as,
                            int32_t track);

#define NAME_ROW(f, n, k, x, run, keep, join) [f] = #f,
static const char *const kName[UNC_FORMAT__COUNT] = { UNC_FORMATS(NAME_ROW) };
#define KIND_FILE     0
#define KIND_ENVELOPE 1
#define KIND_PART     0
#define ENV_ROW(f, n, k, x, run, keep, join) [f] = KIND_##k,
static const unsigned char kEnvelope[UNC_FORMAT__COUNT] = {
    UNC_FORMATS(ENV_ROW)
};

/* Every image's id, in the table's order: the ids are not a run (139 was
 * given back, and is not given to another). */
#define ALL_ID(name, id, role, files) id,
static const short kAllIds[] = { UNC_IMAGES(ALL_ID) };
#define NALL ((int)(sizeof kAllIds / sizeof kAllIds[0]))

static FILE *gRef;
static int gDump, gBad;
static long gLines;

static void emit(const char *line)
{
    gLines++;
    if (gDump) { puts(line); return; }
    if (gBad) return;
    {
        char ref[512];
        if (!fgets(ref, sizeof ref, gRef)) {
            fprintf(stderr, "golden: the table ends at line %ld; got\n  %s\n",
                    gLines, line);
            gBad = 1;
            return;
        }
        ref[strcspn(ref, "\n")] = 0;
        if (strcmp(ref, line) != 0) {
            fprintf(stderr, "golden: line %ld differs\n  table: %s\n  plan:  %s\n",
                    gLines, ref, line);
            gBad = 1;
        }
    }
}

static int32_t io_seek_pos;
static int dseek(void *c, unc_off_t p) { (void)c; io_seek_pos = (int32_t)p; return 0; }

static const char *fname(int f)
{
    return f >= 0 && f < UNC_FORMAT__COUNT && kName[f] ? kName[f] + 11
                                                   : "NOROW";
}

static void result(char *line, int n, const unsigned char *out)
{
    char *p = line + strlen(line);
    int i;
    p += sprintf(p, " => %d", n);
    if (n > 0) {
        p += sprintf(p, " |");
        for (i = 0; i < n + 2; i++) p += sprintf(p, " %02x", out[i]);
    }
}

static UncIO gIo;
static unsigned char gOut[64];
static int gLongest;            /* the longest plan made, in keeps */

/* Every plan goes through here, so that the longest is known. */
static int plan(UncFormat f, int sniff, int pas, int pen, int aen,
                int32_t zip, int32_t dest, int spec)
{
    int n = ovlbox_golden_plan(f, sniff, pas, pen, aen, zip, dest, spec,
                               &gIo, gOut);
    if (n > gLongest) gLongest = n;
    return n;
}

static int fmt_by_name(const char *n)
{
    int i;
    for (i = 0; i < UNC_FORMAT__COUNT; i++)
        if (kName[i] && strcmp(kName[i] + 11, n) == 0) return i;
    fprintf(stderr, "golden: no format %s\n", n);
    exit(2);
}

/* The bits a format's method images read, 0 if none: the oracle's own. */
static int32_t relevant(int f)
{
    int32_t sit = (1L << 13) | (1L << 14) | (1L << 15) | 0x10000L | 0x20000L;
    if (f == fmt_by_name("SIT") || f == fmt_by_name("SIT5")) return sit;
    if (f == fmt_by_name("SPACESAVER")) return 0x18L | 0x20000L;
    if (f == fmt_by_name("LZH")) return 0x0CL | 0x20000L;
    if (f == fmt_by_name("ARC")) return 0x0C00L | 0x20000L;
    if (f == fmt_by_name("NUFX")) return 0xC0L | 0x20000L;
    if (f == fmt_by_name("SUPERDISK")) return 0xFC00L | 0x20000L;
    if (f == fmt_by_name("PACKIT")) return 0x20000L;
    if (f == fmt_by_name("RAR") || f == fmt_by_name("RARSEG")) return 0x3B80L;
    return 0;
}

static void one(char *line, UncFormat f, int sniff, int pas, int pen, int aen,
                int32_t zip, int32_t dest, int spec)
{
    int n = plan(f, sniff, pas, pen, aen, zip, dest, spec);
    result(line, n, gOut);
    emit(line);
}

int main(int argc, char **argv)
{
    int f, as, en, sn, spec, nspec = ovlbox_golden_specs();
    int32_t ret;
    char line[512];
    static const int encs[3] = { -1, 0, 1 };      /* UNKNOWN, NO, YES */
    static const char *const encn[3] = { "unk", "no", "yes" };

    if (argc < 2) return 2;
    gDump = strcmp(argv[1], "dump") == 0;
    if (!gDump) {
        if (argc < 3 || strcmp(argv[1], "check") != 0) return 2;
        gRef = fopen(argv[2], "r");
        if (!gRef) { perror(argv[2]); return 2; }
    }
    memset(&gIo, 0, sizeof gIo);
    gIo.seek = dseek;

    /* A format read as itself: with no sniffer, and with one answering each
     * encryption check; the methods a count names (every subset of the bits
     * the format's images read, the same with every other bit set, and -1);
     * a listing that reports entries, and one that fails. */
    for (f = 0; f < UNC_FORMAT__COUNT; f++) {
        int32_t rel = relevant(f), all = 0x3FFFFL, sub;
        if (!kName[f]) continue;
        for (sn = 0; sn < 4; sn++) {          /* 0 none, 1..3 an answer */
            int aen = sn ? encs[sn - 1] : -1;
            const char *sname = sn ? encn[sn - 1] : "nosniff";
            if (!rel) {
                if (sn && (f == fmt_by_name("ZIP") || f == fmt_by_name("ZIPSEG")))
                    continue;           /* zipscan, below, answers those */
                sprintf(line, "%s plain %s", fname(f), sname);
                one(line, f, sn != 0, 0, -1, aen, -1, -1, -1);
                continue;
            }
            for (sub = rel;; sub = (sub - 1) & rel) {
                sprintf(line, "%s %s m=%lx", fname(f), sname, (long)sub);
                one(line, f, sn != 0, 0, -1, aen, -1, sub, -1);
                sprintf(line, "%s %s m=%lx+noise", fname(f), sname, (long)sub);
                one(line, f, sn != 0, 0, -1, aen, -1, sub | (all & ~rel), -1);
                if (sub == 0) break;
            }
            sprintf(line, "%s %s m=-1", fname(f), sname);
            one(line, f, sn != 0, 0, -1, aen, -1, -1, -1);
            for (spec = 0; sn == 0 && spec < nspec; spec++) {
                sprintf(line, "%s %s listing %d", fname(f), sname, spec);
                one(line, f, sn != 0, 0, -1, aen, -1, -1, spec);
            }
        }
    }

    /* Zip's directory walk, the sniffer's answer: its method bits shifted
     * past two bits of encryption answer, or "no methods read". */
    for (f = 0; f < UNC_FORMAT__COUNT; f++) {
        int32_t zmask = 0x127EL, zm;
        int zc;
        if (f != fmt_by_name("ZIP") && f != fmt_by_name("ZIPSEG")) continue;
        /* The ciphers the encrypted records need (UNC_ZIP_SCAN_CIPHER): none,
         * the traditional one, AES, strong, and their sums. */
        for (en = 0; en < 3; en++)
            for (zc = 0; zc < 8; zc++)
                for (zm = zmask;; zm = (zm - 1) & zmask) {
                    int32_t zr = ((int32_t)zc << UNC_ZIP_SCAN_CIPHER) |
                                 (zm << 2) | (encs[en] + 1);
                    /* Deflate64 and bzip2 (9, 12) are another image's:
                     * with none of ZIPOLD's methods and with all of them. */
                    if ((zm & 0x1200L) && (zm & 0x7EL) && (zm & 0x7EL) != 0x7EL)
                        continue;
                    sprintf(line, "%s zipscan %s zc=%d zm=%lx", fname(f),
                            encn[en], zc, (long)zm);
                    one(line, f, 1, 0, -1, -1, zr, -1, -1);
                    zr = ((int32_t)zc << UNC_ZIP_SCAN_CIPHER) |
                         ((zm | (0xFFFFL & ~zmask)) << 2) | (encs[en] + 1);
                    sprintf(line, "%s zipscan %s zc=%d zm=%lx+noise", fname(f),
                            encn[en], zc, (long)zm);
                    one(line, f, 1, 0, -1, -1, zr, -1, -1);
                    if (zm == 0) break;
                }
        for (en = 0; en < 3; en++)
            for (zc = 0; zc < 8; zc++) {
                /* no methods read */
                int32_t zr = ((int32_t)zc << UNC_ZIP_SCAN_CIPHER) |
                             (0x10000L << 2) | (encs[en] + 1);
                sprintf(line, "%s zipscan %s zc=%d nomethods", fname(f),
                        encn[en], zc);
                one(line, f, 1, 0, -1, -1, zr, -1, -1);
            }
    }

    /* An envelope: whatever its peek names, with each encryption answer, the
     * format it names being any, none, or past the table. */
    for (f = 0; f < UNC_FORMAT__COUNT; f++) {
        if (!kEnvelope[f] || !kName[f]) continue;
        for (as = 0; as <= UNC_FORMAT__COUNT + 1; as++) {
            int named = as == UNC_FORMAT__COUNT + 1 ? 255 : as;
            if (as < UNC_FORMAT__COUNT && !kName[as]) continue;
            for (en = 0; en < 3; en++) {
                sprintf(line, "%s peek %s %s", fname(f), fname(named),
                        encn[en]);
                one(line, f, 1, named, encs[en], -1, -1, -1, -1);
            }
        }
        sprintf(line, "%s peek nosniff", fname(f));
        one(line, f, 0, 0, -1, -1, -1, -1, -1);
    }

    /* A format out of the table, and the plan past its bound. */
    sprintf(line, "OUT_OF_RANGE plain");
    one(line, (UncFormat)UNC_FORMAT__COUNT, 1, 0, -1, -1, -1, -1, -1);
    sprintf(line, "OUT_OF_RANGE 255");
    one(line, (UncFormat)255, 1, 0, -1, -1, -1, -1, -1);

    /* The layer release: a directory of every image with two keeps, the
     * envelope's reader and whatever its tracker said, for every format the
     * peek could have named. */
    for (as = 0; as <= UNC_FORMAT__COUNT; as++) {
        int sit = as == fmt_by_name("SIT") || as == fmt_by_name("SIT5");
        int32_t t, tracks[6] = { -1, 0, 0x2000L, 0x20000L, 0x10000L, 0x1E000L };
        int nt = 6, k;
        for (k = 0; k < (sit ? 35 : nt); k++) {
            unsigned char dir[4 + 12 * NALL];
            int i, nimg = NALL;
            char *p;
            if (sit && k < 32)
                t = ((k & 1) ? 0x2000L : 0) | ((k & 2) ? 0x4000L : 0) |
                    ((k & 4) ? 0x8000L : 0) | ((k & 8) ? 0x10000L : 0) |
                    ((k & 16) ? 0x20000L : 0);
            else if (sit && k > 32)             /* a StuffIt 5 archive */
                t = 0x40000L | (k == 34 ? 0x2000L | 0x20000L : 0);
            else
                t = sit ? -1 : tracks[k];
            memset(dir, 0, sizeof dir);
            dir[0] = (unsigned char)(nimg >> 8);
            dir[1] = (unsigned char)nimg;
            for (i = 0; i < nimg; i++) {
                dir[4 + 12 * i] = 0;
                dir[4 + 12 * i + 1] = (unsigned char)kAllIds[i];
                dir[4 + 12 * i + 3] = 2;
            }
            ret = ovlbox_golden_layer(&gIo, dir, OVL_ID_BINHEX, as, t);
            sprintf(line, "layer %s track=%lx as=%ld =>", fname(as), (long)t,
                    (long)ret);
            p = line + strlen(line);
            for (i = 0; i < nimg; i++)
                if (dir[4 + 12 * i + 3] != 2)
                    p += sprintf(p, " %d:%d", kAllIds[i],
                                 dir[4 + 12 * i + 3]);
            emit(line);
        }
    }

    /* The layer release over what a plan really keeps: an envelope's plan
     * for the format its peek names, kept as the loader keeps it (a count an
     * image), then the layer's release, then what is left. The directory of
     * the lines above has two keeps of everything and so shows no shared
     * image going back; this one does, and
     * tests/ovlbox/golden_uses.py holds what is left to the table's own
     * relation. */
    for (f = 0; f < UNC_FORMAT__COUNT; f++) {
        if (!kEnvelope[f] || !kName[f]) continue;
        for (as = 0; as < UNC_FORMAT__COUNT; as++) {
            int sit = as == fmt_by_name("SIT") || as == fmt_by_name("SIT5");
            int ntrack = sit ? 5 : 1, k, n, i;
            static const int32_t trk[5] = { -1, 0, 0x2000L, 0x34000L,
                                            0x42000L };
            if (!kName[as]) continue;
            for (k = 0; k < ntrack; k++) {
                unsigned char dir[4 + 12 * NALL];
                char *p;
                n = plan((UncFormat)f, 1, as, -1, -1, -1, -1, -1);
                if (n <= 0 || gOut[0] != as) continue;
                memset(dir, 0, sizeof dir);
                dir[0] = (unsigned char)(NALL >> 8);
                dir[1] = (unsigned char)NALL;
                for (i = 0; i < NALL; i++)
                    dir[4 + 12 * i + 1] = (unsigned char)kAllIds[i];
                for (i = 0; i < n; i++) {
                    int id = OVL_ID_CRYPT + gOut[2 + i], j;
                    for (j = 0; j < NALL; j++)
                        if (kAllIds[j] == id) dir[4 + 12 * j + 3]++;
                }
                ret = ovlbox_golden_layer(&gIo, dir,
                                          (short)(OVL_ID_CRYPT + gOut[1]),
                                          as, trk[k]);
                sprintf(line, "layer2 %s as=%s track=%lx now=%ld =>",
                        fname(f), fname(as), (long)trk[k], (long)ret);
                p = line + strlen(line);
                for (i = 0; i < NALL; i++)
                    if (dir[4 + 12 * i + 3] != 0)
                        p += sprintf(p, " %d:%d", kAllIds[i],
                                     dir[4 + 12 * i + 3]);
                emit(line);
            }
        }
    }

    if (!gDump) {
        char ref[8];
        if (!gBad && fgets(ref, sizeof ref, gRef)) {
            fprintf(stderr, "golden: the table has more lines than the plan "
                            "made (after line %ld)\n", gLines);
            gBad = 1;
        }
        fclose(gRef);
        if (gBad) return 1;
        printf("overlay-host: the plan matches its table (%ld cases)\n", gLines);
    }
    /* The loader's buffer: two header bytes, then the keeps. */
    if (gLongest + 2 > OVL_PLAN_MAX) {
        fprintf(stderr, "golden: a plan of %d keeps does not fit the loader's "
                        "plan[%d] (mac/ovl_load.h, OVL_PLAN_MAX)\n",
                gLongest, OVL_PLAN_MAX);
        return 1;
    }
    if (!gDump)
        printf("overlay-host: the longest plan is %d keeps of the %d the "
               "loader holds\n", gLongest, OVL_PLAN_MAX - 2);
    return 0;
}

/* What the plan's file asks of a Macintosh, and nothing it uses here: the
 * peek allocator (never reached, the sniffer being a stand-in) and the
 * image lookup the host's call goes through. */
Ptr NewPtr(Size n) { return (Ptr)malloc((size_t)n); }
void DisposePtr(Ptr p) { free(p); }
OverlayEntry ovl_image(short id) { (void)id; return NULL; }
OverlayEntry ovl_image_q(short id, int quiet) { (void)id; (void)quiet; return NULL; }
/* The listing's buffers, which the stand-in listing never asks for. */
Handle NewHandle(Size n) { (void)n; return NULL; }
void DisposeHandle(Handle h) { (void)h; }
void MoveHHi(Handle h) { (void)h; }
void HLock(Handle h) { (void)h; }
/* The bundle in pieces (mac/ovl_part.inc.c), which this test never is. */
#include "Files.h"
#include "Resources.h"
Zone ovlbox_zone;
short gOvlCut;
void BlockMoveData(const void *src, void *dst, Size n)
{
    (void)src; (void)dst; (void)n;
}
long ovlbox_freemem(void) { return 0; }
Size GetHandleSize(Handle h) { (void)h; return 0; }
void SetHandleSize(Handle h, Size n) { (void)h; (void)n; }
void ReserveMem(Size n) { (void)n; }
void DetachResource(Handle h) { (void)h; }
OSErr PBReadSync(ParamBlockRec *pb) { (void)pb; return -39; }
unsigned long ovl_be32(const unsigned char *p) { (void)p; return 0; }
unsigned short ovl_be16(const unsigned char *p) { (void)p; return 0; }
void ovl_fixup(unsigned char *b, unsigned long n, long d) { (void)b; (void)n; (void)d; }
void ovl_flush_code(void) { }
void SetResLoad(Boolean on) { (void)on; }
Handle GetResource(ResType t, short id) { (void)t; (void)id; return NULL; }
short HomeResFile(Handle h) { (void)h; return 0; }
void HNoPurge(Handle h) { (void)h; }
void HPurge(Handle h) { (void)h; }
