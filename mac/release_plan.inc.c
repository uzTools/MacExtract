/*
 * release_plan.inc.c — what the eager release keeps, decided in an image.
 *
 * mac/ovl_load_eager.c gives back the images an archive cannot want once its
 * format is known, and keeps the rest. Which ones it keeps is decided here:
 * by format, by the envelope peek's answer under an envelope, and by the
 * archive's own directory where it says no entry is encrypted. Included by
 * tools/overlay/ovl_segsetup.c, so that the decision is in the bundle while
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
 * ARC alone has nothing to read for them. KEEP_ZIPOLD is zip's Shrink, Reduce and
 * Implode, kept when its directory names one (meth_images); KEEP_SDLZ is
 * SuperDisk!'s SlowFastA and SlowFastB, kept when a listing of the archive
 * names a method of 10 or more, and KEEP_ARCPAK ARC's Crushed and Distilled,
 * kept the same way (an ARC entry's header names its method; ARC 7's
 * Trimmed, which shares number 10, is listed as 12 and needs none).
 *
 * An ENVELOPE, KEEP_PEEK, keeps its own reader and what the format under it
 * keeps, when the first bytes of its payload say what that is
 * (unc_envelope_peek; DECISIONS.md 2026-11-03, *the envelope that said what
 * it held*); when they say another envelope, it keeps the whole bundle, and
 * when they say nothing, its own reader and `gUnnamed` below (DECISIONS.md
 * 2026-11-11, *the head that named nothing*).
 *
 * A format that is NOT here keeps the whole bundle, which costs memory and
 * loses nothing: MIME, whose parts can be anything; the segment schemes
 * that join to a FILE (StuffIt's, DiskDoubler's, plain NAME.001, MIME's
 * partial), because what they join is unknown until it is joined; Private
 * File, whose reader is in the sniffer's image and its key setup in the
 * ciphers', and which always decrypts to a StuffIt archive unwrapped next;
 * and any format nobody has added here yet, which is the answer that cannot
 * be wrong. Each of those peaks flat, at 8.3 KB at most, under a grant of
 * 25 KB at the smallest tier, and the layer under it is released for its
 * own format from the whole bundle (DECISIONS.md 2026-12-19, *the formats
 * that keep the whole bundle*). */
#include "unc_formats.h"

#define KEEP_ZIPOLD 0x40
#define KEEP_PEEK   0x80
#define KEEP_CRYPT  0x100
/* StuffIt's methods in images of their own (tools/overlay/ovl_sitmeth.h):
 * kept by a StuffIt archive, all four, unless the destination dialog's
 * count walked every header and saw which it uses (meth_images below). */
#define KEEP_SITMETH 0x200
/* ShrinkIt's deflate and bzip2 threads, and SpaceSaver's methods 3 and 4, in
 * images of their own (tools/overlay/ovl_nufxz.h, ovl_sscall.h): kept unless
 * the headers were walked and name none of them (arch_methods below). Zip's
 * Shrink, Reduce and Implode (ovl_zipold.h), KEEP_ZIPOLD, the same. */
#define KEEP_NUFXZ  0x800
#define KEEP_SSALG  0x1000
/* LZH's -lh2- and -lh3-, the same (tools/overlay/ovl_lzhdyn.h). */
#define KEEP_LZHDYN 0x2000
/* SuperDisk!'s SlowFastA and SlowFastB, methods 10 and 11 (ovl_sdlz.h), the
 * same: a fork's method is the highest its blocks name. */
#define KEEP_SDLZ   0x4000
/* ARC's Crushed and Distilled, methods 10 and 11 (ovl_arcpak.h), the same: an
 * ARC entry's header names its method. */
#define KEEP_ARCPAK 0x8000
/* zlib, which zip's reader calls into from its own image
 * (tools/overlay/ovl_zlibcall.h): it stays in gzip's. */
#define KEEP_ZLIB   0x400
/* The image's offset from 128, plus one, in the low six bits. */
#define KEEP_IMAGE_MASK 0x3f
#define KEEP(id, flags) ((unsigned short)(((id) - OVL_ID_CRYPT + 1) | (flags)))
/* A row for every FORMAT of src/unc_formats.h, from its keep column, with
 * the image its run column names; NOKEEP is 0, the whole bundle. */
#define KEEP_IMAGE_RUN(id, which, flags) id
#define KEEP_IMAGE_NORUN                 OVL_ID_CRYPT
#define KEEP_COL_KEEP(flags)             KEEP_HAS, flags
#define KEEP_COL_NOKEEP                  KEEP_NONE, 0
#define KEEP_HAS(id, flags)              KEEP(id, flags)
#define KEEP_NONE(id, flags)             0
#define KEEP_CALL(id, ...)               KEEP_CALL2(id, __VA_ARGS__)
#define KEEP_CALL2(id, m, flags)         m(id, flags)
#define KEEP_SET_ROW(f, n, k, x, run, keep, join) \
    [f] = KEEP_CALL(KEEP_IMAGE_##run, KEEP_COL_##keep),
static const unsigned short gKeepSet[UNC_FORMAT__COUNT] = {
    UNC_FORMATS(KEEP_SET_ROW)
};

/* What an envelope whose payload's first bytes name nothing keeps beside its
 * own reader: the sniffer for the layer under it, the readers of the two
 * formats only an END can name — Compact Pro's index, SuperDisk!'s last
 * record (src/unc_peek.c) — SuperDisk!'s LZSS methods, which nothing before
 * its blocks says it needs, the ciphers Compact Pro may want, and the
 * codecs. A layer that is anything else reads the bundle again, as under a
 * peek that was wrong (mac/ovl_load_eager.c). Each an offset from 128. */
/* A set scheme, which keeps its run-time shell code (ovl_segrun.c): the
 * rows with a join (src/unc_formats.h). */
#define KEEP_JOINS_JOIN_READ(flags, reader) 1
#define KEEP_JOINS_JOIN_EMIT(flags)         1
#define KEEP_JOINS_NOJOIN                   0
#define KEEP_JOIN_ROW(f, n, k, x, run, keep, join) [f] = KEEP_JOINS_##join,
static const unsigned char gIsSet[UNC_FORMAT__COUNT] = {
    UNC_FORMATS(KEEP_JOIN_ROW)
};

static const unsigned char gUnnamed[] = {
    OVL_ID_SNIFF - OVL_ID_CRYPT, OVL_ID_SEGSETUP - OVL_ID_CRYPT,
    OVL_ID_CPT - OVL_ID_CRYPT, OVL_ID_SUPERDISK - OVL_ID_CRYPT,
    OVL_ID_SDLZ - OVL_ID_CRYPT, 0, OVL_ID_CODECS - OVL_ID_CRYPT
};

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
 * first four bytes. */
static void *walk_alloc(void *ctx, uint32_t size)
{
    Handle h = NewHandle((Size)size + 4);
    (void)ctx;
    if (h == NULL) return NULL;
    MoveHHi(h);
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
    pg.ctx = NULL;
    pg.tick = at_tick;
    al.ctx = NULL;
    al.alloc = walk_alloc;
    al.free = walk_free;
    for (i = 0; i < sizeof opt; i++) ((char *)&opt)[i] = 0;
    opt.list_only = 1;
    if (io->seek(io->ctx, 0) < 0) return -1;
    if (((const OverlayHostFns *)host->fns)->extract_as(fmt, io, &sk, &al,
                                                        &pg, &opt) != UNC_OK)
        m = -1;
    io->seek(io->ctx, 0);
    return m;
}

/* StuffIt's method images, a bit each in what at_count answers (negative:
 * every one), each an offset from 128. A fork's method is its nibble
 * (src/fmt_sit.c, unc_sit_decode_fork, which dispatches on it alone); an
 * entry naming any module keeps C-Cube, which decodes `JPEG Lossy`'s. */
static const unsigned char gSitMeth[4] = {
    OVL_ID_SIT13 - OVL_ID_CRYPT, OVL_ID_SIT14 - OVL_ID_CRYPT,
    OVL_ID_ARSENIC - OVL_ID_CRYPT, OVL_ID_CCUBE - OVL_ID_CRYPT
};
static int sit_uses(int32_t m, unsigned i)
{
    return m < 0 || (m & (i == 3 ? 0x10000L : 1L << (13 + i)));
}

/* ShrinkIt's thread formats 6 (deflate) and 7 (bzip2), and SpaceSaver's
 * methods 3 and 4 (a method byte's low seven bits), each a bit of the same
 * count. */
#define NUFXZ_BITS 0xC0L
#define SSALG_BITS 0x18L
/* LZH's method digit, which its listing reports: 2 and 3. */
#define LZHDYN_BITS 0x0CL
/* SuperDisk!'s methods 10 and 11, and any above: its listing reports the
 * highest method a fork's blocks name, 15 for one past 15 (src/fmt_superdisk.c,
 * sd_fork_span). */
#define SDLZ_BITS 0xFC00L
/* ARC's methods 10 (Crushed) and 11 (Distilled). A listing reports ARC 7's
 * Trimmed, which shares the number 10, as 12 (src/fmt_arc.c), and that needs
 * no image. Every other method byte is one the engine declines or one that
 * needs none (the low four bits of 0x7f read as 15). */
#define ARCPAK_BITS 0x0C00L
/* Zip's methods 1 (Shrink), 2 to 5 (Reduce) and 6 (Implode), the low four
 * bits of the method its directory names. A method above 15 reads as one
 * below it, and keeps the image it need not: the safe side. */
#define ZIPOLD_BITS 0x7EL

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
                         UncFormat as, UncIO *io)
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
        if (fmt == UNC_FORMAT_ZIP) {
            m = zm;
        } else {
            g.len = (uint32_t)fmt;
            g.in = io;
            m = host->call(OVL_ID_DESTDLG, OVL_DEST_METHODS, &g, NULL);
            if (m < 0 && fmt != UNC_FORMAT_PACKIT) m = at_count(host, fmt, io);
        }
    }
    return m;
}

/* The method images an archive keeps, one per out byte, from the mask above
 * (`m`); returns the end. */
static unsigned char *meth_images(int32_t m, unsigned row, unsigned char *k)
{
    unsigned i;
    if (row & KEEP_SITMETH)
        for (i = 0; i < 4; i++)
            if (sit_uses(m, i)) *k++ = gSitMeth[i];
    if ((row & KEEP_NUFXZ) && (m < 0 || (m & NUFXZ_BITS)))
        *k++ = OVL_ID_NUFXZ - OVL_ID_CRYPT;
    if ((row & KEEP_SSALG) && (m < 0 || (m & SSALG_BITS)))
        *k++ = OVL_ID_SSALG - OVL_ID_CRYPT;
    if ((row & KEEP_LZHDYN) && (m < 0 || (m & LZHDYN_BITS)))
        *k++ = OVL_ID_LZHDYN - OVL_ID_CRYPT;
    if ((row & KEEP_ZIPOLD) && (m < 0 || (m & ZIPOLD_BITS)))
        *k++ = OVL_ID_ZIPOLD - OVL_ID_CRYPT;
    if ((row & KEEP_SDLZ) && (m < 0 || (m & SDLZ_BITS)))
        *k++ = OVL_ID_SDLZ - OVL_ID_CRYPT;
    if ((row & KEEP_ARCPAK) && (m < 0 || (m & ARCPAK_BITS)))
        *k++ = OVL_ID_ARCPAK - OVL_ID_CRYPT;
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

/* The layer under a peeked envelope, once it is sniffed and before what
 * it keeps is packed (mac/ovl_load_eager.c, OVL_LAYER): the envelope's
 * reader, the sniffer and this image go back, and for a StuffIt archive
 * the methods the envelope's output did not name, which the sniffer's
 * image watched it write (tools/overlay/ovl_sittrack.c): no read of the
 * file. A watch that lost its place answers -1, and every method stays. */
static void release_layer(const OverlayHost *host, unsigned char *bundle,
                          UncIO *io)
{
    (void)io;
    dir_drop(bundle, OVL_ID_CRYPT + gLayerDrop);
    dir_drop(bundle, OVL_ID_SNIFF);
    if (gLayerAs < UNC_FORMAT__COUNT &&
        (gKeepSet[gLayerAs] & KEEP_SITMETH)) {
        int32_t m = host->call(OVL_ID_SNIFF, OVL_TRACK_RESULT, NULL, NULL);
        unsigned i;
        for (i = 0; i < 4; i++)
            if (!sit_uses(m, i)) dir_drop(bundle, OVL_ID_CRYPT + gSitMeth[i]);
        /* And the ciphers, for a classic archive none of whose entries said
         * it was encrypted (a StuffIt 5 one's peek has answered). */
        if (gLayerAs == UNC_FORMAT_SIT && m >= 0 && !(m & 0x20000L))
            dir_drop(bundle, OVL_ID_CRYPT);
    }
    dir_drop(bundle, OVL_ID_SEGSETUP);
}

/* The row for `fmt`, or 0. A peek answers in a byte, so the bound is
 * checked here rather than trusted. */
static unsigned keep_row(unsigned fmt)
{
    return fmt < UNC_FORMAT__COUNT ? gKeepSet[fmt] : 0;
}

/* The plan for `fmt`, read from `io` where it has to be, into `out`:
 * out[0] the format a peek named under an envelope (0 if none), out[1] the
 * envelope's own reader, for the layer under it to give back, and from
 * out[2] the images to keep, each as an offset from 128, one per keep — an
 * image kept twice is listed twice. Returns how many, or 0 to keep the
 * whole bundle. `sniff` is the sniffer's image, which answers the peek and
 * the encryption check; without it every answer is UNKNOWN. */
static int release_plan(const OverlayHost *host, OverlayEntry sniff,
                        UncFormat fmt, UncIO *io, unsigned char *out)
{
    unsigned char *k = out + 2;
    unsigned row, want, inner = 0;
    int enc = UNC_ENC_UNKNOWN;
    int32_t zm = -1;        /* a zip's methods, from its directory's walk */
    int32_t m = -1;         /* what a count or a listing of it names */
    UncFormat as = fmt;     /* whose rules the ciphers and zipold follow */

    /* The sniffer's image (OVL_ID_SNIFF) is in no keep set, on purpose: it
     * has answered by the time this runs, and every later sniff — the next
     * archive after the reload — finds the bundle whole (DECISIONS.md
     * 2026-10-21, *the probes that left with the bundle*). An envelope that
     * was peeked into keeps it for the layer under it, which is sniffed
     * after this. */
    row = keep_row(fmt);
    if (!row) return 0;
    want = (row & KEEP_IMAGE_MASK) - 1;
    if (row & KEEP_PEEK) {
        UncAlloc pal;
        int32_t r;
        if (!sniff) return 0;
        pal.ctx = NULL;
        pal.alloc = peek_alloc;
        pal.free = peek_free;
        r = sniff(host, OVL_ENVELOPE_PEEK, io, &pal);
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
            return 1 + (int)sizeof gUnnamed;
        }
        row = keep_row(as);
        if (!row || (row & KEEP_PEEK)) return 0;
        inner = (row & KEEP_IMAGE_MASK) - 1;
        /* One image can serve both: an LZ4 frame and the MAR in it are
         * both `ovl_zipold`'s, kept twice and given back once. Kept once
         * and given back with the frame, the MAR layer ran with its image
         * gone, "Archive damaged." (measured 2026-11-03; DECISIONS.md, *the
         * frame mar 0.2.0 reads*). */
    }

    /* A zip's directory is walked once, by the sniffer, for both the
     * encryption answer below and the methods its entries name
     * (src/unc_encinfo.c, unc_zip_scan). */
    if (fmt == UNC_FORMAT_ZIP && sniff) {
        int32_t zr = sniff(host, OVL_ZIP_SCAN, io, NULL);
        enc = (int)(zr & 3) - 1;
        zm = zr >> 2;
        if (zm >= UNC_ZIP_SCAN_NOMETH) zm = -1;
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
            enc = (int)sniff(host, OVL_ARCHIVE_ENCRYPTED, io,
                             (void *)(long)fmt);
        if (enc == UNC_ENC_NO) row &= ~KEEP_CRYPT;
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
    if (row & (KEEP_SITMETH | KEEP_NUFXZ | KEEP_SSALG | KEEP_LZHDYN |
               KEEP_ZIPOLD | KEEP_SDLZ | KEEP_ARCPAK) ||
        fmt == UNC_FORMAT_PACKIT)
        m = meth_mask(host, zm, fmt, as, io);
    if ((row & KEEP_CRYPT) && as == fmt &&
        (fmt == UNC_FORMAT_SIT || fmt == UNC_FORMAT_PACKIT) &&
        m >= 0 && !(m & 0x20000L))
        row &= ~KEEP_CRYPT;

    out[0] = 0;
    out[1] = (unsigned char)want;
    *k++ = (unsigned char)want;
    if (as != fmt) {
        out[0] = (unsigned char)as;
        *k++ = (unsigned char)inner;
        *k++ = OVL_ID_SNIFF - OVL_ID_CRYPT;
        *k++ = OVL_ID_SEGSETUP - OVL_ID_CRYPT;
    }
    if (row & KEEP_ZLIB) *k++ = OVL_ID_EXO - OVL_ID_CRYPT;
    if (row & (KEEP_SITMETH | KEEP_NUFXZ | KEEP_SSALG | KEEP_LZHDYN |
               KEEP_ZIPOLD | KEEP_SDLZ | KEEP_ARCPAK))
        k = meth_images(m, row, k);
    if (row & KEEP_CRYPT) *k++ = 0;             /* OVL_ID_CRYPT */
    /* And ALWAYS the codecs, because every decoder calls into them: the bit
     * reader, the Huffman and canonical coders, LZW and LZAH live there and
     * are reached through pointers in the host vector. Releasing the bundle
     * without keeping this image left those pointers aimed at memory that had
     * been given back — which is not a wrong answer but no answer at all:
     * every decoder stub failed at ovl_codecs_ready() and the archive
     * produced nothing. */
    *k++ = OVL_ID_CODECS - OVL_ID_CRYPT;
    /* And a set its own shell code, which asks for and opens each part as
     * the join reaches it (mac/seg_run.inc.c). */
    if (fmt < UNC_FORMAT__COUNT && gIsSet[fmt])
        *k++ = OVL_ID_SEGRUN - OVL_ID_CRYPT;
    return (int)(k - (out + 2));
}
