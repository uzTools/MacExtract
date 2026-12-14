/* fmt_yenc_probe.c — yEnc's probe, in the sniffer's image.
 *
 * Split out so the decoder can live in an overlay (DECISIONS.md
 * 2026-10-21, *the probes that left with the bundle*).
 *
 * Source: reference/notes/yenc_draft_1.3.txt and yEnc TZ's read_yenc
 * (fmt_yenc.c says which rule is whose): an "=ybegin " line, at the start
 * of a line, carrying " line=", " size=" and " name="; without all three
 * "the =ybegin might be part of a text-message with a discussion about
 * yEnc" and "the decoder should assume that there is no binary". A saved
 * article has its headers in front, so the scan reads past the head.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define YE_SNIFF_LIMIT 16384   /* a news article's headers, and then some */
#define YE_PROBE_LINE  128     /* the keywords come before the name       */

static int ye_has(const uint8_t *ln, int32_t n, const char *t)
{
    int32_t i, j;
    for (i = 0; i < n; i++) {
        for (j = 0; t[j] && i + j < n && ln[i + j] == (uint8_t)t[j]; j++) ;
        if (!t[j]) return 1;
    }
    return 0;
}

UncFormat unc_yenc_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    uint8_t chunk[256];
    uint8_t ln[YE_PROBE_LINE];
    int32_t pos = 0, clen = 0, cpos = 0, scanned = 0, ll = 0;

    if (io->seek(io->ctx, (uint32_t)len) < 0) return UNC_FORMAT_UNKNOWN;
    while (scanned < YE_SNIFF_LIMIT) {
        int ch;
        if (pos < len) {
            ch = head[pos++];
        } else {
            if (cpos >= clen) {
                clen = io->read(io->ctx, chunk, (int32_t)sizeof chunk);
                if (clen <= 0) break;
                cpos = 0;
            }
            ch = chunk[cpos++];
        }
        scanned++;
        if (ch == '\r' || ch == '\n' || ll == YE_PROBE_LINE) {
            if (ll >= 8 && ln[0] == '=' && ln[1] == 'y' && ln[2] == 'b' &&
                ln[3] == 'e' && ln[4] == 'g' && ln[5] == 'i' &&
                ln[6] == 'n' && ln[7] == ' ' && ye_has(ln, ll, " line=") &&
                ye_has(ln, ll, " size=") && ye_has(ln, ll, " name="))
                return UNC_FORMAT_YENC;
            if (ch == '\r' || ch == '\n') ll = 0;
            else ll = -1;                    /* the rest of a long line */
            continue;
        }
        if (ll >= 0) ln[ll++] = (uint8_t)ch;
    }
    return UNC_FORMAT_UNKNOWN;
}
