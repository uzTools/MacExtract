/* fmt_rar_blake.c — BLAKE2sp, the checksum of a RAR 5 archive made with -htb:
 * eight BLAKE2s over blocks taken in turn, and a ninth over what they give.
 *
 * Source: RFC 7693 for BLAKE2s (sections 2.5 to 3.3); the tree's parameter
 * block and its last-node flags, *BLAKE2: simpler, smaller, fast as MD5*,
 * sections 2.8 and 2.10. tests/harness/run_rar3.py builds the same hash from
 * Python's hashlib.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

static const uint32_t b2_iv[8] = {
    0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
    0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
};
static const uint8_t b2_order[10][16] = {
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 },
    { 14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3 },
    { 11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4 },
    { 7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8 },
    { 9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13 },
    { 2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9 },
    { 12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11 },
    { 13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10 },
    { 6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5 },
    { 10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0 }
};

#define B2_ROR(x, n) ((x) >> (n) | (x) << (32 - (n)))

static UNC_NOINLINE void b2_mix(uint32_t *v, int a, int b, int c, int d,
                                uint32_t x, uint32_t y)
{
    uint32_t p = v[a], q = v[b], r = v[c], s = v[d];
    p += q + x; s ^= p; s = B2_ROR(s, 16);
    r += s;     q ^= r; q = B2_ROR(q, 12);
    p += q + y; s ^= p; s = B2_ROR(s, 8);
    r += s;     q ^= r; q = B2_ROR(q, 7);
    v[a] = p; v[b] = q; v[c] = r; v[d] = s;
}

/* `last`: 1 a node's last block, 2 in the last node of its row too. */
static UNC_NOINLINE void b2_block(uint32_t h[8], const uint8_t *p, uint32_t n, int last)
{
    uint32_t v[16], m[16];
    int i, r;
    for (i = 0; i < 16; i++) m[i] = unc_get_u32le(p + 4 * i);
    for (i = 0; i < 8; i++) { v[i] = h[i]; v[8 + i] = b2_iv[i]; }
    v[12] ^= n;                 /* a file is under 4 GB */
    if (last) v[14] = ~v[14];
    if (last > 1) v[15] = ~v[15];
    for (r = 0; r < 10; r++) {
        const uint8_t *o = b2_order[r];
        for (i = 0; i < 4; i++)
            b2_mix(v, i, 4 + i, 8 + i, 12 + i, m[o[2 * i]], m[o[2 * i + 1]]);
        for (i = 0; i < 4; i++)
            b2_mix(v, i, 4 + ((i + 1) & 3), 8 + ((i + 2) & 3), 12 + ((i + 3) & 3),
                   m[o[8 + 2 * i]], m[o[9 + 2 * i]]);
    }
    for (i = 0; i < 8; i++) h[i] ^= v[i] ^ v[8 + i];
}

void unc_rar_blake_init(RarBlake *b)
{
    int i, k;
    for (k = 0; k < 9; k++) {
        for (i = 0; i < 8; i++) b->h[k][i] = b2_iv[i];
        /* 32 bytes out, eight leaves, two rows; which leaf; which row. */
        b->h[k][0] ^= 0x02080020u;
        if (k < 8) b->h[k][2] ^= (uint32_t)k;
        b->h[k][3] ^= k < 8 ? 0x20000000u : 0x20010000u;
        b->n[k] = 0;
        if (k < 8) b->have[k] = 0;
    }
    b->leaf = 0;
}

void unc_rar_blake_add(RarBlake *b, const uint8_t *p, uint32_t n)
{
    while (n) {
        int k = b->leaf;
        /* A full block waits until there is another: the last is marked. */
        if (b->have[k] == 64) {
            b->n[k] += 64;
            b2_block(b->h[k], b->buf[k], b->n[k], 0);
            b->have[k] = 0;
        }
        while (n && b->have[k] < 64) {
            b->buf[k][b->have[k]++] = *p++;
            n--;
        }
        if (b->have[k] == 64) b->leaf = (uint8_t)((k + 1) & 7);
    }
}

void unc_rar_blake_end(RarBlake *b, uint8_t out[32])
{
    int i, k;
    for (k = 0; k < 8; k++) {
        for (i = b->have[k]; i < 64; i++) b->buf[k][i] = 0;
        b2_block(b->h[k], b->buf[k], b->n[k] + b->have[k], k == 7 ? 2 : 1);
    }
    for (k = 0; k < 4; k++) {   /* the root's four blocks, two leaves each */
        uint8_t *q = b->buf[0];
        for (i = 0; i < 16; i++) {
            uint32_t v = b->h[2 * k + (i >> 3)][i & 7];
            q[4 * i] = (uint8_t)v; q[4 * i + 1] = (uint8_t)(v >> 8);
            q[4 * i + 2] = (uint8_t)(v >> 16); q[4 * i + 3] = (uint8_t)(v >> 24);
        }
        b2_block(b->h[8], q, 64u * (uint32_t)(k + 1), k == 3 ? 2 : 0);
    }
    for (i = 0; i < 32; i++) out[i] = (uint8_t)(b->h[8][i >> 2] >> (8 * (i & 3)));
}
