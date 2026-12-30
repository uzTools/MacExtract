/*
 * fmt_arc.c — ARC archives (.arc), the SEA/PKARC family, plus the
 * ArcMac container that wraps each entry in Macintosh metadata.
 *
 * Sources (transcribed, never guessed):
 *   docs/formats/arc-container-and-coders.md — this project's own
 *       description, derived 2026-09-20 from archives ARC 5.21q
 *       wrote here (tools/derive_arc.py): the member HEADER, the
 *       RLE90 filter, method 4's node-pair Huffman tree, method 8's
 *       leading width byte and LZW, and method 9's LZW without
 *       either. Methods 1, 2, 3, 4, 8 and 9 of the corpus fixture
 *       are read back by that note's rules alone.
 *   reference/arc/arcunp.c, arcsvc.c         — ARC 5.21q's own reader:
 *       methods 1 to 9 (unpack()'s switch), which of them run through
 *       the 0x90 run filter (putb_ncr: 3, 4, 6, 7 and 8; 1, 2, 5 and 9
 *       do not), method 8's width byte of 12 (arclzw.c, decomp(), CRBITS),
 *       and the CRC: crcbuf() from 0 over the DECODED bytes, the 0xA001
 *       table. The header walk itself is the note above since 2026-09-20.
 *   reference/deark/modules/arc.c            — the methods ARC 5.21q
 *       does not know, as deark's table names them: 0x14..0x16, ARC 7's
 *       informational items; 0x1e and 0x1f, a subdirectory and its end;
 *       Spark's high bit, 12 more header bytes, its 0x80 end marker and
 *       its 0xff, Unix compress behind one byte whose low five bits are
 *       the width (src/fmtutil-lzw.c, the ARC 1-byte header).
 *   reference/arc/arclzw.c, arcunp.c        — SEA's own reader for
 *       methods 5, 6 and 7, which ARC 5.21q reads and no longer
 *       writes: the hashed table, its two hash functions and the
 *       12-bit codes (docs/formats/arc-container-and-coders.md,
 *       *Methods 5, 6 and 7*).
 *   PAK 2.51's own reader for method 0x0a — the method-10 decoder in
 *       the self-extractor PAK.EXE carries, read in 8086 code
 *       (docs/formats/arc-container-and-coders.md, *Method 10,
 *       Crushed*).
 *   reference/deark/src/fmtutil-lzh.c        — method 0x0b, the
 *       "PAK/ARC Distilled" section, the reading this file follows.
 *   reference/arc/arccode.c, arc.c           — ARC 5.21q's own source:
 *       the garble (codebuf(), reset per member by setcode()) and the
 *       upper-casing of `g`'s password; measured against its output by
 *       tools/derive_arc.py --garble since 2026-11-09.
 *   reference/notes/ArcMac.DOC               — ArcMac's own specification,
 *       section "ArcMac File Structure": the header as a Pascal record,
 *       every offset fmt_arc_priv.h names, the fork lengths as the
 *       "unarced" sizes an entry's length is taken from, and their byte
 *       order ("stored in archive using Intel 80xxx byte sex").
 *
 * What no document states is which fork an ArcMac payload starts with.
 * That was MEASURED — ArcMac 1.3c archiving a two-fork file under an
 * emulated Mac Plus, tools/vmac/arcmac.py — and it is the data fork.
 *
 * Methods 8, 9 and 0x7f are Unix compress with the parameters the
 * method fixes, so they run through unc_lzw.c unchanged.
 *
 * Methods 0x0a (Crushed) and 0x0b (Distilled) belong to PAK, from
 * NoGate Consulting — NOT to PKARC/PKPAK, which this project believed
 * for a year (BLOCKERS.md). Two things about them are not in
 * XADMaster:
 *
 *   - Distilled's 8 KB window starts full of SPACES, as LZHUF.C's
 *     does. XADMaster starts it at zero and so decodes any match that
 *     reaches back past the start of the data to the wrong bytes —
 *     6 of the 10 members of a real archive (DECISIONS.md).
 *   - Method 0x0a is AMBIGUOUS: ARC 7.x ("ARC Plus") uses the same
 *     number for Trimmed, a different algorithm. arc_dialect()
 *     decides which, once per archive (ARC_F_TRIMMED below).
 *
 * Harness: tests/harness/run_arc.py
 * Harness: tests/harness/run_pak.py
 * Harness: tests/harness/run_arcplus.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"
#include "fmt_arc_priv.h"
#include "fmt_arcpak_priv.h"
#include "unc_date.h"

/* Methods. Source: ARC 5.21q's arcunp.c for 1..9, PAK's (below) for
 * 0x0a and 0x0b, deark's modules/arc.c for the rest. */

/* Informational items, not members: an ordinary header whose payload
 * is metadata. ARC 7.x writes 0x14 first in every archive it makes,
 * which is why an ARC+Plus file was not recognised as ARC at all until
 * these were walked (neither `unar` nor deark-less tooling reads one).
 * They are skipped: what they carry is a version string and per-file
 * notes this extractor has nothing to do with. */

/* Carried in the `method` int above the byte a header holds: this
 * archive's 0x0a is ARC 7.x's Trimmed, not PAK's Crushed. The two
 * share a method number and are different algorithms, so the decision
 * is the ARCHIVE's, taken once by arc_dialect() and then travelling
 * with the entry — including through the password path, which decodes
 * the same entry up to four times. */
#define ARC_F_TRIMMED     0x1000


/* ArcMac field offsets. Source: reference/notes/ArcMac.DOC, "ArcMac
 * File Structure". */

/* ------------------------------------------------------------------ */
/* Squeeze                                                            */
/* ------------------------------------------------------------------ */

/* One step down the tree: the child of `node` on `bit`, ARC_TREE_LEAF
 * with *sym set, or ARC_TREE_BAD. The table builder walks with this same
 * function, so a table can never disagree with the walk. */
static int32_t arc_squeeze_step(const ArcDec *d, int32_t node, int bit,
                                int32_t *sym);

/* The first-bits table over the Squeeze tree (the block in
 * fmt_arcpak_priv.h says what it is): filled by RUNNING the walk, through
 * the same step function the decoder uses, over every window value. */
static void arc_sq_table(const ArcDec *d)
{
    uint32_t w;

    for (w = 0; w < ARC_FAST_SIZE; w++) {
        int32_t node = 0, sym = 0;
        int i;
        d->sq_fast[w] = 0;
        for (i = 0; i < ARC_FAST_BITS; i++) {
            node = arc_squeeze_step(d, node, (int)((w >> i) & 1u), &sym);
            if (node == ARC_TREE_LEAF) {
                /* A symbol the walk would refuse is left out, so the
                 * walk runs and refuses it exactly as it always did. */
                if (sym >= 0 && sym < 4096)
                    d->sq_fast[w] = (uint16_t)(((uint32_t)(i + 1) << 12)
                                               | (uint32_t)sym);
                break;
            }
            if (node == ARC_TREE_BAD) break;
        }
    }
}

static int arc_squeeze_init(ArcDec *d)
{
    int32_t i;
    int lo, hi, pairs;

    lo = unc_bufin_next(d->in);
    hi = unc_bufin_next(d->in);
    if (lo < 0 || hi < 0) return UNC_ERR_TRUNCATED;
    pairs = lo | (hi << 8);
    d->numnodes = (int32_t)pairs * 2;
    if (d->numnodes >= ARC_SQ_MAXNODES || d->numnodes < 2) return UNC_ERR_CORRUPT;

    for (i = 0; i < d->numnodes; i++) {
        int a = unc_bufin_next(d->in), b = unc_bufin_next(d->in);
        if (a < 0 || b < 0) return UNC_ERR_TRUNCATED;
        d->nodes[i] = (int16_t)(uint16_t)(a | (b << 8));
    }
    unc_bitin_init_le(&d->bit, d->in);
    d->sq_eof = 0;
    arc_sq_table(d);
    return UNC_OK;
}

/* -1 = end of stream, -2 = corrupt/short. */
static int32_t arc_squeeze_step(const ArcDec *d, int32_t node, int bit,
                                int32_t *sym)
{
    int32_t v;
    if (2 * node + bit >= d->numnodes) return ARC_TREE_BAD;
    v = d->nodes[2 * node + bit];
    if (v < 0) { *sym = -(v + 1); return ARC_TREE_LEAF; }
    return v;
}

static int arc_squeeze_byte(ArcDec *d)
{
    int32_t node = 0, sym = 0;
    int depth = 0;

    if (d->sq_eof) return -1;

    if (unc_bitin_fill(&d->bit, ARC_FAST_BITS)) {
        unsigned e = d->sq_fast[d->bit.bitbuf & ARC_FAST_MASK];
        if (e) {
            d->bit.nbits -= (int32_t)(e >> 12);
            d->bit.bitbuf >>= (e >> 12);
            sym = (int32_t)(e & 0xFFFu);
            if (sym == 256) { d->sq_eof = 1; return -1; }
            if (sym > 255) return -2;
            return (int)sym;
        }
    }

    for (;;) {
        int bit = unc_bitin_bit(&d->bit);
        if (bit < 0) return -1;                 /* input ran out */
        node = arc_squeeze_step(d, node, bit, &sym);
        if (node == ARC_TREE_LEAF) {
            if (sym == 256) { d->sq_eof = 1; return -1; }
            if (sym < 0 || sym > 255) return -2;
            return (int)sym;
        }
        if (node == ARC_TREE_BAD) return -2;
        if (++depth > 64) return -2;            /* cyclic tree */
    }
}

/* ------------------------------------------------------------------ */
/* Crunch (methods 5, 6, 7)                                           */
/*                                                                    */
/* Source: reference/arc/arclzw.c, SEA's own reader — init_ucr(),     */
/* getb_ucr(), upd_tab(), hash(), oldh(), newh(), eolist() — and      */
/* arcunp.c, which runs 5 alone, 6 into RLE90 and 7 into RLE90 with   */
/* the other hash; docs/formats/arc-container-and-coders.md, *Methods */
/* 5, 6 and 7*. Twelve-bit codes, the first of each pair taking a     */
/* byte and the top half of the next: most significant bit first.     */
/* A code is a SLOT: the encoder put each new string where the hash of */
/* (its prefix + its last byte) lands, so the reader must put it in    */
/* the same place or every later code reads another string.           */
/* ------------------------------------------------------------------ */

static void arc_crunch_add(ArcDec *d, int32_t pred, int foll)
{
    uint32_t key = (uint32_t)(pred + foll) & 0xffffu, slot, last;

    if (d->fast) {
        slot = (key * 15073u) & 0xfffu;
    } else {
        key |= 0x0800u;                  /* the middle twelve bits of */
        slot = ((key * key) >> 6) & 0xfffu;     /* the key squared    */
    }
    if (d->parent[slot] != ARC_CRUNCH_FREE) {
        /* Taken: the end of this slot's chain, then the first free
         * slot from 101 past it, and the chain extended to it. */
        while (d->next[slot]) slot = d->next[slot];
        last = slot;
        slot = (slot + 101u) & 0xfffu;
        while (d->parent[slot] != ARC_CRUNCH_FREE)
            slot = (slot + 1u) & 0xfffu;
        d->next[last] = (uint16_t)slot;
    }
    d->parent[slot] = (int16_t)pred;
    d->cbyte[slot] = (uint8_t)foll;
    d->next[slot] = 0;
}

static int arc_crunch_byte(ArcDec *d)
{
    int32_t code, slot, p;

    if (!d->started) {
        for (slot = 0; slot < ARC_CRUNCH_SIZE; slot++) {
            d->parent[slot] = ARC_CRUNCH_FREE;
            d->next[slot] = 0;
        }
        for (slot = 0; slot < 256; slot++)
            arc_crunch_add(d, ARC_CRUNCH_ROOT, (int)slot);
        d->numfree = ARC_CRUNCH_SIZE - 256;
        unc_bitin_init(&d->bit, d->in);
        code = unc_bitin_bits(&d->bit, 12);
        if (code < 0) return -1;
        if (d->parent[code] != ARC_CRUNCH_ROOT) return -2;
        d->lastcode = code;
        d->lastbyte = d->cbyte[code];
        d->sp = 0;
        d->started = 1;
        return d->lastbyte;
    }
    if (!d->sp) {
        code = unc_bitin_bits(&d->bit, 12);
        if (code < 0) return -1;                 /* end of input */
        slot = code;
        if (d->parent[slot] == ARC_CRUNCH_FREE) {
            /* Not yet in the table: the previous string and its own
             * first byte. */
            slot = d->lastcode;
            d->stack[d->sp++] = (uint8_t)d->lastbyte;
        }
        while ((p = d->parent[slot]) >= 0) {
            if (d->sp >= ARC_STACK_SIZE - 1) return -2;
            d->stack[d->sp++] = d->cbyte[slot];
            slot = p;
        }
        if (p != ARC_CRUNCH_ROOT) return -2;
        d->lastbyte = d->cbyte[slot];
        d->stack[d->sp++] = (uint8_t)d->lastbyte;
        if (d->numfree) {
            arc_crunch_add(d, d->lastcode, d->lastbyte);
            d->numfree--;
        }
        d->lastcode = code;
    }
    return d->stack[--d->sp];
}

/* ------------------------------------------------------------------ */
/* Producer: a buffer of pre-RLE bytes to a call                      */
/* ------------------------------------------------------------------ */

/* A method that decodes a byte at a time, run until the buffer is full
 * or it stops; the stop is left in d->fillend. */
#define ARC_FILL_LOOP(next)                                             \
    while (n < cap) {                                                   \
        int b_ = next(d);                                               \
        if (b_ < 0) { d->fillend = b_; break; }                         \
        out[n++] = (uint8_t)b_;                                         \
    }

/* Up to cap bytes of the method's output, before RLE90, into out; the
 * count. Fewer than cap, and d->fillend says why. */
static int32_t arc_fill(ArcDec *d, uint8_t *out, int32_t cap)
{
    int32_t n = 0;

    switch (d->method) {
    case ARC_M_STORED_OLD:
    case ARC_M_STORED:
    case ARC_M_PACKED:
        while (n < cap) {
            int b;
            if (d->left == 0 || (b = unc_bufin_next(d->in)) < 0) {
                d->fillend = -1;
                break;
            }
            d->left--;
            out[n++] = (uint8_t)b;
        }
        break;
    case ARC_M_SQUEEZED:
        ARC_FILL_LOOP(arc_squeeze_byte)
        break;
    case ARC_M_CRUNCH5:
    case ARC_M_CRUNCH6:
    case ARC_M_CRUNCH7:
        ARC_FILL_LOOP(arc_crunch_byte)
        break;
    case ARC_M_CRUSHED:
    case ARC_M_DISTILLED:
        n = arc_pak_fill(d, out, cap);
        break;
    default:                                     /* LZW family */
        n = unc_lzw_read(&d->lzw, out, cap);
        if (n <= 0) { d->fillend = n == 0 ? -1 : -2; n = 0; }
        break;
    }
    return n;
}

/* ------------------------------------------------------------------ */
/* Per-entry setup                                                    */
/* ------------------------------------------------------------------ */

static int arc_dec_init(ArcDec *d, UncCtx *c, UncBufIn *in, int method,
                        uint32_t compsize)
{
    int err = UNC_OK;

    d->in = in;
    d->al = c->al;
    d->mem = 0;
    d->method = method & 0x7f;
    d->left = compsize;
    d->rle = 0;
    d->sq_eof = 0;
    d->started = 0;
    d->lzw_open = 0;
    d->fillend = 0;
    d->fast = (d->method == ARC_M_CRUNCH7);

    switch (d->method) {
    case ARC_M_STORED_OLD:
    case ARC_M_STORED:
        break;
    case ARC_M_PACKED:
        d->rle = 1;
        break;
    case ARC_M_SQUEEZED:
        d->mem = (uint8_t *)unc_alloc(c->al,
                     ARC_SQ_MAXNODES * 2u + ARC_FAST_SIZE * 2u);
        if (!d->mem) return UNC_ERR_MEM;
        d->nodes   = (int16_t *)(void *)d->mem;
        d->sq_fast = (uint16_t *)(void *)(d->mem + ARC_SQ_MAXNODES * 2u);
        d->rle = 1;
        err = arc_squeeze_init(d);
        break;
    case ARC_M_CRUNCH5:
    case ARC_M_CRUNCH6:
    case ARC_M_CRUNCH7:
        /* parent[4096] i16 | next[4096] u16 | cbyte[4096] | stack[4096]
         * — one block, 2-aligned first for the 16-bit arrays. */
        d->mem = (uint8_t *)unc_alloc(c->al, ARC_CRUNCH_SIZE * 5u + ARC_STACK_SIZE);
        if (!d->mem) return UNC_ERR_MEM;
        d->parent = (int16_t *)(void *)d->mem;
        d->next   = (uint16_t *)(void *)(d->mem + ARC_CRUNCH_SIZE * 2u);
        d->cbyte  = d->mem + ARC_CRUNCH_SIZE * 4u;
        d->stack  = d->mem + ARC_CRUNCH_SIZE * 5u;
        d->rle = (d->method != ARC_M_CRUNCH5);
        break;
    case ARC_M_CRUSHED:
    case ARC_M_DISTILLED:
        d->rle = (d->method == ARC_M_CRUSHED);   /* PAK's reader, inline */
        err = arc_pak_init(d, c);
        break;
    case ARC_M_CRUNCH8:
    case ARC_M_SQUASHED:
    case ARC_M_COMPRESSED:
        {
            /* Unix compress, its width fixed or in a leading byte: 12 for
             * method 8, which the format fixes, 13 for 9, the byte's low
             * five bits for 0x7f. */
            int b, bits = 13;
            if (d->method != ARC_M_SQUASHED) {
                b = unc_bufin_next(in);
                if (b < 0) return UNC_ERR_TRUNCATED;
                bits = b & 0x1f;
                if (d->method == ARC_M_CRUNCH8) {
                    if (b != 0x0c) return UNC_ERR_CORRUPT;
                    d->rle = 1;
                }
            }
            err = unc_lzw_init(&d->lzw, c->al, in, bits, 1, compsize);
            if (err == UNC_OK) d->lzw_open = 1;
        }
        break;
    default:
        return UNC_ERR_UNSUPPORTED;
    }
    return err;
}

static void arc_dec_free(ArcDec *d)
{
    if (d->lzw_open) unc_lzw_free(&d->lzw, d->al);
    if (d->mem) unc_free(d->al, d->mem);
    d->mem = 0;
    d->lzw_open = 0;
}

/* ------------------------------------------------------------------ */
/* Header walk                                                        */
/* ------------------------------------------------------------------ */


/* The name runs to its NUL, less every trailing space and dot, as a
 * member comes out on DOS, the format's own platform: PAK 2.51 under
 * DOSBox writes `SP2  ` as SP2, `DS. ` as DS, `SD .` as SD and `DOT.` as
 * DOT (measured 2026-12-14; DECISIONS.md, *the name ARC wrote*). DOS also
 * drops a space before the extension's dot (`X .TXT` as X.TXT), which is
 * not done here: a DOS writer cannot store one. A name of nothing else
 * keeps its first character. */
static uint32_t arc_name_len(const uint8_t *p)
{
    uint32_t n = 0;
    while (n < ARC_NAME_LEN - 1 && p[n] != 0) n++;
    while (n > 1 && (p[n - 1] == ' ' || p[n - 1] == '.')) n--;
    return n;
}


/* Write one run of decoded bytes, splitting it across the two forks.
 *
 * `at` is the offset of buf[0] within the entry's single stream and
 * `dsplit` how much of that stream is the data fork — the whole of it for
 * plain ARC, the header's data-fork length for ArcMac. A run can straddle
 * the boundary, so it is written in at most two pieces.
 * Source: the fork order is measured, tools/vmac/arcmac.py. */

/* ------------------------------------------------------------------ */
/* Trimmed (method 0x0a, ARC 7.x) — the OTHER 0x0a                    */
/*                                                                    */
/* -lh1-'s adaptive-Huffman LZSS with a stop code, one shorter match  */
/* range and a window of zeros (unc_lzah.c), then RLE90. It shares a  */
/* method number with PAK's Crushed and is a different algorithm, so  */
/* which one an archive means is decided by arc_dialect() below.      */
/*                                                                    */
/* This is the one method here that PUSHES. Every other is asked for  */
/* a buffer at a time (arc_fill), but unc_lzah.c drives its own loop  */
/* and is shared with StuffIt method 5 and LZH. The RLE90 filter is   */
/* the same push form for both: Trimmed's runs come out of the LZH    */
/* layer, the other methods' buffers go in by arc_entry_data.         */
/*                                                                    */
/* Source: reference/deark/modules/arc.c, decompressor_trimmed.       */
/* ------------------------------------------------------------------ */

/* Returned by the sink callback when the declared length is reached,
 * so a stream that would run on stops at once. Any non-zero return
 * aborts unc_lzah_decode; this one is mapped back to success. */
#define ARC_TRIM_DONE  (-999)

typedef struct ArcTrim {
    UncForkOut out;
    uint8_t    buf[UNC_STAGE];
    uint32_t   outsize;
    UncRle90   rle;              /* the filter, driven from the push side */
    uint8_t    tail_ok;          /* damage after the declared length is  */
                                 /* not an error (Crushed's, below)      */
} ArcTrim;

/* One byte of the FINAL output, until the entry's declared length is
 * reached; the LZH layer above has no idea where that is. */
static int arc_trim_emit(ArcTrim *t, int b)
{
    /* UNC_SIZE_UNKNOWN is 0xFFFFFFFF, which no position reaches. */
    if (unc_fork_pos(&t->out) >= t->outsize) return ARC_TRIM_DONE;
    return unc_fork_put(&t->out, (uint8_t)b);
}

/* A buffer of raw bytes — a run out of the LZH layer, or what arc_fill
 * handed over — through RLE90 into the fork. The run count is inclusive
 * of the byte already emitted.
 * Source: reference/notes/rle90_theunarchiver.md (unc_internal.h). */
static int arc_trim_put(void *ctx, const uint8_t *p, uint32_t n)
{
    ArcTrim *t = (ArcTrim *)ctx;

    while (n-- > 0) {
        int v = unc_rle90_feed(&t->rle, *p++);

        while (v != UNC_RLE90_MORE) {
            int err;
            if (v < 0) {
                /* The pull side stopped at the declared length before it
                 * read the byte that is damaged; here the byte is already
                 * in. */
                if (t->tail_ok && unc_fork_pos(&t->out) >= t->outsize)
                    return ARC_TRIM_DONE;
                return v;
            }
            err = arc_trim_emit(t, v);
            if (err != UNC_OK) return err;
            v = unc_rle90_take(&t->rle);
        }
    }
    return UNC_OK;
}

/* What one entry is, for the calls that decode it, possibly more than once
 * (the password's attempts): the stream at `at`, `compsize` long, and what
 * it should come to. */
typedef struct ArcJob {
    UncCtx   *c;
    UncCrypt *cr;
    uint8_t  *iobuf;
    uint32_t  iocap;
    uint32_t  at;          /* the stream's offset in the file             */
    int       method;
    uint32_t  compsize;
    uint32_t  outsize;
    uint32_t  dsplit;      /* how much of the output is the data fork     */
    uint16_t  crc16;
} ArcJob;

/* Decode one entry's stream into the sink, checking the CRC.
 *
 * The method fills a buffer to a call (arc_fill): the fork's own
 * staging buffer where nothing follows it, a small one that
 * arc_trim_put() reads through RLE90 into the staging buffer where the
 * method has RLE90 after it. Nothing is asked for past the declared
 * length that RLE90 does not make unknowable, and damage found in a
 * buffer past it is not read. */
static int arc_entry_data(const ArcJob *j, UncBufIn *in, int write)
{
    UncCtx *c = j->c;
    int method = j->method;
    uint32_t outsize = j->outsize;
    ArcDec d;
    ArcTrim t;
    int err;
    /* 0x0a is two methods. Which one this archive means was decided
     * once, by arc_dialect(), and rides in the method int. */
    int trimmed = ((method & 0x7f) == ARC_M_CRUSHED &&
                   (method & ARC_F_TRIMMED));

    if (trimmed) {
        d.mem = 0;
        d.lzw_open = 0;
    } else {
        err = arc_dec_init(&d, c, in, method, j->compsize);
        if (err != UNC_OK) { arc_dec_free(&d); return err; }
    }

    unc_fork_out(&t.out, c, UNC_FORK_DATA, write, UNC_CK_CRC16_ARC,
                 t.buf, UNC_STAGE);
    unc_fork_split(&t.out, 0, j->dsplit, j->dsplit, UNC_U32_MAX);
    t.outsize = outsize;
    t.tail_ok = !trimmed;
    unc_rle90_init(&t.rle, 1);
    err = UNC_OK;

    if (trimmed) {
        UncBitIn bi;
        /* The LZH layer's own output is what RLE90 consumes, and RLE90
         * both expands (a run) and contracts (a literal 0x90, which
         * costs two bytes to say), so the cap is twice the declared
         * length. */
        uint32_t cap = (outsize == UNC_SIZE_UNKNOWN || outsize > 0x7fffffffu)
                           ? 0xffffffffu : outsize * 2u + 2u;

        unc_bitin_init(&bi, in);          /* MSB-first, as -lh1- is */
        err = unc_lzah_decode(c->al, &bi, cap, UNC_LZAH_TRIMMED,
                              arc_trim_put, &t);
        if (err == ARC_TRIM_DONE) err = UNC_OK;
    } else for (;;) {
        int32_t n;
        if (unc_fork_pos(&t.out) >= outsize) break;
        if (!d.rle) {
            uint32_t room = t.out.cap - t.out.len;
            if (room > outsize - unc_fork_pos(&t.out))
                room = outsize - unc_fork_pos(&t.out);
            n = arc_fill(&d, t.out.buf + t.out.len, (int32_t)room);
            t.out.len += (uint32_t)n;
            if (t.out.len == t.out.cap) err = unc_fork_flush(&t.out);
        } else {
            n = arc_fill(&d, d.rawbuf, (int32_t)sizeof d.rawbuf);
            err = arc_trim_put(&t, d.rawbuf, (uint32_t)n);
            if (err == ARC_TRIM_DONE) { err = UNC_OK; break; }
        }
        if (err != UNC_OK) break;
        if (d.fillend) {
            /* -1 the end; -2 damage; an error code (UNC_ERR_MEM, an
             * image that cannot be had) as itself. */
            if (d.fillend < -1 && unc_fork_pos(&t.out) < outsize)
                err = d.fillend == -2 ? UNC_ERR_CORRUPT : d.fillend;
            break;
        }
    }
    /* Trimmed's partial output is written even when it ended in damage;
     * the others' staged bytes are not. */
    if (err == UNC_OK || trimmed) {
        int ferr = unc_fork_flush(&t.out);
        if (err == UNC_OK) err = ferr;
    }
    arc_dec_free(&d);

    if (err != UNC_OK) return err;
    if (outsize != UNC_SIZE_UNKNOWN && unc_fork_pos(&t.out) != outsize)
        return UNC_ERR_TRUNCATED;
    if ((uint16_t)t.out.crc32 != j->crc16) return UNC_ERR_CRC;
    return UNC_OK;
}

/* ARC's "garble": the password is XORed over the COMPRESSED bytes,
 * repeating, and nothing in the file says it was done — SEA's format
 * has no encryption flag: ARC 5.21q writes a garbled member's header
 * byte for byte as it writes the plain one. The only evidence is
 * the entry's own CRC, which means a candidate key can only be graded
 * by decoding the whole entry.
 *
 * So where a password is available at all, the entry is decoded once
 * WITHOUT writing to find the key that checks out, and then again to
 * write it. Deciding as it wrote would mean handing the sink the output
 * of a wrong key and then appending the output of the right one to it —
 * which is exactly what the first version of this did.
 *
 * Source: ARC 5.21q's own source, reference/arc/arccode.c codebuf()
 * and setcode(), and its output: tools/derive_arc.py --garble
 * (docs/formats/arc-container-and-coders.md, "The garble"). */
static int arc_run(const ArcJob *j, int write, const uint8_t *pw,
                   uint16_t pwlen)
{
    UncCtx *c = j->c;
    UncBufIn in;
    if (c->io->seek(c->io->ctx, j->at) < 0) return UNC_ERR_IO;
    unc_bufin_init(&in, c->io, &c->ps, j->iobuf, j->iocap);
    in.limit = j->compsize;
    if (pw) {
        unc_crypt_xor(j->cr, pw, pwlen);
        in.crypt = j->cr;
    }
    return arc_entry_data(j, &in, write);
}

/* Is this failure the kind the garble key might explain? A wrong key —
 * and no key at all, on a garbled entry — makes the coder's own input
 * into nonsense, which surfaces three ways: the entry's CRC disagrees,
 * a coder rejects what it read, or a stream ends before its declared
 * output is filled. The third was missing until 2026-09-26, so an entry
 * whose garbled stream happened to run short was refused without the
 * password ever being tried (DECISIONS.md, *the guard that was on the
 * other side*). An I/O error or an abort is nobody's password.
 * `pit_retryable` in src/fmt_packit.c is the same question, and has
 * always included the third. */
static int arc_retryable(int err)
{
    return err == UNC_ERR_CRC || err == UNC_ERR_CORRUPT ||
           err == UNC_ERR_TRUNCATED;
}

static int arc_entry_data_pw(const ArcJob *j, int write)
{
    UncCtx *c = j->c;
    uint32_t hold;
    int est, attempt = 0;

    if (!c->opt.password && !c->opt.ask)
        return arc_run(j, write, NULL, 0);

    /* Not garbled at all is the usual case, and the one to establish
     * first: a password given for an archive that does not need one
     * must not break it. */
    hold = c->ps.done;
    est = arc_run(j, 0, NULL, 0);
    /* Read again below, so not counted, or the bar is full halfway. */
    if (write || est != UNC_OK) c->ps.done = hold;
    if (est == UNC_OK) return write ? arc_run(j, write, NULL, 0) : UNC_OK;
    if (!arc_retryable(est)) return est;

    for (;;) {
        uint8_t pw[UNC_PASSWORD_MAX];
        uint16_t i, n;
        int upper;

        est = unc_password(c, attempt > 0);
        if (est != UNC_OK) return attempt ? UNC_ERR_PASSWORD : UNC_ERR_CRC;

        /* Twice per password: as typed, then upper-cased. `arc` 5.21q
         * upper-cases the password before garbling with it (its arc.c,
         * upper(arg[1]); measured by tools/derive_arc.py --garble),
         * which is the DOS lineage's habit; XADMaster uses
         * the bytes as given. Neither is wrong, so try both — the format
         * carries nothing that could tell them apart. */
        for (upper = 0; upper < 2; upper++) {
            int same = 1;
            n = c->pwlen;
            for (i = 0; i < n; i++) {
                uint8_t b = c->pw[i];
                pw[i] = (upper && b >= 'a' && b <= 'z') ? (uint8_t)(b - 32) : b;
                if (pw[i] != c->pw[i]) same = 0;
            }
            if (upper && same) break;
            unc_trial(&c->ps, j->compsize);
            est = arc_run(j, 0, pw, n);
            unc_trial_end(&c->ps);
            if (est == UNC_OK) return write ? arc_run(j, write, pw, n) : UNC_OK;
            if (!arc_retryable(est)) return est;
        }
        if (!c->opt.ask) return UNC_ERR_PASSWORD;
        attempt++;
    }
}

/* Which dialect's 0x0a this archive holds, decided once for the whole
 * file. Two signals, and they are the ones deark uses
 * (reference/deark/modules/arc.c: member_cb_for_prescan sets
 * has_arc_extensions, do_pak_trailer sets has_pak_trailer):
 *
 *   - an informational item (0x14, 0x15) or a subdirectory (0x1e) is
 *     something ARC 6/7 writes and PAK does not;
 *   - extended records after the end-of-archive marker — 0xfe then a
 *     byte no greater than 4 — are PAK's, from v1.5 on.
 *
 * Trimmed only when the first is present and the second is not, which
 * is deark's rule. Where neither appears the answer is Crushed:
 * PAK 1.0 wrote neither and its archives are the ones in this corpus,
 * and a wrong answer costs the entry its CRC rather than passing
 * quietly. */
static int arc_dialect(UncCtx *c)
{
    uint8_t h[ARC_HDR_MIN], t[2];
    uint32_t pos = 0, compsize;
    int ext = 0, guard = 0;

    for (;;) {
        if (++guard > 8192) return ext;
        if (unc_read_at(c->io, pos, h, ARC_HDR_MIN) != UNC_OK) return ext;
        if (h[0] != 0x1a) return ext;
        if (h[1] == 0) {                          /* end of archive */
            if (unc_read_at(c->io, pos + 2u, t, 2) == UNC_OK &&
                t[0] == 0xfe && t[1] <= 4)
                return 0;                         /* PAK's own trailer */
            return ext;
        }
        if (arc_is_item(h[1]) || h[1] == ARC_M_DIR) ext = 1;
        compsize = unc_get_u32le(h + 0x0f);
        if (compsize > 0x4000000u) return ext;
        if (h[1] == ARC_M_STORED_OLD) {
            pos += 0x19u + compsize;
        } else {
            pos += 0x1du + compsize;
            if (h[1] & 0x80) pos += 12u;
        }
    }
}

/* One entry, once its header is read: offered to the sink and, unless that
 * skips it or the run is only a listing, decoded into it. UNC_OK to go on to
 * the next entry, else what ends the ARCHIVE: a sink that failed, or an error
 * no later entry can escape. */
static int arc_entry_run(const ArcJob *j, const UncEntryInfo *e)
{
    UncCtx *c = j->c;
    int est, sret = c->sink->begin_entry(c->sink->ctx, e);

    if (sret < 0) return UNC_ERR_SINK;
    if (sret == 0) {
        est = UNC_OK;
        if (!c->opt.list_only)
            est = arc_entry_data_pw(j, !c->opt.test_only);
        if (c->sink->end_entry(c->sink->ctx, est) < 0) return UNC_ERR_SINK;
        /* A sink failure ends the ARCHIVE, not just the entry: the
         * host could not write this one and will not be able to
         * write the next either, so carrying on turns a full disk
         * into one identical error per remaining entry. Every other
         * format here already did this; ARC was the one that did
         * not (measured 2026-08-24, filling the destination volume
         * with `run.py --out-kb`). */
        if (unc_fatal(est)) return est;
    }
    return UNC_OK;
}

int unc_arc_extract(UncCtx *c)
{
    uint8_t hdr[ARC_HDR_MIN + 12];
    uint8_t *iobuf;
    uint32_t iocap = UNC_IOBUF;
    uint32_t pos = 0;
    uint8_t  path[UNC_NAME_MAX + 1];
    uint32_t plen = 0;
    int err = UNC_OK, any = 0, arcmac = 0, trimmed = 0;
    UncCrypt *cr;
    ArcJob job;

    /* ArcMac? Its Mac header precedes the PC one; the whole file is
     * either one shape or the other. */
    {
        uint8_t probe[AM_HDRBYTES];
        if (unc_read_at(c->io, 0, probe, AM_HDRBYTES) == UNC_OK &&
            probe[AM_MAGIC1] == 0x1b && probe[AM_MAGIC2] == 0x1a)
            arcmac = 1;
    }
    /* ArcMac is 1988 Macintosh software and predates both claimants to
     * 0x0a, so the question is only asked of the plain container. */
    if (!arcmac) trimmed = arc_dialect(c) ? ARC_F_TRIMMED : 0;

    iobuf = (uint8_t *)unc_alloc(c->al, iocap + (uint32_t)sizeof *cr);
    if (!iobuf) return UNC_ERR_MEM;
    cr = (UncCrypt *)(void *)(iobuf + iocap);
    unc_crypt_init(cr);
    job.c = c;
    job.cr = cr;
    job.iobuf = iobuf;
    job.iocap = iocap;

    for (;;) {
        UncEntryInfo e;
        uint8_t macname[32];
        uint32_t compsize, uncompsize, dlen = 0, rlen = 0;
        uint32_t mactype = 0, maccreator = 0;
        uint32_t hl;              /* this header's own length */
        uint16_t crc16;
        int method;

        if (arcmac) {
            uint8_t mh[AM_HDRBYTES];
            uint32_t i;
            if (unc_read_at(c->io, pos, mh, AM_HDRBYTES) != UNC_OK) break;
            if (mh[AM_MAGIC1] != 0x1b || mh[AM_MAGIC2] != 0x1a) break;
            method = mh[AM_KIND];
            if (method == 0) break;
            for (i = 0; i < 31 && mh[AM_FNAME + i]; i++) macname[i] = mh[AM_FNAME + i];
            macname[i] = 0;
            mactype    = unc_get_u32be(mh + AM_FTYPE);
            maccreator = unc_get_u32be(mh + AM_FAUTH);
            /* Little-endian, like every other sized field in an ARC
             * header. ARCMAC.DOC marks the fork lengths, with size, date,
             * time and crc, as "stored in archive using Intel 80xxx byte
             * sex"; arc.h gives the offsets but not the order, and this
             * read was big-endian until 2026-08-16. Both archives in the
             * wild confirm it: little-endian, the pair sums to the
             * header's own uncompressed size on every entry.
             * Source: reference/notes/ArcMac.DOC, "ArcMac File Structure". */
            dlen = unc_get_u32le(mh + AM_FDATA);
            rlen = unc_get_u32le(mh + AM_FRSRC);
            compsize = unc_get_u32le(mh + AM_MAGIC2 + 0x0f);
            crc16 = unc_get_u16le(mh + AM_MAGIC2 + 0x17);
            uncompsize = dlen + rlen;
            /* Two 32-bit words off the header: a sum that wraps is
             * a short stream said to hold two long forks. */
            if (uncompsize < dlen) { err = UNC_ERR_CORRUPT; break; }
            hl = AM_HDRBYTES;

            unc_entry_clear(&e);
            unc_entry_set_name(&e, macname, i);
            e.type = mactype;
            e.creator = maccreator;
            /* The whole FInfo, at 34..49 — fdType, fdCreator, fdFlags,
             * fdLocation, fdFldr, Macintosh byte order — and the PC
             * header's MS-DOS date and time behind it, the only date an
             * ArcMac entry has.
             * Source: reference/notes/ArcMac.DOC, "ArcMac File
             * Structure" (`fndrInfo: fInfo` after the 32-byte name; the
             * `finfo` record; `date`/`time` "ms-dos style"); the two
             * offsets of the PC fields are arc.h's DATE and TIME. */
            {
                uint32_t k;
                for (k = 0; k < 16; k++) e.finder_info[k] = mh[AM_FTYPE + k];
                e.meta = UNC_META_FINFO;
            }
            e.finder_flags = unc_get_u16be(mh + AM_FINFO);
            e.mod_date = unc_dos_to_mac(unc_get_u16le(mh + AM_MAGIC2 + 0x13),
                                        unc_get_u16le(mh + AM_MAGIC2 + 0x15));
            e.data_size = dlen;
            e.rsrc_size = rlen;
            e.comp_data_size = compsize;
            e.method_data = (uint8_t)(method & 0x7f);

            /* One compressed stream holds both forks, data fork first.
             * Nothing states the order — macunpack's arc.c, the only
             * implementation that ever read the payload, is absent from
             * the distribution — so it was MEASURED, by having ArcMac
             * 1.3c itself archive a two-fork file under the emulator:
             * tools/vmac/arcmac.py, and DECISIONS.md. The CRC covers the
             * concatenation, so it grades the split as well as the
             * decode. */
            job.at = pos + hl;
            job.method = method & 0x7f;
            job.compsize = compsize;
            job.outsize = uncompsize;
            job.dsplit = dlen;
            job.crc16 = crc16;
            err = arc_entry_run(&job, &e);
            if (err != UNC_OK) break;
            any = 1;
            goto step;
        }

        if (unc_read_at(c->io, pos, hdr, ARC_HDR_MIN) != UNC_OK) break;
        if (hdr[0] != 0x1a) break;
        method = hdr[1];
        if (method == 0) break;                       /* end of archive */

        if (method == ARC_M_DIREND || method == 0x80) {
            /* Leave the current directory. */
            while (plen > 0 && path[plen - 1] != '/') plen--;
            if (plen > 0) plen--;
            pos += 2;
            continue;
        }

        compsize = unc_get_u32le(hdr + 0x0f);
        crc16    = unc_get_u16le(hdr + 0x17);
        if (method == ARC_M_STORED_OLD) {
            uncompsize = compsize;
            hl = 0x19u;
        } else {
            uncompsize = unc_get_u32le(hdr + 0x19);
            hl = 0x1du;
            if (method & 0x80) hl += 12u;             /* Archimedes fields */
        }

        /* Informational items carry no name and are not members. They
         * come before the name check because an empty name is exactly
         * what one has. */
        if (arc_is_item(method)) goto step;

        if (!arc_name_ok(hdr + 2)) { err = UNC_ERR_CORRUPT; break; }

        if (method == ARC_M_DIR) {
            uint32_t nl = arc_name_len(hdr + 2), i;
            if (plen > 0 && plen < UNC_NAME_MAX) path[plen++] = '/';
            for (i = 0; i < nl && plen < UNC_NAME_MAX; i++)
                path[plen++] = hdr[2 + i] == '/' ? (uint8_t)':' : hdr[2 + i];
            any = 1;
            goto step;
        }

        unc_entry_clear(&e);
        if (plen) {
            unc_entry_set_path(&e, path, plen);
            unc_entry_path_append(&e, hdr + 2, arc_name_len(hdr + 2));
        } else {
            unc_entry_set_name(&e, hdr + 2, arc_name_len(hdr + 2));
        }
        e.data_size = uncompsize;
        e.rsrc_size = 0;
        e.comp_data_size = compsize;
        /* A listing tells Trimmed from Crushed, which share the number, so
         * that the Macintosh shell keeps Crushed's image for one and not
         * the other (src/unc_images.h, the ARCPAK group): 12, which no
         * method has. */
        e.method_data = (uint8_t)((method & 0x7f) +
                        (trimmed && (method & 0x7f) == ARC_M_CRUSHED ? 2 : 0));
        /* The member's MS-DOS date and time, local time with no zone,
         * at 0x13 and 0x15. Source: reference/deark/modules/arc.c
         * (member_cb_main: the name, the compressed
         * size, then `mod_date_raw` and `mod_time_raw` little-endian,
         * tagged DE_TZCODE_LOCAL). */
        e.mod_date = unc_dos_to_mac(unc_get_u16le(hdr + 0x13),
                                    unc_get_u16le(hdr + 0x15));

        job.at = pos + hl;
        job.method = method | trimmed;
        job.compsize = compsize;
        job.outsize = uncompsize;
        job.dsplit = uncompsize;
        job.crc16 = crc16;
        err = arc_entry_run(&job, &e);
        if (err != UNC_OK) break;
        any = 1;
    step:
        /* On to the next header, past this one and the bytes it says
         * follow. The size is a 32-bit word off the file, and added to
         * `pos` unchecked it wrapped back onto a header already read:
         * 61 bytes listed one member without end (2026-12-24). */
        err = unc_walk_next(c->io, &pos, hl, compsize);
        if (err != UNC_OK) break;
    }

    unc_free(c->al, iobuf);
    if (!any && err == UNC_OK) return UNC_ERR_FORMAT;
    return err;
}
