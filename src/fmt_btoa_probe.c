/* fmt_btoa_probe.c — btoa's probe(s), in the sniffer's image.
 *
 * Split out so the decoder can live in an overlay, and since 2026-10-21 in
 * the sniffer's own image with every other probe, run before the release
 * and given back with it (DECISIONS.md 2026-10-21, *the probes that left
 * with the bundle*).
 *
 * Source: unchanged from fmt_btoa.c, whose provenance comments stand.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

/* Is a line of `n` bytes (11 kept) btoa's? */
static int btoa_line(const uint8_t *ln, int32_t n)
{
    if (n < 11 || ln[0] != 'x' || ln[1] != 'b' || ln[2] != 't' ||
        ln[3] != 'o' || ln[4] != 'a')
        return 0;
    return (ln[5] == ' ' && ln[6] == 'B' && ln[7] == 'e' && ln[8] == 'g' &&
            ln[9] == 'i' && ln[10] == 'n') ||
           (ln[5] == '5' && ln[6] == ' ');
}

UncFormat unc_btoa_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    /* "xbtoa Begin" or "xbtoa5 ", at the start of some line of the text
     * — the sniff head, then `io` from where it ends in 256-byte reads to
     * UNC_SNIFF_TEXT bytes in all, as BinHex's probe and uuencode's reader
     * scan: a btoa file may arrive with mail or news headers in front of
     * it, exactly as a BinHex or uuencoded one does, and those can run
     * past the head. Only past the head does a NUL end the scan
     * (DECISIONS.md 2026-11-21, *the banner a binary file was searched
     * for*); a head with a NUL in it, or one that is not full, is not read
     * past. Lines end at any run of CR and LF. */
    const uint8_t *p = head, *end = head + len;
    uint8_t chunk[256], ln[11];
    int32_t n = 0, left = (int32_t)UNC_SNIFF_TEXT - len, i;
    int more = 0;

    if (len >= UNC_SNIFF_HEAD) {
        for (i = 0; i < len && head[i]; i++) {}
        more = i == len && io->seek(io->ctx, (unc_off_t)len) >= 0;
    }
    for (;;) {
        if (p >= end) {
            int32_t r;
            if (!more || left <= 0) break;
            r = io->read(io->ctx, chunk, left < 256 ? left : 256);
            if (r <= 0) break;
            for (i = 0; i < r && chunk[i]; i++) {}
            if (i < r) { more = 0; r = i; }             /* binary: stop */
            left -= r;
            p = chunk;
            end = chunk + r;
            continue;
        }
        if (*p == '\n' || *p == '\r') {
            /* A line is over: was it the marker? */
            if (btoa_line(ln, n)) return UNC_FORMAT_BTOA;
            n = 0;
            p++;
        } else if (n < 11) {
            ln[n++] = *p++;
        } else {
            /* Past the marker's length only the line's end matters, and n
             * stays 11, which is all that is asked of a line's length;
             * anything above CR is not its end, and any other byte is
             * passed one at a time, as the loop above. */
            p++;
            while (p < end && *p > '\r') p++;
        }
    }
    return btoa_line(ln, n) ? UNC_FORMAT_BTOA : UNC_FORMAT_UNKNOWN;
}
