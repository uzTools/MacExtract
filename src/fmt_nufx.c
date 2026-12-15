/*
 * fmt_nufx.c — ShrinkIt / NuFX, the Apple II archive (.shk, .sdk, .bxy,
 * .bse), read on a Macintosh.
 *
 * Sources:
 *   reference/nulib2/nufxlib/ — NufxLib 3.1.0 (Andy McFadden, BSD): the
 *       reference implementation, the only one this is graded against.
 *       Archive.c, Nu_ReadMasterHeader (the 6-byte "NuFile" ID with its
 *       alternating high bits, the master header's fields and its CRC,
 *       the Binary II wrapper's 128-byte block and its "files to follow"
 *       byte, the self-extracting wrapper's ID and its 0x2ee5 offset);
 *       Record.c, Nu_ReadRecordHeader (the record's "NuFX" ID, fixed
 *       fields, option list, attribute count, in-record filename, and the
 *       header CRC over everything after itself); Thread.c,
 *       Nu_ReadThreadHeader and Nu_ReadThreadHeaders (the 16-byte thread
 *       header, a disk image's length from the record's block count and
 *       size, the filename thread, and that nothing before it reads the
 *       data); Expand.c, Nu_ExpandStream (the CRC rules by record version:
 *       v3 holds the CRC of the uncompressed data, seeded 0xFFFF);
 *       Lzw.c, Nu_ExpandLZW, Nu_ExpandLZW1, Nu_ExpandLZW2, Nu_ExpandRLE
 *       and Nu_LZWGetCode (the two LZW chunk headers, the 4096-byte
 *       block, the 9..12-bit codes, the RLE pass and its escape byte, the
 *       LZW/1 CRC over the whole padded block); Squeeze.c,
 *       Nu_ExpandHuffmanSQ (the tree, the 0x90 run-length escape, the
 *       stop symbol 256). Its NufxLib.h and Crc16.c give the thread ids,
 *       the format numbers, and CRC-16/XMODEM.
 *   reference/ciderpress2/ — CiderPress II 1.2.0 (Apache-2.0): the HFS
 *       type and creator an Apple II file becomes, FileAttribs.cs,
 *       ProDOSToHFS, and that NuFX's option list holds the real ones for
 *       a ProDOS or HFS record (Arc/NuFX_FileEntry.cs, HFSFileType and
 *       HFSCreator: the first eight bytes, 16 or more being there). Facts
 *       read, no code taken (NOTICE).
 *
 * Layout (all fields little-endian, as on the Apple II):
 *
 *   [Binary II block, 128 bytes: 0A 47 4C ... byte 127 = 0]
 *   [self-extractor: A2 2E 00 ... the archive at +0x2EE5]
 *   master  "NuFile" 6, crc 2 (over what follows), records 4, created 8,
 *           modified 8, version 2, 8 reserved, master EOF 4, 6 reserved
 *   record  "NuFX" 4, crc 2 (over what follows, the thread headers
 *           included), attribute count 2, version 2, threads 4,
 *           file system id 2, file system info 2 (low byte: the name's
 *           separator), access 4, file type 4, extra type 4, storage type
 *           2, created 8, modified 8, archived 8, [version 1+: option
 *           size 2, option list], [extra], name length 2 (the attribute
 *           count's last two bytes), name, then a 16-byte header a thread:
 *           class 2, format 2, kind 2, crc 2, EOF 4, compressed EOF 4;
 *           then the threads' data in the order of their headers.
 *   thread  class 2: 1 control (0 mkdir), 2 data (0 data fork, 1 disk
 *           image, 2 resource fork), 3 filename. Format 0 stored, 1 SQ,
 *           2 LZW/1, 3 LZW/2, 4 and 5 UNIX compress's 12 and 16 bits,
 *           6 deflate and 7 bzip2 (not the standard's).
 *
 * What is read: stored, SQ, LZW/1 and LZW/2. A thread in another format
 * (4..7, or one this does not know) fails ITS ENTRY with
 * UNC_ERR_UNSUPPORTED and the walk goes on. The data fork thread is the
 * data fork, the resource fork thread the resource fork, a disk image
 * thread the data fork; the name's separator makes folders; a record with
 * none of the three has nothing to extract and is passed over.
 *
 * Where this reader departs from NufxLib:
 *   - a stream that would write past the block is refused, where NufxLib
 *     writes past its buffer (a corrupt stream, nothing valid does);
 *   - the bytes of an LZW thread left after its last block are ignored
 *     whatever their number, where NufxLib refuses those it had not
 *     buffered (its buffer's size, not the format's, decides);
 *   - the archive is read from its first byte or a wrapper's: NufxLib
 *     also scans up to 1,024 bytes of leading junk;
 *   - dates before 1980 are "not stated" (unc_date.h).
 *
 * Harness: tests/harness/run_shrinkit.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"
#include "unc_date.h"

#define NF_MASTER      48       /* Source: NufxLibPriv.h, kNuMasterHeaderSize */
#define NF_RECFIX      58       /* kNuRecordHeaderBaseSize                    */
#define NF_THREADHDR   16       /* kNuThreadHeaderSize                        */
#define NF_BNY         128      /* kNuBinary2BlockSize                        */
#define NF_SEA         0x2ee5u  /* kNuSEAOffset                               */
#define NF_MAXATTR     256      /* NufxLib.h: kNuReasonableAttribCount        */
#define NF_MAXNAME     1024     /* kNuReasonableFilenameLen                   */
#define NF_MAXTHREADS  16       /* kNuReasonableTotalThreads                  */
#define NF_MAXVERSION  3        /* kNuMaxRecordVersion                        */
#define NF_MAXMASTERV  2        /* kNuMaxMHVersion                            */
#define NF_HDR  (NF_MAXATTR + NF_MAXNAME + NF_MAXTHREADS * NF_THREADHDR)
#define NF_BLOCK       4096     /* Lzw.c: kNuLZWBlockSize                     */
#define NF_FIRSTCODE   0x101    /* kNuLZWFirstCode                            */
#define NF_CLEARCODE   0x100    /* kNuLZWClearCode                            */
#define NF_TABLE       4096     /* codes are 12 bits                          */
#define NF_STAGE       512

/* NufxLib.h: thread classes, kinds and formats. */
#define NF_C_CONTROL   1
#define NF_C_DATA      2
#define NF_C_NAME      3
#define NF_K_DATA      0
#define NF_K_DISK      1
#define NF_K_RSRC      2
#define NF_F_STORED    0
#define NF_F_SQ        1
#define NF_F_LZW1      2
#define NF_F_LZW2      3
#define NF_F_LZC12     4
#define NF_F_LZC16     5
#define NF_F_DEFLATE   6
#define NF_F_BZIP2     7

typedef struct NfThread {
    uint16_t cls, fmt, kind, crc;
    uint32_t eof, comp;      /* what the header says                       */
    uint32_t out;            /* what it expands to (a disk image's own)    */
    uint32_t at;             /* where its data is, in the file             */
} NfThread;

typedef struct NfWork {
    uint8_t  iobuf[UNC_IOBUF];
    uint8_t  hdr[NF_HDR];
    uint8_t  name[NF_MAXNAME + 1];
    uint8_t  stage[NF_STAGE];
    /* LZW: the table from code 0x101 up, the string stack, a block as
     * LZW leaves it and as RLE does. */
    uint16_t prefix[NF_TABLE - 256];
    uint8_t  ch[NF_TABLE - 256];
    uint8_t  stack[NF_BLOCK];
    uint8_t  lzw[NF_BLOCK];
    uint8_t  rle[NF_BLOCK];
    int16_t  tree[257 * 2];  /* SQ: the decode tree, two children a node */
} NfWork;

typedef struct NfRun {
    UncCtx  *c;
    NfWork  *w;
    UncBufIn in;
    uint32_t base;           /* where `in` was started, in the file        */
    uint32_t left;           /* of the thread being read                   */
    uint32_t used;           /* bytes taken from it, for a chunk's check   */
    int      err;            /* why a byte could not be had                */
    uint16_t crc;            /* of what was written                        */
    uint16_t chunk;          /* LZW/1's, over each padded block            */
    uint32_t entry, oldcode, incode, finalc;   /* LZW/2's, across blocks   */
    int      resetfix;
    UncFork  fork;
    int      atbit;
    uint32_t lastbyte;
} NfRun;

static int nf_open(NfRun *r, uint32_t at)
{
    if (r->c->io->seek(r->c->io->ctx, at) < 0) return UNC_ERR_IO;
    unc_bufin_init(&r->in, r->c->io, &r->c->ps, r->w->iobuf, UNC_IOBUF);
    r->base = at;
    return UNC_OK;
}


/* Where the reader is, in the file. */
static uint32_t nf_pos(const NfRun *r)
{
    return r->base + unc_bufin_tell(&r->in);
}

/* Position at `at`: read on from here if it is ahead, which is how the
 * progress count stays what the archive's size is (a thread opened afresh
 * would read again what the buffer held); from the start of the io if not. */
static int nf_goto(NfRun *r, uint32_t at)
{
    if (at >= nf_pos(r)) return unc_bufin_skip_to(&r->in, at - r->base);
    return nf_open(r, at);
}

/* The next byte of the thread, or -1 with r->err set. */
static int nf_byte(NfRun *r)
{
    int b;
    if (r->left == 0) {
        r->err = UNC_ERR_CORRUPT;
        return -1;
    }
    b = unc_bufin_next(&r->in);
    if (b < 0) {
        r->err = r->in.err != UNC_OK ? r->in.err : UNC_ERR_TRUNCATED;
        return -1;
    }
    r->left--;
    r->used++;
    return b;
}

static int nf_read(NfRun *r, uint8_t *p, uint32_t n)
{
    while (n > 0) {
        int b = nf_byte(r);
        if (b < 0) return r->err;
        *p++ = (uint8_t)b;
        n--;
    }
    return UNC_OK;
}

/* Bytes of the file itself, outside any thread. */
static int nf_raw(NfRun *r, uint8_t *p, uint32_t n)
{
    r->left = n;
    return nf_read(r, p, n);
}

/* One block, or a stage's worth, to the sink and the CRC. */
static int nf_put(NfRun *r, UncFork fork, const uint8_t *p, uint32_t n)
{
    r->crc = unc_crc16_xmodem(r->crc, p, (int32_t)n);
    if (r->c->opt.test_only) return UNC_OK;
    return r->c->sink->write(r->c->sink->ctx, fork, p, (int32_t)n) < 0
               ? UNC_ERR_SINK : UNC_OK;
}

/* ------------------------------------------------------------------ */
/* Stored                                                              */
/* ------------------------------------------------------------------ */

static int nf_stored(NfRun *r, UncFork fork, uint32_t n)
{
    while (n > 0) {
        uint32_t k = n < NF_STAGE ? n : NF_STAGE;
        int err = nf_read(r, r->w->stage, k);
        if (err != UNC_OK) return err;
        err = nf_put(r, fork, r->w->stage, k);
        if (err != UNC_OK) return err;
        n -= k;
    }
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* SQ: Huffman, with a 0x90 run-length pass                            */
/* Source: Squeeze.c, Nu_ExpandHuffmanSQ and Nu_USQDecodeHuffSymbol.   */
/* ------------------------------------------------------------------ */

static int nf_sq(NfRun *r, UncFork fork)
{
    int16_t *tree = r->w->tree;
    uint8_t *st = r->w->stage;
    uint32_t n = 0;
    int nodes, i, inrep = 0, bits = 0, bitpos = 99;
    uint8_t lastc = 0;
    uint8_t h[2];
    int err;

    err = nf_read(r, h, 2);
    if (err != UNC_OK) return err;
    nodes = (int16_t)unc_get_u16le(h);
    if (nodes < 0 || nodes >= 257) return UNC_ERR_CORRUPT;
    tree[0] = tree[1] = -(256 + 1);          /* an empty tree: stop at once */
    for (i = 0; i < nodes * 2; i++) {
        err = nf_read(r, h, 2);
        if (err != UNC_OK) return err;
        tree[i] = (int16_t)unc_get_u16le(h);
    }
    for (;;) {
        int val = 0, sym;
        do {
            if (++bitpos > 7) {
                bits = nf_byte(r);
                if (bits < 0) return r->err;
                bitpos = 0;
                val = tree[val * 2 + (bits & 1)];
            } else {
                bits >>= 1;
                val = tree[val * 2 + (bits & 1)];
            }
            /* A child is a node below `nodes` or a symbol, -(s + 1); only the
             * ones a stream walks into are looked at, as NufxLib's are. A
             * node it has not got is refused here, where NufxLib reads
             * memory it never wrote; a symbol past 256 is what it stores
             * as a byte (its low eight bits) or counts as a run, so it is
             * here, the thread's CRC being what notices. */
            if (val >= nodes) return UNC_ERR_CORRUPT;
        } while (val >= 0);
        sym = -(val + 1);
        if (sym == 256) break;
        if (inrep) {
            int cnt = sym;
            if (cnt == 0) { lastc = 0x90; cnt = 2; }
            while (--cnt > 0) {
                st[n++] = lastc;
                if (n == NF_STAGE) {
                    err = nf_put(r, fork, st, n);
                    if (err != UNC_OK) return err;
                    n = 0;
                }
            }
            inrep = 0;
        } else if (sym == 0x90) {
            inrep = 1;
        } else {
            lastc = (uint8_t)sym;
            st[n++] = lastc;
            if (n == NF_STAGE) {
                err = nf_put(r, fork, st, n);
                if (err != UNC_OK) return err;
                n = 0;
            }
        }
    }
    if (inrep) return UNC_ERR_CORRUPT;
    return n ? nf_put(r, fork, st, n) : UNC_OK;
}

/* ------------------------------------------------------------------ */
/* LZW/1 and LZW/2                                                      */
/* Source: Lzw.c (named above). Codes are 9 bits until the table holds  */
/* 0x200 entries, then 10, 11, and 12.                                 */
/* ------------------------------------------------------------------ */

/* Nu_LZWGetCode: a code of `entry`'s width, bytes taken as it needs
 * them. -1 when the thread has none. */
static int nf_code(NfRun *r, uint32_t entry)
{
    static const uint8_t width[17] = { 8, 9, 10, 10, 11, 11, 11, 11, 12, 12,
                                       12, 12, 12, 12, 12, 12, 12 };
    uint32_t w = width[(entry + 1) >> 8], start = (uint32_t)r->atbit;
    uint32_t last = start + w, value;
    int b;

    if (!start) {
        b = nf_byte(r);
        if (b < 0) return -1;
        value = (uint32_t)b;
    } else {
        value = r->lastbyte;
    }
    if (last > 16) {
        b = nf_byte(r);
        if (b < 0) return -1;
        value |= (uint32_t)b << 8;
        b = nf_byte(r);
        if (b < 0) return -1;
        r->lastbyte = (uint32_t)b;
        value |= (uint32_t)b << 16;
    } else {
        b = nf_byte(r);
        if (b < 0) return -1;
        r->lastbyte = (uint32_t)b;
        value |= (uint32_t)b << 8;
    }
    r->atbit = (int)(last & 7u);
    return (int)((value >> start) & ((1u << w) - 1u));
}

/* One chunk of codes to w->lzw, `want` bytes of it (Nu_ExpandLZW1, and
 * Nu_ExpandLZW2 when `two`, whose table carries from chunk to chunk and
 * which has the clear code). */
static int nf_lzwblock(NfRun *r, uint32_t want, int two)
{
    NfWork *w = r->w;
    uint8_t *out = w->lzw, *end = w->lzw + want;
    uint32_t entry = r->entry, oldcode, incode, finalc, ptr;
    int code;

    r->atbit = 0;
    r->lastbyte = 0;
    if (two && (entry != NF_FIRSTCODE || r->resetfix)) {
        oldcode = r->oldcode;
        incode = r->incode;
        finalc = r->finalc;
        r->resetfix = 0;
        goto main_loop;
    }
clear_table:
    entry = NF_FIRSTCODE;
    if (out == end) {                 /* the block ended on a clear */
        oldcode = incode = finalc = 0;
        goto main_loop;
    }
    code = nf_code(r, entry);
    if (code < 0) return r->err;
    finalc = oldcode = incode = (uint32_t)code;
    if (incode > 0xff) return UNC_ERR_CORRUPT;
    *out++ = (uint8_t)incode;
    if (two && out == end) r->resetfix = 1;
main_loop:
    while (out < end) {
        uint32_t depth = 0;
        code = nf_code(r, entry);
        if (code < 0) return r->err;
        incode = ptr = (uint32_t)code;
        if (two && incode == NF_CLEARCODE) goto clear_table;
        if (ptr >= entry) {           /* KwKwK */
            if (ptr != entry) return UNC_ERR_CORRUPT;
            w->stack[depth++] = (uint8_t)finalc;
            ptr = oldcode;
        }
        while (ptr > 0xff) {
            if (ptr == NF_CLEARCODE || depth >= NF_BLOCK) return UNC_ERR_CORRUPT;
            w->stack[depth++] = w->ch[ptr - 256];
            ptr = w->prefix[ptr - 256];
        }
        if ((uint32_t)(end - out) < depth + 1u) return UNC_ERR_CORRUPT;
        finalc = ptr;
        *out++ = (uint8_t)ptr;
        while (depth > 0) *out++ = w->stack[--depth];
        if (entry < NF_TABLE) {
            w->ch[entry - 256] = (uint8_t)finalc;
            w->prefix[entry - 256] = (uint16_t)oldcode;
            entry++;
        }
        oldcode = incode;
    }
    r->entry = entry;
    r->oldcode = oldcode;
    r->incode = incode;
    r->finalc = finalc;
    return UNC_OK;
}

/* Nu_ExpandRLE: `n` bytes at `src` into a block at w->rle, the escape
 * byte `esc`, then the byte, then the count less one. */
static int nf_rle(NfRun *r, const uint8_t *src, uint32_t n, uint8_t esc)
{
    uint8_t *o = r->w->rle, *end = o + NF_BLOCK;
    uint32_t i = 0;

    while (o < end) {
        uint8_t b;
        if (i >= n) return UNC_ERR_CORRUPT;
        b = src[i++];
        if (b == esc) {
            uint32_t cnt;
            if (i + 2 > n) return UNC_ERR_CORRUPT;
            b = src[i++];
            cnt = src[i++];
            if ((uint32_t)(end - o) <= cnt) return UNC_ERR_CORRUPT;
            do *o++ = b; while (cnt-- > 0);
        } else {
            *o++ = b;
        }
    }
    return i == n ? UNC_OK : UNC_ERR_CORRUPT;
}

static int nf_lzw(NfRun *r, UncFork fork, uint32_t total, int two)
{
    NfWork *w = r->w;
    uint32_t filecrc = 0;
    uint8_t h[4], esc;
    int err;

    if (r->left < (two ? 4u : 7u)) return UNC_ERR_CORRUPT;
    if (!two) {
        err = nf_read(r, h, 2);
        if (err != UNC_OK) return err;
        filecrc = unc_get_u16le(h);
        r->chunk = 0;
    }
    err = nf_read(r, h, 2);              /* the volume, and the RLE escape */
    if (err != UNC_OK) return err;
    esc = h[1];
    r->entry = NF_FIRSTCODE;
    r->resetfix = 0;

    while (total > 0) {
        const uint8_t *blk;
        uint32_t rlelen, lzwlen = 0, write = total < NF_BLOCK ? total : NF_BLOCK;
        int lzwused, rleused, mark;

        err = nf_read(r, h, two ? 2 : 3);
        if (err != UNC_OK) return err;
        rlelen = unc_get_u16le(h);
        if (two) {
            lzwused = (rlelen & 0x8000u) != 0;
            rlelen &= 0x1fffu;
            if (lzwused) {
                err = nf_read(r, h, 2);
                if (err != UNC_OK) return err;
                lzwlen = unc_get_u16le(h);
                if (lzwlen < 4) return UNC_ERR_CORRUPT;
                lzwlen -= 4;
            }
        } else {
            if (h[2] > 1) return UNC_ERR_CORRUPT;
            lzwused = h[2];
        }
        if (rlelen == 0 || rlelen > NF_BLOCK) return UNC_ERR_CORRUPT;
        rleused = rlelen != NF_BLOCK;

        if (lzwused) {
            mark = (int)r->used;
            err = nf_lzwblock(r, rlelen, two);
            if (err != UNC_OK) return err;
            if (two && r->used - (uint32_t)mark != lzwlen) return UNC_ERR_CORRUPT;
            blk = w->lzw;
            if (rleused) {
                err = nf_rle(r, w->lzw, rlelen, esc);
                if (err != UNC_OK) return err;
                blk = w->rle;
            }
        } else {
            /* Stored, or only run-length coded: the block's bytes, and for
             * a last block that is not RLE, the zeros that pad it. */
            uint32_t n = rleused ? rlelen : (r->left < NF_BLOCK ? r->left : NF_BLOCK);
            err = nf_read(r, w->lzw, n);
            if (err != UNC_OK) return err;
            blk = w->lzw;
            if (rleused) {
                err = nf_rle(r, w->lzw, rlelen, esc);
                if (err != UNC_OK) return err;
                blk = w->rle;
            } else if (n < NF_BLOCK) {
                if (n < write) return UNC_ERR_CORRUPT;
                {
                    uint32_t z;
                    for (z = n; z < NF_BLOCK; z++) w->lzw[z] = 0;
                }
            }
            r->entry = NF_FIRSTCODE;
            r->resetfix = 0;
        }
        err = nf_put(r, fork, blk, write);
        if (err != UNC_OK) return err;
        if (!two) r->chunk = unc_crc16_xmodem(r->chunk, blk, NF_BLOCK);
        total -= write;
    }
    if (!two && r->chunk != filecrc) return UNC_ERR_CRC;
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* 12- and 16-bit UNIX compress, and deflate                           */
/* ------------------------------------------------------------------ */

/* Source: Lzc.c, Nu_ExpandLZC and Nu_LZC_decompress: the thread is a
 * whole compress(1) file, its 1F 9D magic and flags byte (5 low bits the
 * maximum code width, 0x80 block mode) included, so the .Z reader of
 * this engine (unc_lzw.c, as fmt_exo.c's unc_compressz_extract drives it)
 * reads it. */
static int nf_lzc(NfRun *r, UncFork fork, uint32_t total)
{
    UncLzw z;
    uint8_t h[3];
    int err;
    int32_t got;

    err = nf_read(r, h, 3);
    if (err != UNC_OK) return err;
    if (h[0] != 0x1f || h[1] != 0x9d || (h[2] & 0x1f) > 16 || (h[2] & 0x1f) < 9)
        return UNC_ERR_CORRUPT;
    err = unc_lzw_init(&z, r->c->al, &r->in, h[2] & 0x1f, h[2] & 0x80,
                       r->left);
    if (err != UNC_OK) return err;
    while (total > 0) {
        uint32_t k = total < NF_STAGE ? total : NF_STAGE;
        got = unc_lzw_read(&z, r->w->stage, (int32_t)k);
        if (got < 0) { err = (int)got; break; }
        if (got == 0) { err = UNC_ERR_CORRUPT; break; }
        err = nf_put(r, fork, r->w->stage, (uint32_t)got);
        if (err != UNC_OK) break;
        total -= (uint32_t)got;
    }
    unc_lzw_free(&z, r->c->al);
    return err;
}

static int nf_emit(void *ctx, const uint8_t *p, int32_t n)
{
    NfRun *r = (NfRun *)ctx;
    return nf_put(r, r->fork, p, (uint32_t)n);
}

/* Source: Deflate.c, Nu_ExpandDeflate: zlib's inflateInit, so the thread is
 * a zlib stream (RFC 1950: method 8 in the low nibble of the first byte,
 * the pair a multiple of 31, no preset dictionary; its Adler-32 is not read)
 * round a deflate stream (reference/notes/rfc1951.txt, and puff.c, which
 * the engine's canonical-Huffman reader already cites). This is not
 * unc_inflate_raw: that is zlib, 21 KB of an image, and this is the codes
 * the codecs image has already, in the 14 KB a 400 KB floppy had left. */
#define NF_WIN 32768u

typedef struct NfInfl {
    UncCanon lit, dist;
    UncBitIn bi;
    uint8_t  win[NF_WIN];
    uint32_t pos, total;
    uint32_t n;                    /* staged */
} NfInfl;

static int nf_ipush(NfRun *r, NfInfl *z, uint8_t b)
{
    uint8_t *st = r->w->stage;
    if (z->pos >= z->total) return UNC_ERR_CORRUPT;
    z->win[z->pos++ & (NF_WIN - 1u)] = b;
    st[z->n++] = b;
    if (z->n == NF_STAGE) {
        int err = nf_put(r, r->fork, st, z->n);
        z->n = 0;
        return err;
    }
    return UNC_OK;
}

/* RFC 1951 3.2.5: the length and distance codes' bases and extra bits. */
static const uint16_t nf_lbase[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17,
    19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t nf_lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2,
    2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t nf_dbase[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49,
    65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
    8193, 12289, 16385, 24577 };
static const uint8_t nf_dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5,
    6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

/* The symbols of one block's codes. */
static int nf_icodes(NfRun *r, NfInfl *z)
{
    for (;;) {
        int sym = unc_canon_decode(&z->lit, &z->bi);
        if (sym < 0) return z->bi.err != UNC_OK ? z->bi.err : UNC_ERR_CORRUPT;
        if (sym < 256) {
            int err = nf_ipush(r, z, (uint8_t)sym);
            if (err != UNC_OK) return err;
        } else if (sym == 256) {
            return UNC_OK;
        } else {
            int32_t x;
            int ds;
            uint32_t len, dist, i;
            sym -= 257;
            if (sym >= 29) return UNC_ERR_CORRUPT;
            x = unc_bitin_bits_le(&z->bi, nf_lext[sym]);
            if (x < 0) return z->bi.err;
            len = nf_lbase[sym] + (uint32_t)x;
            ds = unc_canon_decode(&z->dist, &z->bi);
            if (ds < 0 || ds >= 30) return UNC_ERR_CORRUPT;
            x = unc_bitin_bits_le(&z->bi, nf_dext[ds]);
            if (x < 0) return z->bi.err;
            dist = nf_dbase[ds] + (uint32_t)x;
            if (dist > z->pos) return UNC_ERR_CORRUPT;
            for (i = 0; i < len; i++) {
                int err = nf_ipush(r, z, z->win[(z->pos - dist) & (NF_WIN - 1u)]);
                if (err != UNC_OK) return err;
            }
        }
    }
}

/* puff.c, dynamic(): the code lengths' own code, then the two. */
static int nf_idynamic(NfRun *r, NfInfl *z)
{
    static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4,
                                       12, 3, 13, 2, 14, 1, 15 };
    uint8_t lens[320];
    int32_t nlen, ndist, ncode, i, v;
    int err;

    (void)r;
    nlen = unc_bitin_bits_le(&z->bi, 5);
    ndist = unc_bitin_bits_le(&z->bi, 5);
    ncode = unc_bitin_bits_le(&z->bi, 4);
    if (nlen < 0 || ndist < 0 || ncode < 0) return z->bi.err;
    nlen += 257;
    ndist += 1;
    ncode += 4;
    if (nlen > 286 || ndist > 30) return UNC_ERR_CORRUPT;
    for (i = 0; i < 19; i++) lens[i] = 0;
    for (i = 0; i < ncode; i++) {
        v = unc_bitin_bits_le(&z->bi, 3);
        if (v < 0) return z->bi.err;
        lens[order[i]] = (uint8_t)v;
    }
    err = unc_canon_build_le(&z->dist, lens, 19);       /* it, for now */
    if (err != UNC_OK) return err;
    {
        uint8_t all[320];
        int32_t at = 0;
        while (at < nlen + ndist) {
            int sym = unc_canon_decode(&z->dist, &z->bi);
            uint8_t val = 0;
            int32_t rep;
            if (sym < 0) return z->bi.err != UNC_OK ? z->bi.err : UNC_ERR_CORRUPT;
            if (sym < 16) {
                all[at++] = (uint8_t)sym;
                continue;
            }
            if (sym == 16) {
                if (at == 0) return UNC_ERR_CORRUPT;
                val = all[at - 1];
                rep = unc_bitin_bits_le(&z->bi, 2);
                if (rep >= 0) rep += 3;
            } else if (sym == 17) {
                rep = unc_bitin_bits_le(&z->bi, 3);
                if (rep >= 0) rep += 3;
            } else {
                rep = unc_bitin_bits_le(&z->bi, 7);
                if (rep >= 0) rep += 11;
            }
            if (rep < 0) return z->bi.err;
            if (at + rep > nlen + ndist) return UNC_ERR_CORRUPT;
            while (rep-- > 0) all[at++] = val;
        }
        if (all[256] == 0) return UNC_ERR_CORRUPT;     /* no end of block */
        err = unc_canon_build_le(&z->lit, all, nlen);
        if (err != UNC_OK) return err;
        err = unc_canon_build_le(&z->dist, all + nlen, ndist);
        if (err != UNC_OK) return err;
    }
    return UNC_OK;
}

static int nf_deflate(NfRun *r, UncFork fork, uint32_t total)
{
    uint8_t h[2], lens[288];
    NfInfl *z;
    int err, final;

    err = nf_read(r, h, 2);
    if (err != UNC_OK) return err;
    if ((h[0] & 0x0f) != 8 || (h[1] & 0x20) ||
        ((uint32_t)h[0] * 256u + h[1]) % 31u)
        return UNC_ERR_CORRUPT;
    z = (NfInfl *)unc_alloc(r->c->al, (uint32_t)sizeof *z);
    if (!z) return UNC_ERR_MEM;
    r->fork = fork;
    z->pos = z->n = 0;
    z->total = total;
    unc_bitin_init_le(&z->bi, &r->in);
    do {
        int32_t v = unc_bitin_bits_le(&z->bi, 3);
        if (v < 0) { err = z->bi.err; break; }
        final = v & 1;
        v >>= 1;
        if (v == 0) {                                   /* stored */
            int32_t len, nlen, k;
            unc_bitin_align(&z->bi);
            len = unc_bitin_bits_le(&z->bi, 16);
            nlen = unc_bitin_bits_le(&z->bi, 16);
            if (len < 0 || nlen < 0) { err = z->bi.err; break; }
            if ((len ^ nlen) != 0xffff) { err = UNC_ERR_CORRUPT; break; }
            for (k = 0; k < len && err == UNC_OK; k++) {
                int32_t b = unc_bitin_bits_le(&z->bi, 8);
                if (b < 0) { err = z->bi.err; break; }
                err = nf_ipush(r, z, (uint8_t)b);
            }
        } else if (v == 1) {                            /* fixed */
            int i;
            for (i = 0; i < 144; i++) lens[i] = 8;
            for (; i < 256; i++) lens[i] = 9;
            for (; i < 280; i++) lens[i] = 7;
            for (; i < 288; i++) lens[i] = 8;
            err = unc_canon_build_le(&z->lit, lens, 288);
            for (i = 0; i < 30; i++) lens[i] = 5;
            if (err == UNC_OK) err = unc_canon_build_le(&z->dist, lens, 30);
            if (err == UNC_OK) err = nf_icodes(r, z);
        } else if (v == 2) {                            /* dynamic */
            err = nf_idynamic(r, z);
            if (err == UNC_OK) err = nf_icodes(r, z);
        } else {
            err = UNC_ERR_CORRUPT;
        }
    } while (err == UNC_OK && !final);
    if (err == UNC_OK && z->n) err = nf_put(r, fork, r->w->stage, z->n);
    if (err == UNC_OK && z->pos != total) err = UNC_ERR_CORRUPT;
    unc_free(r->c->al, z);
    return err;
}

/* Source: Bzip2.c, Nu_ExpandBzip2: a bzip2 stream, libbz2's. */
static int nf_bzip2(NfRun *r, UncFork fork, uint32_t total)
{
    r->fork = fork;
    return unc_bz2_decode(&r->in, r->c->al, total, nf_emit, r, r->w->stage,
                          NF_STAGE);
}

/* ------------------------------------------------------------------ */
/* A thread to a fork                                                  */
/* ------------------------------------------------------------------ */

static int nf_known(uint16_t fmt)
{
    return fmt <= NF_F_BZIP2;
}

/* Source: Expand.c, Nu_ExpandStream, and Thread.c, Nu_ThreadHasCRC. */
static int nf_expand(NfRun *r, const NfThread *t, UncFork fork, int version)
{
    int err;

    if (!t->eof && !t->comp) return UNC_OK;       /* an empty file */
    if (!nf_known(t->fmt)) return UNC_ERR_UNSUPPORTED;
    err = nf_goto(r, t->at);
    if (err != UNC_OK) return err;
    r->left = t->comp;
    r->used = 0;
    r->crc = 0xffff;                              /* kNuInitialThreadCRC */
    switch (t->fmt) {
    case NF_F_STORED:
        if (t->comp < t->out) return UNC_ERR_CORRUPT;
        err = nf_stored(r, fork, t->out);
        break;
    case NF_F_SQ:
        if (t->comp < 3) return UNC_ERR_CORRUPT;
        err = nf_sq(r, fork);
        break;
    case NF_F_LZW1:
    case NF_F_LZW2:
        if (t->comp && !t->out) return UNC_ERR_CORRUPT;
        err = nf_lzw(r, fork, t->out, t->fmt == NF_F_LZW2);
        break;
    case NF_F_LZC12:
    case NF_F_LZC16:
        err = nf_lzc(r, fork, t->out);
        break;
    case NF_F_DEFLATE:
        err = nf_deflate(r, fork, t->out);
        break;
    default:
        err = nf_bzip2(r, fork, t->out);
        break;
    }
    if (err == UNC_OK && version >= 3 && r->crc != t->crc) err = UNC_ERR_CRC;
    return err;
}

/* ------------------------------------------------------------------ */
/* The entry                                                           */
/* ------------------------------------------------------------------ */

/* A NuFX date: second, minute, hour, year - 1900, day - 1, month - 1,
 * 0, weekday. Source: NufxLib.h, NuDateTime; a year below 40 is 2000+
 * (nulib2's Binary2.c, "P8 uses 0-39 for 2000-2039"); a field out of
 * range and an all-zero date are "not stated" (List.c, FormatDateShort). */
static uint32_t nf_date(const uint8_t *d)
{
    uint32_t y = d[3], mo = d[5], dy = d[4], hh = d[2], mm = d[1], ss = d[0];

    if (!(d[0] | d[1] | d[2] | d[3] | d[4] | d[5] | d[6] | d[7])) return 0;
    if (dy > 30 || mo > 11 || hh > 23 || mm > 59 || ss > 59) return 0;
    if (y < 40) y += 100;
    if (y < 80) return 0;
    y -= 80;                          /* a DOS date's year: since 1980 */
    if (y > 127) return 0;
    {
        uint32_t t = unc_dos_to_mac((y << 9) | ((mo + 1) << 5) | (dy + 1),
                                    (hh << 11) | (mm << 5));
        return t ? t + ss : 0;
    }
}

/* ProDOS file type and auxiliary type to an HFS type and creator.
 * Source: reference/ciderpress2 DiskArc/FileAttribs.cs, ProDOSToHFS, and
 * its constants: creator 'pdos' except for a disk image, which is
 * 'dCpy'/'dImg'; TXT/$0000 is TEXT, NON/$0000 is BINA, SYS is PSYS, S16
 * (but not an $DBxx aux) is PS16, MDI/$0000 MIDI, SND/$0000 AIFF and
 * $0001 AIFC, LBR/$0005 dImg, and anything else 'p', the type, the aux. */
static void nf_types(UncEntryInfo *e, uint32_t pt, uint32_t aux)
{
    uint32_t type, creator = 0x70646f73u;          /* 'pdos' */

    pt &= 0xff;
    aux &= 0xffff;
    if (pt == 0x00 && aux == 0) type = 0x42494e41u;               /* BINA */
    else if (pt == 0x04 && aux == 0) type = 0x54455854u;          /* TEXT */
    else if (pt == 0xff) type = 0x50535953u;                      /* PSYS */
    else if (pt == 0xb3 && (aux & 0xff00u) != 0xdb00u) type = 0x50533136u;
    else if (pt == 0xd7 && aux == 0) type = 0x4d494449u;          /* MIDI */
    else if (pt == 0xd8 && aux == 0) type = 0x41494646u;          /* AIFF */
    else if (pt == 0xd8 && aux == 1) type = 0x41494643u;          /* AIFC */
    else if (pt == 0xe0 && aux == 5) {
        creator = 0x64437079u;                                    /* dCpy */
        type = 0x64496d67u;                                       /* dImg */
    } else {
        type = 0x70000000u | (pt << 16) | aux;
    }
    e->type = type;
    e->creator = creator;
}

/* The name of a record, a path of its separator's components. */
static void nf_path(UncEntryInfo *e, const uint8_t *s, uint32_t n, uint8_t sep)
{
    uint32_t i = 0;

    while (i < n) {
        uint32_t j = i;
        while (j < n && (!sep || s[j] != sep)) j++;
        if (j > i) unc_entry_path_append(e, s + i, j - i);
        i = j + 1;
    }
}

/* Nu_StripHiIfAllSet: a name every byte of which has the high bit set
 * is ASCII written with it on. */
static void nf_strip(uint8_t *s, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (!(s[i] & 0x80)) return;
    for (i = 0; i < n; i++) s[i] &= 0x7f;
}

/* One record: its entry, forks and all. UNC_OK when the walk may go on,
 * else what ends it. `next` is where the record after it begins. */
static int nf_record(NfRun *r, uint32_t at, uint32_t *next)
{
    UncCtx *c = r->c;
    NfWork *w = r->w;
    uint8_t *h = w->hdr;
    NfThread th[NF_MAXTHREADS];
    const NfThread *data = NULL, *disk = NULL, *rsrc = NULL, *nm = NULL;
    UncEntryInfo e;
    uint32_t attr, nthreads, hlen, fnlen, off, i, nlen = 0, ver, opt;
    uint32_t ptype, paux, access_unused;
    int err, sret, eerr = UNC_OK;
    uint8_t sep;

    (void)access_unused;
    err = nf_goto(r, at);
    if (err != UNC_OK) return err;
    err = nf_raw(r, h, NF_RECFIX);
    if (err != UNC_OK) return err == UNC_ERR_TRUNCATED ? err : err;
    /* Source: Record.c, kNufxID: "NuFX" with its alternating high bits. */
    if (h[0] != 0x4e || h[1] != 0xf5 || h[2] != 0x46 || h[3] != 0xd8)
        return UNC_ERR_CORRUPT;
    attr = unc_get_u16le(h + 6);
    ver = unc_get_u16le(h + 8);
    nthreads = unc_get_u32le(h + 10);
    if (attr < NF_RECFIX || attr > NF_MAXATTR || ver > NF_MAXVERSION ||
        nthreads > NF_MAXTHREADS)
        return UNC_ERR_CORRUPT;
    err = nf_raw(r, h + NF_RECFIX, attr - NF_RECFIX);
    if (err != UNC_OK) return err;
    fnlen = unc_get_u16le(h + attr - 2);
    if (fnlen > NF_MAXNAME) return UNC_ERR_CORRUPT;
    hlen = attr + fnlen + nthreads * NF_THREADHDR;
    err = nf_raw(r, h + attr, hlen - attr);
    if (err != UNC_OK) return err;
    if (unc_crc16_xmodem(0, h + 6, (int32_t)(hlen - 6)) != unc_get_u16le(h + 4))
        return UNC_ERR_CRC;

    /* The option list (version 1 and up), as NufxLib clamps it. */
    opt = ver > 0 ? unc_get_u16le(h + 56) : 0;
    if (ver > 0 && opt + 58u > attr - 2u) opt = attr - 2u > 58u ? attr - 2u - 58u : 0;

    off = hlen;
    for (i = 0; i < nthreads; i++) {
        const uint8_t *p = h + attr + fnlen + i * NF_THREADHDR;
        NfThread *t = &th[i];
        t->cls = unc_get_u16le(p);
        t->fmt = unc_get_u16le(p + 2);
        t->kind = unc_get_u16le(p + 4);
        t->crc = unc_get_u16le(p + 6);
        t->eof = unc_get_u32le(p + 8);
        t->comp = unc_get_u32le(p + 12);
        t->at = at + off;
        t->out = t->eof;
        if (t->comp > UNC_U32_MAX - off) return UNC_ERR_CORRUPT;
        off += t->comp;
        if (t->cls == NF_C_DATA && t->kind == NF_K_DATA && !data) data = t;
        else if (t->cls == NF_C_DATA && t->kind == NF_K_RSRC && !rsrc) rsrc = t;
        else if (t->cls == NF_C_DATA && t->kind == NF_K_DISK && !disk) {
            /* Source: Thread.c, Nu_ReadThreadHeaders: the EOF of a disk
             * image is not trusted; it is the record's blocks times its
             * block size (the storage type, up to 13: 512). */
            uint32_t st = unc_get_u16le(h + 30), blocks = unc_get_u32le(h + 26);
            uint32_t bs = st <= 13 ? 512u : st;
            if (st == 256 && blocks == 280 && unc_get_u16le(h + 14) == 2) bs = 512;
            if (blocks && bs > UNC_U32_MAX / blocks) return UNC_ERR_TOOLARGE;
            t->out = blocks * bs;
            disk = t;
        } else if (t->cls == NF_C_NAME && t->kind == 0 && !nm) nm = t;
    }
    *next = at + off;
    if (!data) data = disk;           /* a disk image is the data fork */
    if (!data && !rsrc) return UNC_OK;             /* nothing to extract */

    /* The name: the filename thread is preferred over the one in the
     * record (Thread.c, Nu_ScanThreads). */
    sep = (uint8_t)(unc_get_u16le(h + 16) & 0xff);
    if (nm) {
        nlen = nm->eof < nm->comp ? nm->eof : nm->comp;
        if (nm->comp > NF_MAXNAME) return UNC_ERR_CORRUPT;
        err = nf_goto(r, nm->at);
        if (err != UNC_OK) return err;
        r->left = nlen;
        err = nf_read(r, w->name, nlen);
        if (err != UNC_OK) return err;
    } else if (fnlen) {
        nlen = fnlen;
        for (i = 0; i < fnlen; i++) w->name[i] = h[attr + i];
    }
    for (i = 0; i < nlen; i++)
        if (!w->name[i]) break;
    nlen = i;
    nf_strip(w->name, nlen);
    {   /* leading separators */
        uint32_t lead = 0;
        while (lead < nlen && sep && w->name[lead] == sep) lead++;
        for (i = lead; i < nlen; i++) w->name[i - lead] = w->name[i];
        nlen -= lead;
    }

    unc_entry_clear(&e);
    if (nlen) nf_path(&e, w->name, nlen, sep);
    else unc_entry_set_name(&e, (const uint8_t *)"unnamed", 7);
    ptype = unc_get_u32le(h + 22);
    paux = unc_get_u32le(h + 26);
    if (disk && data == disk) {
        e.type = e.creator = 0;       /* a disk image: not a ProDOS file */
    } else if ((unc_get_u16le(h + 14) == 1 || unc_get_u16le(h + 14) == 5) &&
               opt >= 16 && (unc_get_u32be(h + 58) | unc_get_u32be(h + 62))) {
        /* Source: CiderPress II, NuFX_FileEntry.cs, HFSFileType. */
        e.type = unc_get_u32be(h + 58);
        e.creator = unc_get_u32be(h + 62);
    } else {
        nf_types(&e, ptype, paux);
    }
    e.create_date = nf_date(h + 32);
    e.mod_date = nf_date(h + 40);
    e.data_size = data ? data->out : 0;
    e.rsrc_size = rsrc ? rsrc->out : 0;
    e.comp_data_size = data ? data->comp : 0;
    e.comp_rsrc_size = rsrc ? rsrc->comp : 0;
    e.method_data = data ? (uint8_t)data->fmt : 0;
    e.method_rsrc = rsrc ? (uint8_t)rsrc->fmt : 0;

    sret = c->sink->begin_entry(c->sink->ctx, &e);
    if (sret < 0) return UNC_ERR_SINK;
    if (sret > 0) return UNC_OK;
    if (!c->opt.list_only) {
        if (data) eerr = nf_expand(r, data, UNC_FORK_DATA, (int)ver);
        if (eerr == UNC_OK && rsrc)
            eerr = nf_expand(r, rsrc, UNC_FORK_RSRC, (int)ver);
    }
    if (c->sink->end_entry(c->sink->ctx, eerr) < 0) return UNC_ERR_SINK;
    return unc_fatal(eerr) || eerr == UNC_ERR_TRUNCATED ? eerr : UNC_OK;
}

/* Where the NuFile ID is: 0, or after the wrappers a Binary II block and a
 * GS/OS self-extractor put in front (Archive.c, Nu_ReadMasterHeader). Read
 * with unc_read_at, which counts nothing as progress: the archive is then
 * read from there, once. */
static int nf_start(NfRun *r, uint32_t *at)
{
    uint8_t *b = r->w->hdr;

    *at = 0;
    if (unc_read_at(r->c->io, 0, b, 3) != UNC_OK) return UNC_ERR_FORMAT;
    if (b[0] == 0x0a && b[1] == 0x47 && b[2] == 0x4c) {       /* Binary II */
        uint8_t last;
        if (unc_read_at(r->c->io, NF_BNY - 1, &last, 1) != UNC_OK || last != 0)
            return UNC_ERR_FORMAT;                     /* a real BNY */
        *at = NF_BNY;
        if (unc_read_at(r->c->io, *at, b, 3) != UNC_OK) return UNC_ERR_FORMAT;
    }
    if (b[0] == 0xa2 && b[1] == 0x2e && b[2] == 0x00)      /* self-extractor */
        *at += NF_SEA;
    return UNC_OK;
}

int unc_nufx_extract(UncCtx *c)
{
    NfRun r;
    NfWork *w;
    uint8_t *m;
    uint32_t at, nrec, i;
    int err;

    w = (NfWork *)unc_alloc(c->al, (uint32_t)sizeof *w);
    if (!w) return UNC_ERR_MEM;
    r.c = c;
    r.w = w;
    err = nf_start(&r, &at);
    if (err != UNC_OK) goto out;
    err = nf_open(&r, at);
    if (err != UNC_OK) goto out;
    m = w->hdr;
    err = nf_raw(&r, m, NF_MASTER);
    if (err != UNC_OK) { err = UNC_ERR_FORMAT; goto out; }
    /* Source: Archive.c, kNuMasterID. */
    if (m[0] != 0x4e || m[1] != 0xf5 || m[2] != 0x46 || m[3] != 0xe9 ||
        m[4] != 0x6c || m[5] != 0xe5) { err = UNC_ERR_FORMAT; goto out; }
    if (unc_get_u16le(m + 28) > NF_MAXMASTERV) { err = UNC_ERR_UNSUPPORTED; goto out; }
    if (unc_crc16_xmodem(0, m + 8, NF_MASTER - 8) != unc_get_u16le(m + 6)) {
        err = UNC_ERR_CRC;
        goto out;
    }
    nrec = unc_get_u32le(m + 8);
    at += NF_MASTER;
    for (i = 0; i < nrec; i++) {
        err = nf_record(&r, at, &at);
        if (err != UNC_OK) {
            if (err == UNC_ERR_TRUNCATED) err = UNC_OK;
            break;
        }
    }
out:
    unc_free(c->al, w);
    return err;
}
