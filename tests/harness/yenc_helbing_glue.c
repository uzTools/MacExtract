/* yenc_helbing_glue.c — what Jürgen Helbing's example yDecoder needs to
 * run on its own: his yDecode() (ydecode.c, public domain, from yEnc TZ's
 * source in reference/yenctz/, its CRs made LFs by run_yenc.py) is a part
 * of his newsreader MyNews and calls into it for logging, for a line
 * reader and for a CRC-32. Those, and a main() that finds each "=ybegin "
 * line and calls yDecode() as the "#if 0" caller at the end of his file
 * does, are this file's. Built and run by tests/harness/run_yenc.py, in
 * tools/sandbox.py's box.
 *
 *   ydecode IN OUTDIR    exit 0: every block decoded, nothing said
 *                        against it; 1: he said "Corrupt" or yDecode
 *                        failed; 2: no block found
 *
 * SPDX-License-Identifier: 0BSD
 */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int aDsp = 0;
static int complained = 0;
static char attname[260], attext[260];
static unsigned long ad_rescrc, crc_val;
static long ad_reslen;
static unsigned long crc_tab[256];

static void print(const char *f, ...) { (void)f; }
static void eprint(const char *f, ...)
{
    va_list a;
    va_start(a, f);
    vfprintf(stderr, f, a);
    va_end(a);
    complained = 1;
}

/* His comment: "ad_fgetscr() read data from the input stream into the
 * buffer and removes CRLF." */
static char *ad_fgetscr(char *buf, int size, FILE *f)
{
    size_t n;
    if (!fgets(buf, size, f)) return NULL;
    n = strlen(buf);
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    return buf;
}

/* "Crc32 - functions are available in the yEncoder example": the CRC-32
 * the draft names, kept in crc_val, its result crc_val ^ 0xFFFFFFFF. */
static void CrcInit(void)
{
    unsigned long c;
    int i, k;
    for (i = 0; i < 256; i++) {
        c = (unsigned long)i;
        for (k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
        crc_tab[i] = c;
    }
    crc_val = 0xFFFFFFFFUL;
}
static void CrcAdd(int c)
{
    crc_val = crc_tab[(crc_val ^ (unsigned)c) & 0xFF] ^ (crc_val >> 8);
}

#include "ydecode.c"

int main(int argc, char **argv)
{
    static char line[4100];
    FILE *in, *out;
    int blocks = 0, bad = 0;
    if (argc != 3) return 2;
    in = fopen(argv[1], "rb");
    if (!in) return 2;
    while (ad_fgetscr(line, 4097, in)) {
        char *cp, path[600];
        long y_size, y_line, y_part = 0;
        /* As the "#if 0" caller: name, size, line, then part=. */
        if (strncmp(line, "=ybegin ", 8)) continue;
        cp = strstr(line, "name=");
        if (!cp) continue;
        strcpy(attname, cp + 5);
        *cp = 0;
        cp = strstr(line, "size=");
        if (!cp) continue;
        y_size = atol(cp + 5);
        cp = strstr(line, "line=");
        if (!cp) continue;
        y_line = atol(cp + 5);
        cp = strstr(line, "part=");
        if (cp) {
            y_part = atol(cp + 5);
            if (y_part != 1) continue;
        }
        attext[0] = 0;
        snprintf(path, sizeof path, "%s/%s", argv[2], attname);
        out = fopen(path, "wb");
        if (!out) return 2;
        complained = 0;
        if (yDecode(out, in, y_line, y_size, (int)y_part) || complained) bad = 1;
        fclose(out);
        blocks++;
    }
    fclose(in);
    (void)ad_rescrc; (void)ad_reslen; (void)aDsp;
    return blocks == 0 ? 2 : bad;
}
