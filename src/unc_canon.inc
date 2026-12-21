/*
 * unc_canon.inc — canonical (code-length) Huffman codes: the third part of
 * unc_huffman.c, which includes it (see unc_bitin.inc).
 *
 * The CANONICAL codes owe nothing to another program's code, since
 * 2026-09-19. Sources:
 *   reference/notes/rfc1951.txt section 3.2.2 — the definition: codes
 *     of one length are consecutive in symbol order, shorter codes come
 *     first, and the shortest is all zeros, so the code lengths alone
 *     determine every code;
 *   reference/notes/puff.c (Mark Adler, zlib licence) — construct() and
 *     decode(), the counts-and-offsets build and the walk that carries
 *     `first` and `index` along with the code.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

/* ------------------------------------------------------------------ */
/* Canonical (code-length) Huffman codes                              */
/*                                                                    */
/* RFC 1951 section 3.2.2 defines them and gives the assignment: count */
/* the codes of each length, take the first code of each length as     */
/* (previous first + previous count) << 1 starting from zero, and hand */
/* them out in symbol order within a length. puff.c's construct() is   */
/* the same thing with the symbol table sorted by (length, symbol) and */
/* an over-subscription check carried as the code space left, and its  */
/* decode() is the walk at the bottom of this file. See the file head. */
/*                                                                    */
/* An INCOMPLETE set — code space left over — is legal here and is not */
/* rejected: puff.c returns it as a positive result rather than an     */
/* error, and Compact Pro relies on it, writing trailing codes it      */
/* never uses. What is left over simply decodes as invalid.            */
/* ------------------------------------------------------------------ */

int unc_canon_build(UncCanon *c, const uint8_t *lengths, int32_t nsyms)
{
    return unc_canon_build_ext(c, lengths, nsyms, c->symstore,
                               UNC_CANON_MAX_SYMS, 0);
}

/* The same build, over symbol storage the caller supplies. LZH's
 * literal alphabet is 510 symbols, which does not fit the inline
 * store, and growing that store would widen every UncCanon on every
 * decoder's stack — dd_ddn holds three of them. */
int unc_canon_build_ext(UncCanon *c, const uint8_t *lengths, int32_t nsyms,
                        int16_t *symbuf, int32_t symcap, int le)
{
    int32_t i, l;
    uint32_t code, left;
    uint16_t offs[UNC_CANON_MAX_BITS + 1];

    if (nsyms > symcap) return UNC_ERR_CORRUPT;
    c->sym = symbuf;

    /* Count the codes of each length. A length of zero is a symbol that
     * does not appear and gets no code (RFC 1951 step 3). */
    for (l = 0; l <= UNC_CANON_MAX_BITS; l++) c->count[l] = 0;
    c->maxlen = 0;
    for (i = 0; i < nsyms; i++) {
        int len = lengths[i];
        if (len == 0) continue;
        if (len > UNC_CANON_MAX_BITS) return UNC_ERR_CORRUPT;
        c->count[len]++;
        if (len > c->maxlen) c->maxlen = (int16_t)len;
    }

    /* The first code of each length, and the code space. One bit doubles
     * the codes available and the codes of this length spend that many
     * of them; spending more than there are is over-subscription and the
     * lengths cannot be a prefix code. Having some left is incomplete,
     * which is allowed — see the note above.
     *
     * puff.c carries `left` signed and tests it below zero. Here it is
     * UNSIGNED and the test is made before the subtraction, because
     * UNC_CANON_MAX_BITS is 31, not puff's 15: a stream declaring a
     * length of 31 takes `left` to 1 << 31, which is not an int32_t.
     * The rejections are the same ones. */
    code = 0;
    left = 1;
    for (l = 1; l <= c->maxlen; l++) {
        c->first[l] = code;
        code = (code + c->count[l]) << 1;
        left <<= 1;
        if (c->count[l] > left) return UNC_ERR_CORRUPT;
        left -= c->count[l];
    }

    /* Where each length's codes start in the symbol table, then the
     * symbols themselves in (length, symbol) order. cdelta keeps those
     * starts less each length's first code, which is what the decoder
     * below adds a code to. */
    offs[1] = 0;
    for (l = 1; l < c->maxlen; l++)
        offs[l + 1] = (uint16_t)(offs[l] + c->count[l]);
    for (l = 1; l <= c->maxlen; l++)
        c->cdelta[l] = (uint16_t)(offs[l] - c->first[l]);
    for (i = 0; i < nsyms; i++) {
        int len = lengths[i];
        if (len) c->sym[offs[len]++] = (int16_t)i;
    }

    if (le) {
        /* The LSB-first table. A code's first bit is the window's bit
         * 0, so a code of length l, reversed, fills every index whose
         * low l bits are that: one entry in 1 << l. Prefix-free, so no
         * two codes meet; what is left at 0 walks.
         *
         * The codes are taken in canonical order, which is sym[]'s, and
         * kept reversed as they go: `huff` is the current code turned
         * round, stepped by a reversed increment — a code one longer is
         * the same reversed value, the new bit being 0 at the top.
         * Source: zlib's inflate_table (third_party/zlib/inftrees.c,
         * `incr = 1U << (len - 1)`). Reversing each code a bit at a time
         * instead cost more than the peek saved on an archive of many
         * small forks: method 13 builds three tables a fork (DECISIONS.md
         * 2026-11-10, *the peek that was turned round*). */
        uint32_t huff = 0, s = 0;
        for (i = 0; i < (int32_t)(1u << UNC_CANON_LE_BITS); i++)
            c->fast.le[i] = 0;
        for (l = 1; l <= c->maxlen && l <= UNC_CANON_LE_BITS; l++) {
            uint32_t n = c->count[l], step = 1u << l;
            while (n-- > 0) {
                uint16_t e = (uint16_t)(((uint32_t)c->sym[s++] << 4) |
                                        (uint32_t)l);
                uint32_t at, incr;
                for (at = huff; at < (1u << UNC_CANON_LE_BITS); at += step)
                    c->fast.le[at] = e;
                incr = 1u << (l - 1);
                while (huff & incr) incr >>= 1;
                huff = incr ? (huff & (incr - 1u)) + incr : 0;
            }
        }
        return UNC_OK;
    }

    /* The MSB-first table. Codes of one length are consecutive from
     * first[l], so their UNC_CANON_FAST_BITS-bit prefixes are the
     * consecutive run [first[l] << (K-l), (first[l]+count[l]) << (K-l)),
     * which the over-subscription check above has already bounded by
     * 1 << K. */
    for (i = 0; i < (int32_t)(1u << UNC_CANON_FAST_BITS); i++)
        c->fast.len[i] = 0;
    for (l = 1; l <= c->maxlen && l <= UNC_CANON_FAST_BITS; l++) {
        uint32_t shift = (uint32_t)(UNC_CANON_FAST_BITS - l);
        uint32_t at = c->first[l] << shift;
        uint32_t n  = (uint32_t)c->count[l] << shift;
        while (n-- > 0) c->fast.len[at++] = (uint8_t)l;
    }
    return UNC_OK;
}

/* The bit-at-a-time walk: puff.c's decode(), with `first` read out of the
 * table this build already has rather than carried along. Take one more
 * bit, and if the code is inside this length's run it names the symbol at
 * that offset from where the length's codes start. Out of line, so that
 * the table hit below needs none of the registers it does. */
static UNC_NOINLINE int canon_walk(const UncCanon *c, UncBitIn *bi)
{
    uint32_t code = 0, base = 0;
    int l;

    for (l = 1; l <= c->maxlen; l++) {
        int bit = unc_bitin_bit(bi);
        if (bit < 0) return -1;
        code = (code << 1) | (uint32_t)bit;
        if (code - c->first[l] < c->count[l])
            return c->sym[base + (code - c->first[l])];
        base += c->count[l];
    }
    return -1;   /* invalid: a code the incomplete set does not use */
}

/* One peek, one table lookup, one consume — instead of a call into the
 * bit reader and two array compares PER BIT (28-32 % of a DiskDoubler or
 * Now Compress run and 20 % of a Compact Pro one until 2026-08-27).
 * Both directions since that day: StuffIt method 13 reads LSB-first, and
 * until 2026-11-10 one reversal of the peeked window (two lookups in a
 * 256 B table, ~170 cycles a symbol) let it index the MSB-first table
 * (DECISIONS.md 2026-08-27). Its table is now built at bit-reversed
 * indices instead (`fast.le`, unc_internal.h; DECISIONS.md 2026-11-10,
 * *the peek that was turned round*). The direction is tested
 * ONCE, not inside the peek: folding the two paths into one expression put
 * a second branch on the MSB path and cost Now Compress, Compact Pro and
 * LZH 1.7-2.7 % each, measured.
 *
 * Since 2026-11-10 the bit state is in locals for the whole hit, the
 * refill reads the window directly, and the walk is out of line: it saves
 * four registers instead of seven, and the symbol is one add away from
 * the code (`cdelta`, unc_internal.h). -3.2 to -7.1 % of Mac Plus engine
 * ticks on Compact Pro, LZH, Now Compress, method 13 and DiskDoubler's
 * method 10 (FORMATS.md, *The canonical decoder's table hit*).
 *
 * The refill takes only bytes already in the window, as unc_bitin_fill
 * does, so it cannot cross a substream's limit or set the sticky error
 * early; at a window boundary the walk runs, which is correct whatever is
 * buffered. */
UNC_HOT int unc_canon_decode(const UncCanon *c, UncBitIn *bi)
{
    UncBufIn *in;
    uint32_t buf, peek, pos;
    int32_t n;
    int fl;

    n = bi->nbits;
    buf = bi->bitbuf;
    if (bi->le) {
        if (n < UNC_CANON_LE_BITS) {
            in = bi->in;
            pos = in->pos;
            do {
                if (pos >= in->len) {
                    in->pos = pos; bi->bitbuf = buf; bi->nbits = n;
                    return canon_walk(c, bi);
                }
                buf |= (uint32_t)in->buf[pos++] << n;
                n += 8;
            } while (n < UNC_CANON_LE_BITS);
            in->pos = pos;
        }
        peek = c->fast.le[buf & UNC_CANON_LE_MASK];
        if (peek) {
            fl = (int)(peek & 15u);
            bi->nbits = n - fl;
            bi->bitbuf = buf >> fl;
            return (int)(peek >> 4);
        }
    } else {
        if (n < UNC_CANON_FAST_BITS) {
            in = bi->in;
            pos = in->pos;
            do {
                if (pos >= in->len) {
                    in->pos = pos; bi->bitbuf = buf; bi->nbits = n;
                    return canon_walk(c, bi);
                }
                buf = (buf << 8) | in->buf[pos++];
                n += 8;
            } while (n < UNC_CANON_FAST_BITS);
            in->pos = pos;
        }
        peek = (buf >> (n - UNC_CANON_FAST_BITS)) & UNC_CANON_FAST_MASK;
        fl = c->fast.len[peek];
        if (fl) {
            bi->nbits = n - fl;
            bi->bitbuf = buf;
            return c->sym[(int16_t)((peek >> (UNC_CANON_FAST_BITS - fl))
                                     + c->cdelta[fl])];
        }
    }
    bi->bitbuf = buf;
    bi->nbits = n;
    return canon_walk(c, bi);
}
