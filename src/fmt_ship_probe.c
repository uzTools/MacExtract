/* fmt_ship_probe.c — ship's probe, in the sniffer's image: a line `$` or
 * `$ f`, and after it `ship NAME`, or `cont COUNT NAME` for a later part,
 * in the file's first 16 KB. fmt_ship.c says where the format is from.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

UncFormat unc_ship_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    UncYeScan s;
    uint8_t ln[24];
    int mark = 0;

    (void)head;
    (void)len;
    unc_yenc_open(&s, io, 0);
    while (unc_yenc_line(&s, ln, sizeof ln - 1) >= 0) {
        const uint8_t *p = ln;
        while (*p == ' ') p++;
        if (mark) {
            if (unc_yenc_tag(p, "ship ") == p + 5 && p[5])
                return UNC_FORMAT_SHIP;
            if (unc_yenc_tag(p, "cont ") == p + 5 && p[5] >= '0' && p[5] <= '9')
                return UNC_FORMAT_SHIP;
        }
        mark = *p == '$';
        if (!mark) continue;               /* and p may be at the line's end */
        p++;
        if (p[0] == ' ' && p[1] == 'f') p += 2;
        while (*p == ' ') p++;
        if (*p) mark = 0;
    }
    return UNC_FORMAT_UNKNOWN;
}
