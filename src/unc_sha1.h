/* unc_sha1.h — SHA-1, for the two images that hash with it: WinZip's AES
 * (unc_crypt.c) and RAR 3's (fmt_rar_key3.c). Static functions, so that each
 * image has its own.
 *
 * Source: RFC 3174 sections 5 and 6.1 (reference/notes/rfc3174.txt).
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_SHA1_H
#define UNC_SHA1_H

static void sha1_block(uint32_t h[5], const uint8_t *p)
{
    uint32_t w[80], a, b, c, d, e;
    int i;

    for (i = 0; i < 16; i++) w[i] = unc_get_u32be(p + 4 * i);
    for (i = 16; i < 80; i++)
        w[i] = rotl32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);

    a = h[0]; b = h[1]; c = h[2]; d = h[3]; e = h[4];
    for (i = 0; i < 80; i++) {
        uint32_t f, k, t;
        if (i < 20)      { f = (b & c) | (~b & d);           k = 0x5a827999u; }
        else if (i < 40) { f = b ^ c ^ d;                    k = 0x6ed9eba1u; }
        else if (i < 60) { f = (b & c) | (b & d) | (c & d);  k = 0x8f1bbcdcu; }
        else             { f = b ^ c ^ d;                    k = 0xca62c1d6u; }
        t = rotl32(a, 5) + f + e + k + w[i];
        e = d; d = c; c = rotl32(b, 30); b = a; a = t;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
}

static void sha1_init(UncSha1 *s)
{
    s->h[0] = 0x67452301u; s->h[1] = 0xefcdab89u; s->h[2] = 0x98badcfeu;
    s->h[3] = 0x10325476u; s->h[4] = 0xc3d2e1f0u;
    s->len = 0;
    s->have = 0;
}

static void sha1_update(UncSha1 *s, const uint8_t *p, uint32_t n)
{
    s->len += n;
    while (n > 0) {
        uint32_t k = 64 - s->have;
        uint32_t i;
        if (k > n) k = n;
        for (i = 0; i < k; i++) s->buf[s->have + i] = p[i];
        s->have += k;
        p += k;
        n -= k;
        if (s->have == 64) { sha1_block(s->h, s->buf); s->have = 0; }
    }
}

static void sha1_final(UncSha1 *s, uint8_t out[20])
{
    uint32_t bits = s->len << 3, hi = s->len >> 29;
    uint8_t pad = 0x80;
    int i;
    sha1_update(s, &pad, 1);
    pad = 0;
    while (s->have != 56) sha1_update(s, &pad, 1);
    /* The length field is 64 bits; a fork is under 2 GB, so the top
     * three bits are all that can be set above 32. */
    { uint8_t l[8];
      l[0] = 0; l[1] = 0; l[2] = 0; l[3] = (uint8_t)hi;
      unc_put_u32be(l + 4, bits);
      sha1_update(s, l, 8); }
    for (i = 0; i < 5; i++) unc_put_u32be(out + 4 * i, s->h[i]);
}

#endif
