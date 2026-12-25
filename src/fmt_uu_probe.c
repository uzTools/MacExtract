/* fmt_uu_probe.c — uuencode's probe(s), in the sniffer's image.
 *
 * Split out so the decoder can live in an overlay, and since 2026-10-21 in
 * the sniffer's own image with every other probe, run before the release
 * and given back with it (DECISIONS.md 2026-10-21, *the probes that left
 * with the bundle*).
 *
 * The helpers below come with it and are used by the decoder as well, so this
 * file is compiled into that overlay TOO — one definition, two places.
 *
 * Source: unchanged from fmt_uu.c, whose provenance comments stand.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_uu_priv.h"
/* Used by the probe AND by the decoder, so it lives with the probe —
 * which the uu overlay compiles as well.
 *
 * Returns 0 when the line cannot be a data line, else the mask of the
 * alphabets it fits: UU_TBL_PC, UU_TBL_UNIX, or both. A document is
 * written with ONE of them, so a caller walking a document ANDs these
 * masks as it goes and a line that does not fit what the document has
 * used so far is mail. A line that fits NEITHER is not data at all,
 * and that is what the probe rests on: an English sentence after a
 * "begin" line declares 45 bytes and is short enough to be a data
 * line, and what rejects it is having a space AND lower case.
 *
 * Source: UUTool's own two encode tables, `HEXA` 128 "PC" and `HEXA`
 * 129 "UNIX", read out of the application (tools/derive_mu.py
 * --tables). "PC" is the standard alphabet, 0x20..0x5f. "UNIX" moves
 * the low values up past it so that NO value encodes to a space —
 * 2.0.4 moves 30 of them, to 0x60..0x7d, and 2.3.2 moves 27, to
 * 0x60..0x7a ("changed UNIX encoding table to ignore {,}", its own
 * revision log) — and it is the table UUTool uses unless "use
 * original coding" is set, so its DEFAULT output is not in the
 * standard alphabet at all.
 *
 * And 0x60, which is in the UNIX range as a value of its own, is also
 * the standard alphabet's OTHER spelling of zero: Unix `uuencode`
 * writes the value 0 as '`' rather than as a space, so a mailer
 * stripping trailing whitespace cannot eat it (UU_PC_MAX in
 * fmt_uu_priv.h carries the citation). It narrows nothing, and the
 * mask is therefore the union of
 * three spellings rather than two tables. Requiring 0x20..0x5f of the
 * "PC" half instead — written and withdrawn the same day, 2026-10-06 —
 * made every file BSD and GNU uuencode write unreadable: a line carrying a zero AND a
 * value under 27 fits neither half, so it was skipped as mail and the
 * document decoded to nothing, with no checksum anywhere to object
 * (BLOCKERS.md; DECISIONS.md 2026-10-06).
 *
 * What matters for telling data from mail survives that: the UNIX half
 * excludes 0x20..0x3a and the PC half excludes 0x61..0x7d, so prose
 * needs only a space and one lower-case letter to fit neither.
 * UU_SIXB decodes every table, the & 0x3f doing the work. */
int unc_uu_line_is_data(const uint8_t *p, int32_t len)
{
    int32_t outcount, incount, i;
    int mask = UU_TBL_ANY;

    if (len < 1) return 0;
    outcount = UU_SIXB(p[0]);
    if (outcount == 0 || outcount > 45) return 0;
    incount = (UU_DIV3(outcount) + 1) * 4;
    /* Trailing spaces may have been stripped; the line may be short,
     * never long. */
    if (len > incount + 1) return 0;
    /* The two alphabets are contiguous ranges inside 0x20..0x7d, so all
     * three questions — out of range, above "PC"'s top, below "UNIX"'s
     * bottom — are answered by the line's lowest and highest character:
     * two compares a character, where three tests and their branches
     * were 40 % of a uuencoded file's decode (tools/m68kprof.py,
     * 2026-11-20). The count character is judged with the rest — it
     * comes from the same table, and below 27 the two tables spell it
     * differently. */
    {
        uint8_t lo = p[0], hi = p[0];
        for (i = 1; i < len; i++) {
            uint8_t c = p[i];
            if (c < lo) lo = c;
            if (c > hi) hi = c;
        }
        if (lo < UU_CH_MIN || hi > UU_CH_MAX) return 0;
        if (hi > UU_PC_MAX) mask &= ~UU_TBL_PC;
        if (lo < UU_UNIX_MIN) mask &= ~UU_TBL_UNIX;
    }
    return mask;
}

/* The text the probe reads: the sniff head, then `io` from where the head
 * ends, 256 bytes at a time, to UNC_SNIFF_TEXT bytes in all — what the
 * decoder scans (UU_SCAN_MAX) — so that a "begin" line behind a news
 * header over 512 bytes long is found. Only past the head does a NUL end
 * it, as it ends BinHex's scan (DECISIONS.md 2026-11-21, *the banner a
 * binary file was searched for*): the head is read as it always was, and a
 * head with a NUL in it, which is a binary file's, or one that is not full,
 * is not read past.
 *
 * Lines end at any run of CR and LF, and an empty one is not a line. */
typedef struct {
    const uint8_t *p, *end;
    UncIO *io;                      /* NULL: nothing more to read    */
    int32_t left;                   /* bytes of UNC_SNIFF_TEXT unread */
    uint8_t chunk[256];
} UuText;

static void uu_text_init(UuText *t, const uint8_t *head, int32_t len,
                         UncIO *io)
{
    int32_t i;
    t->p = head;
    t->end = head + len;
    t->io = NULL;
    t->left = (int32_t)UNC_SNIFF_TEXT - len;
    if (len < UNC_SNIFF_HEAD) return;
    for (i = 0; i < len && head[i]; i++) {}
    if (i == len && io->seek(io->ctx, (unc_off_t)len) >= 0) t->io = io;
}

/* The next line's first `cap` bytes in `dst`; its whole length, or 0 at the
 * end of the text. */
static int32_t uu_text_line(UuText *t, uint8_t *dst, int32_t cap)
{
    int32_t n = 0;
    for (;;) {
        if (t->p >= t->end) {
            int32_t r, i;
            if (!t->io || t->left <= 0) return n;
            r = t->io->read(t->io->ctx, t->chunk,
                            t->left < 256 ? t->left : 256);
            if (r <= 0) { t->io = NULL; return n; }
            for (i = 0; i < r && t->chunk[i]; i++) {}
            if (i < r) { t->io = NULL; r = i; }         /* binary: stop */
            t->left -= r;
            t->p = t->chunk;
            t->end = t->chunk + r;
            continue;
        }
        if (*t->p == '\n' || *t->p == '\r') {
            t->p++;
            if (n) return n;
        } else if (n < cap) {
            dst[n++] = *t->p++;
        } else {
            /* Past what is kept only the line's end and length matter;
             * anything above CR is not its end, and one that is not LF
             * or CR is passed one byte at a time, as the loop above. */
            const uint8_t *s = t->p++;
            while (t->p < t->end && *t->p > '\r') t->p++;
            n += (int32_t)(t->p - s);
        }
    }
}

UncFormat unc_uu_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    /* A line unc_uu_line_is_data takes is at most 65 bytes; one kept to 66
     * and counted whole is refused as it always was. */
    uint8_t ln[66];
    UuText t;
    int32_t n;

    uu_text_init(&t, head, len, io);
    /* Only a line's first six bytes tell a "begin" line; the one after it
     * is read whole. */
    while ((n = uu_text_line(&t, ln, 6)) > 0) {
        if (n >= 6 && ln[0] == 'b' && ln[1] == 'e' && ln[2] == 'g' &&
            ln[3] == 'i' && ln[4] == 'n' && ln[5] == ' ') {
            /* Next non-empty line must be a uu data line. */
            n = uu_text_line(&t, ln, (int32_t)sizeof ln);
            if (n <= 0) return UNC_FORMAT_UNKNOWN;   /* the text ends there */
            return unc_uu_line_is_data(ln, n < (int32_t)sizeof ln
                                           ? n : (int32_t)sizeof ln)
                   ? UNC_FORMAT_UU : UNC_FORMAT_UNKNOWN;
        }
    }
    return UNC_FORMAT_UNKNOWN;
}
