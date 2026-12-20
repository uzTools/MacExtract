/*
 * fmt_arc_pak.c — ARC's methods 0x0a (Crushed) and 0x0b (Distilled), PAK's,
 * from NoGate Consulting: the two decoders and what they allocate and read
 * when an entry starts. The container, the other methods and the RLE90
 * filter are fmt_arc.c's, which calls arc_pak_init() and arc_pak_fill()
 * (fmt_arcpak_priv.h); on the Macintosh this file is an image of its own,
 * kept by an archive whose headers name method 10 or 11 (ovl_arcpak.h).
 *
 * Sources are fmt_arc.c's header comment's: PAK 2.51's own reader for
 * Crushed, deark's src/fmtutil-lzh.c for Distilled.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_arcpak_priv.h"

/* ------------------------------------------------------------------ */
/* Crushed (method 0x0a, PAK)                                         */
/*                                                                    */
/* Source: PAK 2.51's own reader — the method-10 decoder of the       */
/* self-extractor PAK.EXE carries, segment 0xa8 offset 0x0b3 —        */
/* described in docs/formats/arc-container-and-coders.md, *Method 10, */
/* Crushed*. LZW whose strings are numbered 1..0x1eff, a byte b being */
/* the code ~b and 0 the end, read least significant bit first. While */
/* fewer than 375 of the last 500 codes were strings, each code has a */
/* flag bit before it: 0, a byte in 8 bits; 1, a string in the        */
/* current width. Otherwise every code is width bits, less 0x100. A   */
/* full table is not cleared: a rotating scan takes the entry least   */
/* used and puts the new string there.                                */
/* ------------------------------------------------------------------ */

/* The next code, framed as the window says. -1 = input ran out. */
static int arc_crush_code(ArcDec *d, int32_t *code)
{
    int32_t v;

    if (d->cr_flagged) {
        int b = unc_bitin_bit(&d->bit);
        if (b < 0) return -1;
        v = unc_bitin_bits_le(&d->bit, b ? (int)d->cr_width : 8);
        if (v < 0) return -1;
        *code = b ? v : -v - 1;
        return 0;
    }
    v = unc_bitin_bits_le(&d->bit, (int)d->cr_width);
    if (v < 0) return -1;
    *code = v - 0x100;
    return 0;
}

/* One code's string into cr_out. 0 = ok, -1 = end, -2 = corrupt. */
static int arc_crush_step(ArcDec *d)
{
    int32_t code, s, n, slot;
    int first, flagged;

    if (arc_crush_code(d, &code)) return -1;
    if (code == 0) return -1;                    /* the end code */
    /* PAK's reader writes a 0xFF for a string not yet in the table,
     * and no stream PAK wrote here sends one (tools/pak_crush.py):
     * here it is damage. */
    if (code > d->cr_numsym) return -2;

    n = 0;
    for (s = code; s > 0; s = d->cr_parent[s]) {
        if (n >= ARC_CRUSH_SLOTS - 1) return -2;          /* a cycle */
        d->cr_usage[s] = 4;
        d->cr_out[n++] = d->cr_chr[s];
    }
    first = (int)(~s & 0xff);
    d->cr_out[n++] = (uint8_t)first;
    d->cr_outlen = n;

    if (!d->cr_prev) {                           /* the first code */
        d->cr_prev = code;
        return 0;
    }

    if (d->cr_ring[d->cr_ringidx]) d->cr_strings--;
    d->cr_ring[d->cr_ringidx] = (uint8_t)(code > 0);
    if (code > 0) d->cr_strings++;
    if (++d->cr_ringidx == ARC_CRUSH_RING) d->cr_ringidx = 0;
    flagged = d->cr_strings < ARC_CRUSH_STRINGS;
    if (flagged != d->cr_flagged) {
        d->cr_flagged = flagged;
        d->cr_bump = ((int32_t)1 << d->cr_width) - (flagged ? 0 : 0x100);
    }

    if (d->cr_numsym == ARC_CRUSH_SLOTS - 1) {
        /* Full: from the slot after the last one taken, each count is
         * looked at and then taken down by one (a byte, so 0 goes to
         * 255), until one reaches 0 or the scan is back where it
         * began; the least count seen, the first of equals, goes. */
        int32_t best = 0x101;
        s = d->cr_scan;
        slot = 0;
        do {
            if (++s == ARC_CRUSH_SLOTS) s = 1;
            if (d->cr_usage[s] < best) { slot = s; best = d->cr_usage[s]; }
        } while (--d->cr_usage[s] != 0 && s != d->cr_scan);
        d->cr_scan = s;
    } else {
        slot = ++d->cr_numsym;
        if (d->cr_numsym >= d->cr_bump) {
            d->cr_width++;
            d->cr_bump = ((int32_t)1 << d->cr_width)
                         - (d->cr_flagged ? 0 : 0x100);
        }
    }
    d->cr_parent[slot] = (int16_t)d->cr_prev;
    d->cr_chr[slot] = (uint8_t)first;
    d->cr_usage[slot] = 2;
    d->cr_prev = code;
    return 0;
}

/* Up to cap bytes of Crushed's output, pre-RLE, into out; the count.
 * A stop short of cap is in d->fillend, the bytes before it are in out. */
static int32_t arc_crush_fill(ArcDec *d, uint8_t *out, int32_t cap)
{
    int32_t n = 0;

    while (n < cap) {
        if (d->cr_outlen == 0) {
            int r = arc_crush_step(d);
            if (r != 0) { d->fillend = r; return n; }
        }
        while (d->cr_outlen > 0 && n < cap) out[n++] = d->cr_out[--d->cr_outlen];
    }
    return n;
}

/* Walks the tree `which` names, 0 the main one and 1 the offsets', through the
 * same step functions the decoder uses (see arcpak_priv's block). */
static void arc_pak_table(const ArcDec *d, int which, int32_t root,
                          uint16_t *tab, int bits);

/* ------------------------------------------------------------------ */
/* Distilled (method 0x0b, PAK)                                       */
/*                                                                    */
/* LZ77 with a stored prefix code for literals and match lengths, a   */
/* fixed one for the offsets, and no adaptive coding — Deflate's      */
/* general shape, simpler. The distinctive part is that the number of */
/* extra offset bits grows with how much has been decoded so far, so  */
/* early matches spend fewer bits on a distance that cannot be large  */
/* yet.                                                               */
/*                                                                    */
/* The window starts full of spaces and PAK's compressor emits        */
/* matches into it, so a decoder that starts it at zero returns the   */
/* wrong bytes near the head of text files and the right length —     */
/* which is what XADMaster does (DECISIONS.md).                       */
/*                                                                    */
/* Source: deark src/fmtutil-lzh.c, "PAK/ARC Distilled".              */
/* ------------------------------------------------------------------ */

/* The fixed offset code, as bit lengths and low-bit-first codes.
 * Source: deark src/fmtutil-lzh.c, distilled_offsetcodes and
 * get_lzhuf_p_len (LZHUF.C's p_code and p_len): the same 64 codes, which
 * deark writes high bit first. */
static const uint8_t arc_dist_offlen[ARC_DIST_OFFSYMS] = {
    3,4,4,4, 5,5,5,5, 5,5,5,5, 6,6,6,6,
    6,6,6,6, 6,6,6,6, 7,7,7,7, 7,7,7,7,
    7,7,7,7, 7,7,7,7, 7,7,7,7, 7,7,7,7,
    8,8,8,8, 8,8,8,8, 8,8,8,8, 8,8,8,8
};
static const uint8_t arc_dist_offcode[ARC_DIST_OFFSYMS] = {
    0x00,0x02,0x04,0x0c,0x01,0x06,0x0a,0x0e,
    0x11,0x16,0x1a,0x1e,0x05,0x09,0x0d,0x15,
    0x19,0x1d,0x25,0x29,0x2d,0x35,0x39,0x3d,
    0x03,0x07,0x0b,0x13,0x17,0x1b,0x23,0x27,
    0x2b,0x33,0x37,0x3b,0x43,0x47,0x4b,0x53,
    0x57,0x5b,0x63,0x67,0x6b,0x73,0x77,0x7b,
    0x0f,0x1f,0x2f,0x3f,0x4f,0x5f,0x6f,0x7f,
    0x8f,0x9f,0xaf,0xbf,0xcf,0xdf,0xef,0xff
};

/* Build the offset code as a binary tree: slot 0 = unused, positive =
 * an internal node, negative = -(symbol + 1). 64 complete codes need
 * 63 internal nodes, so ARC_DIST_OFFNODES is a ceiling, not a guess. */
static int arc_dist_offtree(ArcDec *d)
{
    int32_t next = 1;
    int n, i;

    for (i = 0; i < ARC_DIST_OFFNODES * 2; i++) d->di_off[i] = 0;

    for (n = 0; n < ARC_DIST_OFFSYMS; n++) {
        int len = (int)arc_dist_offlen[n];
        int32_t node = 0;
        for (i = 0; i < len; i++) {
            int bit = (arc_dist_offcode[n] >> i) & 1;
            int32_t at = node * 2 + bit;
            if (i == len - 1) {
                if (d->di_off[at] != 0) return UNC_ERR_CORRUPT;
                d->di_off[at] = (int16_t)(-(n + 1));
            } else {
                if (d->di_off[at] == 0) {
                    if (next >= ARC_DIST_OFFNODES) return UNC_ERR_CORRUPT;
                    d->di_off[at] = (int16_t)next++;
                }
                if (d->di_off[at] < 0) return UNC_ERR_CORRUPT;
                node = d->di_off[at];
            }
        }
    }
    return UNC_OK;
}

static int arc_distill_init(ArcDec *d)
{
    int32_t i, lo, hi, codelen;

    unc_bitin_init_le(&d->bit, d->in);

    lo = unc_bitin_bits_le(&d->bit, 8);
    hi = unc_bitin_bits_le(&d->bit, 8);
    codelen = unc_bitin_bits_le(&d->bit, 8);
    if (lo < 0 || hi < 0 || codelen < 0) return UNC_ERR_TRUNCATED;

    d->di_numnodes = lo | (hi << 8);
    if (d->di_numnodes < 2 || d->di_numnodes > ARC_DIST_MAXNODES ||
        (d->di_numnodes & 1)) return UNC_ERR_CORRUPT;
    if (codelen < 1 || codelen > 16) return UNC_ERR_CORRUPT;

    for (i = 0; i < d->di_numnodes; i++) {
        int32_t v = unc_bitin_bits_le(&d->bit, (int)codelen);
        if (v < 0) return UNC_ERR_TRUNCATED;
        d->di_nodes[i] = (uint16_t)v;
    }

    for (i = 0; i < ARC_DIST_WIN; i++) d->di_win[i] = ' ';
    d->di_wpos = 0;
    d->di_written = 0;
    d->di_msrc = d->di_mlen = 0;

    arc_pak_table(d, 0, d->di_numnodes - 2, d->di_fast, ARC_FAST_BITS);
    if (arc_dist_offtree(d) != UNC_OK) return UNC_ERR_CORRUPT;
    arc_pak_table(d, 1, 0, d->di_offfast, ARC_OFF_BITS);
    return UNC_OK;
}

/* How many extra bits the offset carries, from how much has been
 * decoded. Source: distilled_get_num_extra_bits(), deark. */
/* The Distilled main tree: a value past the end of the table is a leaf.
 * Shared by the walk and the table builder — see the block above. */
static int32_t arc_dist_step(const ArcDec *d, int32_t node, int bit,
                             int32_t *sym)
{
    int32_t v;
    if (node < 0 || node + bit >= d->di_numnodes) return ARC_TREE_BAD;
    v = (int32_t)d->di_nodes[node + bit];
    if (v >= d->di_numnodes) { *sym = v - d->di_numnodes; return ARC_TREE_LEAF; }
    return v;
}

/* The fixed offset tree: negative is a leaf, and 0 is not a child
 * because node 0 is the root. */
static int32_t arc_off_step(const ArcDec *d, int32_t node, int bit,
                            int32_t *sym)
{
    int32_t v = d->di_off[node * 2 + bit];
    if (v < 0) { *sym = -(v + 1); return ARC_TREE_LEAF; }
    if (v == 0) return ARC_TREE_BAD;
    return v;
}

static void arc_pak_table(const ArcDec *d, int which, int32_t root,
                           uint16_t *tab, int bits)
{
    uint32_t n = 1u << bits, w;

    for (w = 0; w < n; w++) {
        int32_t node = root, sym = 0;
        int i;
        tab[w] = 0;
        for (i = 0; i < bits; i++) {
            node = which ? arc_off_step(d, node, (int)((w >> i) & 1u), &sym)
                         : arc_dist_step(d, node, (int)((w >> i) & 1u), &sym);
            if (node == ARC_TREE_LEAF) {
                /* A symbol the walk would refuse is left out, so the
                 * walk runs and refuses it exactly as it always did. */
                if (sym >= 0 && sym < 4096)
                    tab[w] = (uint16_t)(((uint32_t)(i + 1) << 12)
                                        | (uint32_t)sym);
                break;
            }
            if (node == ARC_TREE_BAD) break;
        }
    }
}

static int arc_dist_extrabits(uint32_t written)
{
    uint32_t n = written + 60;
    int x;
    for (x = 12; x >= 6; x--)
        if (n >= (uint32_t)1 << x) return x - 5;
    return 0;
}

static int arc_dist_put(ArcDec *d, int b)
{
    d->di_win[d->di_wpos] = (uint8_t)b;
    d->di_wpos = (d->di_wpos + 1) & (ARC_DIST_WIN - 1);
    d->di_written++;
    return b;
}

/* One symbol: a literal comes back as its byte, put in the window; a
 * match is set up in di_msrc/di_mlen for the caller to copy, and comes
 * back as ARC_DIST_MATCH. -1 the stop code or the input's end, -2 damage. */
#define ARC_DIST_MATCH (-3)

static int arc_distill_sym(ArcDec *d)
{
    int32_t sym = 0, osym, extra, dist, mlen = 0;
    int off;

    /* Two codes for a match, one for a literal, read by the same code: the
     * main tree's (off 0), then the offsets' (off 1). Each is the first bits
     * through its table, and the walk where the table says "longer". */
    for (off = 0; off < 2; off++) {
        const uint16_t *tab = off ? d->di_offfast : d->di_fast;
        int bits = off ? ARC_OFF_BITS : ARC_FAST_BITS;
        int32_t cur = off ? 0 : d->di_numnodes - 2, code = -1;
        int depth = 0;

        if (unc_bitin_fill(&d->bit, bits)) {
            unsigned e = tab[d->bit.bitbuf & ((1u << bits) - 1u)];
            if (e) {
                d->bit.nbits -= (int32_t)(e >> 12);
                d->bit.bitbuf >>= (e >> 12);
                code = (int32_t)(e & 0xFFFu);
            }
        }
        while (code < 0) {
            int bit = unc_bitin_bit(&d->bit);
            if (bit < 0) return -1;
            cur = off ? arc_off_step(d, cur, bit, &code)
                      : arc_dist_step(d, cur, bit, &code);
            if (cur == ARC_TREE_BAD) return -2;
            if (cur == ARC_TREE_LEAF) break;
            if (++depth > (off ? 8 : 64)) return -2;
        }
        if (off) { osym = code; break; }
        sym = code;
        if (sym > ARC_DIST_MAXSYM) return -2;
        if (sym < 256) return arc_dist_put(d, (int)sym);
        if (sym == 256) return -1;               /* the stop code */
        mlen = sym - 254;
    }

    extra = arc_dist_extrabits(d->di_written);
    if (extra > 0) {
        int32_t e = unc_bitin_bits_le(&d->bit, extra);
        if (e < 0) return -1;
        dist = (osym << extra) | e;
    } else {
        dist = osym;
    }

    /* Unsigned, because wpos-1-dist is negative for any match that
     * reaches back past the start and the wrap has to be defined. */
    d->di_msrc = (int32_t)((((uint32_t)d->di_wpos - 1u) - (uint32_t)dist)
                           & (uint32_t)(ARC_DIST_WIN - 1));
    d->di_mlen = mlen;
    return ARC_DIST_MATCH;
}

/* Up to cap bytes of Distilled's output into out; the count. A stop
 * short of cap is in d->fillend, the bytes before it are in out. */
static int32_t arc_distill_fill(ArcDec *d, uint8_t *out, int32_t cap)
{
    int32_t n = 0;

    while (n < cap) {
        int32_t k = d->di_mlen;
        if (k > 0) {
            /* The match, copied out a byte at a time: it may overlap
             * its own output, which is how a run is written. */
            int32_t src = d->di_msrc, pos = d->di_wpos;
            if (k > cap - n) k = cap - n;
            d->di_mlen -= k;
            d->di_written += (uint32_t)k;
            do {
                uint8_t b = d->di_win[src];
                src = (src + 1) & (ARC_DIST_WIN - 1);
                d->di_win[pos] = b;
                pos = (pos + 1) & (ARC_DIST_WIN - 1);
                out[n++] = b;
            } while (--k);
            d->di_msrc = src;
            d->di_wpos = pos;
        } else {
            int r = arc_distill_sym(d);
            if (r >= 0) out[n++] = (uint8_t)r;
            else if (r != ARC_DIST_MATCH) { d->fillend = r; return n; }
        }
    }
    return n;
}


/* ------------------------------------------------------------------ */
/* The two entry points                                               */
/* ------------------------------------------------------------------ */

int arc_pak_init(ArcDec *d, UncCtx *c)
{
    if (d->method == ARC_M_CRUSHED) {
        /* parent i16 | chr | usage | out, ARC_CRUSH_SLOTS each, then
         * ring[500]. Only the ring is cleared: an entry is read only
         * once it has been written. */
        int32_t i;
        d->mem = (uint8_t *)unc_alloc(c->al, ARC_CRUSH_SLOTS * 5u + ARC_CRUSH_RING);
        if (!d->mem) return UNC_ERR_MEM;
        d->cr_parent = (int16_t *)(void *)d->mem;
        d->cr_chr    = d->mem + ARC_CRUSH_SLOTS * 2u;
        d->cr_usage  = d->mem + ARC_CRUSH_SLOTS * 3u;
        d->cr_out    = d->mem + ARC_CRUSH_SLOTS * 4u;
        d->cr_ring   = d->mem + ARC_CRUSH_SLOTS * 5u;
        for (i = 0; i < ARC_CRUSH_RING; i++) d->cr_ring[i] = 0;
        d->cr_numsym  = 0;
        d->cr_prev    = 0;
        d->cr_width   = 1;
        d->cr_bump    = 2;
        d->cr_flagged = 1;
        d->cr_strings = 0;
        d->cr_ringidx = 0;
        d->cr_scan    = 1;
        d->cr_outlen  = 0;
        unc_bitin_init_le(&d->bit, d->in);
        return UNC_OK;
    }
    /* nodes[628] u16 | offtree[64*2] i16 | win[8192] */
    d->mem = (uint8_t *)unc_alloc(c->al,
                 ARC_DIST_MAXNODES * 2u + ARC_DIST_OFFNODES * 4u
                 + ARC_FAST_SIZE * 2u + ARC_OFF_SIZE * 2u
                 + ARC_DIST_WIN);
    if (!d->mem) return UNC_ERR_MEM;
    d->di_nodes   = (uint16_t *)(void *)d->mem;
    d->di_off     = (int16_t *)(void *)(d->mem + ARC_DIST_MAXNODES * 2u);
    d->di_fast    = (uint16_t *)(void *)(d->mem + ARC_DIST_MAXNODES * 2u
                                         + ARC_DIST_OFFNODES * 4u);
    d->di_offfast = d->di_fast + ARC_FAST_SIZE;
    d->di_win     = d->mem + ARC_DIST_MAXNODES * 2u
                    + ARC_DIST_OFFNODES * 4u
                    + ARC_FAST_SIZE * 2u + ARC_OFF_SIZE * 2u;
    return arc_distill_init(d);
}

int32_t arc_pak_fill(ArcDec *d, uint8_t *out, int32_t cap)
{
    return d->method == ARC_M_CRUSHED ? arc_crush_fill(d, out, cap)
                                      : arc_distill_fill(d, out, cap);
}
