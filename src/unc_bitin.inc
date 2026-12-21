/*
 * unc_bitin.inc — the MSB-first bit reader, and the little-endian one beside
 * it: the first part of unc_huffman.c, which includes it.
 *
 * The three parts are files of their own because each is an image of its
 * own on the Macintosh (src/unc_images.h: BITIN, HUFF, CANON; DECISIONS.md
 * 2026-12-21, *the shared images*): the bit reader is called by fourteen
 * images, the Huffman tree by three and the canonical codes by eight. The
 * image compiles its part alone (tools/overlay/ovl_bitin.c); every other
 * build compiles unc_huffman.c, which is the three in one translation unit,
 * as it was: split into three it grew the resident control by 96 B
 * (measured), the one static `unc_bufin_next` of the unit inlined three
 * times.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

/* ------------------------------------------------------------------ */
/* Bit reader                                                         */
/* ------------------------------------------------------------------ */

void unc_bitin_init(UncBitIn *b, UncBufIn *in)
{
    b->in = in;
    b->bitbuf = 0;
    b->nbits = 0;
    b->le = 0;
    b->err = UNC_OK;
}

void unc_bitin_init_le(UncBitIn *b, UncBufIn *in)
{
    unc_bitin_init(b, in);
    b->le = 1;
}

/* Take n bits in one go when the window already holds them, which is the
 * common case: unc_bitin_fill only moves bytes that are in the UncBufIn's
 * buffer already, so this cannot read ahead across a substream boundary or
 * set the sticky error early (see the header). Callgrind put this function
 * at 9-13 % of a DiskDoubler or Now Compress run doing it one bit at a
 * time, through a call each. The per-bit loop stays as the fallback and is
 * what runs at a window boundary and in LSB-first mode. */
int32_t unc_bitin_bits(UncBitIn *b, int n)
{
    int32_t v = 0;
    if (n <= 0) return 0;
    if (!b->le && n <= 24 && unc_bitin_fill(b, n)) {
        b->nbits -= n;
        return (int32_t)((b->bitbuf >> b->nbits) & ((1u << n) - 1u));
    }
    while (n-- > 0) {
        int bit = unc_bitin_bit(b);
        if (bit < 0) return -1;
        v = (v << 1) | bit;
    }
    return v;
}

int32_t unc_bitin_bits_le(UncBitIn *b, int n)
{
    int32_t v = 0;
    int i;
    if (n <= 0) return 0;
    if (b->le && n <= 24 && unc_bitin_fill(b, n)) {
        v = (int32_t)(b->bitbuf & ((1u << n) - 1u));
        b->bitbuf >>= n;
        b->nbits -= n;
        return v;
    }
    for (i = 0; i < n; i++) {
        int bit = unc_bitin_bit(b);
        if (bit < 0) return -1;
        v |= (int32_t)bit << i;
    }
    return v;
}

/* Drop the rest of the byte the reader is inside, and hand any WHOLE
 * bytes unc_bitin_fill moved into bitbuf ahead of it back to the window
 * they came from. Zeroing both fields was right only while nbits could
 * never exceed 8; a caller that byte-aligns may go on reading the
 * UncBufIn directly — fmt_cpt.c does, between Huffman blocks — and
 * would otherwise skip whatever had been read ahead.
 *
 * Giving them back is exact: unc_bitin_fill only ever takes bytes that
 * are already in the window, and it cannot run while nbits >= 8, so the
 * window cannot have been refilled underneath them. */
void unc_bitin_align(UncBitIn *b)
{
    b->in->pos -= (uint32_t)((b->nbits & ~7) >> 3);
    b->nbits = 0;
    b->bitbuf = 0;
}

uint32_t unc_bitin_bytepos(const UncBitIn *b)
{
    /* Bytes handed out by the bufin, minus whole bytes still buffered
     * in bitbuf. (Bytes handed out = fed from io - unread in window.)
     *
     * This is the byte position ROUNDED UP, which is what both callers
     * want — a bit reader half-way through a byte has consumed that
     * byte — and it stays the ceiling however many whole bytes
     * unc_bitin_fill has moved ahead, so read-ahead does not shift it. */
    uint32_t consumed = b->in->lenfed - (b->in->len - b->in->pos);
    return consumed - ((uint32_t)b->nbits >> 3);
}
