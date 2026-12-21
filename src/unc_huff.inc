/*
 * unc_huff.inc — bit-serialized Huffman trees: the second part of
 * unc_huffman.c, which includes it (see unc_bitin.inc).
 *
 * The bit-serialized TREE owes neither, since 2026-09-20. Source:
 * docs/formats/serialized-huffman-tree.md — this project's own
 * description of the serialisation, derived from the output of the
 * three formats that write it (StuffIt method 3, DiskDoubler method 4,
 * PackIt) and from nothing else: a grid of plausible serialisations
 * tried at every offset of a real archive, keeping the one whose
 * decode reproduces an independent oracle's sha256 for a whole fork.
 * Thirteen forks, re-runnable with tools/derive_huffman_tree.py.
 * XADStuffItHuffmanHandle.m and macutils' de_huffman.c were the source
 * of these FACTS until that note existed; what they are not a source
 * of is the code below, which the engine's own rules shape — no
 * recursion, so an explicit stack, and a lookup table the formats know
 * nothing about (NOTICE).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

/* Map every UNC_HUFF_FAST_BITS-bit prefix to the code that starts there,
 * by walking the tree once per prefix — 256 walks of at most eight steps,
 * paid once per tree against a decode that walks it per symbol.
 *
 * A tree whose root is already a leaf gets no table: that code consumes
 * NO bits, and every entry here consumes at least one. `fastok` says so
 * and unc_huff_decode falls back to the walk, which handles it. */
static void huff_build_fast(UncHuff *h)
{
    uint32_t p;

    h->fastok = 0;
    if (h->root < 0) return;
    for (p = 0; p < (1u << UNC_HUFF_FAST_BITS); p++) {
        int16_t cur = h->root;
        int l;
        h->fast[p] = 0;
        for (l = 1; l <= UNC_HUFF_FAST_BITS; l++) {
            int bit = (int)((p >> (UNC_HUFF_FAST_BITS - l)) & 1u);
            cur = h->child[bit][cur];
            if (cur < 0) {
                h->fast[p] = (uint16_t)(((-(cur + 1)) << 4) | l);
                break;
            }
        }
    }
    h->fastok = 1;
}

int unc_huff_read_tree(UncHuff *h, UncBitIn *bi)
{
    /* Stack of pending child slots: (node << 1) | side, filled in the
     * serialized order: zero branch fully, then one branch. */
    int16_t stack[UNC_HUFF_MAX_INTERNAL + 4];
    int32_t sp = 0;
    int have_root = 0;

    h->nnodes = 0;

    for (;;) {
        int bit = unc_bitin_bit(bi);
        int16_t val;
        if (bit < 0) return bi->err != UNC_OK ? bi->err : UNC_ERR_CORRUPT;

        if (bit == 1) {
            int32_t sym = unc_bitin_bits(bi, 8);
            if (sym < 0) return bi->err != UNC_OK ? bi->err : UNC_ERR_CORRUPT;
            val = (int16_t)(-(sym + 1));
        } else {
            if (h->nnodes >= UNC_HUFF_MAX_INTERNAL) return UNC_ERR_CORRUPT;
            val = h->nnodes++;
        }

        if (!have_root) {
            h->root = val;
            have_root = 1;
        } else {
            int16_t slot = stack[--sp];
            h->child[slot & 1][slot >> 1] = val;
        }

        if (val >= 0) {
            /* Internal node: its zero branch comes next in the stream,
             * so push the one-side first (LIFO). */
            if (sp + 2 > (int32_t)(sizeof stack / sizeof stack[0]))
                return UNC_ERR_CORRUPT;
            stack[sp++] = (int16_t)((val << 1) | 1);
            stack[sp++] = (int16_t)((val << 1) | 0);
        }

        if (sp == 0) { huff_build_fast(h); return UNC_OK; }
    }
}

UNC_HOT int unc_huff_decode(const UncHuff *h, UncBitIn *bi)
{
    int16_t cur = h->root;
    int32_t guard = 0;

    /* One peek and one lookup for any code of eight bits or fewer, which
     * is most of the symbols decoded. This walk was 48 % of a StuffIt
     * method-3 run (`derived-EmpireBuilderDemo.sit`) doing it a bit at a
     * time. MSB mode only, and the walk below is the fallback whenever
     * the window holds fewer than eight bits, so nothing depends on the
     * peek succeeding. */
    if (h->fastok && !bi->le && unc_bitin_fill(bi, UNC_HUFF_FAST_BITS)) {
        uint32_t peek = (bi->bitbuf >> (bi->nbits - UNC_HUFF_FAST_BITS))
                        & ((1u << UNC_HUFF_FAST_BITS) - 1u);
        uint16_t e = h->fast[peek];
        if (e) {
            bi->nbits -= (int32_t)(e & 15u);
            return (int)(e >> 4);
        }
    }

    while (cur >= 0) {
        int bit = unc_bitin_bit(bi);
        if (bit < 0) return -1;
        cur = h->child[bit][cur];
        /* A malformed tree cannot loop (children always point to
         * later-allocated nodes or leaves), but guard anyway. */
        if (++guard > 300) return -1;
    }
    return -(cur + 1);
}
