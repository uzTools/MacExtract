/* fmt_rar_crypt.c — RAR's three ciphers: 1.3's (and 1.4's), 1.5's, 2.0's.
 *
 * Written from docs/formats/rar.md, *The ciphers*.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

/* 2.0's table before a password has stirred it. */
static const uint8_t rar_sub[256] = {
    215,  19, 149,  35,  73, 197, 192, 205, 249,  28,  16, 119,  48, 221,   2,  42,
    232,   1, 177, 233,  14,  88, 219,  25, 223, 195, 244,  90,  87, 239, 153, 137,
    255, 199, 147,  70,  92,  66, 246,  13, 216,  40,  62,  29, 217, 230,  86,   6,
     71,  24, 171, 196, 101, 113, 218, 123,  93,  91, 163, 178, 202,  67,  44, 235,
    107, 250,  75, 234,  49, 167, 125, 211,  83, 114, 157, 144,  32, 193, 143,  36,
    158, 124, 247, 187,  89, 214, 141,  47, 121, 228,  61, 130, 213, 194, 174, 251,
     97, 110,  54, 229, 115,  57, 152,  94, 105, 243, 212,  55, 209, 245,  63,  11,
    164, 200,  31, 156,  81, 176, 227,  21,  76,  99, 139, 188, 127,  17, 248,  51,
    207, 120, 189, 210,   8, 226,  41,  72, 183, 203, 135, 165, 166,  60,  98,   7,
    122,  38, 155, 170,  69, 172, 252, 238,  39, 134,  59, 128, 236,  27, 240,  80,
    131,   3,  85, 206, 145,  79, 154, 142, 159, 220, 201, 133,  74,  64,  20, 129,
    224, 185, 138, 103, 173, 182,  43,  34, 254,  82, 198, 151, 231, 180,  58,  10,
    118,  26, 102,  12,  50, 132,  22, 191, 136, 111, 162, 179,  45,   4, 148, 108,
    161,  56,  78, 126, 242, 222,  15, 175, 146,  23,  33, 241, 181, 190,  77, 225,
      0,  46, 169, 186,  68,  95, 237,  65,  53, 208, 253, 168,   9,  18, 100,  52,
    116, 184, 160,  96, 109,  37,  30, 106, 140, 104, 150,   5, 204, 117, 112,  84
};

#define ROL32(x, n) ((uint32_t)(x) << (n) | (uint32_t)(x) >> (32 - (n)))

static uint32_t rar_sbox(const uint8_t *t, uint32_t v)
{
    return (uint32_t)t[v >> 24] << 24 | (uint32_t)t[(v >> 16) & 255u] << 16 |
           (uint32_t)t[(v >> 8) & 255u] << 8 | t[v & 255u];
}

static void rar_put32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* One block of 16, `up` for the key's own schedule and down for data. The
 * key then takes in the ciphertext. */
static void rar_block(RarKey *k, uint8_t *b, int up)
{
    uint32_t v[4], x, y;
    uint8_t in[16];
    int i;

    for (i = 0; i < 16; i++) in[i] = b[i];
    for (i = 0; i < 4; i++) v[i] = unc_get_u32le(b + 4 * i) ^ k->k[i];
    for (i = 0; i < 32; i++) {
        uint32_t key = k->k[(up ? i : 31 - i) & 3];
        x = v[0] ^ rar_sbox(k->sub, (v[2] + ROL32(v[3], 11)) ^ key);
        y = v[1] ^ rar_sbox(k->sub, (v[3] ^ ROL32(v[2], 17)) + key);
        v[0] = v[2];
        v[1] = v[3];
        v[2] = x;
        v[3] = y;
    }
    for (i = 0; i < 4; i++) rar_put32le(b + 4 * i, v[(i + 2) & 3] ^ k->k[i]);
    for (i = 0; i < 16; i++) k->k[i & 3] ^= k->tab[up ? b[i] : in[i]];
}

void unc_rar_key(RarKey *k, int kind, const uint8_t *pw, uint32_t len)
{
    static const uint32_t start[4] = { 0xD3A3B879u, 0x3F6D12F7u,
                                       0x7515A235u, 0xA4E7F123u };
    uint8_t buf[UNC_PASSWORD_MAX + 16];
    uint32_t i, j, a = 0, b = 0, c = 0;

    k->kind = (uint8_t)kind;
    /* A CRC-32 table is what the sum makes of each byte alone. */
    for (i = 0; i < 256; i++) {
        uint8_t one = (uint8_t)i;
        k->tab[i] = unc_crc32(0, &one, 1);
    }
    if (kind == 13) {
        for (i = 0; i < len; i++) {
            a = (a + pw[i]) & 255u;
            b ^= pw[i];
            c = (c + pw[i]) & 255u;
            c = ((c << 1) | (c >> 7)) & 255u;
        }
        k->k0[0] = a;
        k->k0[1] = b;
        k->k0[2] = c;
        return;
    }
    if (kind == 15) {
        a = unc_crc32(UNC_CRC32_INIT, pw, (int32_t)len);
        for (i = 0; i < len; i++) {
            b ^= pw[i] ^ k->tab[pw[i]];
            c += pw[i] + (k->tab[pw[i]] >> 16);
        }
        k->k0[0] = a & 0xFFFFu;
        k->k0[1] = a >> 16;
        k->k0[2] = b & 0xFFFFu;
        k->k0[3] = c & 0xFFFFu;
        return;
    }
    if (len > UNC_PASSWORD_MAX) len = UNC_PASSWORD_MAX;
    for (i = 0; i < sizeof buf; i++) buf[i] = i < len ? pw[i] : 0;
    for (i = 0; i < 256; i++) k->sub[i] = rar_sub[i];
    for (i = 0; i < 4; i++) k->k[i] = start[i];
    for (j = 0; j < 256; j++)
        for (i = 0; i < len; i += 2) {
            uint32_t p = k->tab[(buf[i] - j) & 255u] & 255u;
            uint32_t q = k->tab[(buf[i + 1] + j) & 255u] & 255u, n = 1;
            for (; p != q; p = (p + 1) & 255u, n++) {
                uint8_t *z = &k->sub[(p + i + n) & 255u], t = k->sub[p];
                k->sub[p] = *z;
                *z = t;
            }
        }
    for (i = 0; i < len; i += 16) rar_block(k, buf + i, 1);
    for (i = 0; i < 4; i++) k->k0[i] = k->k[i];
}

/* Every member starts from the password again. */
void unc_rar_key_member(RarKey *k)
{
    int i;
    for (i = 0; i < 4; i++) k->k[i] = k->k0[i];
}

/* In place, on from the last call's bytes. 2.0's is a block cipher: `n` is
 * a multiple of 16 but at a stream's end, whose odd bytes are left. */
void unc_rar_decrypt(RarKey *k, uint8_t *p, uint32_t n)
{
    if (k->kind == 13) {
        uint8_t a = (uint8_t)k->k[0], b = (uint8_t)k->k[1], c = (uint8_t)k->k[2];
        while (n--) {
            b = (uint8_t)(b + c);
            a = (uint8_t)(a + b);
            *p = (uint8_t)(*p - a);
            p++;
        }
        k->k[0] = a;
        k->k[1] = b;
    } else if (k->kind == 15) {
        uint16_t a = (uint16_t)k->k[0], b = (uint16_t)k->k[1];
        uint16_t c = (uint16_t)k->k[2], d = (uint16_t)k->k[3];
        while (n--) {
            uint32_t t;
            a = (uint16_t)(a + 0x1234u);
            t = k->tab[(a >> 1) & 255u];
            b = (uint16_t)(b ^ t);
            c = (uint16_t)(c - (t >> 16));
            a ^= c;
            d = (uint16_t)((uint16_t)(d >> 1 | d << 15) ^ b);
            d = (uint16_t)(d >> 1 | d << 15);
            a ^= d;
            *p++ ^= (uint8_t)(a >> 8);
        }
        k->k[0] = a;
        k->k[1] = b;
        k->k[2] = c;
        k->k[3] = d;
    } else {
        for (; n >= 16; n -= 16, p += 16) rar_block(k, p, 0);
    }
}
