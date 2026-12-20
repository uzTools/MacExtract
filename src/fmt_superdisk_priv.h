/* fmt_superdisk_priv.h — what SuperDisk!'s probe and its decoder both need.
 *
 * The probe stays resident and the decoder can be an overlay, so the record
 * walk they share is declared here and defined once, in the probe file, which
 * that overlay compiles too.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_FMT_SUPERDISK_PRIV_H
#define UNC_FMT_SUPERDISK_PRIV_H

#include "unc_internal.h"

#define SD_TAG_END    0x27u
#define SD_TAG_FILE   0x28u
#define SD_TAG_DIR    0x29u
#define SD_TAG_UPDIR  0x2Au
#define SD_BLOCKMAX   0x8000u      /* the largest ulen a block may claim */
#define SD_WINDOW     0x10000u     /* SlowFastB reaches back 49120 bytes */
#define SD_MODULEMAX  64u          /* modules before we call it a loop      */
#define SD_MAXLEN 24

extern const char sd_modsig[];

int sd_records_start(UncIO *io, uint32_t *start, int *has_module);

/* Working storage, and the state one archive's blocks are decoded through:
 * what the container walk and the two LZSS coders (fmt_superdisk_lz.c, an
 * image of their own on the Macintosh) share. */
typedef struct SdBuf {
    uint8_t *p;
    uint32_t cap;
} SdBuf;

typedef struct SdState {
    UncForkOut out;      /* the sink, the fork, and the staging buffer   */
    uint8_t  sbuf[UNC_STAGE];
    SdBuf    in;         /* one block, exactly as the reference reads it */
    SdBuf    flags;      /* the predictor's flag bitmap, when Huffman-coded */
    SdBuf    table;      /* the predictor's context table                 */
    SdBuf    win;        /* SlowFastB's history + the current block       */
    uint32_t winlen;     /* bytes of history live in win                  */
} SdState;

#endif
