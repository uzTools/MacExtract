/*
 * fmt_hecx.c — the two BinHex encodings before 4.0, `.hex` and `.hcx`, and
 * SUMacC's `.dl` before them.
 *
 * BinHex 2.0 (Yves Lempereur, 1984) writes both of the first two, `.hcx`
 * with File > Compressed checked and `.hex` without:
 *
 *   (This file must be converted with BinHex.Hex)    not needed to read
 *   #TYPECREA$FFFF                                   type, creator, flags
 *   ***COMPRESSED                                    .hcx only
 *   ***RESOURCE FORK                                 either fork, any order
 *   <lines>
 *   ***END OF DATA
 *   ***DATA FORK
 *   <lines>
 *   ***END OF DATA
 *   ***CHECKSUM:hh            .hex: an 8-bit sum of every byte of both forks
 *   ***CRC:hhhh               .hcx: add each byte, rotate left 3, 16 bits
 *
 * A `.hex` line is two upper-case hex digits a byte. A `.hcx` line is a bit
 * stream six bits a character, value = character - 0x20, most significant
 * first: a count byte, then that many bytes.
 *
 * Source: BinHex 2.0's own code, its writer and its reader, described with
 * offsets in docs/formats/binhex2.md, which also lists where this departs
 * from that reader: a `.hcx` line short of its count is filled out with
 * spaces (a mailer strips them), the sum is checked rather than shown, a
 * fork named twice is refused, and lines naming no fork are passed over.
 * The CRC adds each byte unsigned, as BinHex 2.0's code does and every
 * file here agrees (DECISIONS.md 2026-10-14, *the BinHex before 4.0*).
 *
 * The fork sizes are not in the header, so the document is read twice:
 * once to count, and once to write — the shape fmt_uu.c already has.
 *
 * `.dl` is older and smaller: a resource fork alone, no name, type or
 * creator, four bits a character — '@'..'O' are 0..15, high nibble first,
 * and every other character is skipped — ended by '|' and eight more
 * characters whose low four bits are a sum, high nibble first: the byte
 * count plus every byte, all 32 bits. Source: SUMacC's own writer and
 * reader, reference/sumacc/cmd/tohex.c and fromhex.c (docs/formats/
 * binhex2.md; DECISIONS.md 2026-10-25, *the writer that was in 4.3BSD*).
 * The type and creator given are APPL and ????. SUMacC's readers have no
 * first line: they decode the whole file, skipping every other character,
 * because their user ran them on a `.dl`. Its first line here is the first
 * of 32 characters or more, all '@'..'O', opening "@@": the resource
 * fork's 16-byte header, which tohex writes whole on its first line (66
 * characters a line, 33 bytes), at any rewrapping of 32 or wider; "@@" is
 * the high byte of its first long, the offset of its data, under 16 MB in
 * any fork (Inside Macintosh: More Macintosh Toolbox, "Resource File
 * Format"). On the 1,023 other fixtures no line passes it at any length
 * (DECISIONS.md 2026-12-14, *the first line SUMacC wrote*).
 *
 * Harness: tests/harness/run_hecx.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"
#include "fmt_binhex_priv.h"

#define HX_LINE 1024

typedef struct HxDoc {
    uint32_t type, creator;
    uint16_t flags;
    uint32_t start;          /* just after the '#' line */
    uint32_t size[2];        /* data, rsrc */
} HxDoc;

/* 1 if the line starts "***" and then `tag`, as BinHex 2.0 tests a
 * marker: by its start only. Spelt byte by byte: a string constant would
 * be A5 world, resident for the life of the application. */
static int hx_is(const uint8_t *l, int32_t n, const char *tag, int32_t tn)
{
    int32_t i;
    if (n < 3 + tn || l[0] != '*' || l[1] != '*' || l[2] != '*') return 0;
    for (i = 0; i < tn; i++) if (l[3 + i] != (uint8_t)tag[i]) return 0;
    return 1;
}

/* A hex digit, upper case only as BinHex 2.0 reads its body; -1 if not. */
static int hx_hexit(int ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

/* `n` hex digits at `p`, either case; -1 if any is not one. */
static int32_t hx_digits(const uint8_t *p, int32_t n)
{
    int32_t v = 0, d;
    while (n-- > 0) {
        d = *p++;
        if (d >= 'a' && d <= 'f') d -= 'a' - 'A';
        d = hx_hexit(d);
        if (d < 0) return -1;
        v = (v << 4) | d;
    }
    return v;
}

/* One body line decoded in place; returns its byte count, or -1. */
static int32_t hx_decode(uint8_t *l, int32_t n, int compressed)
{
    int32_t i, k, cnt;
    uint32_t acc, v;
    int bits;

    if (!compressed) {
        cnt = n >> 1;              /* an odd last character is dropped */
        for (k = 0; k < cnt; k++) {
            int hi = hx_hexit(l[2 * k]), lo = hx_hexit(l[2 * k + 1]);
            if (hi < 0 || lo < 0) return -1;
            l[k] = (uint8_t)((hi << 4) | lo);
        }
        return cnt;
    }
    /* Six bits a character into `acc`, a byte out of every eight: the
     * count, then the bytes, written behind where they are read. Past the
     * line's end the characters are the spaces a mailer stripped, 0. */
    if (n < 1) return -1;
    acc = 0;
    bits = 0;
    cnt = -1;
    for (i = 0, k = 0; k != cnt; i++) {
        v = i < n ? (uint32_t)l[i] - 0x20 : 0;
        if (v > 63) return -1;
        acc = (acc << 6) | v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            v = (acc >> bits) & 0xFFu;
            if (cnt < 0) cnt = (int32_t)v;
            else l[k++] = (uint8_t)v;
        }
    }
    return cnt;
}

/* The next non-empty line: its length, or an error. A document that ends
 * before its sum line is UNC_ERR_TRUNCATED. */
static int32_t hx_line(UncBufIn *in, uint8_t *line, int *eof)
{
    int32_t n;
    for (;;) {
        if (*eof) return UNC_ERR_TRUNCATED;
        if (unc_readline(in, line, HX_LINE, &n, eof) != UNC_OK)
            return in->err == UNC_ERR_TRUNCATED ? UNC_ERR_TRUNCATED : in->err;
        if (n >= HX_LINE - 1) return UNC_ERR_CORRUPT;
        if (n > 0) return n;
    }
}

/* Walk the document from just after its '#' line: count each fork, check
 * the sum, and when `write` is set hand the bytes to the sink. */
static int hx_walk(UncCtx *c, UncBufIn *in, uint8_t *line, uint8_t *obuf,
                   uint32_t ocap, HxDoc *doc, int write)
{
    int compressed = 0, seen = 0, eof = 0;
    uint32_t sum = 0, crc = 0;
    int32_t n, want;

    n = hx_line(in, line, &eof);
    for (;;) {
        UncFork fork;
        uint32_t got = 0, have = 0;

        if (n < 0) return (int)n;
        if (!seen && hx_is(line, n, "COMPRESSED", 10)) {
            /* BinHex 2.0 looks for it on the next line only; here on any
             * before the first fork. */
            compressed = 1;
            n = hx_line(in, line, &eof);
            continue;
        }
        if (hx_is(line, n, "DATA", 4)) {
            fork = UNC_FORK_DATA;
        } else if (hx_is(line, n, "RESOURCE", 8)) {
            fork = UNC_FORK_RSRC;
        } else if (compressed ? hx_is(line, n, "CRC:", 4)
                              : hx_is(line, n, "CHECKSUM:", 9)) {
            /* The sum line the writer puts after its encoding; the other
             * is passed over, and so is no proof of an empty document. */
            int32_t at = compressed ? 7 : 12, nd = compressed ? 4 : 2;
            want = n >= at + nd ? hx_digits(line + at, nd) : -1;
            if (want < 0) return UNC_ERR_CORRUPT;
            return (uint32_t)want == (compressed ? crc : (sum & 0xFFu))
                   ? UNC_OK : UNC_ERR_CRC;
        } else {
            n = hx_line(in, line, &eof);    /* names no fork: passed over */
            continue;
        }
        /* A fork named twice: BinHex 2.0 adds the second to the first.
         * Refused here before anything is written. */
        if (seen & (1 << fork)) return UNC_ERR_CORRUPT;
        seen |= 1 << fork;

        /* Its lines run to one that starts "***". */
        for (;;) {
            int32_t k, cnt;
            n = hx_line(in, line, &eof);
            if (n < 0) return (int)n;
            if (hx_is(line, n, "", 0)) break;
            cnt = hx_decode(line, n, compressed);
            if (cnt < 0) return UNC_ERR_CORRUPT;
            for (k = 0; k < cnt; k++) {
                sum += line[k];
                crc = (crc + line[k]) & 0xFFFFu;
                crc = ((crc << 3) & 0xFFFFu) | (crc >> 13);
                /* Gathered, not handed over a line at a time: a .hcx line
                 * is 32 bytes, and the Mac sink is an FSWrite per call. */
                if (write) {
                    obuf[have++] = line[k];
                    if (have == ocap) {
                        if (c->sink->write(c->sink->ctx, fork, obuf,
                                           (int32_t)have) < 0)
                            return UNC_ERR_SINK;
                        have = 0;
                    }
                }
            }
            got += (uint32_t)cnt;
            /* Counted as it goes, not at the fork's end: a document cut
             * inside the fork still tells begin_entry what the writing
             * pass will hand over, where it said 0. */
            doc->size[fork == UNC_FORK_RSRC] = got;
        }
        if (have > 0 &&
            c->sink->write(c->sink->ctx, fork, obuf, (int32_t)have) < 0)
            return UNC_ERR_SINK;
        /* Ended by "***END OF DATA", or a line damaged after its "END".
         * By any other "***" line the fork is refused, where BinHex 2.0
         * would take a fork's line as the next fork, unseen by the CRC,
         * and any other as the end of the file. */
        if (!hx_is(line, n, "END", 3)) return UNC_ERR_CORRUPT;
        n = hx_line(in, line, &eof);
    }
}

/* A `.hex` as William Davis's BinHex 1.0.0 wrote it (MS-BASIC, 16 April
 * 1984; Source: reference/notes/binhex_davis_1984.txt, lines 3140-3260):
 * after the '#' line, every line to the end of the file is the data fork,
 * two upper-case hex digits a byte, 31 a line; no resource fork, no
 * marker, no sum. An empty line, or one starting '.', adds nothing, as
 * Davis's reader (lines 2220-2280) skips them; BinHex 2.0's reader opens
 * the data fork with such a document's first line, ends it at the end of
 * the file and says "No checksum present" (docs/formats/binhex2.md). A
 * line of an odd count is refused: with no sum, it is the one sign of
 * damage. */
static int davis_walk(UncCtx *c, UncBufIn *in, uint8_t *line, uint8_t *obuf,
                      uint32_t ocap, HxDoc *doc, int write)
{
    uint32_t got = 0, have = 0;
    int32_t n, k, cnt;
    int eof = 0;

    while (!eof) {
        int r = unc_readline(in, line, HX_LINE, &n, &eof);
        if (r == UNC_ERR_TRUNCATED && eof) break;   /* the end is the end */
        if (r != UNC_OK) return r;
        if (n >= HX_LINE - 1) return UNC_ERR_CORRUPT;
        if (n == 0 || line[0] == '.') continue;
        if (n & 1) return UNC_ERR_CORRUPT;  /* no sum: the one check */
        cnt = hx_decode(line, n, 0);
        if (cnt < 0) return UNC_ERR_CORRUPT;
        got += (uint32_t)cnt;
        doc->size[0] = got;             /* as hx_walk's, line by line */
        for (k = 0; write && k < cnt; k++) {
            obuf[have++] = line[k];
            if (have == ocap) {
                if (c->sink->write(c->sink->ctx, UNC_FORK_DATA, obuf,
                                   (int32_t)have) < 0)
                    return UNC_ERR_SINK;
                have = 0;
            }
        }
    }
    if (have > 0 &&
        c->sink->write(c->sink->ctx, UNC_FORK_DATA, obuf, (int32_t)have) < 0)
        return UNC_ERR_SINK;
    return UNC_OK;
}

/* `.dl` from its first line, as SUMacC's fromhex.c reads it: count the
 * fork and check the sum, and when `write` is set hand the bytes to the
 * sink. Every character is masked to seven bits, '|' ends the fork, and
 * only '@'..'O' count in it; the eight characters after '|' are the sum,
 * as they come. */
static int dl_walk(UncCtx *c, UncBufIn *in, uint8_t *obuf, uint32_t ocap,
                   HxDoc *doc, int write)
{
    uint32_t v = 0, n = 0, sum = 0, want = 0, have = 0;
    int ch, k = -1;

    while (k < 8) {
        ch = unc_bufin_next(in);
        if (ch < 0) {
            doc->size[1] = n >> 1;      /* what a cut fork did hold */
            return in->err;
        }
        ch &= 0x7F;
        if (k >= 0) {
            /* The eight characters straight after '|', as both of
             * SUMacC's readers take them: a line break among them is a
             * digit, and the sum fails. */
            want = (want << 4) | (uint32_t)(ch & 0xF);
            k++;
            continue;
        }
        if (ch == '|') { k = 0; continue; }
        if (ch < '@' || ch > 'O') continue;
        v = (v << 4) | (uint32_t)(ch & 0xF);
        if (++n & 1) continue;
        sum += v;
        if (write) {
            obuf[have++] = (uint8_t)v;
            if (have == ocap) {
                if (c->sink->write(c->sink->ctx, UNC_FORK_RSRC, obuf,
                                   (int32_t)have) < 0)
                    return UNC_ERR_SINK;
                have = 0;
            }
        }
        v = 0;
    }
    if (have > 0 &&
        c->sink->write(c->sink->ctx, UNC_FORK_RSRC, obuf, (int32_t)have) < 0)
        return UNC_ERR_SINK;
    doc->size[1] = n >> 1;
    return want - sum == doc->size[1] ? UNC_OK : UNC_ERR_CRC;
}

/* A `.dl` document's first line: 32 characters or more, all '@'..'O'
 * (the file comment). The "@@" is the caller's. */
static int dl_is_start(const uint8_t *l, int32_t n)
{
    int32_t i;
    if (n < 32) return 0;
    for (i = 0; i < n; i++)
        if (l[i] < '@' || l[i] > 'O') return 0;
    return 1;
}

int unc_hecx_extract(UncCtx *c)
{
    UncBufIn in;
    UncEntryInfo e;
    HxDoc doc;
    uint8_t *iobuf, *line, *obuf;
    uint32_t base = c->ps.done;
    uint32_t at;
    int32_t n;
    int32_t d;
    int eof = 0, err, sret, pass, davis = 0, d3 = 0;
    int dl = c->fmt == UNC_FORMAT_DL;
    uint32_t d3type = 0, d3creator = 0, d3start = 0;   /* either 9-char header */

    iobuf = (uint8_t *)unc_alloc(c->al, UNC_IOBUF + HX_LINE + UNC_IOBUF);
    if (!iobuf) return UNC_ERR_MEM;
    line = iobuf + UNC_IOBUF;
    obuf = line + HX_LINE;

    unc_bufin_init(&in, c->io, &c->ps, iobuf, UNC_IOBUF);
    for (;;) {
        at = unc_bufin_tell(&in);
        if (unc_readline(&in, line, HX_LINE, &n, &eof) != UNC_OK || eof) {
            err = (in.err == UNC_ERR_IO || in.err == UNC_ERR_ABORTED)
                  ? in.err : UNC_ERR_FORMAT;
            goto out;
        }
        if (dl ? dl_is_start(line, n) : unc_hecx_is_header(line, n)) break;
        /* Davis's header: '#', the type and the creator, nothing else
         * (binhex_davis_1984.txt, line 3140), the probe having seen a hex
         * line follow it. */
        if (!dl && n == 9 && line[0] == '#') {
            /* ... or Davis's BinHex 3.0.0 (December 1984; Source:
             * reference/notes/binhex_davis_3.0.0_1984.txt, lines 3280 and
             * 22010 of the listing; docs/formats/binhex2.md): the same
             * nine characters, then a "***DATA FORK" or "***RESOURCE
             * FORK" line, so a BinHex 2.0 document with no '$' and no
             * flags. BinHex 2.0's own reader takes the type and creator
             * from the eight characters after the '#' and the flags only
             * if a '$' follows, so it reads this header with flags 0
             * (binhex2.md, *The reader*). Look at the next non-empty
             * line, keeping this one's fields. */
            d3type = unc_get_u32be(line + 1);
            d3creator = unc_get_u32be(line + 5);
            d3start = unc_bufin_tell(&in);
            davis = 1;
            for (;;) {
                int32_t m;
                if (unc_readline(&in, line, HX_LINE, &m, &eof) != UNC_OK)
                    break;
                if (m > 0) {
                    d3 = hx_is(line, m, "DATA FORK", 9) ||
                         hx_is(line, m, "RESOURCE FORK", 13);
                    break;
                }
                if (eof) break;
            }
            if (d3) davis = 0;
            break;
        }
    }
    /* The first line of the fork, and it must open "@@". */
    if (dl && (line[0] != '@' || line[1] != '@')) {
        err = UNC_ERR_FORMAT;
        goto out;
    }
    doc.size[0] = doc.size[1] = 0;
    if (dl) {
        doc.type = 0x4150504CUL;        /* 'APPL' and '????' */
        doc.creator = 0x3F3F3F3FUL;
        doc.flags = 0;
        doc.start = at;                 /* the first line is data */
    } else if (d3 || davis) {
        /* Both nine-character headers, kept before the peek at the next
         * line. */
        doc.type = d3type;
        doc.creator = d3creator;
        doc.flags = 0;
        doc.start = d3start;
    } else {
        /* '#', the type, the creator, '$' and four digits, as BinHex 2.0
         * writes it; the '$' is the probe's, five from the end. A type
         * with no creator, as one 1985 file has, reads no creator, where
         * BinHex 2.0 would take the '$' and three digits for one. */
        d = n - 5;
        doc.type = d >= 5 ? unc_get_u32be(line + 1) : 0;
        doc.creator = d >= 9 ? unc_get_u32be(line + 5) : 0;
        doc.flags = (uint16_t)hx_digits(line + d + 1, 4);
        doc.start = unc_bufin_tell(&in);
    }

    /* Counting pass, then the writing one. The first one's status is the
     * entry's when nothing is written. */
    for (pass = 0; pass < 2; pass++) {
        if (pass) {
            if (err == UNC_ERR_SINK || err == UNC_ERR_IO ||
                err == UNC_ERR_ABORTED)
                goto out;
            unc_entry_clear(&e);
            if (c->opt.name_hint && c->opt.name_hint_len)
                unc_entry_set_name(&e, c->opt.name_hint, c->opt.name_hint_len);
            e.type = doc.type;
            e.creator = doc.creator;
            e.finder_flags = doc.flags;
            e.data_size = doc.size[0];
            e.rsrc_size = doc.size[1];

            sret = c->sink->begin_entry(c->sink->ctx, &e);
            if (sret < 0) { err = UNC_ERR_SINK; goto out; }
            if (sret > 0) { err = UNC_OK; goto out; }
            if (c->opt.list_only || c->opt.test_only) break;
        }
        c->ps.done = base + doc.start;
        if (c->io->seek(c->io->ctx, doc.start) < 0) {
            err = UNC_ERR_IO;
            if (pass) break;
            goto out;
        }
        unc_bufin_init(&in, c->io, &c->ps, iobuf, UNC_IOBUF);
        err = dl ? dl_walk(c, &in, obuf, UNC_IOBUF, &doc, pass)
            : davis ? davis_walk(c, &in, line, obuf, UNC_IOBUF, &doc, pass)
                    : hx_walk(c, &in, line, obuf, UNC_IOBUF, &doc, pass);
    }
    if (c->sink->end_entry(c->sink->ctx, err) < 0) { err = UNC_ERR_SINK; goto out; }
    if (err != UNC_ERR_SINK && err != UNC_ERR_ABORTED && err != UNC_ERR_IO)
        err = UNC_OK;
out:
    unc_free(c->al, iobuf);
    return err;
}
