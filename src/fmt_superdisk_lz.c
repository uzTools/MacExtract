/*
 * fmt_superdisk_lz.c — SuperDisk!'s methods 10 (SlowFastA) and 11
 * (SlowFastB), the two LZSS coders, apart from the container walk and the
 * context predictor of methods 1..9 (fmt_superdisk.c).
 *
 * On the Macintosh they are an image of their own (tools/overlay/ovl_sdlz.c,
 * called through ovl_sdlzcall.c), kept only by an archive whose headers name
 * a method of 10 or more (mac/release_plan.inc.c, SDLZ_BITS; DECISIONS.md
 * 2026-12-20, *SuperDisk!'s SlowFastA and SlowFastB, an image of their
 * own*). Everywhere else fmt_superdisk.c includes this file, with the
 * linkage `static`; compiled alone, as the engine's wildcard does, it
 * defines the two with external linkage, as the image does (the same shape
 * as fmt_nufx_defl.c).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"
#include "fmt_superdisk_priv.h"

#ifndef SD_LZ_LINKAGE
#define SD_LZ_LINKAGE
#endif

/* ------------------------------------------------------------------ */
/* SlowFastB, method 11 — the Add-In Module @0xfc                     */
/* ------------------------------------------------------------------ */

/* An LZSS with two prefix codes and no explicit end of data: a length
 * escape of 255 terminates. Bits come out of 16-bit big-endian words,
 * LOW bit of each word first, which is what the module's
 * ror/move.w/rol refill amounts to. */
typedef struct SdLz {
    const uint8_t *src;
    uint32_t       len, pos;
    uint32_t       buf;
    unsigned       nbits;
    int            eof;
} SdLz;

static void sd_lz_fill(SdLz *z)
{
    uint32_t w;
    if (z->pos + 2 > z->len) { z->eof = 1; w = 0; }
    else { w = unc_get_u16be(z->src + z->pos); z->pos += 2; }
    z->buf = (z->buf & ((1u << z->nbits) - 1u)) | (w << z->nbits);
    z->nbits += 16;
}

static uint32_t sd_lz_take(SdLz *z, unsigned n)
{
    uint32_t v = z->buf & ((1u << n) - 1u);
    z->buf >>= n;
    z->nbits -= n;
    return v;
}

SD_LZ_LINKAGE int sd_slowfastb(SdState *s, const uint8_t *src, uint32_t len,
                        uint32_t ulen)
{
    SdLz z;
    uint8_t *win = s->win.p;
    uint32_t have = s->winlen;          /* history carried from earlier blocks */
    uint32_t out = 0;
    int e;

    z.src = src; z.len = len; z.pos = 0; z.buf = 0; z.nbits = 0; z.eof = 0;

    for (;;) {
        uint32_t n, off, idx;
        if (z.nbits < 10) sd_lz_fill(&z);
        if (sd_lz_take(&z, 1) == 0) {
            if (sd_lz_take(&z, 1) == 0) {
                uint8_t lit = (uint8_t)sd_lz_take(&z, 8);
                if (out >= ulen) return UNC_ERR_CORRUPT;
                win[have + out] = lit;
                out++;
                continue;
            }
            n = 1;
        } else if (sd_lz_take(&z, 1) == 0) {
            n = sd_lz_take(&z, 1) == 0 ? 2u : 3u;
        } else if (sd_lz_take(&z, 1) == 0) {
            n = 4;
        } else {
            uint32_t v = sd_lz_take(&z, 3);
            if (v != 7) n = v + 5;
            else {
                v = sd_lz_take(&z, 4);
                if (v != 15) n = v + 12;
                else {
                    if (z.nbits < 8) sd_lz_fill(&z);
                    v = sd_lz_take(&z, 8);
                    if (v == 255) break;          /* end of the block */
                    n = v + 27;
                }
            }
        }
        if (z.eof) return UNC_ERR_TRUNCATED;

        if (z.nbits < 15) sd_lz_fill(&z);
        idx = z.buf & 31u;
        (void)sd_lz_take(&z, 3);
        switch (idx & 7u) {
        case 0: off = sd_lz_take(&z, 5) + 1;     break;
        case 4: off = sd_lz_take(&z, 6) + 33;    break;
        case 2: off = sd_lz_take(&z, 7) + 97;    break;
        case 6: off = sd_lz_take(&z, 8) + 225;   break;
        case 1: off = sd_lz_take(&z, 9) + 481;   break;
        case 5: off = sd_lz_take(&z, 10) + 993;  break;
        case 3:
            (void)sd_lz_take(&z, 1);
            if (((idx >> 3) & 1u) == 0) {
                if (z.nbits < 11) sd_lz_fill(&z);
                off = sd_lz_take(&z, 11) + 2017;
            } else {
                if (z.nbits < 12) sd_lz_fill(&z);
                off = sd_lz_take(&z, 12) + 4065;
            }
            break;
        default:                                  /* case 7 */
            if (((idx >> 3) & 1u) == 0) {
                (void)sd_lz_take(&z, 1);
                if (z.nbits < 13) sd_lz_fill(&z);
                off = sd_lz_take(&z, 13) + 8161;
            } else {
                (void)sd_lz_take(&z, 2);
                if (z.nbits < 14) sd_lz_fill(&z);
                off = sd_lz_take(&z, 14) +
                      (((idx >> 4) & 1u) == 0 ? 16353u : 32737u);
            }
            break;
        }
        if (z.eof) return UNC_ERR_TRUNCATED;

        n++;                                       /* dbf runs n+1 times */
        if (off == 0 || off > have + out) return UNC_ERR_CORRUPT;
        if (out + n > ulen) return UNC_ERR_CORRUPT;
        while (n--) {
            win[have + out] = win[have + out - off];
            out++;
        }
    }
    if (out != ulen) return UNC_ERR_CORRUPT;

    for (out = 0; out < ulen; out++)
        if ((e = unc_fork_put(&s->out, win[have + out])) != UNC_OK) return e;

    /* Slide the history: the last SD_WINDOW bytes of the fork so far. */
    if (have + ulen > SD_WINDOW) {
        uint32_t drop = have + ulen - SD_WINDOW;
        uint32_t i;
        for (i = 0; i < SD_WINDOW; i++) win[i] = win[drop + i];
        s->winlen = SD_WINDOW;
    } else {
        s->winlen = have + ulen;
    }
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* SlowFastA, method 10 — `Cmpr` 21 @0x8a                             */
/* ------------------------------------------------------------------ */

/* An LZSS with a control word ahead of every 32 items, MSB first: a set
 * bit is one literal byte, a clear one a match. A match is two bytes —
 * the high nibble of the first is the length, the remaining twelve bits
 * are the offset — and it copies `nibble + 2` bytes from `out - offset
 * + 1`. Twelve bits of 0xF00 or more is an escape: the field's low byte
 * and one further byte make a sixteen-bit offset. An offset of zero ends
 * the block.
 *
 * **The length is nibble + 2 and not 2*(nibble+1)**, which is the whole
 * reason this decoder was graded before it was believed: the copy is one
 * unconditional MOVEB followed by a DBF whose target is the SECOND move
 * (@0xfc, @0xfe, @0x100), so the loop body is one byte, not two. Read
 * as a pair it decodes a stream this engine's own test encoder wrote and
 * disagrees with the module on every match — measured 2026-08-25.
 *
 *   Source: the module itself — `Cmpr` 21 of the Disk Expander 1.2
 *   extension, which `fixtures/alysis-disk-expander-12.hqx` carries and
 *   this engine extracts. Code at 0x8a: the control word is built at
 *   0xc4, literals copied at 0xd8, the two-byte match read at 0xe0, the
 *   twenty-bit escape taken at 0x10a, and the block ends at 0xee where
 *   the offset field is zero. The parameter block it arrives on is
 *   Alysis's own published one (tools/sdmodule/sdmod_run.c).
 *
 * **No corpus archive uses method 10 and nothing reachable writes one**,
 * so the module IS the oracle: `tools/sdmodule/run_sdmodule.py` runs it
 * under qemu-m68k over the same streams this decoder is given and
 * requires the same bytes out.
 *
 * One case is refused rather than copied: an offset of 1 addresses the
 * byte being written, so the reference copies whatever its destination
 * buffer happened to hold. That is not a decodable stream, and a
 * compressor cannot mean it. */
SD_LZ_LINKAGE int sd_slowfasta(SdState *s, const uint8_t *src, uint32_t len,
                        uint32_t ulen)
{
    uint8_t *win = s->win.p;
    uint32_t have = s->winlen;          /* history carried across blocks */
    uint32_t out = 0, at = 0, ctrl = 0;
    unsigned nbit = 0;
    int e;

    for (;;) {
        uint32_t off, n, from;

        if (nbit == 0) {
            if (at + 4 > len) return UNC_ERR_TRUNCATED;
            ctrl = unc_get_u32be(src + at);
            at += 4;
            nbit = 32;
        }
        if (ctrl & 0x80000000u) {                 /* @0xd8: a literal */
            if (at >= len) return UNC_ERR_TRUNCATED;
            if (out >= ulen) return UNC_ERR_CORRUPT;
            win[have + out] = src[at++];
            out++;
            ctrl <<= 1;
            nbit--;
            continue;
        }
        ctrl <<= 1;
        nbit--;

        if (at + 2 > len) return UNC_ERR_TRUNCATED;
        n   = (uint32_t)(src[at] >> 4);
        off = (((uint32_t)src[at] << 8) | src[at + 1]) & 0xFFFu;
        at += 2;
        if (off == 0) break;                      /* @0xee */
        if (off >= 0xF00u) {                      /* @0x10a: sixteen bits */
            /* ASL.W #8 shifts the marker nibble out of the word, so the
             * wide offset is the field's LOW byte joined with the next
             * one — 0..65535, which is the window — and not the marker
             * carried along into a twenty-bit number. */
            if (at >= len) return UNC_ERR_TRUNCATED;
            off = ((off & 0xFFu) << 8) | src[at++];
            if (off == 0) return UNC_ERR_CORRUPT;
        }
        n += 2u;                                  /* @0xfc + @0xfe..@0x100 */
        if (off < 2u || off - 1u > have + out) return UNC_ERR_CORRUPT;
        from = have + out - (off - 1u);
        if (out + n > ulen) return UNC_ERR_CORRUPT;
        while (n--) {
            win[have + out] = win[from];
            out++;
            from++;
        }
    }
    if (out != ulen) return UNC_ERR_CORRUPT;

    for (out = 0; out < ulen; out++)
        if ((e = unc_fork_put(&s->out, win[have + out])) != UNC_OK) return e;

    if (have + ulen > SD_WINDOW) {
        uint32_t drop = have + ulen - SD_WINDOW;
        uint32_t i;
        for (i = 0; i < SD_WINDOW; i++) win[i] = win[drop + i];
        s->winlen = SD_WINDOW;
    } else {
        s->winlen = have + ulen;
    }
    return UNC_OK;
}

