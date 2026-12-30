/* fmt_rar_priv.h — what RAR's reader, its decoders and its probe share.
 *
 * Source: docs/formats/rar.md, section by section.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_FMT_RAR_PRIV_H
#define UNC_FMT_RAR_PRIV_H

#include "unc_internal.h"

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
    uint8_t  flags;
} RarMain;

typedef int (*RarRead)(void *ctx, uint32_t at, void *buf, int32_t len);

/* Find it in `size` bytes read through `rd`. UNC_ERR_FORMAT for a file that
 * holds none, or one only RAR 3 and later could have written. In the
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
    uint8_t   tables;           /* 2.0: this chain's first are in */
} RarLz;

/* Decode until at least `goal` of the chain's bytes are out (never past
 * `end`). A member is started with rar_lz_start. */
int  unc_rar15_run(RarLz *z, uint32_t goal);
int  unc_rar20_run(RarLz *z, uint32_t goal);
int  unc_rar20_tables(RarLz *z);
void unc_rar15_reset(Rar15 *s);
/* A member of 1.5's: what does not outlive one. */
void unc_rar15_member(Rar15 *s);
int  unc_rar_flush(RarLz *z);
int  unc_rar_copy(RarLz *z, uint32_t back, uint32_t n);

/* ---- the three ciphers ---- */
typedef struct RarKey {
    uint32_t tab[256];          /* CRC-32's, which two of them stir with */
    uint8_t  sub[256];
    uint32_t k0[4], k[4];       /* as the password makes it; and now */
    uint8_t  kind;              /* 13, 15 or 20 */
} RarKey;
void unc_rar_key(RarKey *k, int kind, const uint8_t *pw, uint32_t len);
void unc_rar_key_member(RarKey *k);
void unc_rar_decrypt(RarKey *k, uint8_t *p, uint32_t n);

#endif
