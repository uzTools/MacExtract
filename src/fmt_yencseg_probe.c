/*
 * fmt_yencseg_probe.c — one part of a yEnc post saved as a file of its
 * own: the probe, and the set's identity (describe), in the sniffer's
 * image. The set is joined by the joiner (src/unc_segment.c) and read by
 * the reader a single file is (src/fmt_yenc.c), which places every part by
 * its `begin`.
 *
 * Sources:
 *   reference/notes/yenc_draft_1.3.txt — a part's header: `=ybegin part=P
 *       total=T line=L size=S name=NAME` where S is the size of the WHOLE
 *       file and NAME its name, the same in every part; `=ypart begin=B
 *       end=E` which says where in the file the part goes; and `=yend
 *       size=N part=P ...` where N is the part's own size.
 *   reference/yenctz/ — yEnc TZ 1.13's decoded_file_lookup and read_yenc
 *       (cited by routine, GPL, read for facts and nothing taken): it
 *       finds the file a part belongs to by its NAME among every file it
 *       was given, and writes the part at `begin` - 1, so a part's place
 *       is its `begin` and the part number orders nothing it relies on.
 *
 * What a part file is here, and what is left to the reader:
 *   - identity: the name and the size, which every part repeats, and the
 *     part count. The descriptor's fingerprint holds the size, a CRC-32 of
 *     the name, the name's length and the count;
 *   - the joiner's order: the part number, 1..total, so a missing file is
 *     named before anything is read. The reader does not depend on it: it
 *     writes each part where its `begin` says, in any order;
 *   - a file that holds ONE part: its `=ybegin` names part P and the last
 *     `=yend` in it names P too. A file that holds more is not a part of a
 *     set but a post saved whole (or in several parts), and is read as
 *     yEnc as it was before;
 *   - `total=` is required: the draft makes it optional, and without it
 *     nothing says how many files there are.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define YS_SCAN_MAX  16384u   /* how far into a file its first block may be */
#define YS_LINE      300      /* a keyword line, as fmt_yenc.c reads one    */
#define YS_CHUNK     256
#define YS_TAIL      512      /* where the last =yend is looked for         */

typedef struct YsScan {
    UncIO   *io;
    uint32_t pos, size;
    int32_t  n, i;
    uint8_t  chunk[YS_CHUNK];
} YsScan;

/* The next line, its CR and LF dropped and at most YS_LINE bytes kept, in
 * `ln`; empty lines are passed over. Returns its length, or -1 at the end
 * of the file or of the window. */
static int32_t ys_line(YsScan *s, uint8_t *ln)
{
    int32_t len = 0;
    int started = 0;

    for (;;) {
        uint8_t b;
        if (s->i >= s->n) {
            int32_t want = (int32_t)(s->size - s->pos);
            if (want <= 0) break;
            if (want > YS_CHUNK) want = YS_CHUNK;
            if (unc_read_at(s->io, s->pos, s->chunk, want) != UNC_OK) break;
            s->pos += (uint32_t)want;
            s->n = want;
            s->i = 0;
        }
        b = s->chunk[s->i++];
        if (b == '\r' || b == '\n') {
            if (started) return len;
            continue;
        }
        started = 1;
        if (len < YS_LINE) ln[len++] = b;
    }
    return started ? len : -1;
}

static int ys_starts(const uint8_t *ln, int32_t len, const char *m)
{
    int32_t i;
    for (i = 0; m[i]; i++)
        if (i >= len || ln[i] != (uint8_t)m[i]) return 0;
    return 1;
}

/* Where the value of keyword `t` (" size=" and so on) starts in a line, or
 * -1: the first place it occurs, as fmt_yenc.c's ye_tag finds it. */
static int32_t ys_tag(const uint8_t *ln, int32_t len, const char *t)
{
    int32_t i, j;
    for (i = 0; i < len; i++) {
        for (j = 0; t[j] && i + j < len && ln[i + j] == (uint8_t)t[j]; j++) ;
        if (!t[j]) return i + j;
    }
    return -1;
}

/* A decimal keyword value: 0 when it is absent, has no digit or does not
 * fit 32 bits, which no field read here may be. */
static uint32_t ys_num(const uint8_t *ln, int32_t len, const char *t)
{
    int32_t i = ys_tag(ln, len, t);
    uint32_t v = 0;
    if (i < 0) return 0;
    for (; i < len && ln[i] >= '0' && ln[i] <= '9'; i++) {
        uint32_t d = (uint32_t)(ln[i] - '0');
        if (v > 429496729u || (v == 429496729u && d > 5)) return 0;
        v = v * 10u + d;
    }
    return v;
}

/* What the first block says. `ln` holds its =ybegin line, which carries
 * the name. */
typedef struct YsInfo {
    uint32_t part, total, size, begin, end;
    int32_t  nat, nlen;          /* the name, in `ln`                      */
    uint8_t  ln[YS_LINE + 1];
} YsInfo;

/* The name in a header line, as fmt_yenc.c's ye_name takes it: the rest of
 * the line, trailing spaces cut, quotes taken off a quoted one. */
static void ys_name(YsInfo *y, int32_t len)
{
    int32_t i = ys_tag(y->ln, len, " name="), j = len;
    y->nat = y->nlen = 0;
    if (i < 0) return;
    while (j > i && y->ln[j - 1] == ' ') j--;
    if (j - i >= 2 && y->ln[i] == '"' && y->ln[j - 1] == '"') { i++; j--; }
    if (j - i > UNC_NAME_MAX) j = i + UNC_NAME_MAX;
    y->nat = i;
    y->nlen = j - i;
}

/* The first block of a file, which has to be one part of a post: UNC_OK
 * with *y filled, UNC_ERR_FORMAT for anything else. */
static int ys_head(UncIO *io, YsInfo *y)
{
    YsScan s;
    int32_t len;
    int first = 1, seen = 0;

    s.io = io;
    s.pos = 0;
    s.size = unc_io_size32(io);
    if (s.size == UNC_SIZE_UNKNOWN || s.size > YS_SCAN_MAX) s.size = YS_SCAN_MAX;
    s.n = s.i = 0;

    while ((len = ys_line(&s, y->ln)) >= 0) {
        /* The file has to START like a post: the marker itself, or a
         * saved article's headers. Said first, as src/fmt_mimeseg_probe.c
         * says it, because unc_segment_describe asks every scheme about
         * every file a host opens. */
        if (first) {
            first = 0;
            if (!ys_starts(y->ln, len, "=ybegin ") &&
                !unc_mime_is_header(y->ln, len) &&
                unc_mime_ci_prefix(y->ln, len, "from ") == 0)
                return UNC_ERR_FORMAT;
        }
        if (!seen) {
            if (!ys_starts(y->ln, len, "=ybegin ")) continue;
            /* The three keywords yEnc TZ and unc_yenc_probe want. */
            if (ys_tag(y->ln, len, " line=") < 0 ||
                ys_tag(y->ln, len, " name=") < 0 ||
                ys_tag(y->ln, len, " size=") < 0) continue;
            if (ys_tag(y->ln, len, " part=") < 0) return UNC_ERR_FORMAT;
            y->part = ys_num(y->ln, len, " part=");
            y->total = ys_num(y->ln, len, " total=");
            y->size = ys_num(y->ln, len, " size=");
            ys_name(y, len);
            if (y->part < 1 || y->total < y->part ||
                y->total > UNC_SEG_MAX_PARTS || y->size == 0 ||
                y->nlen == 0) return UNC_ERR_FORMAT;
            seen = 1;
            continue;
        }
        /* The next line of the draft's markers is the part's, as
         * fmt_yenc.c reads it (data lines carry no '=' at a line's
         * start but an escape, and an escape is never 'y'). */
        if (ys_starts(y->ln, len, "=ypart ")) {
            y->begin = ys_num(y->ln, len, " begin=");
            y->end = ys_num(y->ln, len, " end=");
            if (y->begin == 0 || y->end < y->begin || y->end > y->size)
                return UNC_ERR_FORMAT;
            return UNC_OK;
        }
        if (ys_starts(y->ln, len, "=y")) return UNC_ERR_FORMAT;
    }
    return UNC_ERR_FORMAT;
}

/* The part the LAST `=yend` of the file says it ends, or 0: the tail is
 * read, not the file, so a part costs two small reads however long it is. */
static uint32_t ys_last_part(UncIO *io)
{
    uint8_t t[YS_TAIL];
    uint32_t size = unc_io_size32(io), at;
    int32_t n, i, e;

    if (size == UNC_SIZE_UNKNOWN || size == 0) return 0;
    at = size > YS_TAIL ? size - YS_TAIL : 0;
    n = (int32_t)(size - at);
    if (unc_read_at(io, at, t, n) != UNC_OK) return 0;
    for (i = n - 6; i >= 0; i--) {
        if (!ys_starts(t + i, n - i, "=yend ")) continue;
        if (i > 0 ? (t[i - 1] != '\r' && t[i - 1] != '\n') : at != 0) continue;
        for (e = i; e < n && t[e] != '\r' && t[e] != '\n'; e++) ;
        return ys_num(t + i, e - i, " part=");
    }
    return 0;
}

static int ys_ok(UncIO *io, YsInfo *y)
{
    return ys_head(io, y) == UNC_OK && ys_last_part(io) == y->part;
}

UncFormat unc_yencseg_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    YsInfo y;

    if (len < 16 || !io) return UNC_FORMAT_UNKNOWN;
    (void)head;
    return ys_ok(io, &y) ? UNC_FORMAT_YENCSEG : UNC_FORMAT_UNKNOWN;
}

int unc_yencseg_describe(UncIO *io, UncSegmentDesc *desc)
{
    YsInfo y;
    uint32_t i, crc;

    if (!io || !ys_ok(io, &y)) return UNC_ERR_FORMAT;
    for (i = 0; i < sizeof *desc; i++) ((uint8_t *)desc)[i] = 0;
    desc->scheme = UNC_FORMAT_YENCSEG;
    desc->part = (uint16_t)y.part;
    desc->nparts = (uint16_t)y.total;
    /* The identity: the whole file's size, a CRC-32 of its name, the
     * name's length and the part count. Every part of a post repeats all
     * four, and the count is there so that the same file posted twice in
     * different cuts is two sets, whose parts do not tile one another. */
    crc = unc_crc32(0xFFFFFFFFu, y.ln + y.nat, y.nlen);
    unc_put_u32be(desc->fp, y.size);
    unc_put_u32be(desc->fp + 4, crc);
    desc->fp[8] = (uint8_t)y.nlen;
    desc->fp[9] = (uint8_t)(y.total >> 8);
    desc->fp[10] = (uint8_t)y.total;
    /* A part is whole; nothing in it is a header the joiner drops. What
     * the joined stream weighs is learned at the last part. */
    desc->head_len = 0;
    desc->total = UNC_SIZE_UNKNOWN;
    desc->data_size = y.size;
    for (i = 0; i < (uint32_t)y.nlen; i++) desc->name[i] = y.ln[y.nat + (int32_t)i];
    desc->name[i] = 0;
    desc->name_len = (uint16_t)y.nlen;
    return UNC_OK;
}
