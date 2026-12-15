/* fmt_yenc_probe.c — yEnc's probe, in the sniffer's image, and the line
 * scan that fmt_yencseg_probe.c shares with it.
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
#define YE_TAIL        512

/* The file's first 16 KB, or with `tail` its last 512 bytes, where a
 * trailer is. */
void unc_yenc_open(UncYeScan *s, UncIO *io, int tail)
{
    s->io = io;
    s->size = unc_io_size32(io);
    s->pos = 0;
    if (tail) {
        if (s->size > YE_TAIL) s->pos = s->size - YE_TAIL;
    } else if (s->size > YE_SNIFF_LIMIT) {
        s->size = YE_SNIFF_LIMIT;
    }
    s->n = s->i = 0;
}

/* The next non-empty line, its CR and LF dropped and at most `cap` bytes
 * kept, in `ln` and ended with a NUL (so `ln` holds cap + 1): its length,
 * or -1 at the end of the file or of the window. */
int32_t unc_yenc_line(UncYeScan *s, uint8_t *ln, int32_t cap)
{
    int32_t len = 0;

    for (;;) {
        uint8_t b;
        if (s->i >= s->n) {
            int32_t want = (int32_t)(s->size - s->pos);
            if (want <= 0) break;
            if (want > (int32_t)sizeof s->chunk) want = (int32_t)sizeof s->chunk;
            if (unc_read_at(s->io, s->pos, s->chunk, want) != UNC_OK) break;
            s->pos += (uint32_t)want;
            s->n = want;
            s->i = 0;
        }
        b = s->chunk[s->i++];
        if (b == '\r' || b == '\n') {
            if (len) break;
            continue;
        }
        if (len < cap) ln[len++] = b;
    }
    ln[len] = 0;
    return len ? len : -1;
}

/* Just past the first place keyword `t` (" size=" and so on) occurs in a
 * line, as fmt_yenc.c's ye_tag finds it, or NULL. A NUL in a line ends it
 * for this, and a keyword line has none. */
const uint8_t *unc_yenc_tag(const uint8_t *ln, const char *t)
{
    for (; *ln; ln++) {
        int32_t j;
        for (j = 0; t[j] && ln[j] == (uint8_t)t[j]; j++) ;
        if (!t[j]) return ln + j;
    }
    return 0;
}

/* A line that opens a post: "=ybegin " first, and the three keywords. */
int unc_yenc_begin(const uint8_t *ln)
{
    return unc_yenc_tag(ln, "=ybegin ") == ln + 8 &&
           unc_yenc_tag(ln, " line=") && unc_yenc_tag(ln, " size=") &&
           unc_yenc_tag(ln, " name=");
}

UncFormat unc_yenc_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    UncYeScan s;
    uint8_t ln[YE_PROBE_LINE + 1];

    (void)head;
    (void)len;
    unc_yenc_open(&s, io, 0);
    while (unc_yenc_line(&s, ln, YE_PROBE_LINE) >= 0)
        if (unc_yenc_begin(ln)) return UNC_FORMAT_YENC;
    return UNC_FORMAT_UNKNOWN;
}
