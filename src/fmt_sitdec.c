/*
 * fmt_sitdec.c — StuffIt's fork decoders: methods 0, 1, 2, 3, 5, 6 and 8,
 * the dispatch to 13, 14, 15 and C-Cube's images, and the Optimizer
 * treatments (unc_sit_decode_fork), shared by StuffIt classic's container
 * (fmt_sit.c) and StuffIt 5's (fmt_sit5.c). Split out of fmt_sit.c
 * 2026-12-22 so that each container is an image without the other's, and
 * both reach the decoders in one (DECISIONS.md 2026-12-22, *StuffIt's
 * container and its methods*). The per-method sources and their notes are
 * as they were in fmt_sit.c, which says where each came from.
 *
 * Source: unchanged code of fmt_sit.c (methods 0-8; its header lists the
 * references of each); nothing here is new.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"
#include "fmt_sit_priv.h"

/* ------------------------------------------------------------------ */
/* Per-method fork decoders. Each writes exactly outlen decoded bytes */
/* (through obuf) to the sink and accumulates the CRC-16/ARC.         */
/* ------------------------------------------------------------------ */


/* Method 0: stored. */
static int sit_store(UncForkOut *f, UncBufIn *in, uint32_t outlen)
{
    /* A span of what the reader holds at a time; a spent buffer is
     * refilled through unc_bufin_next (FORMATS.md, *Stored copies*). */
    while (outlen > 0) {
        const uint8_t *p;
        uint32_t n = unc_bufin_span(in, &p);
        if (n == 0) {
            int b = unc_bufin_next(in);
            if (b < 0) return in->err;
            if (unc_fork_put(f, (uint8_t)b) != UNC_OK) return UNC_ERR_SINK;
            outlen--;
            continue;
        }
        if (n > outlen) n = outlen;
        unc_bufin_drop(in, n);
        outlen -= n;
        if (unc_fork_write(f, p, n) != UNC_OK) return UNC_ERR_SINK;
    }
    return UNC_OK;
}

/* Method 1: RLE90 — 0x90 0x00 is a literal 0x90; 0x90 n>=2 repeats
 * the previous byte n-1 more times; 0x90 0x01 is illegal.
 * Source: reference/notes/rle90_theunarchiver.md (unc_internal.h). */
static int sit_rle90(UncForkOut *f, UncBufIn *in, uint32_t outlen)
{
    UncRle90 r;
    uint32_t left = outlen;

    unc_rle90_init(&r, 1);
    while (left > 0) {
        int v = unc_rle90_take(&r);
        if (v < 0) {
            int b = unc_bufin_next(in);
            if (b < 0) return in->err;
            v = unc_rle90_feed(&r, b);
            if (v == UNC_RLE90_MORE) continue;
            if (v < 0) return v;                 /* UNC_ERR_CORRUPT */
        }
        if (unc_fork_put(f, (uint8_t)v) != UNC_OK) return UNC_ERR_SINK;
        left--;
    }
    return UNC_OK;
}

/* Method 2: compress LZW, 14-bit codes, block mode (flags 0x8e in
 * XADStuffItParser.m). */
static UNC_HOT int sit_lzw(UncForkOut *f, UncBufIn *in, uint32_t outlen, uint32_t complen,
                   UncAlloc *al)
{
    UncLzw z;
    uint32_t left = outlen;
    int err = unc_lzw_init(&z, al, in, 14, 1, complen);
    if (err != UNC_OK) return err;
    while (left > 0) {
        uint32_t space = f->cap - f->len;
        int32_t want = left < space ? (int32_t)left : (int32_t)space;
        int32_t got = unc_lzw_read(&z, f->buf + f->len, want);
        if (got < 0) { err = (int)got; goto out; }
        if (got == 0) { err = UNC_ERR_TRUNCATED; goto out; }
        f->len += (uint32_t)got;
        left -= (uint32_t)got;
        if (f->len == f->cap && (err = unc_fork_flush(f)) != UNC_OK) goto out;
    }
out:
    unc_lzw_free(&z, al);
    return err;
}

/* Method 3: Huffman with the bit-serialized tree, which PackIt and
 * DiskDoubler method 4 write too. Source:
 * docs/formats/serialized-huffman-tree.md, derived from this format's
 * own output — nine method-3 forks across eight archives read by the
 * rule it states, byte-exact against the oracle. */
static UNC_HOT int sit_huffman(UncForkOut *f, UncBufIn *in, uint32_t outlen,
                       UncAlloc *al)
{
    UncBitIn bi;
    UncHuff *h;
    uint32_t i;
    int err;

    h = (UncHuff *)unc_alloc(al, (uint32_t)sizeof *h);
    if (!h) return UNC_ERR_MEM;
    unc_bitin_init(&bi, in);
    err = unc_huff_read_tree(h, &bi);
    if (err == UNC_OK) {
        /* unc_huff_decode's table hit in the loop, the bit state in two
         * locals and the byte straight into the writer's buffer: a call,
         * the state through `bi` and a put a byte were three quarters of
         * a method-3 run (tools/m68kprof.py, 2026-11-22; DECISIONS.md
         * 2026-11-22, *the count that ran into its sentinel*). Two bytes
         * already buffered are taken below sixteen bits (31 at most); a
         * window boundary, a code past the table or a tree with none
         * hands the state to the shared decoder and back. */
        uint32_t bb = bi.bitbuf;
        int32_t nb = bi.nbits;
        uint8_t *d = f->buf + f->len, *de = f->buf + f->cap;
        for (i = 0; i < outlen; i++) {
            int sym;
            uint32_t e = 0;
            if (nb < 16 && in->pos + 2u <= in->len) {
                const uint8_t *p = in->buf + in->pos;
                bb = bb << 16 | (uint32_t)p[0] << 8 | p[1];
                nb += 16;
                in->pos += 2u;
            }
            if (nb >= UNC_HUFF_FAST_BITS && h->fastok)
                e = h->fast[(bb >> (nb - UNC_HUFF_FAST_BITS))
                            & ((1u << UNC_HUFF_FAST_BITS) - 1u)];
            if (e) {
                nb -= (int32_t)(e & 15u);
                sym = (int)(e >> 4);
            } else {
                bi.bitbuf = bb; bi.nbits = nb;
                sym = unc_huff_decode(h, &bi);
                bb = bi.bitbuf; nb = bi.nbits;
                if (sym < 0) {
                    err = bi.err != UNC_OK ? bi.err : UNC_ERR_CORRUPT;
                    break;
                }
            }
            *d++ = (uint8_t)sym;
            if (d == de) {
                int ferr;
                f->len = f->cap;
                ferr = unc_fork_flush(f);
                d = f->buf + f->len;
                if (ferr != UNC_OK) { err = UNC_ERR_SINK; break; }
            }
        }
        f->len = (uint32_t)(d - f->buf);
    }
    unc_free(al, h);
    return err;
}

/* ------------------------------------------------------------------ */
/* Method 6: "fixed Huffman" — a fork is a sequence of independent    */
/* segments, each of which decodes to a PackBits stream that is then  */
/* expanded into the fork.                                            */
/*                                                                    */
/*   s32 size    counted from its own first byte.                     */
/*   size < 0    the segment is stored: |size| - 4 PackBits bytes.    */
/*   size > 0    u32 expanded length, u16 code count, then that many  */
/*               bytes naming what leaf ordinals 1..count stand for,  */
/*               then a bitstream ending at the terminator symbol.    */
/*                                                                    */
/* The Huffman tree's SHAPE is the same in every archive (sit6_tables */
/* .h); only the leaf bytes change per segment, which is what "fixed" */
/* means here.                                                        */
/*                                                                    */
/* Source: docs/formats/stuffit-method-6.md, which describes the code */
/* book, this framing and its three corrections, and which is written */
/* against reference/deark/modules/stuffit.c (MIT — deark credits     */
/* macunpack as documentation and uses none of its code). A reader    */
/* written from that note alone reads all 11 method-6 forks in the    */
/* corpus, byte for byte (tools/derive_sit6.py). XADMaster recognizes */
/* the method and refuses it (XADStuffItParser.m), which is where the */
/* name comes from; this file called macunpack "the ONLY reference    */
/* implementation the project has for method 6" until 2026-09-21, and */
/* that was false.                                                    */
/* ------------------------------------------------------------------ */

#include "sit6_tables.h"

/* The decoder's table width: 11 bits hold 254 of the fixed code book's
 * 257 codes (sit6_runbits: 95 of 11 bits, then two of 13 and the
 * terminator's 12), in 2,048 entries, 4 KB of the fork's allocation. */
#define SIT6_FAST 11u

/* Build the fixed tree from `sit6_runlen`/`sit6_runbits` into two
 * 257-entry arrays the decoder walks. 26 bytes and this function stand
 * in for the 1,028-byte table that used to be compiled in; the arrays
 * are allocated per FORK, so what was permanent code is transient heap
 * and only while a method-6 fork is being read.
 *
 * Source: reference/deark/modules/stuffit.c (MIT). A child <= 258 is a
 * leaf whose value is the ordinal of a byte the segment declares, and
 * 257/258 are the terminator; a larger value is the internal node at
 * `value - 258`. **The terminator gets macunpack's extra level on
 * purpose**: its code is 12 bits and the tree spends 13, accepting
 * either final bit, and a tree that stopped at 12 would consume one
 * bit fewer than every stream here was written for. Checked over all
 * 8,192 bit paths of depth 13 against the table this replaces
 * (sit6_tables.h). */
static void sit6_build(uint16_t *zero, uint16_t *one, uint8_t *flen)
{
    uint32_t code = 0, prev = 0, sym = 0, nodes = 1;
    uint32_t run, k, i;
    int len = 0, prevlen = 0;

    for (i = 0; i < SIT6_INTERNAL; i++) {
        zero[i] = 0;
        one[i] = 0;
    }
    for (i = 0; i < (1u << SIT6_FAST); i++) flen[i] = 0;
    for (run = 0; run < SIT6_RUNS; run++) {
        for (k = 0; k < sit6_runlen[run]; k++, sym++) {
            uint32_t node = 0;
            int b;

            len = sit6_runbits[run];
            if (prevlen == 0)              code = 0;
            else if (len < prevlen)        code = (prev >> (prevlen - len)) + 1;
            else                           code = (prev + 1) << (len - prevlen);
            prev = code;
            prevlen = len;

            /* The same code in the decoder's two tables: every
             * SIT6_FAST-bit window it starts, its length and its
             * ordinal less one. The terminator, past 11 bits, is not. */
            if (len <= (int)SIT6_FAST) {
                uint32_t at = code << (SIT6_FAST - (uint32_t)len);
                uint32_t n = 1u << (SIT6_FAST - (uint32_t)len);
                while (n-- > 0) {
                    flen[at] = (uint8_t)len;
                    flen[(1u << SIT6_FAST) + at] = (uint8_t)sym;
                    at++;
                }
            }

            for (b = len - 1; b >= 0; b--) {
                uint32_t bit = (code >> b) & 1u;
                uint16_t child;

                if (b == 0) {
                    if (bit) one[node] = (uint16_t)(sym + 1);
                    else     zero[node] = (uint16_t)(sym + 1);
                    break;
                }
                child = bit ? one[node] : zero[node];
                if (child == 0) {
                    child = (uint16_t)(SIT6_LEAVES + nodes);
                    if (bit) one[node] = child;
                    else     zero[node] = child;
                    nodes++;
                }
                node = (uint32_t)(child - SIT6_LEAVES);
            }
        }
    }
    /* Symbol 256 is the terminator, and macunpack's tree spends a
     * thirteenth bit on it: its 12-bit code leads to an internal node
     * whose two children are BOTH terminators. There is exactly one
     * leaf 257 to replace, so this stops at the first — a scan that ran
     * on would find the terminator it had just written and split that
     * too, which is the whole of what went wrong the first time. */
    if (nodes < SIT6_INTERNAL) {
        for (i = 0; i < nodes; i++) {
            if (zero[i] == SIT6_CODES) {
                zero[i] = (uint16_t)(SIT6_LEAVES + nodes);
            } else if (one[i] == SIT6_CODES) {
                one[i] = (uint16_t)(SIT6_LEAVES + nodes);
            } else {
                continue;
            }
            zero[nodes] = SIT6_CODES;
            one[nodes] = SIT6_LEAVES;
            nodes++;
            break;
        }
    }
}

/* Largest segment buffer we will allocate. macunpack decodes into a
 * fixed char[32768], so the format does not exceed that; the cap is
 * doubled to leave a real archive room to disagree. Nothing is
 * allocated AT the cap — every buffer is the size the segment in hand
 * declares, which for the corpus's only method-6 fork is 31,806 B. */
#define SIT6_MAX_SEG 65536u

/* Grow the segment buffer to n bytes. The old contents are dead at a
 * segment boundary, so this frees and allocates rather than copying:
 * a copy-based growth would need old + new bytes live at once, which
 * is what made growth-on-demand lose to one-shot sizing for the LZW
 * table (DECISIONS.md, 2026-08-03). */
static int sit6_need(UncAlloc *al, uint8_t **seg, uint32_t *cap, uint32_t n)
{
    if (n <= *cap) return UNC_OK;
    if (n > SIT6_MAX_SEG) return UNC_ERR_CORRUPT;
    unc_free(al, *seg);
    *seg = NULL;
    *cap = 0;
    *seg = (uint8_t *)unc_alloc(al, n);
    if (!*seg) return UNC_ERR_MEM;
    *cap = n;
    return UNC_OK;
}

/* Big-endian scalars, byte-wise (no unaligned loads on a 68000). */
static int sit6_u32(UncBufIn *in, uint32_t *out)
{
    uint32_t v = 0;
    int i, b;
    for (i = 0; i < 4; i++) {
        if ((b = unc_bufin_next(in)) < 0) return in->err;
        v = (v << 8) | (uint32_t)b;
    }
    *out = v;
    return UNC_OK;
}

/* Expand one PackBits stream into the fork, stopping at *left bytes.
 * Standard Macintosh PackBits: a control byte below 0x80 introduces
 * n + 1 literals, 0x80 is a no-op, and above that it repeats the next
 * byte 0x101 - n times. The remaining fork length is a maximum and
 * not an expectation. Source: docs/formats/stuffit-method-6.md,
 * *PackBits, once per block*. */
static int sit6_packbits(UncForkOut *f, const uint8_t *seg, uint32_t seglen,
                         uint32_t *left)
{
    uint32_t p = 0;
    /* A run at a time: the literals through unc_fork_write, a repeat
     * filled straight into the writer's buffer. A put a byte was 11 %
     * of a method-6 run (DECISIONS.md 2026-11-22, *the run PackBits
     * wrote a byte at a time*). */
    while (p < seglen && *left > 0) {
        uint32_t n = seg[p++];
        if (n < 0x80) {
            n++;
            if (seglen - p < n) return UNC_ERR_CORRUPT;
            if (n > *left) n = *left;
            if (unc_fork_write(f, seg + p, n) != UNC_OK) return UNC_ERR_SINK;
            p += n;
            *left -= n;
        } else if (n != 0x80) {
            uint8_t v;
            n = 0x101u - n;
            if (p >= seglen) return UNC_ERR_CORRUPT;
            v = seg[p++];
            if (n > *left) n = *left;
            *left -= n;
            while (n > 0) {
                uint32_t k = f->cap - f->len;
                uint8_t *d = f->buf + f->len, *e;
                if (k > n) k = n;
                n -= k;
                f->len += k;
                for (e = d + k; d != e; ) *d++ = v;
                if (f->len == f->cap && unc_fork_flush(f) != UNC_OK)
                    return UNC_ERR_SINK;
            }
        }
    }
    return UNC_OK;
}

/* Decode one Huffman-coded segment into seg[0..explen).
 *
 * Rewritten 2026-11-22 around one table, built with the tree from the
 * code book (sit6_build): every SIT6_FAST-bit window -> the ordinal and
 * length of the code it starts, 254 of the 257 codes, and 0 for the
 * three longer ones. The loop takes a window, looks it up, and stores
 * the byte the segment's own `leaf` list gives the ordinal; the bits in
 * two locals, refilled two bytes at a time from what the reader holds.
 * The terminator, a longer code, an ordinal the segment did not name and
 * the end of the reader's window go to the walk below, one symbol at a
 * time (DECISIONS.md 2026-11-22, *the table the code book could build*). */
static UNC_NOINLINE UNC_HOT int sit6_huffseg(UncBufIn *in, uint8_t *seg,
                        uint32_t explen, const uint8_t *leaf, uint32_t codes,
                        uint32_t segbytes, uint32_t *used,
                        const uint16_t *sit6_zero, const uint16_t *sit6_one,
                        const uint8_t *flen)
{
    UncBitIn bi;
    uint32_t start, got = 0, bb;
    int32_t nb;
    int ret = UNC_OK;
    const uint8_t *ford = flen + (1u << SIT6_FAST);

    unc_bitin_init(&bi, in);
    start = unc_bitin_bytepos(&bi);
    bb = bi.bitbuf;
    nb = bi.nbits;
    for (;;) {
        uint16_t node = 0, child = 0;
        int depth = 0;
        {
            /* The window LEFT-aligned in `w`: the next SIT6_FAST bits are
             * w >> (32 - SIT6_FAST), a constant shift and no mask, where
             * the right-aligned one was a shift by a count and an
             * `andi.l`. Refilled two bytes at a time below SIT6_FAST
             * bits; the bits past `nb` are zero, so an OR places them. */
            const uint8_t *ip = in->buf + in->pos, *ie = in->buf + in->len;
            uint8_t *op = seg + got, *oe = seg + explen, *lim;
            uint32_t w = nb ? bb << (32 - nb) : 0;
            for (;;) {
                /* One compare a byte: to the segment's end or to the
                 * next bound check, 16 bytes on, whichever is nearer. */
                lim = op + (16u - ((uint32_t)(op - seg) & 15u));
                if (lim > oe) lim = oe;
                while (op != lim) {
                    uint32_t i, len;
                    if (nb < (int32_t)SIT6_FAST) {
                        if (ie - ip < 2) goto out;
                        w |= ((uint32_t)ip[0] << 8 | ip[1]) << (16 - nb);
                        ip += 2;
                        nb += 16;
                    }
                    i = w >> (32 - SIT6_FAST);
                    len = flen[i];
                    if (!len || ford[i] >= codes) goto out;
                    *op++ = leaf[ford[i]];
                    w <<= len;
                    nb -= (int32_t)len;
                }
                if (op == oe) break;
                in->pos = (uint32_t)(ip - in->buf);
                bi.nbits = nb;
                if (unc_bitin_bytepos(&bi) - start > segbytes) {
                    ret = UNC_ERR_CORRUPT;
                    got = (uint32_t)(op - seg);
                    bb = nb ? w >> (32 - nb) : 0;
                    goto done;
                }
            }
out:
            in->pos = (uint32_t)(ip - in->buf);
            got = (uint32_t)(op - seg);
            bb = nb ? w >> (32 - nb) : 0;
        }
        /* One symbol the loop did not take, a bit at a time down the
         * tree: a longer code, the terminator, an ordinal the segment did
         * not name, or too few bits left in the reader's window. */
        bi.bitbuf = bb; bi.nbits = nb;
        do {
            int bit = unc_bitin_bit(&bi);
            if (bit < 0) return bi.err != UNC_OK ? bi.err : UNC_ERR_CORRUPT;
            child = bit ? sit6_one[node] : sit6_zero[node];
            if (child <= SIT6_LEAVES) break;             /* a leaf ordinal */
            node = (uint16_t)(child - SIT6_LEAVES);
        } while (++depth <= SIT6_DEPTH);
        bb = bi.bitbuf; nb = bi.nbits;
        if (child > SIT6_LEAVES) { ret = UNC_ERR_CORRUPT; break; } /* not a tree */
        if (child >= SIT6_LEAVES - 1) break;             /* terminator */
        /* A code for a leaf the segment never named stands for nothing.
         * Both references index their translation array with it and
         * bound it against nothing, handing back a byte an earlier
         * segment left there — a wrong fork rather than a refused one.
         * No segment in the corpus does it (correction 2 of
         * docs/formats/stuffit-method-6.md). */
        if (child > codes || child == 0 || got == explen) {
            ret = UNC_ERR_CORRUPT;
            break;
        }
        seg[got++] = leaf[child - 1];
        /* Bounded by the segment's own byte count, so a bitstream that
         * never terminates cannot read on into the next fork: asked every
         * 16 symbols, a call a symbol having been 7 % of the decode
         * (2026-11-21); the end's check below is exact, and the fork's
         * own limit holds the read meanwhile. */
        if (!(got & 15u)) {
            bi.nbits = nb;
            if (unc_bitin_bytepos(&bi) - start > segbytes) {
                ret = UNC_ERR_CORRUPT;
                break;
            }
        }
    }
done:
    /* Whole bytes the refill took and no code used go back, so the
     * caller's skip to the segment's end starts where the bits did:
     * unc_bitin_bytepos's ceiling. */
    bi.bitbuf = bb;
    in->pos -= (uint32_t)nb >> 3;
    bi.nbits = nb & 7;
    if (ret != UNC_OK) return ret;
    /* The terminator is REQUIRED, and it is where the declared length
     * says it is: across the corpus's 13 Huffman segments the symbol
     * after the declared length is the terminator in 13 of 13
     * (correction 1 of docs/formats/stuffit-method-6.md). deark stops
     * at the length without reading it and macunpack ignores the
     * length and reads until it; requiring both refuses a segment the
     * two would disagree about. */
    if (got != explen) return UNC_ERR_CORRUPT;
    *used = unc_bitin_bytepos(&bi) - start;
    return *used <= segbytes ? UNC_OK : UNC_ERR_CORRUPT;
}

static int sit6_fork(UncForkOut *f, UncBufIn *in, uint32_t outlen, UncAlloc *al)
{
    uint8_t *seg = NULL;
    uint32_t segcap = 0;
    uint32_t left = outlen;
    uint8_t leaf[256];
    uint16_t *tree;
    int err = UNC_OK;

    /* The fixed tree, built once per fork from 26 bytes (sit6_build).
     * Per-entry on failure, like every other allocation here. */
    tree = (uint16_t *)unc_alloc(al, 2u * SIT6_INTERNAL * sizeof(uint16_t) +
                                     (2u << SIT6_FAST));
    if (!tree) return UNC_ERR_MEM;
    sit6_build(tree, tree + SIT6_INTERNAL,
               (uint8_t *)(tree + 2u * SIT6_INTERNAL));

    /* Driven by the fork length rather than by the compressed length:
     * every iteration consumes at least the 4-byte segment header, and
     * the bufin is limited to this fork, so a stream that stops
     * producing output still terminates on truncation. */
    while (left > 0) {
        uint32_t size = 0, seglen, i;
        int stored;

        if ((err = sit6_u32(in, &size)) != UNC_OK) goto out;
        stored = (size & 0x80000000u) != 0;
        if (stored) size = 0u - size;        /* negate without signed UB */
        if (size < 4) { err = UNC_ERR_CORRUPT; goto out; }
        size -= 4;

        if (stored) {
            seglen = size;
            if ((err = sit6_need(al, &seg, &segcap, seglen)) != UNC_OK) goto out;
            for (i = 0; i < seglen; i++) {
                int b = unc_bufin_next(in);
                if (b < 0) { err = in->err; goto out; }
                seg[i] = (uint8_t)b;
            }
        } else {
            uint32_t explen = 0, codes, used = 0;
            int hi, lo;

            if (size < 6) { err = UNC_ERR_CORRUPT; goto out; }
            if ((err = sit6_u32(in, &explen)) != UNC_OK) goto out;
            if ((hi = unc_bufin_next(in)) < 0 ||
                (lo = unc_bufin_next(in)) < 0) {
                err = in->err;
                goto out;
            }
            codes = ((uint32_t)hi << 8) | (uint32_t)lo;
            size -= 6;
            /* Ordinals 257 and 258 are the terminator; a count that
             * reached them would redefine it. */
            if (codes > SIT6_LEAVES - 2 || codes > size || explen == 0) {
                err = UNC_ERR_CORRUPT;
                goto out;
            }
            for (i = 0; i < codes; i++) {
                int b = unc_bufin_next(in);
                if (b < 0) { err = in->err; goto out; }
                leaf[i] = (uint8_t)b;
            }
            size -= codes;
            if ((err = sit6_need(al, &seg, &segcap, explen)) != UNC_OK) goto out;
            if ((err = sit6_huffseg(in, seg, explen, leaf, codes, size,
                                    &used, tree, tree + SIT6_INTERNAL,
                                    (const uint8_t *)(tree +
                                                      2u * SIT6_INTERNAL)))
                    != UNC_OK) goto out;
            /* The bitstream may end before the segment does. */
            for (i = used; i < size; i++) {
                if (unc_bufin_next(in) < 0) { err = in->err; goto out; }
            }
            seglen = explen;
        }
        if ((err = sit6_packbits(f, seg, seglen, &left)) != UNC_OK) goto out;
    }

out:
    unc_free(al, seg);
    unc_free(al, tree);
    return err;
}

/* ------------------------------------------------------------------ */
/* Method 8: "MW" — Miller and Wegman's variation on Ziv-Lempel, in    */
/* which a dictionary entry is the concatenation of two earlier ones   */
/* rather than an entry plus a byte. LSB-first codes, 9 bits growing   */
/* as the dictionary fills.                                           */
/*                                                                    */
/* Source: docs/formats/stuffit-method-8-mw.md, derived from this     */
/* format's own output — all four method-8 forks the corpus has,       */
/* reproduced byte for byte against the oracle                        */
/* (tools/derive_stuffit8.py).                                        */
/*                                                                    */
/* The table RESTART, a code equal to the next free one, is StuffIt   */
/* Deluxe 2.0.1's own: `optimal` over 200,000 bytes of text wrote a    */
/* fork that restarts ten times, at 1,836 to 2,030 entries and 12 bits, */
/* and decodes to the file it was given (the note's *A writer's        */
/* restart*; tests/harness/run_sitopt.py, 14b).                       */
/*                                                                    */
/* The rest of the edge is StuffIt Expander 4.0.2's, fed chosen       */
/* streams (tools/vmac/mwexp.py; the note's *What Aladdin's reader     */
/* does at the edge*): the width reaches 15 bits at 16,384 entries,    */
/* where a restart code restarts the table; the code that would add a  */
/* 16,386th entry stops it, as does a code greater than the next free  */
/* one, so MW_DICT is 16,385 entries. libxad's SIT_mw has the same     */
/* rules, with no bound on its 16,385-entry array; compared, not       */
/* borrowed.                                                          */
/* ------------------------------------------------------------------ */

#define MW_DICT  16385
#define MW_STACK 16384

typedef struct SitMw {
    uint16_t dict[MW_DICT];
    uint16_t stack[MW_STACK];
} SitMw;

/* Emit the chain for ptr (SITMW_out). */
/* One code's string, leaf by leaf, straight into the writer's buffer
 * (`*dp`, flushed at its end): a put a byte was 13 % of a method-8 run
 * (DECISIONS.md 2026-11-22, *the run PackBits wrote a byte at a time*). */
static int mw_out(UncForkOut *f, SitMw *m, int32_t ptr, uint32_t *pos,
                  uint32_t outlen, uint8_t **dp)
{
    uint32_t sp = 1;
    uint8_t *d = *dp, *de = f->buf + f->cap;
    int err = UNC_OK;
    m->stack[0] = (uint16_t)ptr;
    while (sp > 0) {
        ptr = m->stack[--sp];
        while (ptr >= 256) {
            if (sp >= MW_STACK) { err = UNC_ERR_CORRUPT; goto done; }
            m->stack[sp++] = m->dict[ptr];
            ptr = m->dict[ptr - 1];
        }
        if (*pos < outlen) {
            (*pos)++;
            *d++ = (uint8_t)ptr;
            if (d == de) {
                f->len = f->cap;
                err = unc_fork_flush(f);
                d = f->buf + f->len;
                if (err != UNC_OK) { err = UNC_ERR_SINK; goto done; }
            }
        }
    }
done:
    *dp = d;
    return err;
}

static int sit_mw_fork(UncForkOut *f, UncBufIn *in, uint32_t outlen,
                       UncAlloc *al)
{
    SitMw *m;
    UncBitIn bi;
    uint32_t pos = 0, bb;
    int32_t nb;
    uint8_t *d = f->buf + f->len;
    int err = UNC_OK;

    m = (SitMw *)unc_alloc(al, (uint32_t)sizeof *m);
    if (!m) return UNC_ERR_MEM;
    unc_bitin_init_le(&bi, in);
    bb = bi.bitbuf;
    nb = bi.nbits;

    /* A code from the two locals, LSB first; two bytes already buffered
     * are taken when fewer bits than a code are left (a code is at most
     * 15 bits, so 30 at most), and at a window boundary the shared
     * reader takes it. A call a code was a quarter of a method-8 run. */
#define MW_GET(dst, bits)                                               \
    do {                                                                \
        if (nb < (bits)) {                                              \
            if (in->pos + 2u <= in->len) {                              \
                const uint8_t *p_ = in->buf + in->pos;                  \
                bb |= ((uint32_t)p_[0] | (uint32_t)p_[1] << 8) << nb;   \
                nb += 16;                                               \
                in->pos += 2u;                                          \
            } else {                                                    \
                bi.bitbuf = bb; bi.nbits = nb;                          \
                (dst) = unc_bitin_bits_le(&bi, (int)(bits));            \
                if ((dst) < 0) { err = bi.err; goto out; }              \
                bb = bi.bitbuf; nb = bi.nbits;                          \
                break;                                                  \
            }                                                           \
        }                                                               \
        (dst) = (int32_t)(bb & ((1u << (bits)) - 1u));                  \
        bb >>= (bits);                                                  \
        nb -= (bits);                                                   \
    } while (0)

    while (pos < outlen) {
        int32_t max = 256, max1 = 512, bits = 9;
        int32_t ptr;
        MW_GET(ptr, bits);
        if (ptr < max) {
            m->dict[255] = (uint16_t)ptr;
            if ((err = mw_out(f, m, ptr, &pos, outlen, &d)) != UNC_OK) goto out;
            for (;;) {
                if (pos >= outlen) goto out;
                MW_GET(ptr, bits);
                if (ptr >= max) break;
                if (max >= MW_DICT) { err = UNC_ERR_CORRUPT; goto out; }
                m->dict[max++] = (uint16_t)ptr;
                if (max == max1) { max1 <<= 1; bits++; }
                if ((err = mw_out(f, m, ptr, &pos, outlen, &d)) != UNC_OK) goto out;
            }
        }
        if (ptr > max) break;   /* ptr == max restarts the table */
    }
    if (pos < outlen) err = UNC_ERR_TRUNCATED;

out:
#undef MW_GET
    f->len = (uint32_t)(d - f->buf);
    unc_free(al, m);
    return err;
}

/* Output adapter for the -lh1- coder shared with LZH (unc_lzah.c),
 * which hands its output back in runs out of its own window. */
static int sit_put_run(void *ctx, const uint8_t *p, uint32_t n)
{
    return unc_fork_write((UncForkOut *)ctx, p, n);
}

/* Decode one fork (shared with the SIT5 container). Returns a
 * per-entry status. */
int unc_sit_decode_fork(UncCtx *c, UncFork fork, uint32_t at,
                        uint32_t complen, uint32_t outlen, int method,
                        int optdec, uint16_t wantcrc,
                        uint8_t *iobuf, uint32_t iocap,
                        uint8_t *obuf, uint32_t ocap, UncCrypt *cr)
{
    UncBufIn in;
    UncForkOut f;
    int err;
    /* What is STORED, which is the fork's declared length unless an
     * Optimizer shortened it. */
    uint32_t stream = outlen;

    if (outlen == 0) return UNC_OK;

    if (optdec == SIT_OPTDEC_PNTG) {
        /* `MacPaint 1` stores a remnant: its own four-byte length, then
         * the painting from offset 512 on. A declared length shorter
         * than the header it drops describes no painting at all. */
        if (outlen < SIT_PNTG_HEADER) return UNC_ERR_CORRUPT;
        stream = outlen - SIT_PNTG_HEADER + SIT_OPT_REMNANT_LEN;
    }

    /* `JPEG Lossy` is not a stream this engine can decode a piece at a
     * time: its payload is a TIFF, read by offsets, three times over
     * (sit_ccube.c). So the whole stored fork is read in. That is the
     * module's own OUTPUT and already compressed, which is why StuffIt
     * keeps it at method 0 — the only shape seen and the only one
     * handled; anything else is refused rather than guessed at. */
    if (optdec == SIT_OPTDEC_JPEG) {
        uint8_t *raw;
        uint32_t n = complen, i;
        if ((method & 0x0f) != 0) return UNC_ERR_UNSUPPORTED;
        if (complen == 0) return UNC_ERR_CORRUPT;
        /* An ENCRYPTED fork is decrypted as it is read everywhere else
         * — `in.crypt` below, applied by `unc_bufin` on every refill —
         * and this path does not use that reader, so it decrypts the
         * block itself or hands C-Cube's decoder ciphertext. `complen`
         * has already had the entry's sixteen key bytes taken off it by
         * the caller, and `unc_bufin` pads the last part block itself.
         * The TIFF is read by offsets, so a pad at the end is never
         * looked at.
         * Measured 2026-10-02 on the first archive that is both
         * optimized and encrypted — StuffIt Deluxe 2.0.1 with
         * `JPEG Lossy` enabled and `PassLock` armed, which no script
         * can write (tools/vmac/README.md). */
        raw = (uint8_t *)unc_alloc(c->al, n);
        if (!raw) return UNC_ERR_MEM;
        /* Through `unc_bufin` rather than `unc_read_at`, for ONE
         * reason: the cipher lives in its own 'OVLY' image and
         * `fmt_sit.c` lives in another, so a direct `unc_crypt_apply`
         * does not link in the overlay build — measured, by variant 3c
         * failing to build the StuffIt image. The reader is where that
         * call belongs anyway: it is the path every other method's
         * bytes take. */
        if (c->io->seek(c->io->ctx, at) < 0) {
            unc_free(c->al, raw);
            return UNC_ERR_IO;
        }
        unc_bufin_init(&in, c->io, &c->ps, iobuf, iocap);
        in.limit = n;
        if (cr) in.crypt = cr;
        err = UNC_OK;
        for (i = 0; i < n; i++) {
            int b = unc_bufin_next(&in);
            if (b < 0) { err = in.err; break; }
            raw[i] = (uint8_t)b;
        }
        if (err == UNC_OK)
            err = unc_ccube_decode(c, fork, raw, n, outlen, obuf, ocap);
        unc_free(c->al, raw);
        return err;
    }

    if (c->io->seek(c->io->ctx, at) < 0) return UNC_ERR_IO;
    unc_bufin_init(&in, c->io, &c->ps, iobuf, iocap);
    in.limit = complen;
    /* An encrypted fork is decrypted as it is read, so every method
     * below sees exactly what it would have seen unencrypted. */
    if (cr) in.crypt = cr;

    unc_fork_out(&f, c, fork, !c->opt.test_only, UNC_CK_CRC16_ARC,
                 obuf, ocap);

    if (optdec == SIT_OPTDEC_DELTA) f.delta = 1;
    if (optdec == SIT_OPTDEC_PNTG) {
        /* The header the module never puts back, written before the
         * remnant so everything downstream sees one stream. */
        uint32_t i;
        for (i = 0; i < SIT_PNTG_HEADER; i++)
            if (unc_fork_put(&f, 0) != UNC_OK) return UNC_ERR_SINK;
        if ((err = unc_fork_flush(&f)) != UNC_OK) return err;
        f.skip = SIT_OPT_REMNANT_LEN;
    }

    switch (method & 0x0f) {
    case 0:  err = sit_store(&f, &in, stream); break;
    case 1:  err = sit_rle90(&f, &in, stream); break;
    case 2:  err = sit_lzw(&f, &in, stream, complen, c->al); break;
    case 3:  err = sit_huffman(&f, &in, stream, c->al); break;
    case 5:  {
        /* "LZAH" is LHarc's -lh1- coder, and the oracle runs one handle
         * for both; it lives in unc_lzah.c and fmt_lzh.c calls the same
         * function. */
        UncBitIn bi;
        unc_bitin_init(&bi, &in);
        err = unc_lzah_decode(c->al, &bi, stream, UNC_LZAH_LH1, sit_put_run, &f);
        break;
    }
    case 6:  err = sit6_fork(&f, &in, stream, c->al); break;
    case 8:  err = sit_mw_fork(&f, &in, stream, c->al); break;
    case 13: err = unc_sit13_decode(&in, c->al, stream, &f); break;
    case 14: err = unc_sit14_decode(&in, c->al, stream, &f); break;
    case 15: err = unc_arsenic_decode(&in, c->al, stream, &f); break;
    default: return UNC_ERR_UNSUPPORTED;
    }
    if (err == UNC_OK) err = unc_fork_flush(&f);
    /* The remnant states its own length. Checking it against the one
     * derived from the header is the only thing that stands between a
     * misread entry and a file of the right SIZE with the wrong bytes
     * in it — which is what this looked like the first time it was
     * driven by hand (DECISIONS.md 2026-09-29). */
    if (err == UNC_OK && optdec == SIT_OPTDEC_PNTG &&
        (f.skip != 0 || f.skipval != stream))
        err = UNC_ERR_CORRUPT;
    /* Method 15 carries its own CRC-32, checked inside the decoder;
     * the header CRC-16 field is not meaningful for it. An entry
     * `MacPaint 1` optimized carries no checksum either — 0xffff in
     * both fields, where an entry `Sound 1` optimized carries the
     * ORIGINAL file's CRC and so checks out once the delta is undone. */
    if (err == UNC_OK && (method & 0x0f) != 15 &&
        optdec != SIT_OPTDEC_PNTG && (uint16_t)f.crc32 != wantcrc)
        err = UNC_ERR_CRC;
    return err;
}

