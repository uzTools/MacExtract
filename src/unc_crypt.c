/*
 * unc_crypt.c — the ciphers the encrypting formats use, and the layer
 * that puts one underneath a decoder.
 *
 * Eight schemes across the six formats that can encrypt an entry:
 *
 *   ARC          a plain repeating XOR of the password over the
 *                compressed bytes, ARC 5.21q's own codebuf().
 *   PackIt PMa5  an XOR too, but the key is the password run through
 *                DES's PC-1 permutation, which yields 56 bits — so the
 *                keystream is SEVEN bytes, cycled, and restarted at
 *                every entry.
 *   PackIt PMa6  DES in ECB, decrypting eight bytes at a time. Both of
 *                PackIt's are the application's own, read out of and
 *                then RUN out of Packit III 1.3's `CODE` 1 and `CODE`
 *                256 (tools/derive_pitcrypt.py; DECISIONS.md
 *                2026-10-05), which is also where the key being the
 *                zero-padded first eight characters comes from
 *                (@0x0bda, @0x0c1e) and which direction of DES decodes
 *                (@0x3390 writes with the ascending rounds, so reading
 *                is the descending ones). Nine tables in `CODE` 256,
 *                and every one of them is FIPS 46-3's to the word.
 *   StuffIt      a two-stage thing: standard DES with no IP/FP and its
 *   classic      own key schedule ("StuffItDES") derives a per-file key
 *                from the password, the archive's 'MKey' resource and a
 *                per-entry key stored after the fork; the fork itself is
 *                then decrypted by an eight-byte feedback XOR built from
 *                that key.
 *   StuffIt 5    RC4, keyed by MD5(password) truncated to five bytes
 *                followed by the entry's own five key bytes.
 *   zip          PKWARE's stream cipher, three CRC-32-driven keys
 *                updated from each plaintext byte.
 *   zip, AES     WinZip's: PBKDF2-HMAC-SHA1 over a salt in the entry,
 *                AES in counter mode (which encrypts to decrypt, so
 *                only the forward cipher is here), and ten bytes of
 *                HMAC-SHA1 over the ciphertext, which is the only
 *                check an AE-2 entry carries.
 *   Compact Pro  a 64-bit CRC register, seeded 0x0123456789ABCDEF,
 *                folded over the password and then over each PLAINTEXT
 *                byte; the keystream is the register's second byte.
 *                No reference implementation of this exists and no
 *                description has ever been published — The
 *                Unarchiver's own format notes say "the algorithm for
 *                this is unknown". It was read out of Compact Pro
 *                1.51's `CODE` 3: the key at 0x1892, the table at
 *                0x408e, the seed at 0x40fe, the encrypt loop at
 *                0x1152 and the decrypt loop at 0x1f08 — and then
 *                graded by that application, both ways (FORMATS.md,
 *                *Compact Pro's cipher*). The eight-byte preamble an
 *                encrypted entry opens with is fmt_cpt.c's business,
 *                not this file's. DECISIONS.md 2026-08-23.
 *
 * Sources: FIPS 46-3 for DES itself, which is now the whole of both DES
 * ciphers here — StuffIt's variant is that round function and no other
 * (see *StuffItDES* below); StuffIt Engine 3.5.2's own code for StuffIt
 * classic's key schedule and key derivation since 2026-11-09, read out
 * of and run from its `CCOD` -2013 and -2045
 * (docs/formats/stuffit-des-key.md, tools/sitdes/). StuffIt 5's key and
 * hash, and ARC's garble, left XADMaster on 2026-11-09: the first for
 * the archives Aladdin's own writers encrypted, the second for ARC
 * 5.21q's own source and output (both below). Both PackIt handles left
 * on 2026-10-05 for the application itself. The other four left on 2026-09-23 for the documents
 * that state what they do: RFC 3174, RFC 2104 and RFC 2898 for SHA-1,
 * HMAC and PBKDF2, reference/notes/winzip_aes.txt for AE-1/AE-2's
 * parameters, zip_appnote.txt section 6.1 for the traditional zip
 * cipher, and arcfour_draft.txt for RC4's schedule. AES followed on
 * 2026-09-26, to FIPS 197 itself (reference/notes/fips197.pdf).
 * The TABLES in src/crypt_tables.h are nobody's
 * implementation since 2026-09-23: standard DES's are FIPS 46-3's own
 * (reference/notes/fips46-3.pdf), MD5's are RFC 1321's
 * (reference/notes/rfc1321.txt), and the AES S box is built from the
 * definition in FIPS 197 section 5.1.1. They are precomputed because
 * this engine may not have global mutable state. See NOTICE.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"
#include "crypt_tables.h"

/* WHICH CIPHERS THIS COMPILE HOLDS. Every build but the Macintosh's cipher
 * images holds all six groups: the CLI, the unit tests and the resident
 * control. An image (tools/overlay/ovl_crypt*.c) defines UNC_CRYPT_GROUPS to
 * the groups it carries before it includes this file, so that the two
 * functions that name every cipher, unc_crypt_apply and crypt_build, name
 * only what the image keeps; every other function is dropped by the link
 * when nothing in the image reaches it (-ffunction-sections,
 * --gc-sections). The groups are the images' (src/unc_images.h): the XOR
 * ones, with the password and the table's release, in CRYPT itself; DES;
 * RC4 with MD5; Compact Pro's; zip's; WinZip's AES with SHA-1 and PBKDF2. */
#define UNC_CG_XOR 0x01     /* ARC's, PackIt PMa5's: image CRYPT */
#define UNC_CG_DES 0x02     /* StuffIt classic's three, PackIt PMa6's */
#define UNC_CG_RC4 0x04     /* StuffIt 5's, Private File's, with MD5 */
#define UNC_CG_CPT 0x08     /* Compact Pro's */
#define UNC_CG_ZIP 0x10     /* zip's traditional cipher */
#define UNC_CG_AES 0x20     /* WinZip's AES */
#ifndef UNC_CRYPT_GROUPS
#define UNC_CRYPT_GROUPS 0x3f
#endif

/* ------------------------------------------------------------------ */
/* Standard DES (PackIt PMa6, and nothing else)                        */
/*                                                                    */
/* Bit numbering is DES's own: bit 1 is the most significant bit of    */
/* the first byte. The S boxes come merged with the P permutation, so  */
/* a round is eight lookups; the two outer permutations are done bit   */
/* by bit, which costs 128 steps a block and is why this is not the    */
/* cipher anything large is encrypted with. PMa6 archives are floppy   */
/* sized and rare.                                                    */
/* ------------------------------------------------------------------ */

static uint32_t rotl32(uint32_t v, int n)
{
    return n == 0 ? v : ((v << n) | (v >> (32 - n)));
}

static uint32_t rotr32(uint32_t v, int n)
{
    return n == 0 ? v : ((v >> n) | (v << (32 - n)));
}

/* Bit `n` (1-based) of an 8-byte block. */
static uint32_t bit_at(const uint8_t *b, int n)
{
    return (uint32_t)((b[(n - 1) >> 3] >> (7 - ((n - 1) & 7))) & 1);
}

/* ------------------------------------------------------------------ */
/* The tables a round reads, built when a key is set                   */
/*                                                                    */
/* DES reads the S boxes merged with P as eight 64-entry words, and     */
/* Compact Pro's cipher reads a 256-entry table of 64-bit CRC steps.    */
/* That is 2 KB each, and as const data it sat in the A5 world — which  */
/* costs the engine its budget one for one, on every extraction, for   */
/* entries the corpus does not have one of. So they are built HERE,    */
/* into a 2 KB heap block that lives as long as the entry's other      */
/* buffers, from the 512 B of S boxes and 32 B of inverted P that      */
/* crypt_tables.h keeps.                                              */
/*                                                                    */
/* There is ONE DES table, not two. Until 2026-09-19 StuffItDES had a  */
/* second one in a different bit order; tools/fit_sitdes.py shows that */
/* order is a relabelling rather than a cipher, so the variant reads   */
/* this table (see *StuffItDES* below). DECISIONS.md 2026-09-19.       */
/* ------------------------------------------------------------------ */

#define UNC_CRYPT_TAB_WORDS 512u

enum { CRYPT_TAB_NONE = 0, CRYPT_TAB_DES, CRYPT_TAB_CRC64 };

static uint32_t des_sp_entry(int box, int v)
{
    int row = ((v & 0x20) >> 4) | (v & 1);
    int col = (v >> 1) & 0xF;
    int out = unc_des_s[box * 64 + row * 16 + col];
    uint32_t w = 0;
    int b;

    for (b = 0; b < 4; b++) {
        if (out & (8 >> b)) {
            int dest = unc_des_pinv[box * 4 + b];        /* 1..32 */
            w |= 1u << (32 - dest);
        }
    }
    return w;
}

static void crypt_build(uint32_t *tab, int kind)
{
    int i, j;

#if UNC_CRYPT_GROUPS & UNC_CG_CPT
    if (kind == CRYPT_TAB_CRC64) {
        /* Compact Pro 1.51 `CODE` 3 @0x408e, as an algorithm: eight
         * reflected steps of a 64-bit CRC with 0xEDB88320 in both
         * halves, in two 32-bit registers (68000 discipline). */
        for (i = 0; i < 256; i++) {
            uint32_t hi = 0, lo = 0, v = (uint32_t)i;
            for (j = 0; j < 8; j++) {
                uint32_t fb = (lo ^ v) & 1u;
                lo = (lo >> 1) | ((hi & 1u) << 31);
                hi >>= 1;
                if (fb) { hi ^= 0xEDB88320u; lo ^= 0xEDB88320u; }
                v >>= 1;
            }
            tab[2 * i] = hi;
            tab[2 * i + 1] = lo;
        }
        return;
    }
#endif
#if UNC_CRYPT_GROUPS & UNC_CG_DES
    for (i = 0; i < 8; i++)
        for (j = 0; j < 64; j++)
            tab[i * 64 + j] = des_sp_entry(i, j);
#endif
}

/* Make sure cr->tab holds `kind`, allocating it on first use. */
static int crypt_table(UncCrypt *cr, UncAlloc *al, int kind)
{
    if (!cr->tab) {
        cr->tab = (uint32_t *)unc_alloc(al, UNC_CRYPT_TAB_WORDS * 4u);
        if (!cr->tab) return UNC_ERR_MEM;
        cr->tabkind = CRYPT_TAB_NONE;
    }
    if (cr->tabkind != kind) {
        crypt_build(cr->tab, kind);
        cr->tabkind = kind;
    }
    return UNC_OK;
}

void unc_crypt_free(UncCrypt *cr, UncAlloc *al)
{
    unc_free(al, cr->tab);
    cr->tab = NULL;
    cr->tabkind = CRYPT_TAB_NONE;
}

static void des_setkey(uint8_t ks[16][8], const uint8_t key[8])
{
    uint32_t c = 0, d = 0;
    int i, r, j;

    for (i = 0; i < 28; i++) {
        c = (c << 1) | bit_at(key, unc_des_pc1c[i]);
        d = (d << 1) | bit_at(key, unc_des_pc1d[i]);
    }
    for (r = 0; r < 16; r++) {
        int s = unc_des_shifts[r];
        c = ((c << s) | (c >> (28 - s))) & 0x0FFFFFFFu;
        d = ((d << s) | (d >> (28 - s))) & 0x0FFFFFFFu;
        for (j = 0; j < 8; j++) ks[r][j] = 0;
        for (j = 0; j < 48; j++) {
            int b = unc_des_pc2[j];
            uint32_t v = b <= 28 ? (c >> (28 - b)) & 1 : (d >> (56 - b)) & 1;
            ks[r][j / 6] = (uint8_t)(((uint32_t)ks[r][j / 6] << 1) | v);
        }
    }
}

/* The sixteen rounds, and nothing else: standard DES is this between IP
 * and FP, StuffItDES is this alone. On return `*lp` is L16 and `*rp` is
 * R16, so the preoutput a caller writes is R16 then L16. */
static void des_core(uint32_t *lp, uint32_t *rp, uint8_t ks[16][8],
                     int decrypt, const uint32_t *sp)
{
    uint32_t l = *lp, r = *rp;
    int round;

    for (round = 0; round < 16; round++) {
        const uint8_t *sk = ks[decrypt ? 15 - round : round];
        uint32_t f = 0, t;
        int g;
        for (g = 0; g < 8; g++) {
            /* The E expansion picks bits 4g, 4g+1 .. 4g+5 (1-based, and
             * 0 means 32), which is a rotate and a shift. */
            uint32_t e = (rotl32(r, (4 * g + 31) & 31) >> 26) & 0x3Fu;
            f ^= sp[g * 64 + (int)(e ^ sk[g])];
        }
        t = r;
        r = l ^ f;
        l = t;
    }
    *lp = l;
    *rp = r;
}

static void des_crypt(uint8_t ks[16][8], uint8_t block[8], int decrypt,
                      const uint32_t *sp)
{
    uint32_t l = 0, r = 0;
    uint8_t pre[8];
    int i;

    for (i = 0; i < 32; i++) l = (l << 1) | bit_at(block, unc_des_ip[i]);
    for (i = 32; i < 64; i++) r = (r << 1) | bit_at(block, unc_des_ip[i]);

    des_core(&l, &r, ks, decrypt, sp);

    /* Preoutput is R16 L16 — the final swap. */
    pre[0] = (uint8_t)(r >> 24); pre[1] = (uint8_t)(r >> 16);
    pre[2] = (uint8_t)(r >> 8);  pre[3] = (uint8_t)r;
    pre[4] = (uint8_t)(l >> 24); pre[5] = (uint8_t)(l >> 16);
    pre[6] = (uint8_t)(l >> 8);  pre[7] = (uint8_t)l;

    for (i = 0; i < 8; i++) block[i] = 0;
    for (i = 0; i < 64; i++)
        block[i >> 3] = (uint8_t)(block[i >> 3] |
                                  (bit_at(pre, unc_des_fp[i]) << (7 - (i & 7))));
}

/* ------------------------------------------------------------------ */
/* StuffItDES                                                          */
/*                                                                    */
/* StuffIt Engine 3.5.2's block routine (CCOD -2013 @0x0f3e) is        */
/* sixteen rounds of DES's round function with no IP and no FP — its   */
/* tables are the S boxes through P, its state held rotated one bit —  */
/* so the rounds ARE des_core above, graded against that routine under */
/* qemu-m68k on every single-bit key and block (tools/sitdes/). How   */
/* the round was folded onto DES's first is DECISIONS.md 2026-09-19,   */
/* *the DES that was only wearing a disguise*. What is not standard is */
/* the schedule below: it reads all 64 key bits where PC-1 drops       */
/* eight. Used only to derive keys: a handful of blocks per archive.   */
/* ------------------------------------------------------------------ */

/* The schedule, from StuffIt Engine 3.5.2's own (CCOD -2013 @0x1820;
 * docs/formats/stuffit-des-key.md). Round r reads the key as sixteen
 * nibbles, high nibble of byte 0 first, at r plus a fixed offset mod 16,
 * and each pair of S-boxes takes three of them as one twelve-bit number:
 * the odd box's subkey is its top six bits, the even box's the low six.
 * A pair's three offsets are the three nibbles of its word here. */
static const uint16_t sitdes_pairs[4] = { 0x185, 0xa3e, 0x6b2, 0xd09 };

static void sitdes_setkey(const uint8_t key[8], uint8_t ks[16][8])
{
    uint8_t nib[16];
    int r, k;

    for (k = 0; k < 8; k++) {
        nib[2 * k] = (uint8_t)(key[k] >> 4);
        nib[2 * k + 1] = (uint8_t)(key[k] & 15);
    }
    for (r = 0; r < 16; r++)
        for (k = 0; k < 4; k++) {
            uint16_t p = sitdes_pairs[k];
            uint16_t twelve = (uint16_t)((nib[(r + (p >> 8)) & 15] << 8) |
                                         (nib[(r + (p >> 4)) & 15] << 4) |
                                         nib[(r + p) & 15]);
            ks[r][2 * k] = (uint8_t)(twelve >> 6);
            ks[r][2 * k + 1] = (uint8_t)(twelve & 63);
        }
}

/* DES with no IP and no FP: the block IS L0 R0, and the preoutput is
 * the answer. `enc` runs the subkeys forwards, which is what des_core
 * calls NOT decrypting. */
static void sitdes_crypt(uint8_t data[8], uint8_t ks[16][8], int enc,
                         const uint32_t *sp)
{
    uint32_t l = unc_get_u32be(&data[0]);
    uint32_t r = unc_get_u32be(&data[4]);

    des_core(&l, &r, ks, !enc, sp);

    unc_put_u32be(&data[0], r);
    unc_put_u32be(&data[4], l);
}

/* ------------------------------------------------------------------ */
/* MD5 (StuffIt 5's key derivation, and nothing else)                  */
/* Source: RFC 1321 (reference/notes/rfc1321.txt) — sections 3.4's four  */
/* round functions, and the 64 round calls of its reference             */
/* implementation, which are src/crypt_tables.h's three tables. See      */
/* NOTICE.                                                              */
/* ------------------------------------------------------------------ */

static void md5_block(uint32_t abcd[4], const uint8_t *p)
{
    uint32_t x[16], a = abcd[0], b = abcd[1], c = abcd[2], d = abcd[3];
    int i;

    for (i = 0; i < 16; i++) x[i] = unc_get_u32le(p + 4 * i);

    for (i = 0; i < 64; i++) {
        uint32_t f, t;
        if (i < 16)      f = (b & c) | (~b & d);
        else if (i < 32) f = (d & b) | (~d & c);
        else if (i < 48) f = b ^ c ^ d;
        else             f = c ^ (b | ~d);
        t = a + f + x[unc_md5_x[i]] + unc_md5_t[i];
        a = d;
        d = c;
        c = b;
        b = b + rotl32(t, unc_md5_s[i]);
    }

    abcd[0] += a;
    abcd[1] += b;
    abcd[2] += c;
    abcd[3] += d;
}

/* One-shot MD5 of a short message (the only kind this engine hashes:
 * a password, then a 5-byte digest). `len` under 56 fits one block
 * with its padding, which is all StuffIt 5 ever needs — a longer
 * password takes the loop below. */
void unc_md5(const uint8_t *msg, uint32_t len, uint8_t out[16])
{
    uint32_t abcd[4];
    uint8_t block[64];
    uint32_t i, done = 0;

    abcd[0] = 0x67452301u; abcd[1] = 0xefcdab89u;
    abcd[2] = 0x98badcfeu; abcd[3] = 0x10325476u;

    while (len - done >= 64) {
        md5_block(abcd, msg + done);
        done += 64;
    }
    for (i = 0; i < 64; i++) block[i] = 0;
    for (i = 0; done + i < len; i++) block[i] = msg[done + i];
    block[i++] = 0x80;
    if (i > 56) {                 /* padding needs a block of its own */
        md5_block(abcd, block);
        for (i = 0; i < 64; i++) block[i] = 0;
    }
    /* Length in BITS, little-endian. 32 bits is the whole range here. */
    block[56] = (uint8_t)(len << 3);
    block[57] = (uint8_t)(len >> 5);
    block[58] = (uint8_t)(len >> 13);
    block[59] = (uint8_t)(len >> 21);
    block[60] = (uint8_t)(len >> 29);
    md5_block(abcd, block);

    for (i = 0; i < 4; i++) {
        out[4 * i + 0] = (uint8_t)abcd[i];
        out[4 * i + 1] = (uint8_t)(abcd[i] >> 8);
        out[4 * i + 2] = (uint8_t)(abcd[i] >> 16);
        out[4 * i + 3] = (uint8_t)(abcd[i] >> 24);
    }
}



/* ------------------------------------------------------------------ */
/* SHA-1, HMAC-SHA1 and PBKDF2 (WinZip's AES, and nothing else)        */
/* Source: the standards, since 2026-09-23. RFC 3174 sections 5 and 6.1 */
/* for SHA-1's K constants, its five initial words and the round;       */
/* RFC 2104 for HMAC's 0x36/0x5C pads over a 64-byte block; RFC 2898    */
/* section 5.2 for PBKDF2's U_1 xor ... xor U_c over a four-octet       */
/* big-endian INT(i). The PARAMETERS are WinZip's published AES spec    */
/* (reference/notes/winzip_aes.txt): 1,000 iterations, a salt half the  */
/* key's length, and the last two bytes as the verifier. See NOTICE.    */
/* ------------------------------------------------------------------ */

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

/* HMAC-SHA1, kept as two saved states so the outer hash does not have
 * to re-key: exactly what hmac_sha1.c does. */
static void hmac_init(UncHmac *m, const uint8_t *key, uint32_t keylen)
{
    uint8_t block[64], digest[20];
    uint32_t i;

    if (keylen > 64) {
        UncSha1 s;
        sha1_init(&s);
        sha1_update(&s, key, keylen);
        sha1_final(&s, digest);
        key = digest;
        keylen = 20;
    }
    for (i = 0; i < 64; i++) block[i] = i < keylen ? (uint8_t)(key[i] ^ 0x36)
                                                  : 0x36;
    sha1_init(&m->in);
    sha1_update(&m->in, block, 64);
    for (i = 0; i < 64; i++) block[i] = i < keylen ? (uint8_t)(key[i] ^ 0x5c)
                                                  : 0x5c;
    sha1_init(&m->out);
    sha1_update(&m->out, block, 64);
}

void unc_hmac_update(UncHmac *m, const uint8_t *p, uint32_t n)
{
    sha1_update(&m->in, p, n);
}

void unc_hmac_final(UncHmac *m, uint8_t out[20])
{
    uint8_t digest[20];
    sha1_final(&m->in, digest);
    sha1_update(&m->out, digest, 20);
    sha1_final(&m->out, out);
}

/* PBKDF2-HMAC-SHA1, as XADWinZipAESHandle's DeriveKey. */
static void pbkdf2(const uint8_t *pw, uint32_t pwlen,
                   const uint8_t *salt, uint32_t saltlen,
                   uint32_t iterations, uint8_t *out, uint32_t outlen)
{
    uint32_t block, done = 0;

    for (block = 1; done < outlen; block++) {
        UncHmac m;
        uint8_t counter[4], buf[20], acc[20];
        uint32_t j, n;

        counter[0] = (uint8_t)(block >> 24); counter[1] = (uint8_t)(block >> 16);
        counter[2] = (uint8_t)(block >> 8);  counter[3] = (uint8_t)block;
        hmac_init(&m, pw, pwlen);
        unc_hmac_update(&m, salt, saltlen);
        unc_hmac_update(&m, counter, 4);
        unc_hmac_final(&m, buf);
        for (j = 0; j < 20; j++) acc[j] = buf[j];

        for (j = 1; j < iterations; j++) {
            uint32_t k;
            hmac_init(&m, pw, pwlen);
            unc_hmac_update(&m, buf, 20);
            unc_hmac_final(&m, buf);
            for (k = 0; k < 20; k++) acc[k] ^= buf[k];
        }
        n = outlen - done < 20 ? outlen - done : 20;
        for (j = 0; j < n; j++) out[done + j] = acc[j];
        done += n;
    }
}

/* Three hooks for the unit tests, which grade these against hashlib
 * and openssl. Nothing in the engine calls them. */
void unc_hmac_init_test(UncHmac *m, const uint8_t *key, uint32_t keylen)
{
    hmac_init(m, key, keylen);
}

void unc_pbkdf2_test(const uint8_t *pw, uint32_t pwlen,
                     const uint8_t *salt, uint32_t saltlen,
                     uint32_t iterations, uint8_t *out, uint32_t outlen)
{
    pbkdf2(pw, pwlen, salt, saltlen, iterations, out, outlen);
}

/* ------------------------------------------------------------------ */
/* AES, forward direction only                                         */
/*                                                                    */
/* Counter mode encrypts to decrypt, so the inverse cipher is never    */
/* needed and neither are its tables: one 256-byte S box and the       */
/* column mix, which costs speed and saves four kilobytes on a machine */
/* that has one megabyte.                                             */
/*                                                                    */
/* Source: FIPS 197 (reference/notes/fips197.pdf), the standard        */
/* itself — section 5.2 and its Fig. 11 for the key expansion below,   */
/* section 5.1 for the round, section 4.2.1 for the xtime doubling     */
/* that Rcon and MixColumns are both built out of, and appendix C for  */
/* the known-answer vectors two of the three key sizes are graded on   */
/* (tools/synth_crypt.py, at import; AES-192 is 7-Zip's in ci.sh).     */
/* It cited Gladman's Crypto/aeskey.c and aescrypt.c until 2026-09-26, */
/* which state the same algorithm in a shape nothing here shares:      */
/* those are 32-bit word machines, macro-unrolled, one function per    */
/* key size, with Rcon as a table and the schedule kept as a running   */
/* four-word state. DECISIONS.md 2026-09-26.                          */
/* ------------------------------------------------------------------ */

/* Multiplication by {02} in GF(2^8), modulo x^8+x^4+x^3+x+1: FIPS 197
 * section 4.2.1. Both Rcon and MixColumns are built out of it. */
static uint8_t xtime(uint8_t x)
{
    return (uint8_t)((x << 1) ^ ((x & 0x80) ? 0x1b : 0));
}

/* The key expansion, FIPS 197 section 5.2 and its Fig. 11, written a
 * byte at a time because the round key is XORed into the state a byte
 * at a time: `i` is the standard's word index and cr->rk[i * 4 + j] is
 * its w[i]. Nk is 4, 6 or 8 and Nr is Nk + 6 (section 5 and its
 * Fig. 4), so with Nb = 4 the bound Nb * (Nr + 1) is (nk + 7) * 4
 * words. Rcon[i / Nk] is [x^(i/Nk - 1), {00}, {00}, {00}], which is
 * the standard's DEFINITION evaluated rather than a table of its
 * values — the same choice tools/gen_crypt_tables.py makes for the S
 * box. */
static void aes_setkey(UncCrypt *cr, const uint8_t *key, int keybytes)
{
    int nk = keybytes / 4;                 /* 4, 6 or 8 words */
    int total = (nk + 7) * 4;              /* (rounds + 1) * 4 words */
    uint8_t rcon = 1;
    int i;

    cr->aesrounds = nk + 6;
    for (i = 0; i < keybytes; i++) cr->rk[i] = key[i];
    for (i = nk; i < total; i++) {
        uint8_t t[4];
        int j;
        for (j = 0; j < 4; j++) t[j] = cr->rk[(i - 1) * 4 + j];
        if (i % nk == 0) {
            uint8_t tmp = t[0];
            t[0] = (uint8_t)(unc_aes_sbox[t[1]] ^ rcon);
            t[1] = unc_aes_sbox[t[2]];
            t[2] = unc_aes_sbox[t[3]];
            t[3] = unc_aes_sbox[tmp];
            rcon = xtime(rcon);
        } else if (nk > 6 && i % nk == 4) {
            for (j = 0; j < 4; j++) t[j] = unc_aes_sbox[t[j]];
        }
        for (j = 0; j < 4; j++)
            cr->rk[i * 4 + j] = (uint8_t)(cr->rk[(i - nk) * 4 + j] ^ t[j]);
    }
}

/* The cipher, FIPS 197 section 5.1 and its Fig. 5. SubBytes and
 * ShiftRows are done in one pass, which is the standard's own first
 * property in section 5.3.5: the two transformations commute, because
 * SubBytes is bytewise. The last round is the loop's last iteration
 * with MixColumns skipped, which is what Fig. 5 writes out as a
 * separate step. */
static void aes_encrypt_block(const UncCrypt *cr, uint8_t st[16])
{
    int round, i;

    for (i = 0; i < 16; i++) st[i] ^= cr->rk[i];
    for (round = 1; round <= cr->aesrounds; round++) {
        uint8_t t[16];
        /* SubBytes + ShiftRows, in the column-major order AES uses
         * (section 3.4): byte (r,c) lives at 4*c + r, and section
         * 5.1.2 shifts row r left by r columns. */
        for (i = 0; i < 16; i++)
            t[i] = unc_aes_sbox[st[(i + 4 * (i & 3)) & 15]];
        if (round != cr->aesrounds) {
            for (i = 0; i < 16; i += 4) {          /* MixColumns */
                uint8_t a0 = t[i], a1 = t[i + 1], a2 = t[i + 2], a3 = t[i + 3];
                uint8_t x = (uint8_t)(a0 ^ a1 ^ a2 ^ a3);
                st[i]     = (uint8_t)(a0 ^ x ^ xtime((uint8_t)(a0 ^ a1)));
                st[i + 1] = (uint8_t)(a1 ^ x ^ xtime((uint8_t)(a1 ^ a2)));
                st[i + 2] = (uint8_t)(a2 ^ x ^ xtime((uint8_t)(a2 ^ a3)));
                st[i + 3] = (uint8_t)(a3 ^ x ^ xtime((uint8_t)(a3 ^ a0)));
            }
        } else {
            for (i = 0; i < 16; i++) st[i] = t[i];
        }
        for (i = 0; i < 16; i++) st[i] ^= cr->rk[round * 16 + i];
    }
}

void unc_aes_encrypt_test(UncCrypt *cr, const uint8_t *key, int keybytes,
                          uint8_t block[16])
{
    aes_setkey(cr, key, keybytes);
    aes_encrypt_block(cr, block);
}

/* WinZip's AES: PBKDF2 over the salt gives an encryption key, an
 * authentication key and a two-byte verifier, and the data is a counter
 * mode stream with the counter LITTLE-endian and starting at 1.
 * Source: reference/notes/winzip_aes.txt, WinZip's own AE-1/AE-2
 * specification, for everything but the counter's endianness and start
 * value, which it leaves to Gladman's library and which are therefore
 * the one thing here graded only by the fixtures that decrypt.
 * `keybytes` is 16, 24 or 32; `salt` is keybytes/2 long. Returns
 * UNC_ERR_PASSWORD if the verifier disagrees. */
int unc_crypt_winzip_aes(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen,
                         const uint8_t *salt, int keybytes,
                         const uint8_t verifier[2])
{
    uint8_t keybuf[2 * 32 + 2];
    int i;

    unc_crypt_clear(cr, UNC_CRYPT_AES, 1);
    pbkdf2(pw, pwlen, salt, (uint32_t)(keybytes / 2), 1000, keybuf,
           (uint32_t)(2 * keybytes + 2));
    if (keybuf[2 * keybytes] != verifier[0] ||
        keybuf[2 * keybytes + 1] != verifier[1])
        return UNC_ERR_PASSWORD;

    aes_setkey(cr, keybuf, keybytes);
    hmac_init(&cr->hmac, keybuf + keybytes, (uint32_t)keybytes);
    for (i = 0; i < 16; i++) cr->ctr[i] = 0;
    cr->ctrpos = 0;
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* Constructors                                                        */
/* ------------------------------------------------------------------ */

void unc_crypt_clear(UncCrypt *cr, int kind, uint32_t blocksize)
{
    uint8_t *p = (uint8_t *)cr;
    uint32_t *tab = cr->tab;          /* the caller's to free, not ours */
    int tabkind = cr->tabkind;
    uint32_t i;
    for (i = 0; i < sizeof *cr; i++) p[i] = 0;
    cr->kind = kind;
    cr->blocksize = blocksize;
    cr->tab = tab;
    cr->tabkind = tabkind;
}

/* ARC's garble: the password, cycled from its first byte at every
 * member, XORed over the member's packed bytes (the keystream's `pos`
 * is the offset into them). Source: ARC 5.21q, reference/arc/arccode.c
 * codebuf() and setcode(), applied in arcpack.c putb_pak and arcunp.c
 * getb_unp; measured against that ARC's own `g` output by
 * tools/derive_arc.py --garble (docs/formats/arc-container-and-coders.md,
 * "The garble"). Which case the password is in is the caller's. */
void unc_crypt_xor(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen)
{
    uint16_t i;
    unc_crypt_clear(cr, UNC_CRYPT_XOR, 1);
    if (pwlen > (uint16_t)sizeof cr->key) pwlen = (uint16_t)sizeof cr->key;
    for (i = 0; i < pwlen; i++) cr->key[i] = pw[i];
    cr->keylen = pwlen;
    if (pwlen == 0) cr->kind = UNC_CRYPT_NONE;
}

/* PackIt PMa5. The key is DES's PC-1 applied to eight password bytes,
 * and PC-1 selects 56 of the 64, so what comes out is seven bytes and
 * the eighth is never written: Packit III 1.3 allocates exactly seven
 * (CODE 1 @0x3386, the counter it resets to) and cycles them.
 * Source: tools/derive_pitcrypt.py, which runs that routine; the table
 * itself is FIPS 46-3's PC-1. */
void unc_crypt_packit_xor(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen)
{
    uint8_t passbuf[8];
    int i;

    unc_crypt_clear(cr, UNC_CRYPT_PIT_XOR, 1);
    for (i = 0; i < 8; i++) passbuf[i] = i < pwlen ? pw[i] : 0;
    for (i = 0; i < 56; i++) {
        /* PC-1, its C half then its D half, which is how the
         * standard's own table divides at 28 — and the order the
         * application's single 56-entry table has it in. */
        int bitindex = (i < 28 ? unc_des_pc1c[i] : unc_des_pc1d[i - 28]) - 1;
        cr->key[i / 8] = (uint8_t)(cr->key[i / 8] |
            (((passbuf[bitindex / 8] << (bitindex % 8)) & 0x80) >> (i % 8)));
    }
    cr->keylen = 7;
}

/* PackIt PMa6: DES, keyed on the first eight password bytes zero-padded,
 * and the operation that DECODES is DES's decrypt — Packit III 1.3
 * writes with the block routine whose rounds ascend (CODE 1 @0x33fc,
 * reached only from the writer) and reads with the one whose rounds
 * descend. Graded by two archives its own code encrypted
 * (tools/derive_pitcrypt.py --make). */
int unc_crypt_packit_des(UncCrypt *cr, UncAlloc *al, const uint8_t *pw,
                         uint16_t pwlen)
{
    uint8_t key[8];
    int i, err;
    if ((err = crypt_table(cr, al, CRYPT_TAB_DES)) != UNC_OK) return err;
    unc_crypt_clear(cr, UNC_CRYPT_PIT_DES, 8);
    for (i = 0; i < 8; i++) key[i] = i < pwlen ? pw[i] : 0;
    des_setkey(cr->ks, key);
    return UNC_OK;
}

/* Compact Pro. The password becomes a nine-byte key: a length capped
 * at eight, then the password's bytes ADDED into eight accumulators in
 * rotation, so a password of eight or fewer characters is its own key.
 * Those bytes are then folded into the CRC register one at a time, by
 * the same step the data uses. Source: Compact Pro 1.51 `CODE` 3
 * @0x1892 (the key) and @0x40fe (the seed and the fold). */
int unc_crypt_cpt(UncCrypt *cr, UncAlloc *al, const uint8_t *pw,
                  uint16_t pwlen)
{
    uint8_t key[9];
    int i, n, err;

    if ((err = crypt_table(cr, al, CRYPT_TAB_CRC64)) != UNC_OK) return err;
    unc_crypt_clear(cr, UNC_CRYPT_CPT, 1);
    for (i = 0; i < 9; i++) key[i] = 0;
    for (i = 0; i < (int)pwlen; i++)
        key[(i & 7) + 1] = (uint8_t)(key[(i & 7) + 1] + pw[i]);
    n = pwlen > 8 ? 8 : (int)pwlen;
    key[0] = (uint8_t)n;

    cr->hi = 0x01234567u;
    cr->lo = 0x89abcdefu;
    for (i = 1; i <= n; i++) {
        uint32_t idx = (uint32_t)(key[i] ^ (cr->lo & 0xFF));
        uint32_t lo = ((cr->hi << 24) | (cr->lo >> 8)) ^ cr->tab[2 * idx + 1];
        cr->hi = (cr->hi >> 8) ^ cr->tab[2 * idx];
        cr->lo = lo;
    }
    return UNC_OK;
}

/* RC4's key schedule. Source: reference/notes/arcfour_draft.txt section
 * 3.1 (draft-kaukonen-cipher-arcfour-03), whose S2 is the key repeated to
 * 256 bytes — which is what indexing by i % keylen does. */
void unc_crypt_rc4(UncCrypt *cr, const uint8_t *key, uint16_t keylen)
{
    int i;
    uint8_t j = 0;
    unc_crypt_clear(cr, UNC_CRYPT_RC4, 1);
    for (i = 0; i < 256; i++) cr->s[i] = (uint8_t)i;
    if (keylen == 0) { cr->kind = UNC_CRYPT_NONE; return; }
    for (i = 0; i < 256; i++) {
        uint8_t t;
        j = (uint8_t)(j + cr->s[i] + key[i % keylen]);
        t = cr->s[i]; cr->s[i] = cr->s[j]; cr->s[j] = t;
    }
    cr->si = cr->sj = 0;
}

/* StuffIt 5: the archive key is the first five bytes of MD5(password),
 * and the archive header carries MD5 of THAT, also truncated to five,
 * so a wrong password is known before anything is decoded.
 * Source: the archives Aladdin's own writers encrypted under chosen
 * passwords (three DropStuff 5.0.1, two StuffIt Deluxe 7.0.3): the hash
 * is that, at 4, 9 and 17 characters, and every fork's CRC verifies
 * under RC4 keyed by these five bytes and the fork's own five, and under
 * no other five of the digest (tools/derive_sit5crypt.py --macextract;
 * docs/formats/stuffit5-container.md, "What is still nobody else's"). */
int unc_crypt_sit5_key(const uint8_t *pw, uint16_t pwlen,
                       const uint8_t hash[UNC_SIT5_KEYLEN],
                       uint8_t out[UNC_SIT5_KEYLEN])
{
    uint8_t digest[16];
    int i;

    unc_md5(pw, pwlen, digest);
    for (i = 0; i < UNC_SIT5_KEYLEN; i++) out[i] = digest[i];
    unc_md5(out, UNC_SIT5_KEYLEN, digest);
    for (i = 0; i < UNC_SIT5_KEYLEN; i++)
        if (digest[i] != hash[i]) return UNC_ERR_PASSWORD;
    return UNC_OK;
}

/* Private File: RC4 keyed by the first `keylen` bytes of MD5(password).
 * Source: PF Encrypt™ 2.0, CODE 4, CCrypt::Encrypt — MD5::Update over the
 * password's bytes, GetDigest, then RC4::SetKey(digest, keylen) (fmt_pf.c
 * has the rest of the format). */
void unc_crypt_pf(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen,
                  uint16_t keylen)
{
    uint8_t digest[16];
    unc_md5(pw, pwlen, digest);
    unc_crypt_rc4(cr, digest, keylen > 16 ? 16 : keylen);
}

/* StuffIt classic's keys, as StuffIt Engine 3.5.2's reader derives them
 * (CCOD -2013: the fold @0x19a8, the check @0x05ee, the file key
 * @0x0692; docs/formats/stuffit-des-key.md), graded against that code
 * under qemu-m68k by tools/sitdes/run_sitdes.py. Three keys: the ARCHIVE
 * key, folded out of the password; the archive IV, which is the 'MKey'
 * resource decrypted under it and which checks the password; and the
 * FILE key and IV, out of the sixteen bytes after the entry's fork. */
int unc_crypt_sit(UncCrypt *cr, UncAlloc *al, const uint8_t *pw,
                  uint16_t pwlen, const uint8_t entrykey[16],
                  const uint8_t mkey[8], int scheme)
{
    uint8_t ks[16][8], ak[8], iv[8], probe[8], fk[8], fiv[8];
    const uint32_t *sp;
    uint16_t at = 0;
    int i, err = crypt_table(cr, al, CRYPT_TAB_DES);

    if (err != UNC_OK) return err;
    sp = cr->tab;

    /* The fold: one schedule from 01 23 45 67 89 ab cd ef, a block that
     * starts as those bytes, and at least once, up to eight password
     * bytes of seven bits each XORed in and the block encrypted. So
     * ceil(len/8) folds and one for the empty password — the count the
     * three archives 3.5.1 wrote here also need (FORMATS.md, *StuffIt
     * classic's archive key*). */
    for (i = 0; i < 8; i++) ak[i] = (uint8_t)(0x01 + 0x22 * i);
    sitdes_setkey(ak, ks);
    do {
        for (i = 0; i < 8 && at < pwlen; i++) ak[i] ^= pw[at++] & 0x7f;
        sitdes_crypt(ak, ks, 1, sp);
    } while (at < pwlen);

    /* The check: the IV's first half and 00 00 00 04, encrypted, must
     * end in the IV's second half. */
    sitdes_setkey(ak, ks);
    for (i = 0; i < 8; i++) {
        iv[i] = mkey[i];
        probe[i] = 0;
    }
    sitdes_crypt(iv, ks, 0, sp);
    for (i = 0; i < 4; i++) probe[i] = iv[i];
    probe[7] = 4;
    sitdes_crypt(probe, ks, 1, sp);
    for (i = 4; i < 8; i++)
        if (probe[i] != iv[i]) return UNC_ERR_PASSWORD;

    /* The fork's last sixteen bytes: the file key decrypted under the
     * archive key and XORed with the IV, then the file IV decrypted
     * under the file key. */
    for (i = 0; i < 8; i++) {
        fk[i] = entrykey[i];
        fiv[i] = entrykey[8 + i];
    }
    sitdes_crypt(fk, ks, 0, sp);
    for (i = 0; i < 8; i++) fk[i] ^= iv[i];
    sitdes_setkey(fk, ks);
    sitdes_crypt(fiv, ks, 0, sp);

    /* Everything above is shared by all three schemes — the archive key,
     * the 'MKey' and its verifier, the file key and IV — and only the
     * fork transform differs. Measured 2026-10-02 against a known
     * PLAINTEXT: StuffIt Deluxe 2.0.1 stuffed one subject three times in
     * one boot, with `des`, with `newde` and with neither, so the
     * control holds the exact 286 compressed bytes behind both
     * ciphertexts (tools/vmac/sitopt.py --psdes). Both come out with 0
     * bytes differing. */
    if (scheme == UNC_SIT_SCHEME_DES) {
        unc_crypt_clear(cr, UNC_CRYPT_SIT_CBC, 8);
        des_setkey(cr->ks, fk);
    } else if (scheme == UNC_SIT_SCHEME_NEWDE) {
        unc_crypt_clear(cr, UNC_CRYPT_SIT_NEWDE, 8);
        sitdes_setkey(fk, cr->ks);
    } else {
        unc_crypt_clear(cr, UNC_CRYPT_SIT_DES, 8);
        cr->a = unc_get_u32be(&fk[0]);
        cr->b = unc_get_u32be(&fk[4]);
    }
    /* c and d are the IV for the feedback and the chaining block for
     * the two CBC schemes; both advance the same way through
     * `unc_crypt_apply`. */
    cr->c = unc_get_u32be(&fiv[0]);
    cr->d = unc_get_u32be(&fiv[4]);
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* The transform                                                       */
/*                                                                    */
/* `pos` is the offset of buf[0] within the encrypted stream. The two  */
/* position-keyed ciphers use it; the four stateful ones (both DES     */
/* feedbacks, RC4, zip) require the calls to be sequential and ignore  */
/* it, which is what UncBufIn guarantees — it only ever moves forward, */
/* and a decoder that needs to jump re-initialises the whole reader.   */
/* ------------------------------------------------------------------ */

/* The loops that run a byte at a time are functions of their own in an
 * image, built for speed, and inline in every other build. A decryption
 * spends its time in them, and in an image of a few ciphers the compiler's
 * size mode left each one's end test, buffer or key on the stack where the
 * switch of all of them had had them in registers (measured on a Mac Plus:
 * ARC's garble +1.9 % of an extraction, zip's +0.4 %; DECISIONS.md
 * 2026-12-22, *the ciphers an archive's format names*). The DES loops work a
 * block at a time and stay in the switch. */
#ifdef OVL_IMAGE
#define CRYPT_HOT static __attribute__((noinline, optimize("O2")))
#else
#define CRYPT_HOT static inline __attribute__((always_inline))
#endif
#define CRYPT_RUN static inline __attribute__((always_inline))

#if UNC_CRYPT_GROUPS & UNC_CG_XOR
CRYPT_HOT void run_xor(UncCrypt *cr, uint8_t *buf, uint32_t len, uint32_t pos)
{
    /* One division a refill, then an index that wraps: a `%` a byte
     * was a __umodsi3 call each on the 68000. PackIt's keylen is 7. */
    const uint8_t *key = cr->key, *kend = key + cr->keylen;
    const uint8_t *k = key + pos % cr->keylen;
    uint8_t *end = buf + len;
    while (buf != end) {
        *buf++ ^= *k++;
        if (k == kend) k = key;
    }
}
#endif

#if UNC_CRYPT_GROUPS & UNC_CG_DES
CRYPT_RUN void run_pit_des(UncCrypt *cr, uint8_t *buf, uint32_t len)
{
    uint32_t i;
    for (i = 0; i + 8 <= len; i += 8) des_crypt(cr->ks, buf + i, 1, cr->tab);
}

CRYPT_RUN void run_sit_feedback(UncCrypt *cr, uint8_t *buf, uint32_t len)
{
    uint32_t i;
    /* An eight-byte feedback XOR: the two halves are masked with
     * A^C and B^D, and D then folds in the CIPHERtext of the block
     * just consumed. A and B never change. */
    for (i = 0; i + 8 <= len; i += 8) {
        uint32_t left = unc_get_u32be(buf + i);
        uint32_t right = unc_get_u32be(buf + i + 4);
        unc_put_u32be(buf + i, left ^ cr->a ^ cr->c);
        unc_put_u32be(buf + i + 4, right ^ cr->b ^ cr->d);
        cr->c = cr->d;
        cr->d = rotr32(left ^ right ^ cr->a ^ cr->b ^ cr->d, 1);
    }
}

CRYPT_RUN void run_sit_cbc(UncCrypt *cr, uint8_t *buf, uint32_t len)
{
    uint32_t i;
    /* CBC: decrypt the block, XOR the previous CIPHERtext into it,
     * and carry that ciphertext forward — across refills too, which
     * is why it lives in the struct. `DES` is the standard cipher,
     * IP and FP included; `NewDE` is StuffItDES, which omits them.
     * The key schedule is the same shape for both and was built at
     * key setup. */
    for (i = 0; i + 8 <= len; i += 8) {
        uint32_t cl = unc_get_u32be(buf + i);
        uint32_t cr2 = unc_get_u32be(buf + i + 4);
        if (cr->kind == UNC_CRYPT_SIT_CBC)
            des_crypt(cr->ks, buf + i, 1, cr->tab);
        else
            sitdes_crypt(buf + i, cr->ks, 0, cr->tab);
        unc_put_u32be(buf + i, unc_get_u32be(buf + i) ^ cr->c);
        unc_put_u32be(buf + i + 4, unc_get_u32be(buf + i + 4) ^ cr->d);
        cr->c = cl;
        cr->d = cr2;
    }
}
#endif

#if UNC_CRYPT_GROUPS & UNC_CG_RC4
CRYPT_HOT void run_rc4(UncCrypt *cr, uint8_t *buf, uint32_t len)
{
    uint32_t i;
    /* The two indices are copied out for the loop and written back
     * once. Through the struct they were loaded and stored on every
     * byte, because `buf` is a uint8_t * and may alias them, so the
     * compiler could not keep them in registers: 21 68000
     * instructions a byte, measured with tools/m68kprof.py, and this
     * loop is two thirds of decrypting a Private File (DECISIONS.md
     * 2026-10-09). */
    uint8_t *s = cr->s;
    uint8_t si = cr->si, sj = cr->sj;
    for (i = 0; i < len; i++) {
        uint8_t t = s[++si];
        sj = (uint8_t)(sj + t);
        s[si] = s[sj];
        s[sj] = t;
        buf[i] ^= s[(uint8_t)(t + s[si])];
    }
    cr->si = si;
    cr->sj = sj;
}
#endif

#if UNC_CRYPT_GROUPS & UNC_CG_CPT
CRYPT_HOT void run_cpt(UncCrypt *cr, uint8_t *buf, uint32_t len)
{
    uint32_t i;
    for (i = 0; i < len; i++) {
        uint32_t idx, lo;
        buf[i] ^= (uint8_t)(cr->lo >> 8);          /* keystream byte */
        idx = (uint32_t)(buf[i] ^ (cr->lo & 0xFF));/* on the PLAINtext */
        lo = ((cr->hi << 24) | (cr->lo >> 8)) ^ cr->tab[2 * idx + 1];
        cr->hi = (cr->hi >> 8) ^ cr->tab[2 * idx];
        cr->lo = lo;
    }
}
#endif

#if UNC_CRYPT_GROUPS & UNC_CG_AES
CRYPT_HOT void run_aes(UncCrypt *cr, uint8_t *buf, uint32_t len)
{
    uint32_t i;
    /* Counter mode, and the authentication code is over the
     * CIPHERtext, so it is fed before the XOR. */
    unc_hmac_update(&cr->hmac, buf, len);
    for (i = 0; i < len; i++) {
        if (cr->ctrpos == 0) {
            int k;
            for (k = 0; k < 8; k++) if (++cr->ctr[k] != 0) break;
            for (k = 0; k < 16; k++) cr->ctrbuf[k] = cr->ctr[k];
            aes_encrypt_block(cr, cr->ctrbuf);
        }
        buf[i] ^= cr->ctrbuf[cr->ctrpos];
        cr->ctrpos = (uint8_t)((cr->ctrpos + 1) & 15);
    }
}
#endif

#if UNC_CRYPT_GROUPS & UNC_CG_ZIP
CRYPT_HOT void run_zip(UncCrypt *cr, uint8_t *buf, uint32_t len)
{
    uint32_t i;
    for (i = 0; i < len; i++) {
        /* 32-bit: the two 16-bit halves multiply to more than a
         * 16-bit int holds, and on a 32-bit int that is signed
         * overflow rather than the wrap the algorithm wants. */
        uint32_t temp = (cr->k2 | 2u) & 0xFFFFu;
        buf[i] ^= (uint8_t)((temp * (temp ^ 1u)) >> 8);
        unc_crypt_zip_update(cr, buf[i]);
    }
}
#endif

void unc_crypt_apply(UncCrypt *cr, uint8_t *buf, uint32_t len, uint32_t pos)
{
    (void)pos;
    switch (cr->kind) {
    case UNC_CRYPT_NONE:
        break;
#if UNC_CRYPT_GROUPS & UNC_CG_XOR
    case UNC_CRYPT_XOR:
    case UNC_CRYPT_PIT_XOR:
        run_xor(cr, buf, len, pos);
        break;
#endif
#if UNC_CRYPT_GROUPS & UNC_CG_DES
    case UNC_CRYPT_PIT_DES:
        run_pit_des(cr, buf, len);
        break;
    case UNC_CRYPT_SIT_DES:
        run_sit_feedback(cr, buf, len);
        break;
    case UNC_CRYPT_SIT_CBC:
    case UNC_CRYPT_SIT_NEWDE:
        run_sit_cbc(cr, buf, len);
        break;
#endif
#if UNC_CRYPT_GROUPS & UNC_CG_RC4
    case UNC_CRYPT_RC4:
        run_rc4(cr, buf, len);
        break;
#endif
#if UNC_CRYPT_GROUPS & UNC_CG_CPT
    case UNC_CRYPT_CPT:
        run_cpt(cr, buf, len);
        break;
#endif
#if UNC_CRYPT_GROUPS & UNC_CG_AES
    case UNC_CRYPT_AES:
        run_aes(cr, buf, len);
        break;
#endif
#if UNC_CRYPT_GROUPS & UNC_CG_ZIP
    case UNC_CRYPT_ZIP:
        run_zip(cr, buf, len);
        break;
#endif
    default:
        break;
    }
}

/* ------------------------------------------------------------------ */
/* Resource forks                                                      */
/*                                                                    */
/* Only because StuffIt classic keeps its password verifier in one.    */
/* Layout (Inside Macintosh: More Macintosh Toolbox, "Resource File    */
/* Format"): a 16-byte header gives the offsets of the data area and   */
/* the map; the map's type list is at map+24 (a u16 offset), each type */
/* entry names a 4-char type, a count-1 and the offset of its          */
/* reference list within the type list; each reference gives an id and */
/* a 24-bit offset into the data area, where the resource is a u32     */
/* length followed by the bytes.                                       */
/* ------------------------------------------------------------------ */

int unc_resfork_find(const uint8_t *fork, uint32_t forklen,
                     uint32_t type, int16_t id,
                     uint32_t *off, uint32_t *len)
{
    uint32_t dataoff, mapoff, datalen, maplen, typelistoff, ntypes, i, te;
    uint16_t tlrel;

    if (!fork || forklen < 16 + 30) return UNC_ERR_FORMAT;
    dataoff = unc_get_u32be(fork + 0);
    mapoff  = unc_get_u32be(fork + 4);
    datalen = unc_get_u32be(fork + 8);
    maplen  = unc_get_u32be(fork + 12);
    /* Every range is validated by subtraction after bounding its start.
     * The offsets and lengths are attacker-controlled, and an
     * `a + b > forklen` test wraps the moment `a + b` passes 2^32 — which
     * let a wild `mapoff` reach the `fork + mapoff + 24` read below. */
    if (mapoff > forklen || maplen > forklen - mapoff) return UNC_ERR_FORMAT;
    if (dataoff > forklen || datalen > forklen - dataoff) return UNC_ERR_FORMAT;
    if (maplen < 30) return UNC_ERR_FORMAT;

    /* mapoff+24..25 (the type-list offset, relative to the map) is inside
     * the map: maplen >= 30 and mapoff+maplen <= forklen put it at or
     * before forklen-6. */
    tlrel = unc_get_u16be(fork + mapoff + 24);
    if (tlrel > forklen - mapoff) return UNC_ERR_FORMAT;
    typelistoff = mapoff + tlrel;
    if (forklen - typelistoff < 2u) return UNC_ERR_FORMAT;
    ntypes = (uint32_t)unc_get_u16be(fork + typelistoff) + 1u;
    if (ntypes > 4096) return UNC_ERR_FORMAT;

    /* te starts <= forklen, and each `forklen - te >= 8` gate keeps the
     * `te += 8` within range, so the stride never wraps. */
    te = typelistoff + 2u;
    for (i = 0; i < ntypes; i++, te += 8u) {
        uint32_t nrefs, reflist, j, re;
        uint16_t rlrel;
        if (te > forklen || forklen - te < 8u) return UNC_ERR_FORMAT;
        if (unc_get_u32be(fork + te) != type) continue;
        nrefs = (uint32_t)unc_get_u16be(fork + te + 4) + 1u;
        rlrel = unc_get_u16be(fork + te + 6);
        if (rlrel > forklen - typelistoff) return UNC_ERR_FORMAT;
        reflist = typelistoff + rlrel;
        re = reflist;
        for (j = 0; j < nrefs; j++, re += 12u) {
            uint32_t dat, dlo;
            if (re > forklen || forklen - re < 12u) return UNC_ERR_FORMAT;
            if ((int16_t)unc_get_u16be(fork + re) != id) continue;
            dlo = unc_get_u32be(fork + re + 4) & 0x00FFFFFFu;
            if (dlo > forklen - dataoff) return UNC_ERR_FORMAT;
            dat = dataoff + dlo;
            if (forklen - dat < 4u) return UNC_ERR_FORMAT;
            *len = unc_get_u32be(fork + dat);
            *off = dat + 4u;
            if (*len > forklen - *off) return UNC_ERR_FORMAT;
            return UNC_OK;
        }
        return UNC_ERR_FORMAT;      /* the type is there, the id is not */
    }
    return UNC_ERR_FORMAT;
}

/* ------------------------------------------------------------------ */
/* Password plumbing                                                   */
/* ------------------------------------------------------------------ */

/* Fetch a password to try. `again` means the last one was rejected, so
 * the host is asked for another. Returns UNC_OK with c->pw/pwlen set,
 * or UNC_ERR_PASSWORD when there is nothing (more) to try. */
int unc_password(UncCtx *c, int again)
{
    uint16_t len = 0;

    if (!again) {
        if (c->pwstate == UNC_PW_STATIC || c->pwstate == UNC_PW_ASKED)
            return UNC_OK;                       /* one is in hand */
        if (c->pwstate != UNC_PW_UNSET) return UNC_ERR_PASSWORD;
    } else {
        if (c->pwstate == UNC_PW_NONE) return UNC_ERR_PASSWORD;
        c->pwattempt++;
        /* A rejected static password is not offered again; the callback
         * (if any) is what can produce a different one. */
        if (c->pwstate == UNC_PW_STATIC) c->pwstate = UNC_PW_TRIED;
    }

    if (c->pwstate == UNC_PW_UNSET && c->opt.password) {
        uint16_t n = c->opt.password_len, i;
        if (n > UNC_PASSWORD_MAX) n = UNC_PASSWORD_MAX;
        for (i = 0; i < n; i++) c->pw[i] = c->opt.password[i];
        c->pwlen = n;
        c->pwstate = UNC_PW_STATIC;
        return UNC_OK;
    }
    if (c->opt.ask && c->opt.ask->ask &&
        c->opt.ask->ask(c->opt.ask->ctx, c->pw, UNC_PASSWORD_MAX, &len,
                        c->pwattempt)) {
        c->pwlen = len > UNC_PASSWORD_MAX ? UNC_PASSWORD_MAX : len;
        c->pwstate = UNC_PW_ASKED;
        return UNC_OK;
    }
    c->pwstate = UNC_PW_NONE;
    return UNC_ERR_PASSWORD;
}
