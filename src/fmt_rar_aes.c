/* fmt_rar_aes.c — AES backwards, in chained blocks, as RAR 3 (128 bits) and
 * RAR 5 (256) use it. In the image of each one's cipher.
 *
 * Source: FIPS 197 (reference/notes/fips197.pdf): the key expansion, section
 * 5.2; the equivalent inverse cipher, 5.3.5, whose round is four look-ups a
 * column in one table of 256 longs, turned for each row; the S box from its
 * definition, 5.1.1. The tables are made when the first key is.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

static UNC_INLINE uint32_t aes_turn(uint32_t v, int n)
{
    return v << n | v >> ((32 - n) & 31);
}

static uint8_t aes_twice(uint8_t v)
{
    return (uint8_t)(v << 1 ^ (v & 0x80 ? 0x1B : 0));
}

static void aes_tables(RarAes *a)
{
    uint8_t p = 1, q = 1;
    int i;

    /* `p` runs through every value but 0 as powers of 3, `q` through their
     * inverses. */
    a->sub[0] = 0x63;
    a->inv[0x63] = 0;
    do {
        uint8_t s;
        p = (uint8_t)(p ^ aes_twice(p));
        q = (uint8_t)(q ^ q << 1);
        q = (uint8_t)(q ^ q << 2);
        q = (uint8_t)(q ^ q << 4);
        if (q & 0x80) q ^= 0x09;
        s = (uint8_t)(q ^ (q << 1 | q >> 7) ^ (q << 2 | q >> 6) ^
                      (q << 3 | q >> 5) ^ (q << 4 | q >> 4) ^ 0x63);
        a->sub[p] = s;
        a->inv[s] = p;
    } while (p != 1);
    for (i = 0; i < 256; i++) {         /* 14, 9, 13 and 11 times */
        uint8_t x = a->inv[i], x2 = aes_twice(x), x4 = aes_twice(x2);
        uint8_t x8 = aes_twice(x4), x9 = (uint8_t)(x8 ^ x);
        a->mix[i] = (uint32_t)(uint8_t)(x8 ^ x4 ^ x2) << 24 |
                    (uint32_t)x9 << 16 | (uint32_t)(uint8_t)(x9 ^ x4) << 8 |
                    (uint8_t)(x9 ^ x2);
    }
    a->made = 1;
}

void unc_rar_aes_key(RarAes *a, RarSlot *s, const uint8_t *key, int bytes)
{
    int nk = bytes / 4, n, i, k;
    uint8_t rcon = 1;

    if (!a->made) aes_tables(a);
    s->rounds = (uint8_t)(nk + 6);
    n = 4 * (nk + 7);
    for (i = 0; i < nk; i++) s->rk[i] = unc_get_u32be(key + 4 * i);
    for (; i < n; i++) {
        uint32_t t = s->rk[i - 1];
        if (i % nk == 0) t = aes_turn(t, 8);
        if (i % nk == 0 || (nk > 6 && i % nk == 4))
            t = (uint32_t)a->sub[t >> 24] << 24 |
                (uint32_t)a->sub[t >> 16 & 255] << 16 |
                (uint32_t)a->sub[t >> 8 & 255] << 8 | a->sub[t & 255];
        if (i % nk == 0) {
            t ^= (uint32_t)rcon << 24;
            rcon = aes_twice(rcon);
        }
        s->rk[i] = s->rk[i - nk] ^ t;
    }
    /* Every round's key but the first and last through the column mix. */
    for (i = 4; i < n - 4; i++) {
        uint32_t t = s->rk[i], v = 0;
        for (k = 0; k < 4; k++)
            v ^= aes_turn(a->mix[a->sub[t >> (24 - 8 * k) & 255]], (32 - 8 * k) & 31);
        s->rk[i] = v;
    }
}

/* Whole blocks. */
UNC_HOT void unc_rar_aes(RarAes *a, int slot, uint8_t *p, uint32_t n)
{
    RarSlot *s = &a->s[slot];
    const uint32_t *mix = a->mix;

    for (; n >= 16; n -= 16, p += 16) {
        const uint32_t *k = s->rk + 4 * s->rounds;
        uint32_t v[4], t[4];
        int i, r;

        for (i = 0; i < 4; i++) v[i] = unc_get_u32be(p + 4 * i) ^ k[i];
        for (r = s->rounds - 1; r; r--) {
            k -= 4;
            for (i = 0; i < 4; i++) {
                uint32_t x = mix[v[(i + 1) & 3] & 255];
                x = aes_turn(x, 24) ^ mix[v[(i + 2) & 3] >> 8 & 255];
                x = aes_turn(x, 24) ^ mix[v[(i + 3) & 3] >> 16 & 255];
                t[i] = aes_turn(x, 24) ^ mix[v[i] >> 24] ^ k[i];
            }
            for (i = 0; i < 4; i++) v[i] = t[i];
        }
        k -= 4;
        for (i = 0; i < 4; i++) {
            uint32_t x = (uint32_t)a->inv[v[i] >> 24] << 24 |
                         (uint32_t)a->inv[v[(i + 3) & 3] >> 16 & 255] << 16 |
                         (uint32_t)a->inv[v[(i + 2) & 3] >> 8 & 255] << 8 |
                         a->inv[v[(i + 1) & 3] & 255];
            t[i] = x ^ k[i] ^ unc_get_u32be(s->iv + 4 * i);
        }
        for (i = 0; i < 16; i++) s->iv[i] = p[i];
        for (i = 0; i < 4; i++) unc_put_u32be(p + 4 * i, t[i]);
    }
}
