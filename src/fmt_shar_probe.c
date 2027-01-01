/* fmt_shar_probe.c — the shell archive's probe, in the sniffer's image.
 * fmt_shar.c says where the format is from.
 *
 * What is claimed: a `sed` or `cat` command (or, after a word of the second
 * kind below, `uudecode`) that reads a here-document and
 * writes a file, in the first 32 KB, and one of
 *   - a script that strips a prefix, `s/^X//`, into a file named outright,
 *     and a quoted end word;
 *   - "shell archive", "shar" or "unbundle" in a comment above it;
 *   - an `echo` naming the file in the line before, and a quoted end word.
 * A `configure` script writes its test programs with `cat > F <<EOF` and
 * has none of the three.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_shar_priv.h"

#define SH_SNIFF 32768u    /* the farthest first file seen: 17,732 bytes  */
#define SH_LN    300

/* `t`, in lower case, in the line, and no letter either side of it. */
static int sh_has(const uint8_t *s, const char *t)
{
    uint8_t before = 0;
    for (; *s; before = (uint8_t)(*s++ | 0x20)) {
        int i;
        if ((*s | 0x20) != (uint8_t)t[0] || (before >= 'a' && before <= 'z'))
            continue;
        for (i = 0; t[i] && (s[i] | 0x20) == (uint8_t)t[i]; i++) ;
        if (!t[i] && !((s[i] | 0x20) >= 'a' && (s[i] | 0x20) <= 'z')) return 1;
    }
    return 0;
}

static int sh_within(const uint8_t *s, const uint8_t *t)
{
    for (; *s; s++) {
        int i;
        for (i = 0; t[i] && s[i] == t[i]; i++) ;
        if (!t[i]) return i > 0;
    }
    return 0;
}

UncFormat unc_shar_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    UncYeScan s;
    uint8_t ln[SH_LN + 1], prev[SH_LN + 1], w[SH_LN + 3];
    int32_t i;
    int marked = 0, solid = 0;

    /* Text, before anything is read: no NUL. Other control characters
     * are let through, an MMDF mailbox starting with four of them. */
    for (i = 0; i < len && i < 64; i++)
        if (!head[i]) return UNC_FORMAT_UNKNOWN;
    unc_yenc_open(&s, io, 0);
    s.size = unc_io_size32(io);
    if (s.size > SH_SNIFF) s.size = SH_SNIFF;
    prev[0] = 0;
    while (unc_yenc_line(&s, ln, SH_LN) >= 0) {
        const uint8_t *p = ln, *script;
        ShCmd c;
        while (*p == ' ' || *p == '\t') p++;
        for (i = 0; ln[i] > ' ' && ln[i] != '<'; i++) ;
        /* BinHex, base64, btoa and uuencode: a program is not inside one,
         * and reading on through it is a second of every such file's
         * opening on a Macintosh Plus. */
        solid = !ln[i] && i >= 56 ? solid + 1 : 0;
        if (solid == 4 || (p[0] == 'b' && p[1] == 'e' && p[2] == 'g' &&
                           p[3] == 'i' && p[4] == 'n' && p[5] == ' ' &&
                           p[6] >= '0' && p[6] <= '7')) break;
        while (ln[i] && !(ln[i] == '<' && ln[i + 1] == '<')) i++;
        if (ln[i] && *p != '#') {
            const uint8_t *q = p;
            while ((q = unc_shar_cmd(q, w, &c)) != 0 && !c.here) ;
            if (q && marked && c.nw == 1 && unc_shar_eq(c.w[0], "uudecode"))
                return UNC_FORMAT_SHAR;
            if (q && unc_shar_reads(&c, &script)) {
                while (*q == '|' || *q == ' ') q++;
                if (marked ? c.out || (c.piped && q[0] == 'u' && q[1] == 'u')
                           : c.out && !c.outdyn && c.hquoted &&
                             ((script && script[0] == 's' && script[1] &&
                               script[2] == '^' && script[3] > ' ' &&
                               script[3] != script[1]) ||
                              (sh_has(prev, "echo") && sh_within(prev, c.out))))
                    return UNC_FORMAT_SHAR;
            }
        } else if (!marked && (*p == '#' || *p == ':')) {
            /* A comment's: looked for in every line, the words cost a
             * BinHex or uuencoded file a second pass over itself. */
            marked = sh_has(ln, "shell archive") || sh_has(ln, "shar") ||
                     sh_has(ln, "unbundle");
        }
        prev[0] = 0;
        if (*p == 'e') for (i = 0; (prev[i] = p[i]) != 0; i++) ;
    }
    return UNC_FORMAT_UNKNOWN;
}
