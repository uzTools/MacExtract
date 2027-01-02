/*
 * unc_internal.h — shared internals of libmacextract.
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_INTERNAL_H
#define UNC_INTERNAL_H

#include "macextract.h"
#include "unc_formats.h"

/* ------------------------------------------------------------------ */
/* Byte-wise big-endian readers.                                      */
/* Every multi-byte field in every classic Mac format is big-endian.  */
/* These are the ONLY sanctioned way to read them: zero unaligned     */
/* dereferences (the 68000 hard-crashes on those).                    */
/* ------------------------------------------------------------------ */

static inline uint16_t unc_get_u16be(const uint8_t *p)
{
    return (uint16_t)((p[0] << 8) | p[1]);
}

static inline uint32_t unc_get_u32be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  |  (uint32_t)p[3];
}

/* The one writer: the fork ciphers work on whole 32-bit halves, and a
 * byte-wise store is the only way to put one back without an unaligned
 * dereference. */
static inline void unc_put_u16be(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}
static inline void unc_put_u32be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* Little-endian variants (zip/gzip live in that world). */
static inline uint16_t unc_get_u16le(const uint8_t *p)
{
    return (uint16_t)((p[1] << 8) | p[0]);
}

static inline uint32_t unc_get_u32le(const uint8_t *p)
{
    return ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[1] << 8)  |  (uint32_t)p[0];
}

/* ------------------------------------------------------------------ */
/* I/O helpers                                                        */
/* ------------------------------------------------------------------ */

/* The largest single read the engine expresses. UncIO.read takes an
 * int32_t length, so a buffer to be filled in one call is bounded here
 * — the same number as UNC_MAC_MAX and a different idea from it. */
#define UNC_READ_MAX 0x7FFFFFFFu

/* Read exactly len bytes or fail. Returns UNC_OK, UNC_ERR_TRUNCATED
 * (clean EOF hit first) or UNC_ERR_IO. */
int unc_read_full(UncIO *io, void *buf, int32_t len);

/* Read exactly len bytes at absolute offset pos. */
int unc_read_at(UncIO *io, unc_off_t pos, void *buf, int32_t len);

/* The container's size as a format that addresses 32 bits sees it.
 * Clamped to UNC_U32_MAX, which is exactly as tight a bound as the
 * true size for every offset such a format can form — and which is
 * UNC_SIZE_UNKNOWN, so a container past 4 GiB reads to these parsers
 * as one whose length the host did not state. That is the same
 * leniency a streamed container gets, and none of them can address
 * far enough to be misled by it. A format that CAN address further
 * (zip, tar) calls io->size directly and carries unc_off_t. */
uint32_t unc_io_size32(UncIO *io);

/* Skip len bytes forward from the current position (via seek). */
int unc_skip(UncIO *io, uint32_t len);

/* ------------------------------------------------------------------ */
/* Allocation helpers                                                 */
/* ------------------------------------------------------------------ */

static inline void *unc_alloc(UncAlloc *al, uint32_t size)
{
    return al->alloc(al->ctx, size);
}

static inline void unc_free(UncAlloc *al, void *p)
{
    if (p) al->free(al->ctx, p);
}

/* ------------------------------------------------------------------ */
/* Progress pump                                                      */
/* ------------------------------------------------------------------ */

/* Decoders call this every UNC_PROGRESS_STEP input bytes. The one     */
/* place the step is set: how long a click on the Macintosh waits, and  */
/* nothing else depends on its size (FORMATS.md, *How long a click      */
/* waits*; DECISIONS.md 2026-11-06, *the step a click waits for*).      */
#define UNC_PROGRESS_STEP 512u
/* The buffer a stored fork is copied through. Its own constant, so the */
/* step can move without moving a format's memory.                      */
#define UNC_COPY_BUF 8192u

typedef struct UncProgressState {
    UncProgress *prog;       /* may be NULL */
    uint32_t     total;      /* archive size or UNC_SIZE_UNKNOWN */
    uint32_t     done;       /* bytes consumed so far */
    uint32_t     since_tick; /* bytes since last tick */
    uint32_t     hold;       /* nonzero: accumulate, but do not tick */
    uint32_t     from, part; /* `part` nonzero: a password is being tried
                              * (unc_trial) */
} UncProgressState;

/* What is decoded from here on, `span` bytes of input, only tells whether a
 * password is right: the ticks say how much of that is done
 * (UNC_PROGRESS_KEY), and after unc_trial_end none of it was read. */
static inline void unc_trial(UncProgressState *ps, uint32_t span)
{
    ps->from = ps->done;
    ps->part = span / 100u + 1u;
}
static inline void unc_trial_end(UncProgressState *ps)
{
    ps->done = ps->from;
    ps->part = 0;
}

/* How far a key is, in hundredths. `ps` may be NULL. */
static inline int unc_key_tick(const UncProgressState *ps, uint32_t pct)
{
    return ps && ps->prog && ps->prog->tick &&
           !ps->prog->tick(ps->prog->ctx, pct, UNC_PROGRESS_KEY)
           ? UNC_ERR_ABORTED : UNC_OK;
}

/* Account for n consumed input bytes; fires prog->tick at bounded
 * intervals, unless ps->hold is set. Returns UNC_OK or UNC_ERR_ABORTED. */
int unc_progress_add(UncProgressState *ps, uint32_t n);

/* Fire prog->tick at an explicit position, ignoring both the interval
 * check and ps->hold. Returns UNC_OK or UNC_ERR_ABORTED; tolerates a
 * NULL ps.
 *
 * This exists for decoders whose input position is a bad description of
 * their progress. Arsenic decodes a whole block from the input and only
 * then walks it into output, so the input pump runs to the end of the
 * fork and then goes silent for as long as the walk takes — minutes,
 * under the sampled index. Such a decoder sets ps->hold, keeps the
 * input pump quiet, and reports its own position interpolated across
 * the fork's input span instead. The number the UI sees stays in one
 * unit (bytes of archive consumed) and stays monotonic. */
int unc_progress_at(UncProgressState *ps, uint32_t done);

/* ------------------------------------------------------------------ */
/* Ciphers (src/unc_crypt.c)                                          */
/*                                                                    */
/* One state struct for all seven, because a decoder does not care     */
/* which it is reading through: it attaches a UncCrypt to its UncBufIn */
/* and every refill is decrypted before the decoder sees a byte.       */
/* ------------------------------------------------------------------ */

enum {
    UNC_CRYPT_NONE = 0,
    UNC_CRYPT_XOR,        /* ARC: password repeated over the stream    */
    UNC_CRYPT_PIT_XOR,    /* PackIt PMa5                               */
    UNC_CRYPT_PIT_DES,    /* PackIt PMa6                               */
    UNC_CRYPT_SIT_DES,    /* StuffIt classic fork cipher               */
    UNC_CRYPT_SIT_CBC,    /* StuffIt 2.x `DES`: standard DES in CBC     */
    UNC_CRYPT_SIT_NEWDE,  /* StuffIt 2.x `NewDE`: StuffItDES in CBC     */
    UNC_CRYPT_RC4,        /* StuffIt 5                                 */
    UNC_CRYPT_ZIP,        /* PKWARE's zip stream cipher                */
    UNC_CRYPT_CPT,        /* Compact Pro's 64-bit CRC keystream        */
    UNC_CRYPT_AES,        /* WinZip's AES, in counter mode             */
    UNC_CRYPT_SES         /* zip's strong encryption: AES in CBC       */
};

/* HMAC-SHA1: two saved SHA-1 states, so the outer hash never re-keys.
 * Only WinZip's AES uses it — for the key derivation and for the ten
 * bytes of authentication code an AES entry ends with. */
typedef struct UncSha1 {
    uint32_t h[5];
    uint32_t len;          /* bytes hashed so far */
    uint8_t  buf[64];
    uint32_t have;
} UncSha1;

typedef struct UncHmac {
    UncSha1 in, out;
} UncHmac;

#define UNC_SIT5_KEYLEN 5      /* 40 bits, all StuffIt 5 uses          */

typedef struct UncCrypt {
    int      kind;
    uint32_t blocksize;    /* 1, or 8 for the two block ciphers: what
                            * a refill must be a whole number of      */
    uint8_t  key[UNC_PASSWORD_MAX];  /* XOR / PackIt key material.
                            * A whole password long, not eight: ARC
                            * repeats the password itself, and a key cut
                            * to eight decodes a longer one to rubbish. */
    uint16_t keylen;
    uint8_t  ks[16][8];    /* DES subkeys, eight six-bit groups a round */
    uint32_t a, b, c, d;   /* StuffIt classic fork cipher state         */
    uint8_t  s[256];       /* RC4                                       */
    uint8_t  si, sj;
    uint32_t k0, k1, k2;   /* zip                                       */
    uint32_t hi, lo;       /* Compact Pro's 64-bit register             */
    /* WinZip AES: the expanded key (15 rounds at most), the counter and
     * its keystream block, and the authentication state. */
    uint8_t  rk[16 * 15];
    int      aesrounds;
    uint8_t  ctr[16], ctrbuf[16], ctrpos;
    UncHmac  hmac;
    /* The one 2 KB table the two DES variants and Compact Pro's CRC-64
     * read a round or a byte through — built at key setup into a heap
     * block the caller frees with unc_crypt_free, from 544 B of S boxes
     * and P. Resident as three const tables it was 6 KB of A5 world on
     * every extraction, for entries nothing in the corpus has
     * (DECISIONS.md 2026-09-19). Preserved across crypt_clear; the
     * ciphers that need none leave it NULL. */
    uint32_t *tab;
    int      tabkind;
    UncProgressState *ps;  /* told how WinZip's key gets on; may be NULL, and
                            * is the caller's to set before each key */
} UncCrypt;

/* Before the first key: no cipher, no table. Every host of a UncCrypt
 * calls this once, because the struct usually sits inside a buffer that
 * was never zeroed. */
static inline void unc_crypt_init(UncCrypt *cr)
{
    cr->kind = UNC_CRYPT_NONE;
    cr->tab = NULL;
    cr->tabkind = 0;
}

/* Reset a UncCrypt to `kind` (the table it holds stays, for the caller to
 * free): what every key setup starts with. Not static, because zip's lives
 * in a file of its own (unc_crypt_zip.c). */
void unc_crypt_clear(UncCrypt *cr, int kind, uint32_t blocksize);

/* Give the table back. Safe on a UncCrypt that never needed one. */
void unc_crypt_free(UncCrypt *cr, UncAlloc *al);

void unc_crypt_xor(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen);
void unc_crypt_packit_xor(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen);
/* The three that build a table take the allocator and can fail with
 * UNC_ERR_MEM — per entry, like any other allocation. */
int  unc_crypt_packit_des(UncCrypt *cr, UncAlloc *al, const uint8_t *pw,
                          uint16_t pwlen);
int  unc_crypt_zip(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen);
int  unc_crypt_cpt(UncCrypt *cr, UncAlloc *al, const uint8_t *pw,
                   uint16_t pwlen);
void unc_crypt_zip_update(UncCrypt *cr, uint8_t plain);
void unc_crypt_rc4(UncCrypt *cr, const uint8_t *key, uint16_t keylen);
int  unc_crypt_sit5_key(const uint8_t *pw, uint16_t pwlen,
                        const uint8_t hash[UNC_SIT5_KEYLEN],
                        uint8_t out[UNC_SIT5_KEYLEN]);
/* Private File: RC4 under the first `keylen` (1..16) bytes of
 * MD5(password). */
void unc_crypt_pf(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen,
                  uint16_t keylen);
/* `scheme` picks what the FORK is encrypted with — the key derivation
 * above it is the same for all three, measured 2026-10-02 on archives
 * StuffIt Deluxe 2.0.1 and 3.5.1 wrote (FORMATS.md, *The three ways
 * 2.0.1 encrypts*). */
#define UNC_SIT_SCHEME_FEEDBACK 0   /* 3.5's built-in: the 8-byte XOR  */
#define UNC_SIT_SCHEME_DES      1   /* 2.x `DES`: standard DES, CBC    */
#define UNC_SIT_SCHEME_NEWDE    2   /* 2.x `NewDE`: StuffItDES, CBC    */
int  unc_crypt_sit(UncCrypt *cr, UncAlloc *al, const uint8_t *pw,
                   uint16_t pwlen, const uint8_t entrykey[16],
                   const uint8_t mkey[8], int scheme);
int  unc_crypt_winzip_aes(UncCrypt *cr, const uint8_t *pw, uint16_t pwlen,
                          const uint8_t *salt, int keybytes,
                          const uint8_t verifier[2]);
/* Zip's strong encryption (src/unc_crypt_ses.c), from `io` at an entry's
 * data: reads the header there, whose length goes into `*used`, and tries the
 * password. Its tables are `cr->tab`, the caller's to free. */
int  unc_crypt_ses(UncCrypt *cr, UncAlloc *al, UncIO *io, const uint8_t *pw,
                   uint32_t pwlen, uint32_t crc, uint32_t usize,
                   uint32_t csize, uint32_t *used);
void unc_crypt_ses_run(UncCrypt *cr, uint8_t *buf, uint32_t len);
void unc_hmac_update(UncHmac *m, const uint8_t *p, uint32_t n);
/* Test hooks; nothing in the engine calls these. */
void unc_hmac_init_test(UncHmac *m, const uint8_t *key, uint32_t keylen);
void unc_pbkdf2_test(const uint8_t *pw, uint32_t pwlen,
                     const uint8_t *salt, uint32_t saltlen,
                     uint32_t iterations, uint8_t *out, uint32_t outlen);
void unc_aes_encrypt_test(UncCrypt *cr, const uint8_t *key, int keybytes,
                          uint8_t block[16]);
void unc_hmac_final(UncHmac *m, uint8_t out[20]);

/* Decrypt `len` bytes in place; `pos` is buf[0]'s offset within the
 * encrypted stream (used by the two position-keyed ciphers, ignored by
 * the stateful ones, which require sequential calls). */
void unc_crypt_apply(UncCrypt *cr, uint8_t *buf, uint32_t len, uint32_t pos);

/* MD5 of a short message. Exposed for the unit tests, which grade it
 * against published digests. */
void unc_md5(const uint8_t *msg, uint32_t len, uint8_t out[16]);

/* ------------------------------------------------------------------ */
/* Buffered byte-wise input reader                                    */
/* Many decoders consume input a byte at a time; UncBufIn batches the */
/* io->read calls and drives the progress pump on each refill.        */
/* ------------------------------------------------------------------ */

typedef struct UncBufIn {
    UncIO            *io;
    UncProgressState *ps;    /* may be NULL */
    uint8_t          *buf;   /* caller-provided storage */
    uint32_t          cap;
    uint32_t          len;   /* bytes of buf handed out so far: all of them,
                              * or a slice more at each call of next_slow */
    uint32_t          full;  /* valid bytes in buf */
    uint32_t          slice; /* the most handed out at once */
    uint32_t          pos;   /* read cursor */
    uint32_t          lenfed; /* total bytes handed out so far, so that
                              * `lenfed - len` is where buf begins */
    uint32_t          limit; /* max bytes to pull from io (default ~0u):
                              * bounds a substream (e.g. one compressed
                              * fork) so corrupt data cannot read past
                              * its end into unrelated bytes */
    UncCrypt         *crypt; /* NULL: the stream is plaintext. Set AFTER
                              * unc_bufin_init and BEFORE the first read:
                              * a refill already in the buffer is not
                              * revisited. Every refill is decrypted as
                              * it arrives, so no decoder above this
                              * knows the difference. */
    int               err;   /* sticky: UNC_OK until EOF/error */
} UncBufIn;

void unc_bufin_init(UncBufIn *b, UncIO *io, UncProgressState *ps,
                    uint8_t *storage, uint32_t cap);

/* Returns next byte (0..255), or -1 with b->err set to
 * UNC_ERR_TRUNCATED (EOF), UNC_ERR_IO, or UNC_ERR_ABORTED. */
int unc_bufin_next_slow(UncBufIn *b);

/* Absolute position in the stream, and forward-only seeking to one. */
void unc_bufin_init_mem(UncBufIn *b, const uint8_t *mem, uint32_t len);
uint32_t unc_bufin_tell(const UncBufIn *b);
int unc_bufin_skip_to(UncBufIn *b, uint32_t abs);

static inline int unc_bufin_next(UncBufIn *b)
{
    if (b->pos < b->len) return b->buf[b->pos++];
    return unc_bufin_next_slow(b);
}

/* The bytes that are already in the buffer: *p is set to the first of
 * them and their count returned, which is 0 when the buffer is spent —
 * the caller's cue to go through unc_bufin_next, refill and ask again.
 * unc_bufin_drop consumes n of them. BinHex takes a whole 64-character
 * line this way, and the stored copies (zip, StuffIt, DiskDoubler) a
 * buffer at a time, rather than pay the bounds test and the cursor store
 * once per byte (FORMATS.md, *Stored copies*). */
static inline uint32_t unc_bufin_span(const UncBufIn *b, const uint8_t **p)
{
    *p = b->buf + b->pos;
    return b->len - b->pos;
}

static inline void unc_bufin_drop(UncBufIn *b, uint32_t n)
{
    b->pos += n;
}

/* The next byte WITHOUT consuming it, or -1 at EOF (which sets the
 * sticky error, as reading it would have). One byte of lookahead is
 * enough for the only caller: unc_readline, which has to take CRLF as a
 * single terminator. */
static inline int unc_bufin_peek(UncBufIn *b)
{
    int c;
    if (b->pos < b->len) return b->buf[b->pos];
    c = unc_bufin_next_slow(b);
    if (c < 0) return -1;
    b->pos--;                       /* next_slow refilled, then consumed */
    return c;
}

/* ------------------------------------------------------------------ */
/* Text line reader (unc_util.c)                                      */
/*                                                                    */
/* CR, LF and CRLF all end a line, and a last line need not be        */
/* terminated at all — and the one a btoa file saved on a Mac needed  */
/* (FORMATS.md, "btoa").                                              */
/* Source: reference/deark/src/deark-dbuf.c (MIT), dbuf_find_line —   */
/* CR alone, LF alone and CR+LF each end a line, a line with no EOL   */
/* at end of file is still a line, and nothing at all is not one. The */
/* same file this header already cites four lines down for the bit    */
/* reader; it was macutils' readline.c until 2026-10-05, when the     */
/* 2026-09-27 sweep that had asked deark about one of these four      */
/* rules was asked about this one too (DECISIONS.md 2026-10-05, *the  */
/* negative that was about one rule*).                                */
/* Unlike the readers inside fmt_uu.c and fmt_btoa.c, this            */
/* one consumes CRLF as ONE terminator instead of letting the LF come  */
/* back as an empty line: those two formats may ignore a blank line    */
/* anywhere, and MIME may not — a blank line is where a part's headers */
/* stop and its body starts.                                          */
/*                                                                    */
/* Fills buf (cap bytes, NUL-terminated) and *len with the line, minus */
/* the terminator; a longer line is truncated and the rest skipped.    */
/* *eof is set once the stream ends. Returns UNC_ERR_TRUNCATED when    */
/* there was nothing left to read at all.                             */
/* ------------------------------------------------------------------ */
int unc_readline(UncBufIn *in, uint8_t *buf, int32_t cap, int32_t *len,
                 int *eof);

/* UNC_INLINE — inline this helper at every call site, whatever the
 * optimiser would decide. `static inline` alone is a hint: at the
 * overlays' -Os (tools/overlay/mkoverlay.sh) GCC emitted unc_bitin_bit
 * and unc_bitin_fill out of line in nine and two files and CALLED them
 * per bit. Forced in: -lh1-/method 5 -21 %, implode -25 %, method 6
 * -31 % of Mac Plus engine ticks for +1,160 B across the images
 * (FORMATS.md, *Inlining the shared readers*; DECISIONS.md 2026-11-09,
 * *the inline the compiler declined*). Measured per helper: the same
 * mark on unc_bufin_next and unc_fork_put was not kept. */
#if defined(__GNUC__)
#define UNC_INLINE inline __attribute__((always_inline))
#else
#define UNC_INLINE inline
#endif

/* unc_bufin_next with its fast path forced in, for the one per-byte read
 * of a decoder that measured a gain from it alone: LZ4's lz_in, -2.9 %
 * (FORMATS.md, *Stored copies*). On every call site the same mark was
 * +3,500 B (FORMATS.md, *Inlining the shared readers*). */
static UNC_INLINE int unc_bufin_next_hot(UncBufIn *b)
{
    if (b->pos < b->len) return b->buf[b->pos++];
    return unc_bufin_next_slow(b);
}

/* ------------------------------------------------------------------ */
/* MSB-first bit reader over UncBufIn                                 */
/* (Classic Mac compressors emit bits high-to-low within each byte.)  */
/* Source: reference/deark/src/deark-dbuf.c (MIT) — de_bitreader and  */
/* de_bitbuf_lowlevel, the same design in the same two modes: a right- */
/* aligned buffer refilled a byte at a time, the next bits taken with  */
/* >> nbits_in_bitbuf & mask in MSB mode and off the bottom in LSB     */
/* mode, and de_bitreader_skip_to_byte_boundary where this has         */
/* unc_bitin_align. It was macutils' de_huffman.c (getbit_be) and     */
/* XADMaster's CSInputBuffer.h until 2026-09-27.                       */
/* ------------------------------------------------------------------ */

typedef struct UncBitIn {
    UncBufIn *in;
    uint32_t  bitbuf;   /* up to 32 buffered bits. MSB mode: the next bit
                         * is at position nbits-1, so bits are right-
                         * aligned and a refill shifts in at the bottom.
                         * LE mode: the next bit is at position 0 and a
                         * refill ors in above.                          */
    int32_t   nbits;
    int       le;       /* LSB-first bit order within each byte
                         * (StuffIt method 13; everything else is MSB) */
    int       err;      /* sticky */
} UncBitIn;

void unc_bitin_init(UncBitIn *b, UncBufIn *in);
void unc_bitin_init_le(UncBitIn *b, UncBufIn *in);
/* Next single bit (0/1), or -1 with err set.
 *
 * Inline for the same reason unc_bufin_next is: this is called once per
 * BIT by every canonical-Huffman format (Compact Pro, DiskDoubler, Now
 * Compress, StuffIt methods 3/13, LZH) and several times per symbol by
 * Arsenic's renormalisation, and seven calls in eight need nothing but
 * the buffered byte. Callgrind put 2.1-13.7 % of various runs in the
 * call itself.
 *
 * The REFILL is inline too, and that is not incidental: a version whose
 * refill was an out-of-line unc_bitin_bit_slow() measured 3.1-6.6 %
 * WORSE than the plain function on Compact Pro, DiskDoubler and Now
 * Compress, because the opaque call forced bitbuf/nbits/le to be
 * reloaded around every eighth bit — and unc_canon_decode compiles in
 * the same translation unit unc_bitin_bit used to live in, where gcc
 * was already inlining the whole of it with that state in registers.
 * The refill's own byte read stays unc_bufin_next, which -Os may call:
 * spelling it out here too was 0-3 % for ~1 KB more, not kept. */
static UNC_INLINE int unc_bitin_bit(UncBitIn *b)
{
    if (b->nbits == 0) {
        int byte = unc_bufin_next(b->in);
        if (byte < 0) { b->err = b->in->err; return -1; }
        b->bitbuf = (uint32_t)byte;
        b->nbits = 8;
    }
    b->nbits--;
    if (b->le) {
        int bit = (int)(b->bitbuf & 1u);
        b->bitbuf >>= 1;
        return bit;
    }
    return (int)((b->bitbuf >> b->nbits) & 1u);
}

/* Top up bitbuf to at least `n` bits (n <= 24) from bytes ALREADY in the
 * UncBufIn's window, and say whether it got there.
 *
 * "Already in the window" is the whole design. It never calls into io, so
 * it cannot pull a byte across a substream's `limit`, cannot set the
 * sticky error early, and cannot turn a stream that ends exactly on a
 * symbol boundary into a truncation. At a window boundary it simply
 * fails and the caller takes its bit-at-a-time path, which is correct
 * whatever is buffered. The two functions that convert a bit position
 * back into a byte position — unc_bitin_align and unc_bitin_bytepos —
 * count whole buffered bytes rather than discarding them, so a caller
 * that byte-aligns and asks where it is gets the same answer it did when
 * nothing was ever buffered ahead. */
static UNC_INLINE int unc_bitin_fill(UncBitIn *b, int n)
{
    UncBufIn *in = b->in;
    while (b->nbits < n) {
        uint32_t byte;
        if (in->pos >= in->len) return 0;
        byte = in->buf[in->pos++];
        if (b->le) b->bitbuf |= byte << b->nbits;
        else       b->bitbuf = (b->bitbuf << 8) | byte;
        b->nbits += 8;
    }
    return 1;
}
/* Next n bits (n <= 24) as an MSB-first integer, or -1 with err set.
 * (MSB mode only.) */
int32_t unc_bitin_bits(UncBitIn *b, int n);
/* Next n bits assembled LSB-first (first bit read = bit 0), n <= 24.
 * (LE mode only; CSInputNextBitStringLE semantics.) */
int32_t unc_bitin_bits_le(UncBitIn *b, int n);
/* Discard buffered bits up to the next byte boundary. */
void unc_bitin_align(UncBitIn *b);
/* Bytes consumed from the underlying io up to the current bit
 * position (byte-aligned reads only; call unc_bitin_align first). */
uint32_t unc_bitin_bytepos(const UncBitIn *b);

/* ------------------------------------------------------------------ */
/* Bit-serialized Huffman (prefix) trees                              */
/* Used by PackIt, StuffIt method 3 and DiskDoubler method 4:         */
/* serialized depth-first, one bit per node — 1 = leaf followed by 8  */
/* value bits, 0 = internal node (zero branch first, then one).       */
/* Source since 2026-09-20: docs/formats/serialized-huffman-tree.md,  */
/* this project's own description, derived from the three formats'    */
/* output by experiment (tools/derive_huffman_tree.py). NOTICE has    */
/* said so since that day; this comment still named parseTree and     */
/* read_sub_tree until 2026-09-26.                                    */
/* ------------------------------------------------------------------ */

/* macutils sizes its node pool at 515 "because StuffIt Classic needs
 * more than the needed 511"; internal nodes only need child slots. */
#define UNC_HUFF_MAX_INTERNAL 320

/* The same trade on the other Huffman decoder, and the same answer:
 * 8 -> 10 is 8.7 % of derived-EmpireBuilderDemo.sit and 11 only 1.2 %
 * more. Entries are uint16_t here (the symbol is stored), so the table
 * is 2 KB. The length is packed into the low four bits, which holds any
 * K up to 15. */
#define UNC_HUFF_FAST_BITS 10

typedef struct UncHuff {
    /* child[side][node]: value >= 0 is a node index, < 0 is a leaf
     * holding symbol -(value+1). */
    int16_t child[2][UNC_HUFF_MAX_INTERNAL];
    int16_t nnodes;
    int16_t root;       /* node index, or negative leaf code */
    /* Next UNC_HUFF_FAST_BITS bits -> (symbol << 4) | length, or 0 when
     * the code is longer than that and the walk below has to run. The
     * symbol IS stored here, unlike the canonical decoder's table: this
     * tree is arbitrary, so there is no arithmetic that recovers it.
     * Eight bits and 255 symbols fit a uint16_t with room for the
     * length. Zero throughout when the root is a bare leaf, because
     * that case must consume NO bits and a table entry cannot say so. */
    uint16_t fast[1u << UNC_HUFF_FAST_BITS];
    int16_t  fastok;
} UncHuff;

/* Build from the serialized form. Iterative (explicit stack), caps
 * the node count; returns UNC_OK or UNC_ERR_CORRUPT/bit error. */
int unc_huff_read_tree(UncHuff *h, UncBitIn *bi);

/* Decode one symbol (0..255), or -1 with bi->err/corrupt. */
int unc_huff_decode(const UncHuff *h, UncBitIn *bi);

/* ------------------------------------------------------------------ */
/* Canonical (code-length) Huffman codes                              */
/* Codes assigned in (length, symbol) order, shortest code all-zeros; */
/* MSB-first. Compact Pro serializes 4-bit lengths, two to a byte     */
/* behind a count byte (docs/formats/compact-pro.md, correction 1),   */
/* and writes trailing codes it never uses, so an incomplete set is   */
/* legal — see unc_huffman.c, which says where that comes from.       */
/* Source since 2026-09-19: reference/notes/rfc1951.txt section       */
/* 3.2.2 and reference/notes/puff.c. NOTICE has said so since that    */
/* day; this comment still named XADPrefixCode.m and cpt_readHuff     */
/* until 2026-09-26.                                                  */
/* ------------------------------------------------------------------ */

#define UNC_CANON_MAX_SYMS 384
#define UNC_CANON_MAX_BITS 31   /* method-13 tables reach 18; the
                                 * serialized form could go higher */

/* Bits looked up at once by unc_canon_decode's fast path, and the size of
 * the table that answers them: 1 byte per entry, so 1 KB.
 *
 * TEN rather than eight, measured. Eight covers every code of eight bits
 * or fewer, which for a 256-symbol alphabet is most of the symbols
 * decoded — but Now Compress codes 0x122 of them and DiskDoubler DDn 257,
 * and there the tail past eight bits is where the time was. Going 8 -> 10
 * is another 17.0 % of a Now Compress run, 8.0 % of DiskDoubler and 7.8 %
 * of Compact Pro; 11 adds 2.7 % more and 12 a further 0.7 %, for two and
 * four times the table. The build cost is 1 << K writes per code table,
 * and archives of many small entries were checked for it: keyAhead.cpt
 * got FASTER at 10, so the fill is not what those pay. */
#define UNC_CANON_FAST_BITS 10
#define UNC_CANON_FAST_MASK ((1u << UNC_CANON_FAST_BITS) - 1u)

/* The LSB-first table's width (UncCanon, `fast.le`): 512 two-byte
 * entries are the 1 KB the MSB-first table's 1,024 lengths take. On
 * StuffIt method 13, its one user, 4.1-5.0 % of symbols have ten-bit
 * codes and walk because of it (measured 2026-11-10, three archives;
 * DECISIONS.md 2026-11-10, *the peek that was turned round*). */
#define UNC_CANON_LE_BITS 9
#define UNC_CANON_LE_MASK ((1u << UNC_CANON_LE_BITS) - 1u)

typedef struct UncCanon {
    uint16_t count[UNC_CANON_MAX_BITS + 1]; /* codes per bit length */
    uint32_t first[UNC_CANON_MAX_BITS + 1]; /* first code value per length */
    /* Where length l's codes start in sym[], LESS first[l], mod 2^16: a
     * code of length l is then sym[(int16_t)(code + cdelta[l])], one add
     * and no compare. Exact while the true index is below 32,768; the
     * largest alphabet is LZH's 510 literals.
     * It was the start alone (`cbase`) until 2026-11-10; the subtraction
     * per symbol is what moved into the build. */
    uint16_t cdelta[UNC_CANON_MAX_BITS + 1];
    int16_t *sym;                           /* symbols in (len,sym) order */
    int16_t  maxlen;
    /* The fast table, one of two layouts in the same 1 KB.
     *
     * MSB-first (unc_canon_build/_ext): the next UNC_CANON_FAST_BITS
     * bits -> the length of the code that starts there, or 0 when it is
     * longer than that and the bit-at-a-time walk has to run. The symbol
     * itself is not stored: codes of one length are consecutive from
     * first[l], so it is sym[code + cdelta[l]], which is two shifts and
     * an add against the 1 KB more a symbol per entry would cost.
     *
     * LSB-first (unc_canon_build_le): the next UNC_CANON_LE_BITS bits,
     * as they leave the stream, index (symbol << 4) | length directly,
     * each code stored at its bit-reversed positions as zlib does, so
     * nothing is turned round per symbol; 0 is a walk. Nine bits rather
     * than ten, so that the entries fit the bytes `len` has. */
    union {
        uint8_t  len[1u << UNC_CANON_FAST_BITS];
        uint16_t le[1u << UNC_CANON_LE_BITS];
    } fast;
    int16_t  symstore[UNC_CANON_MAX_SYMS];  /* what `sym` points at unless
                                             * the caller supplied storage */
} UncCanon;

/* Build from per-symbol code lengths (0 = unused). Incomplete codes
 * are allowed; over-subscribed ones return UNC_ERR_CORRUPT. */
int unc_canon_build(UncCanon *c, const uint8_t *lengths, int32_t nsyms);

/* The same, over symbol storage the caller owns: for an alphabet
 * larger than UNC_CANON_MAX_SYMS (LZH's 510 literals). `le` non-zero
 * builds the fast table for a stream read LSB-first (unc_bitin_init_le);
 * a table built one way decodes only a reader of that direction. One
 * function with a flag rather than two because an overlay reaches the
 * codecs only through the host vector, where an entry is resident A5. */
int unc_canon_build_ext(UncCanon *c, const uint8_t *lengths, int32_t nsyms,
                        int16_t *symbuf, int32_t symcap, int le);

/* The same as unc_canon_build, for a stream read LSB-first
 * (unc_bitin_init_le): the fast table in its `le` layout. */
static inline int unc_canon_build_le(UncCanon *c, const uint8_t *lengths,
                                     int32_t nsyms)
{
    return unc_canon_build_ext(c, lengths, nsyms, c->symstore,
                               UNC_CANON_MAX_SYMS, 1);
}

/* Decode one symbol, or -1 with bi->err set / on an invalid code. */
int unc_canon_decode(const UncCanon *c, UncBitIn *bi);

/* ------------------------------------------------------------------ */
/* Unix compress(1)-compatible LZW (see unc_lzw.c)                    */
/* StuffIt method 2 (14-bit, block mode) and .Z (params from header). */
/* ------------------------------------------------------------------ */

typedef struct UncLzw {
    UncBufIn *in;
    UncAlloc *al;           /* kept for the growth safety net */
    uint8_t  *mem;          /* single allocation, see unc_lzw_init */
    uint16_t *parent;       /* [capsymbols] */
    uint8_t  *chr;          /* [capsymbols] */
    uint8_t  *len;          /* [capsymbols] string length, 255 = "or more" */
    uint32_t  bitbuf;       /* LSB-first bit accumulator */
    int32_t   nbits;
    /* maxsymbols is the DECLARED ceiling (1 << maxbits) and governs
     * decode semantics — code-width growth and the table-full point —
     * so it must not be lowered. capsymbols is what is allocated. */
    int32_t   capsymbols;
    int32_t   maxsymbols, numsymbols, reserved;
    int32_t   prevsymbol;
    int32_t   symbolsize;   /* current code width in bits */
    uint32_t  symbolcounter;
    /* A string longer than the caller's buffer is handed over in
     * pieces: pendsym/pendn/pende say which one and how far in. */
    int32_t   pendsym, pendn, pende;
    int32_t   pendtop;      /* the string ends with topbyte (see unc_lzw.c) */
    uint8_t   topbyte;
    uint8_t   lastfirst;    /* first byte of the string last handed over */
    int       blockmode;
} UncLzw;

/* insize is the compressed size of the stream in bytes, or 0 when it is
 * not known; it only sizes the initial allocation and never changes the
 * decoded output. See unc_lzw.c. */
int  unc_lzw_init(UncLzw *z, UncAlloc *al, UncBufIn *in,
                  int maxbits, int blockmode, uint32_t insize);
void unc_lzw_free(UncLzw *z, UncAlloc *al);
int32_t unc_lzw_read(UncLzw *z, uint8_t *out, int32_t want);

/* ------------------------------------------------------------------ */
/* CRC primitives (per-format tables live with their decoders)        */
/* ------------------------------------------------------------------ */

/* CRC-16/XMODEM: poly 0x1021, init 0, no reflection, no final xor.
 * Used by MacBinary II and BinHex 4.
 * Source: reference/notes/binhex40_lewis.txt, section "CRCs". The
 * table is checked against that polynomial by
 * tools/check_crc_tables.py; see src/unc_crc_xmodem.c, which an image
 * that calls it lists and the resident build does not link (DECISIONS.md
 * 2026-12-21, *the three CRC tables*); likewise unc_crc_arc.c and
 * unc_crc_32.c below. */
uint16_t unc_crc16_xmodem(uint16_t crc, const uint8_t *buf, int32_t len);

/* CRC-16/ARC: poly 0xA001 (reflected), init 0, no final xor.
 * Used by StuffIt classic (header + fork CRCs).
 * Source: the polynomial itself — deark and lhasa each build this
 * table from 0xA001, as tools/check_crc_tables.py does here.
 * Check value: 0xBB3D over "123456789". */
uint16_t unc_crc16_arc(uint16_t crc, const uint8_t *buf, int32_t len);

/* CRC-32 (IEEE, reflected, poly 0x04C11DB7 => table 0xEDB88320,
 * init 0xFFFFFFFF, final xor 0xFFFFFFFF handled by caller).
 * Used by Arsenic, gzip, zip.
 * Source: reference/notes/zip_appnote.txt, which states the
 * polynomial and the 0xdebb20e3 residue. */
uint32_t unc_crc32(uint32_t crc, const uint8_t *buf, int32_t len);

/* The initial value that definition calls for. The final xor is the
 * same number and is written `~crc` at the call sites; neither is a
 * ceiling, and naming this one keeps it out of a search for one. */
#define UNC_CRC32_INIT 0xFFFFFFFFu

/* ------------------------------------------------------------------ */
/* Sink helpers                                                       */
/* ------------------------------------------------------------------ */

void unc_entry_clear(UncEntryInfo *e);

/* What a packed file's own record still holds of the original (UncOwn), for a
 * format that stores none of it. Here and not in unc_util.c: two images use
 * it, and the resident code would pay. */
static inline void unc_entry_own(UncEntryInfo *e, const UncOwn *w)
{
    int i;
    if (!w) return;
    e->backup_date = w->backup;
    e->locked = w->locked;
    for (i = 0; i < 16; i++) e->finder_info[16 + i] = w->fx[i];
    e->meta |= UNC_META_FXINFO | UNC_META_BACKUP;
    /* The label may have been changed since. */
    e->finder_flags = (uint16_t)((e->finder_flags & 0xFFF1u) |
                                 (w->flags & 0x000Eu));
    if (e->meta & UNC_META_FINFO)
        e->finder_info[9] = (uint8_t)e->finder_flags;
    if (w->comment_len) {
        e->comment = w->comment;
        e->comment_len = w->comment_len;
    }
}

/* UTF-8, with a character past ASCII in it? 0 for neither.
 * Here and not in unc_util.c, as unc_entry_own is: zip's image and tar's. */
static inline int unc_utf8_is(const uint8_t *p, uint32_t n)
{
    int more = 0, any = 0;
    for (; n; n--, p++) {
        if (more) {
            if ((*p & 0xC0u) != 0x80u) return 0;
            more--;
        } else if (*p >= 0x80) {
            if (*p < 0xC2 || *p > 0xF4) return 0;
            more = *p < 0xE0 ? 1 : *p < 0xF0 ? 2 : 3;
            any = 1;
        }
    }
    return any && !more;
}

/* Easy-GZ and Easy-BZ keep the type and creator in the packed file's Get Info
 * comment, `[TEXT/ttxt]`. Source: what Easy-GZ 1.1 and Easy-BZ 1.0 wrote on
 * Mac OS 9.2 (tools/vmac/os9doc.py). */
static inline void unc_entry_note(UncEntryInfo *e, const UncOwn *w)
{
    if (w && w->comment_len == 11 && w->comment[0] == '[' &&
        w->comment[5] == '/' && w->comment[10] == ']') {
        e->type = unc_get_u32be(w->comment + 1);
        e->creator = unc_get_u32be(w->comment + 6);
    }
}
int  unc_entry_set_name(UncEntryInfo *e, const uint8_t *name, uint32_t len);

/* Set e->name to an already-formed '/'-separated path verbatim (no
 * component swap: the bytes were produced by unc_entry_path_append or
 * come from a format whose names natively use '/', like zip/tar). */
void unc_entry_set_path(UncEntryInfo *e, const uint8_t *path, uint32_t len);

/* Append one Mac path component to e->name ('/'-separated path),
 * applying the classic reversible '/'->':' swap to the component
 * (':' cannot occur in an HFS name, '/' can — see DECISIONS.md M4).
 * Truncates at UNC_NAME_MAX, setting e->name_truncated. */
void unc_entry_path_append(UncEntryInfo *e, const uint8_t *comp, uint32_t len);

/* Is this per-entry status one that ends the whole walk? A decoder
 * failure belongs to its entry and the next one is still worth trying;
 * a dead sink, a user who cancelled and an unreadable file do not get
 * better by reading on. Every archive walk asks this, and it was
 * written out at nineteen sites before it was a function. */
static inline int unc_fatal(int err)
{
    return err == UNC_ERR_SINK || err == UNC_ERR_ABORTED ||
           err == UNC_ERR_IO;
}

/* ------------------------------------------------------------------ */
/* A folder path being walked                                         */
/*                                                                    */
/* What an entry table needs while it descends: components joined      */
/* with '/', the classic '/'->':' swap applied per component, and a    */
/* note of the depth at which a FOLDER name was first cut to fit.      */
/* DiskDoubler, Now Compress and SuperDisk! each wrote this out        */
/* (DECISIONS.md 2026-08-27, the scaffolding audit); StuffIt and       */
/* Compact Pro do the same job through unc_entry_path_append, which is */
/* the other half of it and is what unc_path_leaf ends in.             */
/*                                                                    */
/* NO DEPTH LIMIT IS CHOSEN HERE; the one there is follows from the     */
/* path string (UNC_PATH_DEPTH_MAX, below). There was a chosen one:     */
/* `UNC_PATH_MAXDEPTH`, 24, which three formats "chose                  */
/* independently" — three transcriptions of XADMaster's number — and    */
/* which two fixed arrays here were sized by. Nothing justified it.     */
/* Measured 2026-10-07 (`tools/vmac/depthtest/`, FORMATS.md, *What the  */
/* DESTINATION actually allows*): System 6.0.8 creates 250 levels by    */
/* dirID and reads all 250 back with noErr, and HFS itself takes 89.    */
/* The one real limit is the PATH STRING — 255 bytes, which is          */
/* UNC_NAME_MAX and is also what a classic Str255 full pathname holds.  */
/* So a push fails when the string is full, which is the over-long      */
/* path `truncdepth` already reports and both hosts already shorten.    */
/*                                                                      */
/* The string does NOT bound `depth`, though this said so until         */
/* 2026-12-24 ("a push writes at least a separator"): a host's          */
/* `long_name` buffer holds 64 KB of path, and an EMPTY name pushed     */
/* onto an empty path writes nothing at all. Now Compress keeps one     */
/* counter per open level and both shapes wrote past its array. So      */
/* `depth` is bounded by its own test, at UNC_PATH_DEPTH_MAX: the       */
/* levels UNC_NAME_MAX bytes can hold, more than a Macintosh was        */
/* measured to create. A push past it is counted in `lost` exactly as   */
/* one the string had no room for, and its entries reported cut.        */
/*                                                                      */
/* Components are popped by RE-SCANNING for the separator, which is     */
/* what removed the arrays. That is unambiguous and not a guess: a '/'  */
/* inside a component is swapped to ':' on the way in, by this file's   */
/* own push and leaf, so a '/' in `buf` is always one this walker put   */
/* there. It was done by stored length until 2026-10-07, and the        */
/* storing is the whole of what a depth limit ever bought.              */
/* There is no recursion anywhere in it.                                */
/* ------------------------------------------------------------------ */

/* The deepest a path in UNC_NAME_MAX bytes can be when every level
 * costs at least its separator, and the most levels unc_path_push
 * opens whatever the buffer: anything indexed by `depth - 1` needs this
 * many slots and no more. */
#define UNC_PATH_DEPTH_MAX (UNC_NAME_MAX + 1)

struct UncCtx;

typedef struct UncPath {
    /* The path is built in ONE buffer and measured by ONE length. Which
     * buffer depends on the host: a `UncOptions.long_name` big enough to
     * beat this one is written into directly (the Linux CLI offers 64
     * KB), so the walk holds the WHOLE path and `len` is its real
     * length; otherwise this, and `len` stops at UNC_NAME_MAX.
     *
     * It was two of each until 2026-10-07 — `buf`/`len` for the path as
     * reported and a parallel `full` for the path uncut, each with its
     * own stack of per-level restore points, which is what
     * `UNC_PATH_MAXDEPTH` was sized to bound. Keeping the second one in
     * step across a pop without its array cost more than the limit ever
     * saved; writing the uncut path where the host can already see it
     * means there is no second one to keep. */
    uint8_t  buf[UNC_NAME_MAX + 1];
    uint8_t *w;
    uint32_t wcap;
    uint16_t len;
    int      depth;
    /* Depth at which a component was first cut to fit, 0 for none. A
     * leaf under it carries a path that is not the archive's even when
     * the leaf itself fitted. */
    int      truncdepth;
    /* Components the buffer had no room for at all, not yet come back
     * up. Counted rather than flagged because four of the five walks pop
     * by a COUNT — a marker record, or a level counter — so a push that
     * wrote nothing and a pop that still happened left the walk
     * SHALLOWER than it went down and misfiled every entry after it into
     * a real folder it was not in (DECISIONS.md 2026-10-07, *the pop
     * that outlived its push*). They nest, so one counter is enough. */
    int      lost;
    struct UncCtx *c;
} UncPath;

void unc_path_init(UncPath *p, struct UncCtx *c);

/* The depth the ARCHIVE asked for, which is what a walk comparing its
 * position against a level field in a record must use: `depth` alone
 * stops where the string fills and would then never come back up. */
#define unc_path_askdepth(p) ((p)->depth + (p)->lost)

/* Descend into `name`. UNC_OK, or UNC_ERR_TRUNCATED when the path string
 * had no room left for even a separator — the path is then left alone
 * and the omission is COUNTED, so ignoring the result is safe: the pop
 * this descent will be matched by undoes it rather than a level that was
 * really pushed. The entry is reported as truncated either way, which is
 * what it is. Nothing else can fail. */
int  unc_path_push(UncPath *p, const uint8_t *name, uint32_t nlen);

/* Come back up one level — or undo one omitted push, which is the same
 * level as far as the archive is concerned. */
void unc_path_pop(UncPath *p);

/* The full path of a leaf, without disturbing the stack. Where the path
 * does not fit UNC_NAME_MAX it reports the WHOLE length in
 * e->name_full_len, and hands the whole name to the host through
 * UncOptions.long_name when there is room for it (name_truncated 2). */
void unc_path_leaf(const UncPath *p, UncEntryInfo *e,
                   const uint8_t *name, uint32_t nlen);

/* ------------------------------------------------------------------ */
/* Per-format sniffers and extractors                                 */
/*                                                                    */
/* Each fmt_*.c exposes a cheap content probe and an extractor, and   */
/* both have ONE shape:                                               */
/*                                                                    */
/*   UncFormat probe(const uint8_t *head, int32_t len, UncIO *io);    */
/*   int       extract(UncCtx *c);                                    */
/*                                                                    */
/* The probe reads `head` — the first UNC_SNIFF_HEAD bytes, already   */
/* read — and answers with the format it claims or UNC_FORMAT_UNKNOWN.*/
/* `io` is there for the probes that need more than the head (a       */
/* MacBinary CRC, tar at 257, a Compact Pro trailer, a zip's EOCD);   */
/* the rest take it and ignore it, which is the price of unc_sniff    */
/* being an ORDERED TABLE rather than a chain of twenty-eight `if`s.  */
/* Returning the format rather than a flag is what lets one probe     */
/* answer for several: AppleSingle and AppleDouble share a magic.     */
/* ------------------------------------------------------------------ */

struct UncCtx;
typedef UncFormat (*UncProbe)(const uint8_t *head, int32_t len, UncIO *io);
typedef int (*UncExtract)(struct UncCtx *c);

#ifdef UNC_AT_OVERLAY
/* The Macintosh build with images dispatches every reader on UncCtx.fmt
 * (mac/ovl_shim.c): unc_run_file for a format read as a file
 * (unc_extract_as), unc_run for the reader of a set's joined stream
 * (unc_extract_segments), whose fmt is the scheme. */
int unc_run_file(struct UncCtx *c);
int unc_run(struct UncCtx *c);
#endif

/* Reading a segmented archive by the addresses it actually stores.
 *
 * Only formats that address themselves as (part, offset within that
 * part) need this — in practice zip, whose central directory stores
 * both numbers per entry. NULL for an archive read out of one file,
 * which is every other case; a decoder that finds a non-zero part
 * number with no map in hand is looking at a set it was handed one
 * member of, and should say UNC_ERR_SEGMENTED rather than guess.
 *
 * The pairs are kept as pairs. An earlier version flattened the set
 * into one address space and translated, which is the obvious thing to
 * do and costs a pass over every part to learn the sizes that make the
 * translation possible — on a one-drive Mac, a disk swap each, before
 * a byte is extracted. Keeping the pairs needs no sizes at all:
 * position, read, and roll into the next part at EOF (DECISIONS.md
 * 2026-08-09). */
typedef struct UncSegMap {
    void     *ctx;
    /* Position the stream at `off` within part `part` (1-based). An
     * `off` past that part's end rolls into the following ones, so a
     * caller may skip forward without knowing where the cuts fell.
     * Reads afterwards cross part boundaries invisibly. */
    int      (*seek_part)(void *ctx, int part, uint32_t off);
    /* Skip `n` bytes forward from wherever the stream is now. */
    int      (*skip)(void *ctx, uint32_t n);
    /* Length of part `part`, opening it if that is the only way to
     * tell. UNC_SIZE_UNKNOWN if it cannot be had. */
    uint32_t (*part_size)(void *ctx, int part);
    uint16_t  nparts;
} UncSegMap;

/* Where the password in hand came from. A rejected one moves the state
 * along rather than being asked for twice. */
enum {
    UNC_PW_UNSET = 0,   /* nothing tried yet                          */
    UNC_PW_STATIC,      /* opt.password is in c->pw                    */
    UNC_PW_TRIED,       /* opt.password was tried and rejected         */
    UNC_PW_ASKED,       /* opt.ask supplied what is in c->pw           */
    UNC_PW_NONE         /* the host has nothing (more) to offer        */
};

typedef struct UncCtx {
    UncIO            *io;
    UncSink          *sink;
    UncAlloc         *al;
    const UncSegMap  *segmap;   /* NULL unless the archive is joined */
    UncProgressState  ps;
    UncOptions        opt;
    /* The password for this archive, fetched the first time an entry
     * needs one and kept for the rest of the walk: every format here
     * keys every entry from the same password. */
    uint8_t           pw[UNC_PASSWORD_MAX];
    uint16_t          pwlen;
    uint8_t           pwstate;
    /* The UncFormat being extracted, for an extractor that serves two:
     * unc_hecx_extract reads BinHex before 4.0 and SUMacC's `.dl`, so that
     * one overlay entry and one Macintosh shim carry both. */
    uint8_t           fmt;
    int               pwattempt;
} UncCtx;

/* Hand the host the WHOLE name of an entry whose name had to be cut,
 * where the format still has it (UncOptions.long_name). Does nothing
 * without a buffer; sets e->name_truncated to 2 when it filled one. */
void unc_entry_long_name(UncCtx *c, UncEntryInfo *e, const uint8_t *name,
                         uint32_t len);

/* Get a password to try. `again` = the last one was rejected. Returns
 * UNC_OK with c->pw/c->pwlen valid, or UNC_ERR_PASSWORD when the host
 * has none left. */
int unc_password(UncCtx *c, int again);

/* Copy `size` bytes from the CURRENT io position straight to the sink,
 * in `bufsz` chunks, pumping progress. For a fork that is stored rather
 * than compressed, which is every fork of MacBinary, AppleSingle and a
 * StuffIt segment. Positioning before and padding after are the
 * caller's. */
int unc_copy_fork(UncCtx *c, UncFork fork, uint32_t size,
                  uint8_t *buf, uint32_t bufsz);

/* ------------------------------------------------------------------ */
/* RLE90                                                              */
/*                                                                    */
/* An escape byte followed by a count: ESC 0 is a literal escape, and  */
/* ESC n means the byte before it stands n times in total, so n-1      */
/* more follow the one already out. Five formats here run it —         */
/* StuffIt method 1, BinHex, DiskDoubler method 3, and ARC both        */
/* before and after its LZH layer — and each had written it out.       */
/*                                                                    */
/* They agreed on everything except ESC 1, a run of one that no        */
/* encoder emits: four call it corrupt, and DiskDoubler's reference    */
/* (macutils' dd_rle, whose `while (--b > 0)` simply emits nothing)    */
/* lets it pass. That is the `strict` flag, and it is the whole of the */
/* difference — which is worth knowing, because five copies could not  */
/* say whether it was a decision or a slip (DECISIONS.md 2026-08-27,   */
/* the fork writer and the filter).                                   */
/*                                                                    */
/* Source: reference/notes/rle90_theunarchiver.md — the format's own   */
/* published description, which states all four rules this implements: */
/* `0x90 N` for N nonzero is N-1 repeats of the last byte, `0x90 0x00` */
/* is a literal 0x90, anything else is a literal, and `0x90 0x01`      */
/* "seems to either be a no-op or illegal" — which is the `strict`     */
/* flag above, named as an open question by the description and        */
/* settled here by measuring five implementations. Re-cited from       */
/* XADRLE90Handle.m on 2026-09-21: the page was in reference/notes/    */
/* the whole time (DECISIONS.md 2026-09-27, *the inventory that was    */
/* kept twice*).                                                       */
/* ------------------------------------------------------------------ */

#define UNC_RLE90_ESC  0x90
#define UNC_RLE90_MORE (-256)   /* nothing to emit; feed another raw byte */

typedef struct UncRle90 {
    uint8_t  last;      /* the byte a run repeats                      */
    uint8_t  esc;       /* an escape is waiting for its count byte     */
    uint8_t  strict;    /* nonzero: ESC 1 is UNC_ERR_CORRUPT           */
    uint16_t run;       /* bytes still owed by the run in progress     */
} UncRle90;

static inline void unc_rle90_init(UncRle90 *r, int strict)
{
    r->last = 0;
    r->esc = 0;
    r->strict = (uint8_t)(strict != 0);
    r->run = 0;
}

/* The two halves are inline and take no callback, which is the whole
 * shape of this: the caller reads its own source and writes its own
 * output, so nothing here is reached through a pointer. Measured —
 * a callback version of the same filter cost a .hqx run 15 %, because
 * BinHex puts every byte it decodes through it (DECISIONS.md
 * 2026-08-27, the fork writer and the filter). */

/* The next byte of a run in progress, or UNC_RLE90_MORE if none is. */
static inline int unc_rle90_take(UncRle90 *r)
{
    if (!r->run) return UNC_RLE90_MORE;
    r->run--;
    return r->last;
}

/* Feed one RAW byte. Returns the byte to emit, UNC_RLE90_MORE when
 * there is nothing yet (the escape was consumed, or a lenient run of
 * one produced nothing), or UNC_ERR_CORRUPT. A run that starts here
 * yields its first byte; unc_rle90_take drains the rest.
 *
 * After a raw byte that was the escape, r->esc stays set until the
 * count arrives — which is how a caller tells a stream that ended
 * cleanly from one that ended holding an escape. DiskDoubler is the
 * only reader that has to make that distinction. */
static inline int unc_rle90_feed(UncRle90 *r, int b)
{
    if (r->esc) {
        r->esc = 0;
        if (b == 0) { r->last = UNC_RLE90_ESC; return UNC_RLE90_ESC; }
        if (b == 1) return r->strict ? UNC_ERR_CORRUPT : UNC_RLE90_MORE;
        r->run = (uint16_t)(b - 2);
        return r->last;
    }
    if (b == UNC_RLE90_ESC) { r->esc = 1; return UNC_RLE90_MORE; }
    r->last = (uint8_t)b;
    return b;
}

/* ------------------------------------------------------------------ */
/* Fork output                                                        */
/*                                                                    */
/* Every decoder here ends the same way: stage the bytes it produces  */
/* so the sink sees runs rather than bytes, keep a checksum over      */
/* them, and write them where the entry says. Eight formats wrote     */
/* that out separately (DECISIONS.md 2026-08-27, the fork writer      */
/* and the filter).                                                   */
/*                                                                    */
/* What is deliberately NOT here is per-byte work only one format     */
/* knows about: DiskDoubler's delta transform and running sum, btoa's */
/* three whole-stream checksums, and — the one worth stating — the    */
/* CAP at the entry's declared length. Four formats have one and in   */
/* every one of them the same counter is also the decode loop's own   */
/* condition, so hoisting it here would have bought nothing and cost  */
/* every other format a compare per byte in its hottest loop. Those   */
/* formats keep their own put(), which ends in unc_fork_put.          */
/* ------------------------------------------------------------------ */

/* Which checksum the writer keeps over what it produces. A format    */
/* whose checksum is per-byte, or is taken over something other than  */
/* the output, keeps its own and asks for NONE.                       */
/*                                                                    */
/* The loops come with the choice: a UncCk names them, and a caller   */
/* whose image carries a CRC (src/unc_crc_*.c, which each image that  */
/* checksums lists for itself) reaches them by naming the kind.       */
/* The resident flush has no CRC of its own and no table; what a      */
/* caller names is what it runs (DECISIONS.md 2026-12-21, *the three  */
/* CRC tables*).                                                      */
typedef uint32_t (*UncCk)(uint32_t crc, const uint8_t *buf, int32_t len);
uint32_t unc_ck_arc(uint32_t crc, const uint8_t *buf, int32_t len);  /* unc_crc_arc.c */
#define UNC_CK_NONE      ((UncCk)0)
#define UNC_CK_CRC16_ARC unc_ck_arc         /* StuffIt classic, LZH, ARC   */
#define UNC_CK_CRC32     unc_crc32          /* Compact Pro, yEnc, Arsenic  */

/* Staging size for a writer whose buffer is not the caller's own. */
#define UNC_STAGE 512u

/* The staging a format allocates for itself: UncBufIn's input side,
 * and the output side of a decoder that hands back runs. It was a
 * bare 4096 in eleven files and named in one, which is how a size
 * nobody chose becomes a size nobody can change. A format that wants
 * a different one says so with a constant of its own. */
#define UNC_IOBUF 4096u

/* UNC_HOT — compile this ONE function for speed, whatever the rest of the
 * translation unit is built at. Carried by StuffIt's two hot method
 * decoders, the LZW and Huffman primitives, unc_crc16_arc, and since
 * 2026-09-19 Compact Pro's unc_cpt_lzh_fork, cpt_rle_push and the two
 * functions its stages were fused into (-14.8 % of that format's engine
 * time for +1,028 B when the marks went on, tick probe).
 *
 * The Macintosh application builds at -Os because the application is
 * resident and the floor target is a 1 MB machine. That is right for the
 * ~40 functions in a file and wrong for the two or three an extraction
 * actually spends its time in: on a 7 MHz 68000, -O3 on four whole files
 * took derived-EmpireBuilderDemo.sit from 70.4 s to 52.5 s and cost
 * 8,850 B of text, of which the largest single item was
 * unc_huff_read_tree — a function that is 0.44 % of that run
 * (mac/CMakeLists.txt has the table; DECISIONS.md 2026-08-30).
 *
 * Marking the functions instead of the files also puts them under the
 * differential suite: every one of the 932 fixtures on Linux then decodes
 * through the same aggressively optimised code the Mac runs, which a flag
 * that lives in mac/CMakeLists.txt cannot arrange.
 *
 * GCC only. Clang parses `optimize` and ignores it with a warning, and no
 * other compiler this builds under has an equivalent worth guessing at. */
#if defined(__GNUC__) && !defined(__clang__)
#define UNC_HOT __attribute__((optimize("O3")))
#else
#define UNC_HOT
#endif

/* UNC_NOINLINE — keep this function out of its caller. Used where a cold
 * branch's body would otherwise make its CALLER too big to inline into a
 * hot loop, which measured worse than the branch itself ever cost
 * (fmt_cpt.c, cpt_rle_fill). */
#if defined(__GNUC__)
#define UNC_NOINLINE __attribute__((noinline))
#else
#define UNC_NOINLINE
#endif

typedef struct UncForkOut {
    UncCtx  *c;
    UncFork  fork;       /* destination, unless `split` is set        */
    uint8_t *buf;        /* staging, owned by the caller              */
    uint32_t cap, len;
    uint32_t written;    /* bytes already handed to the sink          */
    UncCk    ck;
    /* 0: decode and checksum, write nothing. WHAT that means is the
     * caller's: `test_only` alone for some formats, that and
     * `list_only` for others, and Compact Pro's password grading needs
     * a third answer. Four spellings, and they are now four visible
     * arguments rather than four flush functions that looked alike. */
    uint8_t  write;
    uint8_t  split;      /* nonzero: route by the four spans below    */
    uint32_t crc32;      /* what `ck` computes: a CRC-16's in the low half */
    /* Two forks inside ONE decoded stream, as absolute positions in
     * it: MacLHA compresses a MacBinary payload and ArcMac splits at
     * one offset. Only meaningful while `split` is set. */
    uint32_t dstart, dend, rstart, rend;
    /* What a StuffIt 2.0 Optimizer did to the fork before it was
     * compressed, undone here at flush time and BEFORE the checksum —
     * because the entry's CRC is over the ORIGINAL bytes wherever the
     * module is exactly reversible (FORMATS.md, *What an Optimizer did
     * to the fork*). Both are off for every other format and cost one
     * test per flush.
     *
     * `delta`: the fork is a byte-wise difference; undo it with a
     * running sum carried across flushes in `dacc`. That is the whole
     * of what `Sound 1` and `Photoshop 1` do, and their two 'DCMP'
     * resources are byte-identical apart from the name and the id.
     *
     * `skip`: drop this many bytes from the FRONT of the stream,
     * accumulating them big-endian into `skipval` so the format can
     * check them — `MacPaint 1` puts its remnant's own length there,
     * and four bytes shifted into a long is both the smallest code and
     * the value the caller wants. */
    uint8_t  delta, dacc, skip;
    uint32_t skipval;
} UncForkOut;

/* `write` and `ck` as above; `buf`/`cap` are the caller's staging.
 * A format that seeds its checksum (Compact Pro carries one CRC-32
 * across both forks) assigns o->crc32 afterwards. */
void unc_fork_out(UncForkOut *o, UncCtx *c, UncFork fork, int write,
                  UncCk ck, uint8_t *buf, uint32_t cap);

/* Route what follows to two forks by position in the decoded stream. */
void unc_fork_split(UncForkOut *o, uint32_t dstart, uint32_t dend,
                    uint32_t rstart, uint32_t rend);

int unc_fork_flush(UncForkOut *o);

/* Bytes produced so far, staged and written together. */
static inline uint32_t unc_fork_pos(const UncForkOut *o)
{
    return o->written + o->len;
}

/* One decoded byte. Stays inline: this is a per-byte call in the
 * hottest loop every format has, and the 68000 pays for a real one
 * (DECISIONS.md 2026-08-24, the performance pass). */
static inline int unc_fork_put(UncForkOut *o, uint8_t b)
{
    o->buf[o->len++] = b;
    if (o->len == o->cap) return unc_fork_flush(o);
    return UNC_OK;
}

/* A run of decoded bytes: staged in pieces the buffer can hold, and
 * flushed as each fills. The shape the run-callback decoders below
 * hand their output over in. */
int unc_fork_write(UncForkOut *o, const uint8_t *p, uint32_t n);

/* How the LZ decoders below hand their output back: a RUN at a time,
 * straight out of the decoder's own window, rather than one byte at a
 * time through a pointer. A per-byte callback was 6 % of an LZH or
 * -lh1- run on Linux (callgrind, 2026-09-18) and an indirect call is
 * dearer still on a 68000; the window is already the staging, so a run
 * costs no memory. Returns UNC_OK or a per-entry error, which stops
 * the decoder. */
typedef int (*UncPutRun)(void *ctx, const uint8_t *p, uint32_t n);

/* ------------------------------------------------------------------ */
/* Compact Pro's two decode stages, shared with DiskDoubler method 8,   */
/* which is Compact Pro compression inside a DiskDoubler container      */
/* THAT METHOD 8 IS COMPACT PRO'S STAGES IS MEASURED, since            */
/* 2026-09-27: all 7 method-8 forks in reach decode byte for byte      */
/* against the oracle's sha256 with a reader written from Compact      */
/* Pro's three published wiki pages alone (tools/derive_dd8.py).       */
/* AND SO IS THE BLOCK SIZE, since 2026-10-06, by the archives          */
/* themselves: a wrong size yields the right NUMBER of bytes and the    */
/* wrong ones, and a method-8 fork's header states a CRC-16/ARC over    */
/* the decoded result. Over the 9 forks in reach, 0xfff0 is the only    */
/* size of eleven swept whose output satisfies that stored CRC — no     */
/* oracle and no reference implementation in the loop, only the file    */
/* (tools/derive_dd8.py; DECISIONS.md 2026-10-06, *the other half of    */
/* that citation*). It took two wild forks, 210,944 and 242,237 B,      */
/* to reach a flush at all: until they were found no stream here        */
/* crossed even 0x400 cost units and every size above that read every   */
/* fork identically.                                                    */
/* The only difference from Compact Pro is the                          */
/* Huffman block size: 0x1fff0 for Compact Pro (fmt_cpt.c, CPT_BLOCK,   */
/* and the published description agrees) and 0xfff0 for DiskDoubler     */
/* (fmt_dd.c, at the call). This comment had the two the WRONG WAY      */
/* ROUND until 2026-09-20, when a fetched specification disagreed with  */
/* it and the code turned out to be right.                              */
/* ------------------------------------------------------------------ */

typedef struct CptRle {
    /* The CRC-32 is Compact Pro's and runs across BOTH forks, so the
     * caller seeds out.crc32; the DiskDoubler container that borrows
     * this stage asks for the CRC-16/ARC it checks instead, in the `ck`
     * unc_cpt_rle_start is given. See fmt_dd.c. */
    UncForkOut out;
    uint32_t remaining;   /* output bytes still owed */
    int      state;
    uint8_t  saved;       /* last emitted byte (repeat source) */
    int      err;         /* sticky */
} CptRle;

typedef struct CptLzh {
    UncCanon lit, len, off;
} CptLzh;

void unc_cpt_rle_start(CptRle *r, UncCtx *c, UncFork fork, uint32_t outlen,
                       uint32_t crc, uint8_t *obuf, uint32_t ocap,
                       UncCk ck);
int unc_cpt_lzh_fork(CptRle *rle, UncBufIn *in, CptLzh *hz,
                     uint8_t *window, uint32_t blocksize);
int unc_cpt_rle_fork(CptRle *rle, UncBufIn *in, uint32_t complen);
int unc_cpt_rle_flush(CptRle *r);

/* Every format's extractor, probe and set description, declared from
 * src/unc_formats.h's lists, so that a format added there is declared here
 * with nothing more to write (tools/overlay/mkforwards.py reads the same
 * lists for the ones the host vector carries). A set's match can be absent,
 * 0 in its list, so those are declared by hand beside their format, and a
 * declaration kept under a comment that describes it is a harmless
 * duplicate. */
#define UNC_DECL_X_FILE(x)       int x(UncCtx *c);
#define UNC_DECL_X_ENVELOPE(x)   int x(UncCtx *c);
#define UNC_DECL_X_PART(x)
#define UNC_DECL_FORMAT(f, n, k, x, run, keep, join) UNC_DECL_X_##k(x)
UNC_FORMATS(UNC_DECL_FORMAT)
#define UNC_DECL_DECODER(fn) int fn(UncCtx *c);
UNC_DECODERS(UNC_DECL_DECODER)
#define UNC_DECL_PROBE(fn, answers) \
    UncFormat fn(const uint8_t *head, int32_t len, UncIO *io);
UNC_PROBES(UNC_DECL_PROBE)
#define UNC_DECL_SEGID(f, describe, match) \
    int describe(UncIO *io, UncSegmentDesc *desc);
UNC_SEGIDS(UNC_DECL_SEGID)


int unc_macbinary_meta(UncEntryInfo *e, const uint8_t *b);

/* An UncIO that knows only its length: what the MacBinary probe asks of
 * a header inside an archive entry (MacLHA's, ZipIt's), whose stream it
 * cannot read but whose length the entry states. */
static inline unc_off_t unc_len_size(void *ctx)
{
    return (unc_off_t)*(const uint32_t *)ctx;
}
static inline void unc_len_io(UncIO *io, uint32_t *len)
{
    io->ctx = len;
    io->read = 0;
    io->seek = 0;
    io->tell = 0;
    io->size = unc_len_size;
}

/* Where a MacBinary header puts its forks in a stream of `total` bytes:
 * the data fork after the secondary header, the resource fork after the
 * data fork padded to 128. 0 when the two do not fit. Compared by
 * subtraction: a length within 127 of 4 GB padded to 128 wraps to 0, and
 * the sum it was checked as then fit. */
static inline int unc_macbinary_layout(const uint8_t *mb, uint32_t total,
                                       uint32_t *ds, uint32_t *rs)
{
    uint32_t dlen = unc_get_u32be(mb + 83), rlen = unc_get_u32be(mb + 87);
    uint32_t d = 128u + ((unc_get_u16be(mb + 120) + 127u) & ~127u), r, pad;
    if (d > total || dlen > total - d) return 0;
    r = d + dlen;
    pad = (0u - dlen) & 127u;
    if (pad > total - r || rlen > total - r - pad) return 0;
    *ds = d;
    *rs = r + pad;
    return 1;
}

void unc_as_record(UncEntryInfo *e, uint32_t id, const uint8_t *p,
                   uint32_t n);

/* Mac OS X's AppleDouble sidecars (unc_sidecar.c): the header of one,
 * captured out of a stream, and the names that pair it with its file. */
#define UNC_AD_CAP     65536u /* the most of a sidecar's metadata held   */
#define UNC_AD_HD      128u   /* header, 8 entries, Finder info: in place */
#define UNC_AD_WIN     1024u  /* ... and what is tried when that is refused */
#define UNC_AD_READING 0
#define UNC_AD_YES     1      /* a sidecar: the table is in, and sane  */
#define UNC_AD_NOT     2      /* not one: it comes out as a file       */
typedef struct UncAdCap {
    uint8_t *buf;             /* the metadata region, from the allocator */
    UncAlloc *al;
    uint32_t got;             /* bytes of the sidecar kept in `buf`     */
    uint32_t bcap;            /* what `buf` holds                       */
    uint32_t need;            /* what is wanted of it so far            */
    uint32_t size;            /* its declared length                    */
    uint32_t roff, rlen;      /* entry 2, the resource fork             */
    uint32_t tlen;            /* the header and its table, 26 + 12 n    */
    uint8_t  state;
    /* Its head, which no allocation can refuse: the first UNC_AD_HD bytes
     * while it is read. After unc_ad_apply, the entry's comment where that
     * lay in a block: the block is freed there, and the comment is the
     * host's to read until end_entry returns (macextract.h). */
    uint8_t  hd[UNC_ENTRY_COMMENT_MAX];
} UncAdCap;
void unc_ad_init(UncAdCap *a, uint32_t size, UncAlloc *al);
int  unc_ad_feed(UncAdCap *a, const uint8_t *p, uint32_t n); /* 1: done */
void unc_ad_end(UncAdCap *a);       /* the stream ended: decide */
void unc_ad_free(UncAdCap *a);      /* the metadata is no longer read */
/* Once per capture, and it frees the capture's block: a comment it gave
 * the entry stays valid until the capture's next unc_ad_init. */
void unc_ad_apply(UncAdCap *a, UncEntryInfo *e);

#define UNC_SIDE_NO   0       /* an ordinary name                       */
#define UNC_SIDE_DIR  1       /* a folder under __MACOSX: not emitted   */
#define UNC_SIDE_FILE 2       /* named as a sidecar                     */
int unc_side_kind(const uint8_t *p, uint32_t n, int isdir);
/* Is `s` the sidecar's name for the path `p`? */
int unc_side_of(const uint8_t *s, uint32_t sn, const uint8_t *p,
                uint32_t pn);

/* MacZip's name for a resource fork's record, "XtraStuf.mac/" + the file's
 * path, and what a zip's record is with those counted as sidecars. */
#define UNC_SIDE_XTRA 13u
int unc_side_xtra(const uint8_t *p, uint32_t n);
int unc_side_zip_kind(const uint8_t *p, uint32_t n, int isdir);

/* zip's pairing over its central directory, held in memory. */
typedef struct UncSideZip {
    UncAdCap cap;             /* the sidecar at `caprel`, captured      */
    const uint8_t *cd;
    uint32_t cdsize, n;
    uint32_t caprel;
    uint32_t lastfile;        /* the last ordinary record walked        */
    uint8_t  files[128], sides[128];  /* leaf filters                  */
    UncProgressState *ps;     /* the scans tick it; `abort` says it stopped */
    uint8_t  abort;
} UncSideZip;
/* NULL when no record is named as a sidecar, or there is no memory. */
UncSideZip *unc_side_zip_open(UncAlloc *al, const uint8_t *cd,
                              uint32_t cdsize, uint32_t n,
                              UncProgressState *ps);
/* For the record at `rel`: its partner's offset, or UNC_SIZE_UNKNOWN. A
 * file's partner is its sidecar; a sidecar's (*isside set) its file.
 * Called for every record in order: it keeps the walk's last file. */
uint32_t unc_side_zip_pair(UncSideZip *z, uint32_t rel, int *isside);
int unc_hecx_extract(UncCtx *c);
int unc_hecx_is_header(const uint8_t *l, int32_t n);

int unc_cptseg_match(const UncSegmentDesc *desc, const uint8_t *head,
                     int32_t len);

/* One part of a StuffIt segmented set (fmt_sitseg.c). unc_sitseg_emit
 * writes the single joined entry, reading its forks from `base`:
 * UNC_SEG_HEAD for a lone part, 0 for the stream unc_segment.c joins.
 * `data_first` says which fork the stream begins with — StuffIt puts
 * the resource fork first, DiskDoubler's `SPLT` the data fork. `ioerr`,
 * when not NULL, is the stream's own sticky error, which a read that
 * failed because of it then reports as the entry's status; the joiner
 * passes its own, a lone part NULL. */
UncFormat unc_sitseg_probe(const uint8_t *head, int32_t len, UncIO *io);
int unc_sitseg_extract(UncCtx *c);
int unc_sitseg_emit(UncCtx *c, const UncSegmentDesc *desc, uint32_t base,
                    int data_first, const int *ioerr);
int unc_sitseg_match(const UncSegmentDesc *desc,
                     const uint8_t *head, int32_t len);
/* The two running CRC-16/ARCs a part stores: at 96 over the resource
 * fork's bytes in parts 1..its own, at 98 the data fork's (`fork` 0 and
 * 1); the joiner holds each part to the one its last byte falls in
 * (unc_segment.c). */
uint16_t unc_sitseg_stored_crc(const uint8_t *head, int fork);

/* One part of a DiskDoubler `SPLT` set (fmt_ddseg.c). unc_ddseg_payload
 * is what the joiner asks a freshly opened part: how many of its bytes
 * are payload, given that the part declares it and also re-proves that
 * it belongs to this set and is this part. */
UncFormat unc_ddseg_probe(const uint8_t *head, int32_t len, UncIO *io);
int unc_ddseg_extract(UncCtx *c);
int unc_ddseg_describe(UncIO *io, UncSegmentDesc *desc);
int unc_ddseg_match(const UncSegmentDesc *desc, const uint8_t *head,
                    int32_t len);
int unc_ddseg_payload(const UncSegmentDesc *desc, const uint8_t *head,
                      int32_t len, int part, uint32_t size,
                      uint32_t *payload);
/* The CRC-16/XMODEM the part stores over its own payload. The joiner
 * checks it against a running CRC when a part happens to be read
 * straight through, which is the common case and not a guarantee
 * (unc_segment.c). */
uint16_t unc_ddseg_stored_crc(const uint8_t *head, int fork);

/* One part of a spanned ("split") zip set (fmt_zipseg.c). The probe
 * needs the io handle because the only part that identifies itself
 * unambiguously does so at the END of the file. */
UncFormat unc_zipseg_probe(const uint8_t *head, int32_t len, UncIO *io);
int unc_zipseg_extract(UncCtx *c);
int unc_zipseg_describe(UncIO *io, UncSegmentDesc *desc);

/* The one backwards scan for a zip's end-of-central-directory record,
 * shared by the describe path and both extraction paths. Reads through
 * `rd` so the caller decides what "offset" means — a position in a file
 * for a whole archive, a position in the LAST PART for a segmented one.
 * `end` is one past the last byte that may be scanned. */
typedef int (*UncZipReadAt)(void *ctx, uint32_t off, void *buf, int32_t len);
int unc_zip_scan_eocd(void *ctx, UncZipReadAt rd, uint32_t end, uint32_t *at);

/* Does this archive hold an encrypted entry? Answered from its own directory
 * before anything is decoded, and only for the formats that keep a per-entry
 * flag somewhere a reader can walk: Compact Pro and zip. src/unc_encinfo.c.
 *
 * UNKNOWN is the answer for every other format and for a directory that could
 * not be read, and a caller must treat it as YES. StuffIt and StuffIt 5 flag
 * encryption per entry with no directory to consult, PackIt in each block's
 * magic, and ARC not at all. */
#define UNC_ENC_NO       0
#define UNC_ENC_YES      1
#define UNC_ENC_UNKNOWN (-1)
int unc_archive_encrypted(UncFormat fmt, UncIO *io);

/* One walk of a zip's central directory (src/unc_encinfo.c) for both what
 * unc_archive_encrypted says and the methods it names, which the Macintosh
 * release keeps zip's Shrink, Reduce and Implode for: (methods << 2) |
 * (UNC_ENC_* + 1), the methods a bit each by the low four bits of each
 * record's method, so one above 15 reads as one below it. UNC_ZIP_SCAN_NOMETH
 * stands for the methods where the directory cannot be read (a part of a
 * set, Zip64, damage), which a caller treats as every method. */
#define UNC_ZIP_SCAN_NOMETH 0x10000L
#define UNC_ZIP_SCAN_NONE   (UNC_ZIP_SCAN_NOMETH << 2)
/* And above those, from bit UNC_ZIP_SCAN_CIPHER, which ciphers the
 * encrypted records need: bit 0 the traditional one, bit 1 WinZip's AES (a
 * record whose method is 99), bit 2 the strong encryption of flag bit 6.
 * Meaningful where the answer is YES. */
#define UNC_ZIP_SCAN_CIPHER 19
#define UNC_ZIP_SCAN_ZIPCRYPT 1
#define UNC_ZIP_SCAN_AES      2
#define UNC_ZIP_SCAN_SES      4
int32_t unc_zip_scan(UncIO *io);

/* What the envelope `io` holds, sniffed from the first bytes of its payload
 * (src/unc_peek.c): UNC_FORMAT_UNKNOWN when those do not say, or when `io`
 * is no envelope. *enc gets unc_archive_encrypted's answer over the same
 * bytes, UNKNOWN for a zip, whose answer is at its end. Allocates through
 * `al`; leaves `io` at 0. */
UncFormat unc_envelope_peek(UncIO *io, UncAlloc *al, int *enc);

/* One StuffIt fork: seek to `at`, decode `complen` -> `outlen` bytes
 * with the given method, verify the CRC-16/ARC (`wantcrc`; method 15
 * verifies its own internal CRC-32 instead). Shared by the classic
 * and SIT5 containers. Returns a per-entry status.
 *
 * `optdec` says what a StuffIt 2.0 Optimizer left behind and how to put
 * it back — one of fmt_sit_priv.h's SIT_OPTDEC_* values, and 0 for every
 * caller that has no such thing. It can change what is STORED as well
 * as what comes out: `MacPaint 1` declares the original length and
 * stores a shorter remnant. */
int unc_sit_decode_fork(UncCtx *c, UncFork fork, uint32_t at,
                        uint32_t complen, uint32_t outlen, int method,
                        int optdec, uint16_t wantcrc,
                        uint8_t *iobuf, uint32_t iocap,
                        uint8_t *obuf, uint32_t ocap, UncCrypt *cr);

/* The payload a StuffIt 2.0 `JPEG Lossy` Optimizer stores: C-Cube's
 * JPEG inside a TIFF behind an 80-byte module header (sit_ccube.c).
 * `stored` is the entry's STORED fork, whole — that Optimizer's output
 * is already compressed and StuffIt keeps it at method 0, which is the
 * only shape this handles. Writes `outlen` bytes of planar RGB to
 * `fork` and returns a per-entry status. */
int unc_ccube_decode(UncCtx *c, UncFork fork, const uint8_t *stored,
                     uint32_t storedlen, uint32_t outlen,
                     uint8_t *obuf, uint32_t ocap);

/* LHarc's -lh1- coder (unc_lzah.c): a 4 KB-window LZSS whose literals
 * and lengths come from an adaptive Huffman tree of 314 leaves. Shared
 * by StuffIt classic's method 5 and LZH's -lh1-, which are the same
 * scheme — XADMaster instantiates one handle for both. `bi` is an
 * MSB-first reader the caller has already positioned; `put` receives
 * the decoded bytes in runs (UncPutRun) and returns UNC_OK or a
 * per-entry error. */
/* LHarc's -lh2-: both codes adaptive, and the position tree grows with
 * the output. src/unc_lzdyn.c. */
int unc_lzdyn_decode(UncAlloc *al, UncBitIn *bi, uint32_t outlen,
                     UncPutRun put, void *pctx);

/* LHarc's -lh3-: a static code rebuilt per block. src/unc_lzdyn.c. */
int unc_lzst0_decode(UncAlloc *al, UncBitIn *bi, uint32_t outlen,
                     UncPutRun put, void *pctx);

/* Adaptive-Huffman LZSS, in three dialects that share a tree of 314
 * leaves and differ only in what the codes above 0xff mean and in what
 * the window starts as:
 *
 *   UNC_LZAH_LH1      LHarc's -lh1- and StuffIt method 5: 0x100 is a
 *                     match of 3, and the window starts as spaces
 *                     (src/unc_lzah.c, lzah_preload, and its sources;
 *                     XADMaster's runs-and-ramps pattern until
 *                     2026-11-22).
 *   UNC_LZAH_TRIMMED  ARC 7.x's "Trimmed": 0x100 is a STOP code, 0x101
 *                     is a match of 3 (so 3..59, one shorter than
 *                     -lh1-), and the window starts as zeros.
 *                     Source: reference/deark/foreign/lzhuf.h,
 *                     lzhuf_Decode_init's is_arc_trimmed branch, and
 *                     modules/arc.c's decompressor_trimmed, which
 *                     chains RLE90 after it.
 *
 * The window fill is uniform in both, so LZHUF's ring-buffer start of
 * N-F does not appear here: a match reaching back before the first byte
 * reads the fill byte wherever the cursor started.
 *
 * A third mode, UNC_LZAH_DART, was Apple's LZHUF over a window of
 * zeros; it left with DART on 2026-09-25 (DECISIONS.md, *the disk
 * images that found another home*). */
#define UNC_LZAH_LH1      0
#define UNC_LZAH_TRIMMED  1

int unc_lzah_decode(UncAlloc *al, UncBitIn *bi, uint32_t outlen, int mode,
                    UncPutRun put, void *pctx);

/* Zip method 1, Shrink: LZW whose table is partially cleared rather than
 * reset (unc_lzw.c). Decodes `usize` bytes from `in` — whose `limit`, if
 * set, sizes the table — staging them in `obuf`, which must hold at
 * least 8,192 B: one string can be that long. Adds them to `*crc` and
 * hands them to `emit`. */
int unc_shrink_decode(UncAlloc *al, UncBufIn *in, uint32_t usize,
                      uint32_t *crc, uint8_t *obuf, uint32_t ocap,
                      UncPutRun emit, void *ectx);

/* Zip methods 2 to 5, Reduce with compression factor 1 to 4
 * (unc_reduce.c). Decodes `usize` bytes from `in`, using the first
 * 4,096 B of `obuf` as the window, adds them to `*crc` and hands them
 * to `emit`. */
int unc_reduce_decode(UncAlloc *al, UncBufIn *in, uint32_t factor,
                      uint32_t usize, uint32_t *crc, uint8_t *obuf,
                      uint32_t ocap, UncPutRun emit, void *ectx);

/* Zip method 6, Implode (unc_implode.c): its dictionary and tree count
 * from the general-purpose `flags`, PKZIP 1.01/1.02's minimum match
 * length where `mmlbug`. Decodes `usize` bytes from `in`, adds them to
 * `*crc` and hands them to `emit`. */
int unc_implode_decode(UncAlloc *al, UncBufIn *in, uint32_t flags,
                       uint32_t usize, uint32_t *crc, uint32_t mmlbug,
                       UncPutRun emit, void *ectx);

/* Arsenic (method 15) core, in sit_arsenic.c. Writes into the fork
 * writer directly, and has it keep the CRC-32 the stream ends with:
 * `f` comes back set to UNC_CK_CRC32, flushed, and checked. It used to
 * take a per-byte callback and CRC each byte through unc_crc32, and the
 * two calls were 10 % of a fast-path run (callgrind, 2026-09-18). */
int unc_arsenic_decode(UncBufIn *in, UncAlloc *al, uint32_t outlen,
                       UncForkOut *f);

/* Method 14 (sit14.c): LZSS over a window of up to 256 KB, both
 * alphabets Huffman-coded per block. Writes into the fork writer, which
 * keeps the container's CRC-16 — unlike Arsenic, this method carries no
 * check of its own. */
int unc_sit14_decode(UncBufIn *in, UncAlloc *al, uint32_t outlen,
                     UncForkOut *f);

/* Method 13 (sit14.c): LZSS over a 64 KB window, Huffman-coded with
 * one of five fixed code sets or one the fork carries. */
int unc_sit13_decode(UncBufIn *in, UncAlloc *al, uint32_t outlen,
                     UncForkOut *f);

/* Methods 13 and 14's match copy (sit14.c): n >= 1 bytes from `from`
 * to `pos` in a window of mask + 1 bytes, forward, wrapping. */
void unc_sit_match(uint8_t *window, uint32_t mask, uint32_t pos,
                   uint32_t from, uint32_t n);
/* ...and their flush (sit14.c): window bytes [from, to), at most a
 * window's worth, handed to the fork writer in at most two pieces. */
int unc_sit_flush(UncForkOut *f, const uint8_t *window, uint32_t win,
                  uint32_t from, uint32_t to);

/* Raw-deflate decode via vendored zlib (unc_inflate.c). Decodes one
 * complete deflate stream from `in`, leaving the reader positioned on
 * the first byte after it. maxout: expected output size cap, or
 * UNC_SIZE_UNKNOWN. *crc (if non-NULL) is updated as CRC-32 over the
 * output. Output chunks go to emit(). */
int unc_inflate_raw(UncBufIn *in, UncAlloc *al,
                    uint8_t *obuf, uint32_t ocap,
                    uint32_t maxout, uint32_t *produced, uint32_t *crc,
                    int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                    void *ectx);
/* Apple Backup (fmt_abk.c): a set of disks, read in addressed mode. */
int unc_diamond_describe(UncIO *io, UncSegmentDesc *desc);
/* Which part of a split RAR a name makes a file (unc_segment.c), as
 * unc_segment_name_part answers for the others. */
int unc_rar_name_part(const uint8_t *stem, uint32_t stemlen,
                      const uint8_t *name, uint32_t namelen);
int unc_diamond_match(const UncSegmentDesc *desc, const uint8_t *head,
                      int32_t len);
UncFormat unc_abk_probe(const uint8_t *head, int32_t len, UncIO *io);
int unc_abk_describe(UncIO *io, UncSegmentDesc *desc);
int unc_abk_match(const UncSegmentDesc *desc, const uint8_t *head,
                  int32_t len);

/* uuencode, including UUTool's two-fork shape (fmt_uu.c). The probe
 * needs no io: a uu file identifies itself in its first lines. */
UncFormat unc_btoa_probe(const uint8_t *head, int32_t len, UncIO *io);
int unc_btoa_extract(UncCtx *c);
/* yEnc (fmt_yenc.c); its probe reads past the head, for a saved article's
 * headers. */
UncFormat unc_yenc_probe(const uint8_t *head, int32_t len, UncIO *io);
int unc_yenc_extract(UncCtx *c);

/* The scan both yEnc probes make (fmt_yenc_probe.c): the lines of a file's
 * first 16 KB or last 512 bytes, and a keyword in one. */
typedef struct UncYeScan {
    UncIO   *io;
    uint32_t pos, size;
    int32_t  n, i;
    uint8_t  chunk[256];
} UncYeScan;
void unc_yenc_open(UncYeScan *s, UncIO *io, int tail);
int32_t unc_yenc_line(UncYeScan *s, uint8_t *ln, int32_t cap);
const uint8_t *unc_yenc_tag(const uint8_t *ln, const char *t);
int unc_yenc_begin(const uint8_t *ln);
/* ShrinkIt / NuFX (fmt_nufx.c); its bzip2 thread format is fmt_nufx_bz2.c's,
 * which decodes one stream of `total` bytes through `emit`. */
UncFormat unc_nufx_probe(const uint8_t *head, int32_t len, UncIO *io);
int unc_nufx_extract(UncCtx *c);

/* `h` is a ShrinkIt thread's zlib header, or NULL for a zip's Deflate64
 * stream (src/fmt_nufx_defl.c). Neither reads the entry's own checksum. */
int unc_nufx_inflate(UncBufIn *in, UncAlloc *al, const uint8_t h[2],
                     uint32_t total,
                     int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                     void *ctx, uint8_t *stage, uint32_t cap);
int unc_bz2_decode(UncBufIn *in, UncAlloc *al, uint32_t total,
                   int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                   void *ctx, uint8_t *stage, uint32_t stagecap);
int unc_bz2_stream(UncBufIn *in, UncAlloc *al, uint32_t total, uint32_t hint,
                   int (*emit)(void *ctx, const uint8_t *p, int32_t n),
                   void *ctx, uint8_t *stage, uint32_t stagecap);
UncFormat unc_uu_probe(const uint8_t *head, int32_t len, UncIO *io);
int unc_uu_extract(UncCtx *c);

/* The line-level half of uuencode, shared with fmt_mime.c: a uuencoded
 * body inside a multipart is decoded by the MIME walk, and decoding it
 * a second time there is how two transcriptions of one format come to
 * disagree. UNC_UU_LINE_MAX is a full line (45 payload bytes = 60
 * characters, plus the length character and slack); a decoded line
 * needs UNC_UU_DEC_MAX. */
#define UNC_UU_LINE_MAX   96
#define UNC_UU_DEC_MAX    48    /* ((45/3)+1)*3, mu_convert's obuf bound */

/* Decoded bytes (0..45), or -1 for a line that cannot be one. */
int32_t unc_uu_data_line(uint8_t *buf, int32_t len, uint8_t *out, int *mask);
/* Can this line be uu data at all? Its first character declares how
 * many bytes it encodes, so the length has to agree. */
int unc_uu_line_is_data(const uint8_t *p, int32_t len);
/* Where the name sits inside a "begin" line. */
int unc_uu_mode_lock(const uint8_t *buf, int32_t len, int32_t at);
void unc_uu_name_span(const uint8_t *buf, int32_t len, int32_t *soff,
                      int32_t *eoff);

/* base64 (fmt_b64.c), and the streaming decoder MIME shares with it.
 *
 * Source: reference/mpack/decode.c from64() and
 * reference/deark/modules/xfer.c do_base64_internal(), which agree on
 * every byte that matters: characters outside the alphabet are skipped
 * rather than refused (mailers wrap, indent and re-flow these streams),
 * '=' ends the data, and a group left part-decoded yields the bytes it
 * implies — two characters one byte, three characters two. */
typedef struct UncB64 {
    uint8_t q[4];        /* six-bit values of the group so far */
    int     n;
    int     done;        /* '=' seen: the data ended there */
} UncB64;

static inline void unc_b64_reset(UncB64 *b) { b->n = 0; b->done = 0; }
/* The next run of decoded bytes from `in`, into `out` (room of 3 or more),
 * a buffer's worth of characters a call: 0 when the data ended, at '=' or at
 * the end of the input (fmt_b64.c). */
uint32_t unc_b64_pull(UncB64 *b, UncBufIn *in, uint8_t *out, uint32_t room);


/* MIME messages (fmt_mime.c). The probe scans past the mail headers,
 * which are longer than the sniff window, so it takes io. */
/* Shared with fmt_mimeseg.c: the header and parameter rules, once. */
int32_t unc_mime_ci_prefix(const uint8_t *s, int32_t len, const char *pfx);
uint32_t unc_mime_param(const uint8_t *h, int32_t hlen, const char *key,
                        uint8_t *out, uint32_t cap, int *trunc);
void unc_mime_ctype_of(const uint8_t *h, int32_t hlen, uint8_t *out,
                       uint32_t cap);
int unc_mime_is_header(const uint8_t *s, int32_t len);

/* The same probe, restricted to a message that declares a multipart
 * with a boundary — parts the walk can ENUMERATE. unc_sniff runs this
 * one before uuencode, btoa and BinHex, whose scans would otherwise
 * claim a whole message on the strength of one part of it and drop the
 * rest (DECISIONS.md 2026-08-29, a part that hid its message). */
UncFormat unc_mime_probe_multipart(const uint8_t *head, int32_t len,
                                   UncIO *io);
int unc_mime_extract(UncCtx *c);

/* ARC / ArcMac (fmt_arc.c). The probe reads the next header to place
 * this one, so it takes io. */
/* message/partial: a message split across several FILES (fmt_mimeseg.c).
 * The parts are mail messages, so the probe reads on through io past
 * the sniff window, as the MIME probe does. */
UncFormat unc_mimeseg_probe(const uint8_t *head, int32_t len, UncIO *io);
int unc_mimeseg_describe(UncIO *io, UncSegmentDesc *desc);
/* This part's OWN header length — they differ from part to part, which
 * no other scheme's do — and the check that it is the part the joiner
 * asked for. */
int unc_mimeseg_head(const UncSegmentDesc *d, UncIO *io, int part,
                     uint32_t size, uint32_t *out);
/* One piece of a file Split & Join (fmt_asdgseg_probe.c) or SplitIt!
 * (fmt_fragseg_probe.c) cut. The heads answer the joiner (unc_segment.c,
 * SegHooks.hdr). */
int unc_asdgseg_describe(UncIO *io, UncSegmentDesc *desc);
int unc_asdgseg_head(const UncSegmentDesc *d, UncIO *io, int part,
                     uint32_t size, uint32_t *out);
int unc_fragseg_describe(UncIO *io, UncSegmentDesc *desc);
int unc_fragseg_match(const UncSegmentDesc *desc, const uint8_t *head,
                      int32_t len);
int unc_fragseg_head(const UncSegmentDesc *d, UncIO *io, int part,
                     uint32_t size, uint32_t *out);
/* And one SplitsVille cut (fmt_svseg_probe.c). */
int unc_svseg_describe(UncIO *io, UncSegmentDesc *desc);
int unc_svseg_match(const UncSegmentDesc *desc, const uint8_t *head,
                    int32_t len);


/* LZH / LHA (fmt_lzh.c). */
UncFormat unc_lzh_probe(const uint8_t *head, int32_t len, UncIO *io);
int unc_lzh_extract(UncCtx *c);

/* Every probe is in its reader's `_probe.c` (DECISIONS.md 2026-10-20, *one
 * place for every probe*), and the Macintosh application carries them all,
 * with the sniffer, in one 'OVLY' image (DECISIONS.md 2026-10-21, *the
 * probes that left with the bundle*). */
UncFormat unc_nowcompress_probe(const uint8_t *head, int32_t len, UncIO *io);
UncFormat unc_superdisk_probe(const uint8_t *head, int32_t len, UncIO *io);
UncFormat unc_spacesaver_probe(const uint8_t *head, int32_t len, UncIO *io);
uint32_t unc_superdisk_single_body(const uint8_t *head, int32_t len);

/* ------------------------------------------------------------------ */
/* The step of a container walk                                       */
/*                                                                    */
/* A walk finds its next header by adding sizes the FILE states to    */
/* where this one is, and a size nobody checked sends it anywhere: a  */
/* sum that wraps 32 bits lands on a header already read, and the     */
/* walk never ends (ARC and ShrinkIt, 61 to 198 crafted bytes,        */
/* 2026-12-24). So the step is taken here: `*pos`, where this header  */
/* begins, moves past its `hlen` bytes and the `dlen` it says follow, */
/* when that is PAST this header and INSIDE the container. A next     */
/* header exactly at the end is inside: that is where a walk without  */
/* an end marker stops. UNC_ERR_TRUNCATED when the sizes reach beyond */
/* the container, or beyond what 32 bits address where its size is    */
/* not known (unc_io_size32); UNC_ERR_CORRUPT when they are both      */
/* zero. `*pos` is left alone on either.                              */
/* ------------------------------------------------------------------ */
/* A static inline, not a function of unc_util.c: that file is resident on
 * the Macintosh and only the images that walk (ARC, ShrinkIt) need these
 * lines, which are compiled into each of them. */
static inline int unc_walk_next(UncIO *io, uint32_t *pos, uint32_t hlen,
                                uint32_t dlen)
{
    uint32_t end = unc_io_size32(io), at = *pos, step = hlen + dlen;

    if (step < hlen || at > end || step > end - at) return UNC_ERR_TRUNCATED;
    if (step == 0) return UNC_ERR_CORRUPT;
    *pos = at + step;
    return UNC_OK;
}

#endif /* UNC_INTERNAL_H */
