/*
 * fmt_yencseg_probe.c — one part of a yEnc post saved as a file of its
 * own: the probe, and the set's identity (describe), in the sniffer's
 * image. The set is joined by the joiner (src/unc_segment.c) and read by
 * the reader a single file is (src/fmt_yenc.c), which places every part by
 * its `begin`. The lines are read by fmt_yenc_probe.c's scan, which the
 * probe for a post in one file reads with.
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
 *     the name, the name's length and the count. The name is the rest of
 *     its line as it stands: the reader's cut of trailing spaces and
 *     quotes is not made, since every part of a post has the same line;
 *   - the joiner's order: the part number, 1..total, so a missing file is
 *     named before anything is read. The reader does not depend on it: it
 *     writes each part where its `begin` says, in any order;
 *   - a file that holds ONE part: its `=ybegin` names part P and the last
 *     `=yend` in its final 512 bytes names P too. A file that holds more
 *     is not a part of a set but a post saved whole (or in several
 *     parts), and is read as yEnc as it was before;
 *   - `total=` is required: the draft makes it optional, and without it
 *     nothing says how many files there are;
 *   - the `=ypart` line, `begin` and `end` are the reader's to check, as
 *     it does.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define YS_LINE  300     /* a keyword line, as fmt_yenc.c reads one      */
#define YS_SHORT 100     /* a trailer: a marker and a few keys           */

typedef struct YsInfo {
    uint32_t part, total, size;
    const uint8_t *name;         /* in `ln`                                */
    int32_t  nlen;
    uint8_t  ln[YS_LINE + 1];    /* the =ybegin line                       */
} YsInfo;

/* A decimal keyword value: 0 when it is absent, has no digit or does not
 * fit 32 bits, which no field read here may be. */
static uint32_t ys_num(const uint8_t *ln, const char *t)
{
    const uint8_t *p = unc_yenc_tag(ln, t);
    uint32_t v = 0;
    if (!p) return 0;
    for (; *p >= '0' && *p <= '9'; p++) {
        uint32_t d = (uint32_t)(*p - '0');
        if (v > 429496729u || (v == 429496729u && d > 5)) return 0;
        v = v * 10u + d;
    }
    return v;
}

/* Whether the file is one part of a post, and what its first block says. */
static int ys_ok(UncIO *io, YsInfo *y)
{
    UncYeScan s;
    uint8_t t[YS_SHORT + 1];
    int32_t len;
    uint32_t last = 0;
    int first = 1;

    unc_yenc_open(&s, io, 0);
    for (;;) {
        len = unc_yenc_line(&s, y->ln, YS_LINE);
        if (len < 0) return 0;
        if (unc_yenc_begin(y->ln)) break;
        /* The file has to START like a post: the marker itself, or a
         * saved article's headers. Said first, as src/fmt_mimeseg_probe.c
         * says it, because unc_segment_describe asks every scheme about
         * every file a host opens. */
        if (first && !unc_mime_is_header(y->ln, len) &&
            unc_mime_ci_prefix(y->ln, len, "from ") == 0)
            return 0;
        first = 0;
    }
    y->part = ys_num(y->ln, " part=");
    y->total = ys_num(y->ln, " total=");
    y->size = ys_num(y->ln, " size=");
    y->name = unc_yenc_tag(y->ln, " name=");
    y->nlen = (int32_t)(y->ln + len - y->name);
    if (y->nlen > UNC_NAME_MAX) y->nlen = UNC_NAME_MAX;
    if (y->part < 1 || y->total < y->part || y->total > UNC_SEG_MAX_PARTS ||
        y->size == 0 || y->nlen == 0)
        return 0;
    /* The part the LAST `=yend` of the file says it ends: the tail is
     * read, not the file, so a part costs two small reads however long
     * it is. */
    unc_yenc_open(&s, io, 1);
    while (unc_yenc_line(&s, t, YS_SHORT) >= 0)
        if (unc_yenc_tag(t, "=yend ") == t + 6) last = ys_num(t, " part=");
    return last == y->part;
}

UncFormat unc_yencseg_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    YsInfo y;

    (void)head;
    (void)len;
    return ys_ok(io, &y) ? UNC_FORMAT_YENCSEG : UNC_FORMAT_UNKNOWN;
}

int unc_yencseg_describe(UncIO *io, UncSegmentDesc *desc)
{
    YsInfo y;
    uint32_t i;

    if (!ys_ok(io, &y)) return UNC_ERR_FORMAT;
    for (i = 0; i < sizeof *desc; i++) ((uint8_t *)desc)[i] = 0;
    desc->scheme = UNC_FORMAT_YENCSEG;
    desc->part = (uint16_t)y.part;
    desc->nparts = (uint16_t)y.total;
    /* The identity: the whole file's size, a CRC-32 of its name, the
     * name's length and the part count. Every part of a post repeats all
     * four, and the count is there so that the same file posted twice in
     * different cuts is two sets, whose parts do not tile one another. */
    unc_put_u32be(desc->fp, y.size);
    unc_put_u32be(desc->fp + 4, unc_crc32(0xFFFFFFFFu, y.name, y.nlen));
    desc->fp[8] = (uint8_t)y.nlen;
    desc->fp[9] = (uint8_t)(y.total >> 8);
    desc->fp[10] = (uint8_t)y.total;
    /* A part is whole; nothing in it is a header the joiner drops. What
     * the joined stream weighs is learned at the last part. */
    desc->head_len = 0;
    desc->total = UNC_SIZE_UNKNOWN;
    desc->data_size = y.size;
    for (i = 0; i < (uint32_t)y.nlen; i++) desc->name[i] = y.name[i];
    desc->name_len = (uint16_t)y.nlen;
    return UNC_OK;
}
