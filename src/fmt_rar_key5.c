/* fmt_rar_key5.c — RAR 5's key: PBKDF2 with HMAC-SHA256.
 *
 * Source: FIPS 180-4 for SHA-256 (sections 4.1.2, 4.2.2, 5.3.3, 6.2.2); RFC
 * 2104 for HMAC, RFC 2898 section 5.2 for PBKDF2 (reference/notes); what RAR
 * takes from them, docs/formats/rar.md, *The ciphers*.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

static const uint32_t sha_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
    0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
    0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
    0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};
static const uint32_t sha_h[8] = {
    0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
    0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
};

#define SHA_ROR(x, n) ((x) >> (n) | (x) << (32 - (n)))

/* A 68000 turns a long by two cycles a bit, so each sum's three turns are
 * nested, 25 and 22 places for 42 and 37; and the eight words keep their
 * places while the round's names go round them. */
#define SHA_ROUND(a, b, c, d, e, f, g, h) \
    t = SHA_ROR(e, 14) ^ e; \
    t = SHA_ROR(t, 5) ^ e; \
    h += SHA_ROR(t, 6) + (g ^ (e & (f ^ g))) + *k++ + *p++; \
    d += h; \
    t = SHA_ROR(a, 9) ^ a; \
    t = SHA_ROR(t, 11) ^ a; \
    h += SHA_ROR(t, 2) + ((a & b) | (c & (a | b)))

/* One block of sixteen words, which are written over. */
static UNC_HOT UNC_NOINLINE void sha_block(uint32_t s[8], uint32_t w[16])
{
    uint32_t a = s[0], b = s[1], c = s[2], d = s[3];
    uint32_t e = s[4], f = s[5], g = s[6], h = s[7], t, u;
    const uint32_t *k = sha_k, *p;
    int i, n;

    for (n = 0; n < 4; n++) {
        if (n)
            for (i = 0; i < 16; i++) {
                t = w[(i + 1) & 15];
                u = w[(i + 14) & 15];
                w[i] += (SHA_ROR(SHA_ROR(t, 11) ^ t, 7) ^ t >> 3) +
                        w[(i + 9) & 15] +
                        (SHA_ROR(SHA_ROR(u, 2) ^ u, 17) ^ u >> 10);
            }
        p = w;
        for (i = 0; i < 2; i++) {
            SHA_ROUND(a, b, c, d, e, f, g, h);
            SHA_ROUND(h, a, b, c, d, e, f, g);
            SHA_ROUND(g, h, a, b, c, d, e, f);
            SHA_ROUND(f, g, h, a, b, c, d, e);
            SHA_ROUND(e, f, g, h, a, b, c, d);
            SHA_ROUND(d, e, f, g, h, a, b, c);
            SHA_ROUND(c, d, e, f, g, h, a, b);
            SHA_ROUND(b, c, d, e, f, g, h, a);
        }
    }
    s[0] += a; s[1] += b; s[2] += c; s[3] += d;
    s[4] += e; s[5] += f; s[6] += g; s[7] += h;
}

/* HMAC's two halves, the key in them. A key over a block is hashed first,
 * which no password is (64 bytes at most). */
typedef struct ShaKey { uint32_t in[8], out[8]; } ShaKey;

static void sha_key(ShaKey *m, const uint8_t *key, uint32_t len)
{
    uint32_t w[16], i, side;
    for (side = 0; side < 2; side++) {
        uint32_t *h = side ? m->out : m->in;
        for (i = 0; i < 16; i++) w[i] = side ? 0x5C5C5C5Cu : 0x36363636u;
        for (i = 0; i < len; i++) w[i >> 2] ^= (uint32_t)key[i] << (24 - 8 * (i & 3));
        for (i = 0; i < 8; i++) h[i] = sha_h[i];
        sha_block(h, w);
    }
}

/* Over `n` bytes (55 at most) already in `w`, high byte first: what comes of
 * it is there too, eight words. */
static void sha_mac(const ShaKey *m, uint32_t w[16], uint32_t n)
{
    uint32_t h[8], i;
    int side;
    for (side = 0; side < 2; side++) {
        const uint32_t *from = side ? m->out : m->in;
        for (i = 0; i < 8; i++) h[i] = from[i];
        w[n >> 2] |= 0x80u << (24 - 8 * (n & 3));
        w[15] = (64 + n) * 8;
        sha_block(h, w);
        for (i = 0; i < 16; i++) w[i] = i < 8 ? h[i] : 0;
        n = 32;
    }
}

int unc_rar5_key(RarAes *a, int slot, const uint8_t *pw, uint32_t len,
                 const RarSeal *seal, UncProgressState *ps)
{
    RarSlot *s = &a->s[slot], *o = &a->s[!slot];
    ShaKey m;
    uint32_t w[16], t[8], i, r, n = (uint32_t)1 << seal->kdf;
    uint8_t key[32], check[8];
    int k, err;

    for (; s; s = s == o ? NULL : o)
        if (s->set == 5 && s->kdf == seal->kdf) {
            for (i = 0; i < 16 && s->salt[i] == seal->salt[i]; i++) ;
            if (i == 16) {
                if (s == o) a->s[slot] = *o;
                return UNC_OK;
            }
        }
    s = &a->s[slot];
    s->set = 0;
    sha_key(&m, pw, len);
    for (i = 0; i < 16; i++) w[i] = 0;
    for (i = 0; i < 4; i++) w[i] = unc_get_u32be(seal->salt + 4 * i);
    w[4] = 1;                           /* PBKDF2's first block, and only */
    sha_mac(&m, w, 20);
    for (i = 0; i < 8; i++) t[i] = w[i];
    /* The key after 2^kdf rounds; sixteen more key the checksums, and
     * sixteen more check the password. */
    for (r = 1; ; r++) {
        if (r == n) {
            for (i = 0; i < 8; i++) unc_put_u32be(key + 4 * i, t[i]);
        } else if (r == n + 16) {
            for (i = 0; i < 8; i++) unc_put_u32be(s->sum + 4 * i, t[i]);
        } else if (r == n + 32) {
            break;
        }
        sha_mac(&m, w, 32);
        for (i = 0; i < 8; i++) t[i] ^= w[i];
        /* Half a second of a Mac Plus. */
        if ((r & 0x1Fu) == 0 && r < n &&
            (err = unc_key_tick(ps, r * 100 >> seal->kdf)) != UNC_OK)
            return err;
    }
    for (k = 0; k < 8; k++)
        check[k] = (uint8_t)((t[k >> 2] ^ t[2 + (k >> 2)] ^ t[4 + (k >> 2)] ^
                              t[6 + (k >> 2)]) >> (24 - 8 * (k & 3)));
    if (seal->how & RAR_CHECKED)
        for (k = 0; k < 8; k++)
            if (check[k] != seal->check[k]) return UNC_ERR_PASSWORD;
    for (k = 0; k < 16; k++) s->salt[k] = seal->salt[k];
    s->kdf = seal->kdf;
    unc_rar_aes_key(a, s, key, 32);
    s->set = 5;
    return UNC_OK;
}

/* A checksum keyed: a hash (32 bytes) by HMAC, a CRC-32, low byte first, by
 * HMAC folded to four bytes. */
void unc_rar5_sum(RarAes *a, int slot, uint8_t *sum, int bytes)
{
    ShaKey m;
    uint32_t w[16];
    int i;
    sha_key(&m, a->s[slot].sum, 32);
    for (i = 0; i < 16; i++) w[i] = 0;
    for (i = 0; i < bytes; i++) w[i >> 2] |= (uint32_t)sum[i] << (24 - 8 * (i & 3));
    sha_mac(&m, w, (uint32_t)bytes);
    for (i = 0; i < bytes; i++) sum[i] = 0;
    for (i = 0; i < 32; i++)
        sum[i % bytes] ^= (uint8_t)(w[i >> 2] >> (24 - 8 * (i & 3)));
}
