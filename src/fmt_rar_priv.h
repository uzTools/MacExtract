/* fmt_rar_priv.h — what RAR's reader, its decoders and its probe share.
 *
 * Source: docs/formats/rar.md, section by section.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_FMT_RAR_PRIV_H
#define UNC_FMT_RAR_PRIV_H

#include "unc_internal.h"

uint8_t unc_rar5_flags(uint32_t v);

/* How far into a program its archive is looked for. The self-extractors
 * measured put it 5,291 to 28,898 bytes in (docs/formats/rar.md). */
#define RAR_SFX_SCAN 0x20000u

/* Archive flags, the same in both containers. */
#define RAR_VOLUME  0x01u
#define RAR_SOLID   0x08u
/* Member flags, the low byte the same in both. */
#define RAR_BEFORE  0x01u       /* goes on from the part before */
#define RAR_AFTER   0x02u       /* goes on in the next */
#define RAR_CRYPT   0x04u
#define RAR_COMMENT 0x08u
#define RAR_CHAIN   0x10u       /* 2.0: the member needs those before it */

/* The container: where it starts, whose it is, and its first block. */
typedef struct RarMain {
    uint32_t base, next;
    uint8_t  old;               /* "RE~^", RAR 1.3 and 1.4 */
    uint8_t  five;              /* RAR 5 and later's */
    uint8_t  sealed;            /* the headers from `next` on are encrypted */
    uint8_t  flags;
} RarMain;

/* What an encrypted member or header says of its key. */
#define RAR_CHECKED 1u          /* `check` is there */
#define RAR_TWEAKED 2u          /* the checksum goes through the key too */
typedef struct RarSeal {
    uint8_t salt[16], iv[16], check[8];
    uint8_t kdf, how;
} RarSeal;

/* A member's header, from any container. */
#define RAR_CRC   1u
#define RAR_BLAKE 2u
typedef struct RarMember {
    uint32_t at;                /* its first packed byte, in its part */
    uint32_t pack, size, sum;
    uint32_t date, made;        /* a Mac's: changed, and created */
    uint32_t dict;
    const uint8_t *name;        /* in the header last read */
    uint16_t nlen, mode;
    uint8_t  flags, ver, method, host, attr, dir;
    uint8_t  type[4], creator[4], finfo[8];
    uint8_t  meta;              /* 1: type and creator; 2: flags, place too */
    uint8_t  utc;               /* the dates are instants */
    uint16_t note;              /* its comment, so far before `at` */
    uint8_t  utf8, wide;        /* the name: UTF-8; with a Unicode one behind */
    uint8_t  sums;              /* which checksums it has */
    uint8_t  huge;              /* past 4 GB, or of a length not said */
    uint8_t  link;              /* 5.0: a link of this kind, and no data: 4 a
                                 * hard one, 5 a file kept once for two */
    uint16_t tolen;             /* ...to this name */
    const uint8_t *to;
    uint8_t  salted;            /* 3.0: `seal` has a salt */
    RarSeal  seal;
    uint8_t  hash[32];
} RarMember;

/* A header's bytes, being read. */
typedef struct RarSpan { const uint8_t *p, *end; uint8_t big, bad; } RarSpan;
uint32_t unc_rar_vint(RarSpan *s);
int  unc_rar_seal(RarSpan *s, RarSeal *a, int iv);
int  unc_rar5_member(RarSpan *s, uint32_t flags, uint32_t extra, RarMember *e);
uint8_t unc_rar_utf8_is(const uint8_t *p, uint32_t n);
uint32_t unc_rar_wide(const uint8_t *p, uint32_t plain, uint32_t n,
                      uint8_t *to, uint32_t cap);
uint32_t unc_rar_utf16(const uint8_t *p, uint32_t n, uint8_t *to, uint32_t cap,
                       int *cut);
#define RAR_PASS_MAX (2 * UNC_PASSWORD_MAX)
enum { RAR_PASS_UTF8, RAR_PASS_WIDE, RAR_PASS_DOS, RAR_PASS_MAC };
uint32_t unc_rar_pass(const uint8_t *pw, uint32_t len, int as,
                      const uint8_t *dos, uint8_t *to);
void unc_rar3_times(const uint8_t *p, uint32_t n, RarMember *e);

typedef int (*RarRead)(void *ctx, uint32_t at, void *buf, int32_t len);

/* Find it in `size` bytes read through `rd`. UNC_ERR_FORMAT for a file that
 * holds none. In the
 * sniffer's image and the reader's (fmt_rar_probe.c). */
int unc_rar_main(RarRead rd, void *ctx, uint32_t size, RarMain *m);

/* ---- the 1.5 method: seven codes no stream carries, everything else
 * adaptive ---- */
typedef struct Rar15 {
    uint16_t flag[256], lit[256], dist[256];
    uint8_t  flagto[256], litto[256], distto[256], near[256];
    uint32_t avglit, avglen, avgdist, avgnear, avgshort;
    uint32_t far;
    uint32_t wlit, wmatch;
    uint32_t lits, repeats;
    uint8_t  bits, left, plain, alt;
} Rar15;

/* ---- the 2.0 method ---- */
typedef struct RarTone {        /* one channel of sampled sound */
    int16_t  w[5], d[4], last;
    uint32_t err[11];
    uint8_t  byte, count;
} RarTone;

typedef struct Rar20 {
    uint8_t  len[1028];
    UncCanon code[4];           /* symbols, distances, lengths; or four tones */
    RarTone  tone[4];
    int16_t  delta;             /* the last change, whichever the channel */
    uint8_t  sound, channels, ch;
} Rar20;

/* ---- the 3.0 method, RAR 3 and 4's (version 29) ---- */
#define RAR_CHANNELS 32         /* RAR writes 31 at most (rar.txt, -mc) */
#define RAR_FILTERS  128        /* waiting at once */
#define R3_MAIN 299
#define R3_DIST 60
#define R3_LOW  17
#define R3_LEN  28
#define R3_PROGS 64             /* filter programs a chain has named */
#define R3_CODE  512            /* one filter's description */

/* What is done to a stretch of the output, and never to the window. */
enum { RARF_NONE, RARF_DELTA, RARF_E8, RARF_E8E9, RARF_ARM, RARF_AUDIO,
       RARF_RGB, RARF_IA64 };
typedef struct RarFilter {
    uint32_t at, len;           /* `at` in the chain, as RarLz.pos */
    uint32_t a, b;              /* channels; a row's bytes and red's place */
    uint8_t  kind;
} RarFilter;

struct RarPpm;                  /* fmt_rar_ppm.c */

typedef struct Rar3 {
    uint8_t  len[R3_MAIN + R3_DIST + R3_LOW + R3_LEN];
    UncCanon code[4];           /* symbols, distances, their low bits, lengths */
    int16_t  syms[R3_MAIN];
    uint8_t  ppm;               /* this block is PPMd's */
    uint8_t  begun;             /* this chain has a model to go on with */
    uint8_t  escape;            /* PPMd's byte that is no literal */
    uint8_t  low, lows;         /* the last low bits, and how often again */
    uint8_t  progs, prog;       /* named so far, and the last used */
    struct { uint32_t len; uint8_t kind; } known[R3_PROGS];
    struct RarPpm *model;
    uint8_t *arena;             /* the model's memory */
    uint8_t  text[R3_CODE];
} Rar3;

/* ---- the 5.0 method ---- */
#define R5_MAIN 306
#define R5_DIST 64
#define R5_LOW  16
#define R5_LEN  44

typedef struct Rar5 {
    uint8_t  len[R5_MAIN + R5_DIST + R5_LOW + R5_LEN];
    UncCanon code[4];
    int16_t  syms[R5_MAIN];
    uint32_t from, bytes;       /* the block: where its bits start, and size */
    uint8_t  bits;              /* used of its last byte */
    uint8_t  open, last;        /* one is being read; it is the member's last */
} Rar5;

typedef struct RarLz {
    UncAlloc *al;
    UncBitIn  bi;
    UncBufIn  in;
    UncForkOut *out;
    uint8_t  *win;
    uint32_t  cap, mask;        /* the window's size, and that less one */
    uint32_t  pos, flushed;     /* bytes since the chain began */
    uint32_t  old[4], back, run;
    uint32_t  oi;
    uint32_t  end;              /* `pos` where the member stops */
    Rar15    *m15;
    Rar20    *m20;
    uint8_t   tables;           /* 2.0 on: this chain's first are in */
    uint8_t   solid;            /* another member may lean on this one */
    uint8_t   nf;               /* filters waiting, in the order of `at` */
    uint32_t  begin;            /* `pos` where the member began */
    Rar3     *m3;
    Rar5     *m5;
    RarFilter *f;               /* RAR_FILTERS of them */
    /* What a comment further on needs beside a solid chain's decoder, 0 with
     * none: asked only where memory is short (fmt_rar_ppm.c, pp_arena). */
    uint32_t (*spare)(void *host);
    void     *host;
} RarLz;

/* Decode until at least `goal` of the chain's bytes are out (never past
 * `end`). A member is started with rar_lz_start. */
int  unc_rar15_run(RarLz *z, uint32_t goal);
int  unc_rar20_run(RarLz *z, uint32_t goal);
int  unc_rar20_tables(RarLz *z);
void unc_rar15_reset(Rar15 *s);
/* A member of 1.5's: what does not outlive one. */
void unc_rar15_member(Rar15 *s);
/* 3.0's and 5.0's decode the whole member, writing it as they go. */
int  unc_rar3_run(RarLz *z);
int  unc_rar3_tables(RarLz *z);
int  unc_rar5_run(RarLz *z);

/* Write what is decoded. RAR_FILTER: it stopped at a filter whose stretch is
 * all there, which unc_rar_filter or the caller's own does. */
#define RAR_FILTER 1
int  unc_rar_flush(RarLz *z);
int  unc_rar_filter(RarLz *z);
int  unc_rar_defer(RarLz *z, const RarFilter *f);
void unc_rar_done(RarLz *z);
int  unc_rar_copy(RarLz *z, uint32_t back, uint32_t n);

/* RAR_FULL and RAR_PUT: the window as the decoders use it. Room for the
 * longest match (0x1004 bytes and more in 5.0's, 4,101) is left always. */
#define RAR_PUT(z, b) ((z)->win[(z)->pos++ & (z)->mask] = (uint8_t)(b))
#define RAR_FULL(z) ((z)->pos - (z)->flushed >= ((z)->cap >> 1))

/* ---- PPMd variant H, as RAR 3 frames it (fmt_rar_ppm.c) ---- */
enum { RARP_GOAL, RARP_FULL, RARP_ESCAPE };     /* why a run came back; at an
                                 * escape, with the byte behind it added */
/* Begin a block: a model of `order` in `mb` MB, or, order 0, go on with the
 * one there is. The coder's first bytes are read either way. */
int  unc_rar_ppm_open(RarLz *z, int order, uint32_t mb);
/* Literals and matches until `goal`, a half full window, or an escape that is
 * neither: RARP_*, or an UNC_ERR_*. */
int  unc_rar_ppm_run(RarLz *z, uint32_t goal, int escape);
int  unc_rar_ppm_byte(RarLz *z);        /* -1: no more */

/* ---- 1.x's and 2.x's ciphers ---- */
typedef struct RarKey {
    uint32_t tab[256];          /* CRC-32's, which two of them stir with */
    uint8_t  sub[256];
    uint32_t k0[4], k[4];       /* as the password makes it; and now */
    uint8_t  kind;              /* 13, 15 or 20 */
} RarKey;
void unc_rar_key(RarKey *k, int kind, const uint8_t *pw, uint32_t len);
void unc_rar_key_member(RarKey *k);
void unc_rar_decrypt(RarKey *k, uint8_t *p, uint32_t n);

/* ---- AES, RAR 3's and 5's (fmt_rar_aes.c, fmt_rar_key3.c, _key5.c) ----
 * Two keys, because a set's next header is read in the middle of a member. */
typedef struct RarSlot {
    uint32_t rk[60];
    uint8_t  iv[16];            /* the block before */
    uint8_t  iv0[16];           /* 3.0's, which comes of the password */
    uint8_t  salt[16], sum[32]; /* `sum` keys 5.0's checksums */
    uint8_t  rounds, kdf, set;
} RarSlot;
typedef struct RarAes {
    RarSlot  s[2];
    uint32_t mix[256];
    uint8_t  inv[256], sub[256];
    uint8_t  made;
} RarAes;
void unc_rar_aes_key(RarAes *a, RarSlot *s, const uint8_t *key, int bytes);
void unc_rar_aes(RarAes *a, int slot, uint8_t *p, uint32_t n);
/* The slot's key from a password. 5.0's says UNC_ERR_PASSWORD where the
 * archive has the means to tell. `ps` ticks: this takes minutes on a 68000. */
int  unc_rar3_key(RarAes *a, int slot, const uint8_t *pw, uint32_t len,
                  const RarSeal *s, int salted, UncProgressState *ps);
int  unc_rar5_key(RarAes *a, int slot, const uint8_t *pw, uint32_t len,
                  const RarSeal *s, UncProgressState *ps);
/* What a checksum becomes under RAR_TWEAKED. */
void unc_rar5_sum(RarAes *a, int slot, uint8_t *sum, int bytes);

/* ---- BLAKE2sp, a 5.0 archive's other checksum (fmt_rar_blake.c) ---- */
typedef struct RarBlake {
    uint32_t h[9][8];           /* eight leaves and the root */
    uint32_t n[9];
    uint8_t  buf[8][64];
    uint8_t  have[8], leaf;
} RarBlake;
void unc_rar_blake_init(RarBlake *b);
void unc_rar_blake_add(RarBlake *b, const uint8_t *p, uint32_t n);
void unc_rar_blake_end(RarBlake *b, uint8_t out[32]);

#endif
