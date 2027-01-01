/* unc_crypt_ses.c — zip's "strong encryption" (general purpose bit 6), with a
 * password and AES-128, 192 or 256.
 *
 * Source: reference/notes/zip_appnote.txt, 7.2: the decryption header an
 * entry's data begins with (7.2.4), and the order of the steps (7.2.5). What
 * it leaves out is from reference/notes/7zip_ZipStrong.cpp, read and not
 * copied: DeriveKey (also libarchive's crypt_derive_key_sha1,
 * reference/notes/libarchive_read_support_format_zip.c), the padding of the
 * random data, which is not hashed, and an absent IV counting for 12 bytes
 * where it is hashed. The cipher is FIPS 197's, src/fmt_rar_aes.c.
 *
 * Another algorithm, or a certificate, is UNC_ERR_ENCRYPTED.
 *
 * Harness: tools/run_crypt.py, against 7-Zip.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

static uint32_t rotl32(uint32_t v, int n) { return v << n | v >> (32 - n); }
#include "unc_sha1.h"

/* A SHA-1's 20 bytes made the 32 a key is cut from: the hash over 64 bytes
 * of 0x36 with them XORed in, then of 0x5C. */
static void ses_key(UncSha1 *s, uint8_t key[40])
{
    uint8_t d[20], b[64];
    int k, i;

    sha1_final(s, d);
    for (k = 0; k < 2; k++) {
        for (i = 0; i < 64; i++)
            b[i] = (uint8_t)((k ? 0x5C : 0x36) ^ (i < 20 ? d[i] : 0));
        sha1_init(s);
        sha1_update(s, b, 64);
        sha1_final(s, key + 20 * k);
    }
}

static void ses_start(RarAes *a, const uint8_t *key, int bytes,
                      const uint8_t iv[16])
{
    int i;
    unc_rar_aes_key(a, &a->s[0], key, bytes);
    for (i = 0; i < 16; i++) a->s[0].iv[i] = iv[i];
}

/* The header, already read whole into `h`, `n` bytes from its Format on. */
static int ses_header(RarAes *a, uint8_t *h, uint32_t n, const uint8_t iv[16],
                      uint32_t ivlen, const uint8_t *pw, uint32_t pwlen)
{
    uint8_t key[40], *v;
    uint32_t alg = unc_get_u16le(h + 2), flags = unc_get_u16le(h + 6);
    uint32_t rd = unc_get_u16le(h + 8), vs, i;
    int bytes;
    UncSha1 s;

    if (unc_get_u16le(h) != 3 || alg < 0x660E || alg > 0x6610 ||
        !(flags & 1) || (flags & 0x4002))
        return UNC_ERR_ENCRYPTED;
    alg -= 0x660E;
    bytes = (int)(16 + 8 * alg);
    if (unc_get_u16le(h + 4) != 128 + 64 * alg) return UNC_ERR_ENCRYPTED;
    if (rd < 16 || (rd & 15) || rd + 16 > n) return UNC_ERR_CORRUPT;
    if (unc_get_u32le(h + 10 + rd)) return UNC_ERR_ENCRYPTED;
    vs = unc_get_u16le(h + 14 + rd);
    if (vs < 16 || (vs & 15) || vs != n - rd - 16) return UNC_ERR_CORRUPT;

    /* The random data, under the password's key; its last block is padding. */
    sha1_init(&s);
    sha1_update(&s, pw, pwlen);
    ses_key(&s, key);
    ses_start(a, key, bytes, iv);
    unc_rar_aes(a, 0, h + 10, rd);
    rd -= 16;
    for (i = 0; i < 16; i++)
        if (h[10 + rd + i] != 16) return UNC_ERR_PASSWORD;

    /* The entry's own key, whose stream begins with the check. */
    sha1_init(&s);
    sha1_update(&s, iv, ivlen);
    sha1_update(&s, h + 10, rd);
    ses_key(&s, key);
    ses_start(a, key, bytes, iv);
    v = h + n - vs;
    unc_rar_aes(a, 0, v, vs);
    return ~unc_crc32(UNC_CRC32_INIT, v, (int32_t)(vs - 4)) ==
           unc_get_u32le(v + vs - 4) ? UNC_OK : UNC_ERR_PASSWORD;
}

int unc_crypt_ses(UncCrypt *cr, UncAlloc *al, UncIO *io, const uint8_t *pw,
                  uint32_t pwlen, uint32_t crc, uint32_t usize,
                  uint32_t csize, uint32_t *used)
{
    uint8_t iv[16], b[4], *h;
    uint32_t ivlen, n;
    int i, err;
    RarAes *a;

    unc_crypt_clear(cr, UNC_CRYPT_SES, 16);
    if (csize < 6 || unc_read_full(io, b, 2) != UNC_OK) return UNC_ERR_CORRUPT;
    ivlen = unc_get_u16le(b);
    for (i = 0; i < 16; i++) iv[i] = 0;
    if (ivlen == 16) {
        if (unc_read_full(io, iv, 16) != UNC_OK) return UNC_ERR_CORRUPT;
    } else if (ivlen) {
        return UNC_ERR_ENCRYPTED;       /* another algorithm's block */
    } else {                            /* the CRC-32 and a 64-bit size */
        for (i = 0; i < 4; i++) {
            iv[i] = (uint8_t)(crc >> (8 * i));
            iv[4 + i] = (uint8_t)(usize >> (8 * i));
        }
    }
    if (unc_read_full(io, b, 4) != UNC_OK) return UNC_ERR_CORRUPT;
    n = unc_get_u32le(b);
    if (n < 16 || n > 0x40000u || csize < 6 + ivlen ||
        n > csize - 6 - ivlen || ((csize - 6 - ivlen - n) & 15))
        return UNC_ERR_CORRUPT;
    *used = 6 + ivlen + n;

    if (!cr->tab) {
        cr->tab = (uint32_t *)unc_alloc(al, (uint32_t)sizeof *a);
        if (!cr->tab) return UNC_ERR_MEM;
        ((RarAes *)cr->tab)->made = 0;
    }
    a = (RarAes *)cr->tab;
    h = (uint8_t *)unc_alloc(al, n);
    if (!h) return UNC_ERR_MEM;
    err = unc_read_full(io, h, (int32_t)n) != UNC_OK ? UNC_ERR_CORRUPT
        : ses_header(a, h, n, iv, ivlen ? 16 : 12, pw, pwlen);
    unc_free(al, h);
    return err;
}

/* The entry's data, whole blocks (UncCrypt, blocksize). */
void unc_crypt_ses_run(UncCrypt *cr, uint8_t *buf, uint32_t len)
{
    unc_rar_aes((RarAes *)cr->tab, 0, buf, len & ~15u);
}
