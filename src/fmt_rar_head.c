/* fmt_rar_head.c — RAR 5's headers, and the names of both containers since
 * RAR 3. In the walk's image.
 *
 * Written from docs/formats/rar.md, *The 5.0 container* and *Names*.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"
#include "unc_date.h"

/* The next number: seven bits a byte, low first, the top bit saying there is
 * more. One past 32 bits comes back as all ones. */
uint32_t unc_rar_vint(RarSpan *s)
{
    uint32_t v = 0;
    int shift;
    for (shift = 0; shift < 70; shift += 7) {
        uint8_t b;
        if (s->p == s->end) break;
        b = *s->p++;
        if (shift > 28 ? (b & 0x7Fu) : shift == 28 && (b & 0x70u)) s->big = 1;
        else if (shift <= 28) v |= (uint32_t)(b & 0x7Fu) << shift;
        if (!(b & 0x80u)) {
            if (!s->big) return v;
            s->big = 0;
            return 0xFFFFFFFFu;
        }
    }
    s->bad = 1;
    return 0;
}

static const uint8_t *rar_span(RarSpan *s, uint32_t n)
{
    const uint8_t *p = s->p;
    if (n > (uint32_t)(s->end - p)) { s->bad = 1; return NULL; }
    s->p += n;
    return p;
}

static void rar_bytes(RarSpan *s, uint8_t *to, uint32_t n)
{
    const uint8_t *p = rar_span(s, n);
    while (p && n--) *to++ = *p++;
}

/* What a password is tried with: version, flags, the count, salt, and in a
 * member's record the first block; then eight bytes that check it. */
int unc_rar_seal(RarSpan *s, RarSeal *a, int iv)
{
    uint32_t ver = unc_rar_vint(s);
    a->how = (uint8_t)unc_rar_vint(s);
    rar_bytes(s, &a->kdf, 1);
    rar_bytes(s, a->salt, 16);
    if (iv) rar_bytes(s, a->iv, 16);
    if (a->how & RAR_CHECKED) rar_bytes(s, a->check, 8);
    if (s->bad) return UNC_ERR_CORRUPT;
    return ver || a->kdf > 24 ? UNC_ERR_UNSUPPORTED : UNC_OK;
}

/* A file's or a service's header, `s` behind its flags and lengths. */
int unc_rar5_member(RarSpan *s, uint32_t flags, uint32_t extra, RarMember *e)
{
    uint32_t has = unc_rar_vint(s), v, how, n;
    const uint8_t *p, *more;

    e->size = unc_rar_vint(s);
    v = unc_rar_vint(s);
    e->attr = (uint8_t)v;
    e->mode = (uint16_t)v;
    e->date = 0;
    if ((has & 2) && (p = rar_span(s, 4)) != NULL)
        e->date = unc_unix_to_mac(unc_get_u32le(p));
    e->utc = 1;
    e->sums = 0;
    e->sum = 0;
    if ((has & 4) && (p = rar_span(s, 4)) != NULL) {
        e->sum = unc_get_u32le(p);
        e->sums = RAR_CRC;
    }
    how = unc_rar_vint(s);
    e->host = unc_rar_vint(s) == 0 ? 2 : 3;
    n = unc_rar_vint(s);
    p = rar_span(s, n);
    if (s->bad || !p || n > 0xFFFFu) return UNC_ERR_CORRUPT;
    e->name = p;
    e->nlen = (uint16_t)n;
    e->utf8 = 1;
    e->ver = 50;
    e->method = (uint8_t)((how >> 7) & 7u);
    e->dir = (uint8_t)(has & 1u);
    e->flags = (uint8_t)((flags & 8 ? RAR_BEFORE : 0) |
                         (flags & 16 ? RAR_AFTER : 0) |
                         (how & 0x40 ? RAR_CHAIN : 0));
    v = (how >> 10) & 0x1Fu;
    /* Version 1 is RAR 7's, for a dictionary past 4 GB; with this bit its
     * way of writing the size, over the same method. */
    if ((how & 0x3Fu) == 1 && (how & 0x100000u)) {
        if (how & 0xF8000u) v++;
    } else if (how & 0x3Fu) {
        e->ver = 70;
    }
    e->dict = v < 14 ? 0x20000u << v : 0x80000000u;
    if ((has & 8) || e->size == 0xFFFFFFFFu) e->huge = 1;
    more = s->end - (extra < (uint32_t)(s->end - s->p) ? extra
                                                       : (uint32_t)(s->end - s->p));
    s->p = more;
    while (s->p < s->end) {
        RarSpan x;
        n = unc_rar_vint(s);
        if (!(x.p = rar_span(s, n))) return UNC_ERR_CORRUPT;
        x.end = x.p + n;
        x.big = x.bad = 0;
        switch (unc_rar_vint(&x)) {
        case 1:
            e->flags |= RAR_CRYPT;
            if ((v = (uint32_t)unc_rar_seal(&x, &e->seal, 1)) != UNC_OK) e->ver = 70;
            break;
        case 2:
            if (unc_rar_vint(&x) == 0) {
                rar_bytes(&x, e->hash, 32);
                if (!x.bad) e->sums |= RAR_BLAKE;
            }
            break;
        case 3:                 /* changed, created, read: as Unix has a time,
                                 * or Windows; RAR 7 states one only here */
            v = unc_rar_vint(&x);
            for (n = 2; n <= 4; n <<= 1) {
                uint32_t t;
                if (!(v & n) || !(p = rar_span(&x, v & 1 ? 4 : 8))) continue;
                t = v & 1 ? unc_unix_to_mac(unc_get_u32le(p))
                          : unc_filetime_to_mac(p);
                if (n == 2) e->date = t;
                else if (e->host == 2) e->made = t;     /* Unix has none */
            }
            break;
        case 5:
            e->link = (uint8_t)unc_rar_vint(&x);
            (void)unc_rar_vint(&x);
            n = unc_rar_vint(&x);
            e->to = rar_span(&x, n);
            e->tolen = e->to && n <= 0xFFFFu ? (uint16_t)n : 0;
            break;
        default:
            break;
        }
    }
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* Names                                                               */
/* ------------------------------------------------------------------ */

static uint32_t rar_utf8(uint8_t *to, uint32_t at, uint32_t cap, uint32_t c)
{
    if (c < 0x80) {
        if (at < cap) to[at++] = (uint8_t)c;
    } else if (c < 0x800) {
        if (at + 2 <= cap) {
            to[at++] = (uint8_t)(0xC0 | c >> 6);
            to[at++] = (uint8_t)(0x80 | (c & 63));
        }
    } else if (c < 0x10000) {
        if (at + 3 <= cap) {
            to[at++] = (uint8_t)(0xE0 | c >> 12);
            to[at++] = (uint8_t)(0x80 | ((c >> 6) & 63));
            to[at++] = (uint8_t)(0x80 | (c & 63));
        }
    } else if (at + 4 <= cap) {
        to[at++] = (uint8_t)(0xF0 | c >> 18);
        to[at++] = (uint8_t)(0x80 | ((c >> 12) & 63));
        to[at++] = (uint8_t)(0x80 | ((c >> 6) & 63));
        to[at++] = (uint8_t)(0x80 | (c & 63));
    }
    return at;
}

/* Is every byte past ASCII a part of a UTF-8 character? */
uint8_t unc_rar_utf8_is(const uint8_t *p, uint32_t n)
{
    int more = 0;
    for (; n; n--, p++) {
        if (more) {
            if ((*p & 0xC0u) != 0x80u) return 0;
            more--;
        } else if (*p >= 0x80) {
            if (*p < 0xC2 || *p > 0xF4) return 0;
            more = *p < 0xE0 ? 1 : *p < 0xF0 ? 2 : 3;
        }
    }
    return more == 0;
}

/* A 4.x name with the Unicode one behind a zero: 16-bit characters, written
 * as what differs from the plain name in front. Its length in `to`, UTF-8. */
uint32_t unc_rar_wide(const uint8_t *p, uint32_t plain, uint32_t n,
                      uint8_t *to, uint32_t cap)
{
    const uint8_t *q = p + plain + 1, *end = p + n;
    uint32_t at = 0, i = 0, high, pair = 0;
    uint8_t bits = 0;
    int left = 0;

    if (q >= end) return 0;
    high = (uint32_t)*q++ << 8;
    while (q < end) {
        uint32_t c = 0, run = 1, add = 0, kind;
        if (left == 0) {
            bits = *q++;
            left = 8;
            if (q == end) break;
        }
        left -= 2;
        kind = (uint32_t)(bits >> left) & 3u;
        c = *q++;
        if (kind == 1) {
            c |= high;
        } else if (kind == 2) {
            if (q == end) break;
            c |= (uint32_t)*q++ << 8;
        } else if (kind == 3) {
            run = (c & 0x7Fu) + 2;
            if (c & 0x80u) {
                if (q == end) break;
                add = 0x100u | *q++;
            }
        }
        for (; run; run--, i++) {
            if (kind == 3) {
                if (i >= plain) return at;
                c = add ? high | ((p[i] + add) & 0xFFu) : p[i];
            }
            if (c >= 0xD800 && c < 0xDC00) { pair = c; continue; }
            if (c >= 0xDC00 && c < 0xE000 && pair)
                c = 0x10000u + ((pair & 0x3FFu) << 10) + (c & 0x3FFu);
            pair = 0;
            at = rar_utf8(to, at, cap, c);
        }
    }
    return at;
}

/* 16-bit characters, low byte first, as UTF-8, up to a zero; `*cut` where
 * `cap` ended it. */
uint32_t unc_rar_utf16(const uint8_t *p, uint32_t n, uint8_t *to, uint32_t cap,
                       int *cut)
{
    uint32_t at = 0, pair = 0;
    *cut = 0;
    for (; n >= 2; n -= 2, p += 2) {
        uint32_t c = unc_get_u16le(p), was = at;
        if (c == 0) break;
        if (c >= 0xD800 && c < 0xDC00) { pair = c; continue; }
        if (c >= 0xDC00 && c < 0xE000 && pair)
            c = 0x10000u + ((pair & 0x3FFu) << 10) + (c & 0x3FFu);
        pair = 0;
        at = rar_utf8(to, at, cap, c);
        if (at == was) { *cut = 1; break; }
    }
    return at;
}

/* RAR 3's finer times, behind a member's name: four bits each for changed,
 * created, read and archived. 8: there; 4: a second more than MS-DOS's two
 * can say; and how many bytes of fraction. All but the first have the MS-DOS
 * time too. */
void unc_rar3_times(const uint8_t *p, uint32_t n, RarMember *e)
{
    uint32_t bits, t, more;
    int i;
    if (n < 2) return;
    bits = unc_get_u16le(p);
    p += 2;
    n -= 2;
    for (i = 0; i < 2; i++) {
        uint32_t b = (bits >> (12 - 4 * i)) & 15u;
        if (!(b & 8)) continue;
        more = (b & 3) + (i ? 4 : 0);
        if (n < more) return;
        t = e->date;
        if (i) {
            t = unc_get_u32le(p);
            t = unc_dos_to_mac(t >> 16, t & 0xFFFFu);
        }
        if (t && (b & 4)) t++;
        if (i == 0) e->date = t;
        else if (e->host == 2) e->made = t;     /* a Unix one has none */
        p += more;
        n -= more;
    }
}

/* ------------------------------------------------------------------ */
/* Passwords                                                           */
/* ------------------------------------------------------------------ */

/* MacRoman from 0x80. Source: generated from Python's mac_roman codec
 * (tests/harness/run_rarmeta.py builds it again and compares). */
static const uint16_t rar_roman[128] = {
    0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1,
    0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8,
    0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3,
    0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC,
    0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF,
    0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
    0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211,
    0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8,
    0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB,
    0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153,
    0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA,
    0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
    0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1,
    0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4,
    0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC,
    0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7
};

/* A password as it was typed, in UTF-8 or MacRoman, made what the archive's
 * program was given: UTF-8 (RAR 5 on), 16-bit characters (3 and 4), a DOS
 * code page's bytes through `dos`, which has them in MacRoman, or a
 * Macintosh's own. ASCII is all of them but for the 16 bits. Its length in
 * `to`, RAR_PASS_MAX bytes. One no such program could take goes as it is. */
uint32_t unc_rar_pass(const uint8_t *pw, uint32_t len, int as,
                      const uint8_t *dos, uint8_t *to)
{
    int utf8 = unc_rar_utf8_is(pw, len);
    uint32_t i = 0, at = 0, k;

    while (i < len) {
        uint32_t c = pw[i++], b = c;
        if (c >= 0x80 && utf8) {
            int more = c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
            c &= 0x3Fu >> more;
            while (more--) c = c << 6 | (pw[i++] & 0x3Fu);
            for (k = 0; k < 128 && rar_roman[k] != c; k++) ;
            b = k < 128 ? 0x80u + k : 0;
        } else if (c >= 0x80) {
            c = rar_roman[c - 0x80];
        }
        if (as == RAR_PASS_UTF8) {
            k = rar_utf8(to, at, UNC_PASSWORD_MAX, c);
            if (k == at) break;
            at = k;
        } else if (as == RAR_PASS_WIDE) {
            if (c >= 0x10000u) {
                c -= 0x10000u;
                if (at + 4 > RAR_PASS_MAX) break;
                to[at++] = (uint8_t)(c >> 10);
                to[at++] = (uint8_t)(0xD8u | c >> 18);
                c = 0xDC00u | (c & 0x3FFu);
            }
            if (at + 2 > RAR_PASS_MAX) break;
            to[at++] = (uint8_t)c;
            to[at++] = (uint8_t)(c >> 8);
        } else {
            if (b >= 0x80 && as == RAR_PASS_DOS) {
                for (k = 0; k < 128 && dos[k] != b; k++) ;
                b = k < 128 ? 0x80u + k : 0;
            }
            if (b == 0) {
                for (at = 0; at < len; at++) to[at] = pw[at];
                break;
            }
            to[at++] = (uint8_t)b;
        }
    }
    return at;
}
