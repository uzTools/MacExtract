/* fmt_binhex_probe.c — BinHex's probe(s), in the sniffer's image.
 *
 * Split out so the decoder can live in an overlay, and since 2026-10-21 in
 * the sniffer's own image with every other probe, run before the release
 * and given back with it (DECISIONS.md 2026-10-21, *the probes that left
 * with the bundle*).
 *
 * Source: unchanged from fmt_binhex.c, whose provenance comments stand.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_binhex_priv.h"

const char bh_banner[40] = "(This file must be converted with BinHex";

/* The "#TYPECREA$FFFF" line that opens a `.hex` or `.hcx` document.
 * Source: BinHex 2.0's own writer, which puts '#', the type, the creator,
 * '$' and the flags as four hex digits on that line (docs/formats/
 * binhex2.md); the '$' is found five from the end, so a line with a type
 * and no creator, as one 1985 file has, is one too. The four digits are
 * what lets a probe trust one line. Shared with fmt_hecx.c, which is compiled into
 * its own overlay (ovl_hecx.c) beside a copy of this file. */
int unc_hecx_is_header(const uint8_t *l, int32_t n)
{
    int32_t i;
    if (n < 6 || l[0] != '#' || l[n - 5] != '$') return 0;
    for (i = n - 4; i < n; i++) {
        uint8_t d = l[i];
        if (!((d >= '0' && d <= '9') || (d >= 'A' && d <= 'F') ||
              (d >= 'a' && d <= 'f')))
            return 0;
    }
    return 1;
}

#define HX_PROBE_LINE 32
/* A line's bytes kept: the longest line unc_uu_line_is_data takes is 65, and
 * a longer one is refused on its length before any byte past the first is
 * read. */
#define HX_KEEP 66

/* Does the line at `l` open with `s`? Its length is the caller's to know:
 * the bytes tested must have been kept. */
static int hx_has(const uint8_t *l, const char *s)
{
    while (*s)
        if (*l++ != (uint8_t)*s++) return 0;
    return 1;
}

UncFormat unc_binhex_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    /* The banner can sit deep inside mail headers/digests, so scan up
     * to BH_SNIFF_LIMIT bytes: first the sniff head we were given, then
     * onward from the io handle with a rolling 40-byte window.
     *
     * The same scan finds the two encodings before 4.0. Their banner,
     * "(This file must be converted with BinHex.Hex)", matches the 40
     * characters above, and two of the three 1985 `.hcx` files here have
     * none at all, so what tells them apart is the document: a header
     * line (unc_hecx_is_header) whose next non-empty line is a "***"
     * marker. After a banner, the first line that is not such a header
     * settles it as BinHex 4. Before any banner, a `#` line of the type
     * and the creator alone, then a line of upper-case hex, is William
     * Davis's 1984 `.hex` (fmt_hecx.c).
     *
     * And SUMacC's `.dl`, which has no marker at all: before any banner,
     * a line of 32 characters or more, every one '@'..'O', opening "@@":
     * the resource fork's 16-byte header as SUMacC's tohex writes it
     * (fmt_hecx.c's file comment). Only the FIRST such line is looked
     * at, since decoding starts there: one that does not open "@@" ends
     * the question rather than passing it to a later line.
     *
     * And what the two probes before this one (fmt_btoa_probe.c,
     * fmt_uu_probe.c) cannot see, since they read the sniff head only: a
     * news or mail header can run past it, and the same lines this scan
     * walks are asked their question as they end. Before any banner of
     * ours, a line that opens "xbtoa Begin" or "xbtoa5 " and is 11 bytes
     * or more is btoa's, as that probe takes one; and the first line that
     * opens "begin " is uuencode's if the next non-empty line is a data
     * line (unc_uu_line_is_data), and the only one asked, as that probe
     * asks it. The first of these three in the text wins, which for a
     * file whose marker is in the head is what the order already says,
     * since those probes answered before this one was asked. A line cut by
     * the end of the file or by BH_SNIFF_LIMIT is not asked (what the
     * scan has not finished is not read), and a NUL ends the scan for
     * them as for the banner. */
    uint8_t window[40];
    uint8_t chunk[256];
    uint8_t ln[HX_KEEP];
    int32_t have = 0, w = 0, scanned = 0, pos = 0, clen = 0, cpos = 0;
    int32_t ll = 0;
    int banner = 0, in_banner = 0, hdr = 0, dl = 1, dlseen = 0;
    int dav = 0, hexl = 1, cr = 0, d3 = 0, uu = 0;

    /* Earlier probes may have moved the position; continue after head. */
    if (io->seek(io->ctx, (uint32_t)len) < 0) return UNC_FORMAT_UNKNOWN;

    while (scanned < BH_SNIFF_LIMIT) {
        int ch;
        int32_t i;
        if (pos < len) {
            ch = head[pos++];
        } else {
            if (cpos >= clen) {
                clen = io->read(io->ctx, chunk, (int32_t)sizeof chunk);
                if (clen <= 0) {
                    if (dav == 2 && !banner) return UNC_FORMAT_BINHEX_OLD;
                    break;
                }
                cpos = 0;
            }
            ch = chunk[cpos++];
        }
        scanned++;
        /* A NUL ends the scan, and before the banner that is "not
         * BinHex": binary, not mail (after it, BinHex text has none).
         * The 212 BinHex,
         * .hex/.hcx and .dl fixtures have none before it, 16 of them
         * 8-bit bytes (so those cannot be the test), and a binary file
         * — the decoded layer sniffed again for another one — has one
         * early: it was read to the limit, half a million 68000
         * instructions (DECISIONS.md 2026-11-21, *the banner a binary
         * file was searched for*). */
        if (ch == 0) break;
        if (ch == '\n' && cr && ll == 0) {
            /* the LF of a CR LF: one line end, not an empty line */
        } else if (ch == '\r' || ch == '\n') {
            if (ll > 0 && !banner) {
                if (ll >= 11 && (hx_has(ln, "xbtoa Begin") ||
                                 hx_has(ln, "xbtoa5 ")))
                    return UNC_FORMAT_BTOA;
                if (uu == 1) {
                    uu = 2;
                    if (unc_uu_line_is_data(ln, ll))
                        return UNC_FORMAT_UU;
                } else if (uu == 0 && ll >= 6 && hx_has(ln, "begin ")) {
                    uu = 1;
                }
            }
            if (!banner && !dlseen && dl && ll >= 32) {
                if (ln[0] == '@' && ln[1] == '@') return UNC_FORMAT_DL;
                dlseen = 1;
            }
            /* William Davis's BinHex 3.0.0 (December 1984; Source:
             * reference/notes/binhex_davis_3.0.0_1984.txt, lines 3280,
             * 22010: '#', the type and the creator, nothing more, then
             * "***DATA FORK" or "***RESOURCE FORK"; docs/formats/
             * binhex2.md): BinHex 2.0's document without the '$' and the
             * flags, which its reader takes as flags 0. The marker is
             * what tells it from a C file's nine-character `#define X`,
             * so it must be one of the two, not any "***" line, and an
             * empty line between is passed over as BinHex 2.0's reader
             * does. */
            if (ll > 0 && !banner) {
                if (d3 && ((ll >= 12 && ln[3] == 'D' && ln[4] == 'A' &&
                            ln[5] == 'T' && ln[6] == 'A' && ln[7] == ' ' &&
                            ln[8] == 'F' && ln[9] == 'O' && ln[10] == 'R' &&
                            ln[11] == 'K' && ln[0] == '*' && ln[1] == '*' &&
                            ln[2] == '*') ||
                           (ll >= 16 && ln[0] == '*' && ln[1] == '*' &&
                            ln[2] == '*' && ln[3] == 'R' && ln[4] == 'E' &&
                            ln[5] == 'S' && ln[6] == 'O' && ln[7] == 'U' &&
                            ln[8] == 'R' && ln[9] == 'C' && ln[10] == 'E' &&
                            ln[11] == ' ' && ln[12] == 'F' && ln[13] == 'O' &&
                            ln[14] == 'R' && ln[15] == 'K')))
                    return UNC_FORMAT_BINHEX_OLD;
                d3 = ll == 9 && ln[0] == '#';
            }
            if (ll > 0 && !in_banner) {
                int is = ll <= HX_PROBE_LINE && unc_hecx_is_header(ln, ll);
                if (hdr && ll >= 3 && ln[0] == '*' && ln[1] == '*' &&
                    ln[2] == '*')
                    return UNC_FORMAT_BINHEX_OLD;
                if (banner && !is) return UNC_FORMAT_BINHEX;
                hdr = is;
            }
            /* William Davis's BinHex 1.0.0 (1984; Source: reference/notes/
             * binhex_davis_1984.txt, lines 3140-3260; fmt_hecx.c):
             * a '#' line of the type and the creator alone, and on the
             * very next line upper-case hex, 62 digits (31 bytes), or
             * fewer and even on the last line of the file. */
            if (!banner && dav == 1 && ll > 0 && ll <= 62 && hexl &&
                !(ll & 1)) {
                if (ll == 62) return UNC_FORMAT_BINHEX_OLD;
                dav = 2;
            } else if (ll > 0 || dav == 1) {
                dav = ll == 9 && ln[0] == '#';
            }
            if (ll > 0) in_banner = 0;
            ll = 0;
            dl = 1;
            hexl = 1;
        } else {
            if (ch < '@' || ch > 'O') dl = 0;
            if (!((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F')))
                hexl = 0;
            if (ll < HX_KEEP) ln[ll] = (uint8_t)ch;
            if (ll < 0x7FFF) ll++;
        }
        cr = ch == '\r';
        window[w] = (uint8_t)ch;
        if (++w == 40) w = 0;
        if (have < 40) have++;
        if (have == 40 && !banner) {
            int32_t j = w;
            for (i = 0; i < 40; i++) {
                if (window[j] != (uint8_t)bh_banner[i]) break;
                if (++j == 40) j = 0;
            }
            if (i == 40) { banner = 1; in_banner = 1; hdr = 0; }
        }
    }
    return banner ? UNC_FORMAT_BINHEX : UNC_FORMAT_UNKNOWN;
}
