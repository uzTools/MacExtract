/* fmt_rar_key3.c — RAR 3 and 4's key: SHA-1 over the password 262,144 times.
 *
 * Written from docs/formats/rar.md, *The ciphers*.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

static uint32_t rotl32(uint32_t v, int n) { return v << n | v >> (32 - n); }
#include "unc_sha1.h"

/* A block RAR hashed out of the middle of a long run came back changed: the
 * last sixteen words of the schedule, low byte first. The next time round it
 * is that which is hashed. So from the 29th character of a password on. */
static void key3_spoil(uint8_t *p)
{
    uint32_t w[16], t;
    int i;
    for (i = 0; i < 16; i++) w[i] = unc_get_u32be(p + 4 * i);
    for (i = 16; i < 80; i++) {
        t = w[(i - 3) & 15] ^ w[(i - 8) & 15] ^ w[(i - 14) & 15] ^ w[i & 15];
        w[i & 15] = rotl32(t, 1);
    }
    for (i = 0; i < 64; i++) p[i] = (uint8_t)(w[i >> 2] >> (8 * (i & 3)));
}

int unc_rar3_key(RarAes *a, int slot, const uint8_t *pw, uint32_t len,
                 const RarSeal *seal, int salted, UncProgressState *ps)
{
    RarSlot *s = &a->s[slot], *o = &a->s[!slot];
    uint8_t text[2 * UNC_PASSWORD_MAX + 11], sum[20], key[16];
    UncSha1 h, t;
    uint32_t n = 0, i;
    int k, err;

    for (; s; s = s == o ? NULL : o)    /* one of them may be it */
        if (s->set == 1 + salted) {
            for (i = 0; i < 16 && s->salt[i] == seal->salt[i]; i++) ;
            if (i == 16 || !salted) {
                if (s == o) a->s[slot] = *o;
                return UNC_OK;
            }
        }
    s = &a->s[slot];
    for (i = 0; i < len; i++) {         /* as 16-bit characters */
        text[n++] = pw[i];
        text[n++] = 0;
    }
    if (salted) for (i = 0; i < 8; i++) text[n++] = seal->salt[i];
    sha1_init(&h);
    for (i = 0; i < 0x40000u; i++) {
        uint32_t at = 64 - h.have, m = n + 3;
        text[n] = (uint8_t)i;           /* the count goes with the text */
        text[n + 1] = (uint8_t)(i >> 8);
        text[n + 2] = (uint8_t)(i >> 16);
        if (m < at) {                   /* two times in three, and no call */
            uint8_t *d = h.buf + h.have;
            const uint8_t *p = text;
            h.have += m;
            h.len += m;
            do *d++ = *p++; while (--m);
        } else if (n <= at) {
            sha1_update(&h, text, m);
        } else {
            sha1_update(&h, text, at);
            for (; n - at >= 64; at += 64) {
                sha1_update(&h, text + at, 64);
                key3_spoil(text + at);
            }
            sha1_update(&h, text + at, m - at);
        }
        if ((i & 0x3FFFu) == 0) {
            t = h;
            sha1_final(&t, sum);
            s->iv0[i >> 14] = sum[19];
        }
        /* Half a second of a Mac Plus. */
        if ((i & 0xFFu) == 0 && (err = unc_key_tick(ps, i * 100 >> 18)) != UNC_OK) {
            s->set = 0;
            return err;
        }
    }
    sha1_final(&h, sum);
    for (k = 0; k < 16; k++) key[k] = sum[k ^ 3];
    for (k = 0; k < 16; k++) s->salt[k] = seal->salt[k];
    unc_rar_aes_key(a, s, key, 16);
    s->set = (uint8_t)(1 + salted);
    return UNC_OK;
}
