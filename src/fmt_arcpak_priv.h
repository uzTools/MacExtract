/* fmt_arcpak_priv.h — the decoder state ARC's methods share, and the two
 * calls into PAK's Crushed and Distilled (fmt_arc_pak.c), which are an image
 * of their own on the Macintosh (tools/overlay/ovl_arcpak.h).
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_FMT_ARCPAK_PRIV_H
#define UNC_FMT_ARCPAK_PRIV_H

#include "unc_internal.h"
#include "fmt_arc_priv.h"

/* Crunch: a 4096-entry table, addressed by hash (TABSIZE, arclzw.c). */
#define ARC_CRUNCH_SIZE  4096
#define ARC_STACK_SIZE   4096
#define ARC_CRUNCH_FREE  (-2)         /* a slot nothing was put in      */
#define ARC_CRUNCH_ROOT  (-1)         /* NO_PRED: a string of one byte  */

/* Squeeze: at most 257 leaves, so 257 node pairs. */
#define ARC_SQ_MAXNODES  (257 * 2)

/* Crushed, as PAK's own reader holds it: strings 1..0x1eff, a byte b
 * as the code ~b, 0 the end; a window of the last 500 codes. */
#define ARC_CRUSH_SLOTS    0x1f00     /* slot 0 unused                  */
#define ARC_CRUSH_RING     500
#define ARC_CRUSH_STRINGS  375        /* fewer strings than this in the
                                       * window: codes carry a flag bit */

/* Distilled: an 8 KB window, at most 628 tree nodes (314 internal for
 * 315 codes), and a fixed 64-entry prefix code for the offsets. */
#define ARC_DIST_WIN       8192
#define ARC_DIST_MAXNODES  628
#define ARC_DIST_MAXSYM    314        /* 256 literals + stop + lengths */
#define ARC_DIST_OFFSYMS   64
#define ARC_DIST_OFFNODES  64

/* The decoder state. */
typedef struct ArcDec {
    int        method;       /* method & 0x7f */
    UncBufIn  *in;
    UncAlloc  *al;
    uint8_t   *mem;          /* single allocation for the tables */

    uint32_t   left;         /* stored: input bytes still to copy    */

    int        rle;          /* RLE90 after the method                */

    /* Squeeze (method 4). */
    UncBitIn   bit;
    int16_t   *nodes;
    uint16_t  *sq_fast;   /* first-bits table over `nodes`   */
    int32_t    numnodes;
    int        sq_eof;

    /* Crunch (methods 5, 6, 7). */
    int16_t   *parent;       /* [4096], ARC_CRUNCH_FREE / _ROOT / slot  */
    uint8_t   *cbyte;        /* [4096]                                  */
    uint16_t  *next;         /* [4096], the next slot of the same hash  */
    uint8_t   *stack;        /* [4096]                                  */
    int32_t    sp;
    int32_t    numfree;
    int32_t    lastcode;
    int        lastbyte;
    int        fast;         /* method 7's hash                         */
    int        started;

    /* Crushed (method 0x0a). */
    int16_t   *cr_parent;    /* [ARC_CRUSH_SLOTS], a string or ~byte    */
    uint8_t   *cr_chr;       /* [ARC_CRUSH_SLOTS]                       */
    uint8_t   *cr_usage;     /* [ARC_CRUSH_SLOTS]                       */
    uint8_t   *cr_out;       /* [ARC_CRUSH_SLOTS], one string, leaf first */
    uint8_t   *cr_ring;      /* [500], 1 where that code was a string   */
    int32_t    cr_numsym, cr_prev;
    int32_t    cr_width, cr_bump;
    int32_t    cr_strings, cr_ringidx, cr_scan;
    int32_t    cr_outlen;
    int        cr_flagged;

    /* Distilled (method 0x0b). */
    uint16_t  *di_nodes;     /* [628], the stored decode tree          */
    int16_t   *di_off;       /* [64*2], the fixed offset code as a tree */
    uint16_t  *di_fast;      /* first-bits table over di_nodes          */
    uint16_t  *di_offfast;   /* and over di_off                         */
    uint8_t   *di_win;       /* [8192], starts full of spaces          */
    int32_t    di_numnodes;
    int32_t    di_wpos;      /* next window write position             */
    uint32_t   di_written;   /* bytes produced — the offset ladder     */
    int32_t    di_msrc, di_mlen;   /* the match being copied out       */

    /* Unix compress (methods 8, 9, 0x7f). */
    UncLzw     lzw;
    int        lzw_open;

    /* What a method hands over is a buffer to a call (arc_fill). What
     * stopped a fill short of its buffer: -1 the end of the data, -2
     * damage, 0 while nothing has. */
    int        fillend;
    uint8_t    rawbuf[64];   /* where a method with RLE90 after it fills */
} ArcDec;


/* ------------------------------------------------------------------ */
/* First-bits tables over the node trees                              */
/*                                                                    */
/* Squeeze and Distilled both store an explicit tree of node pairs and */
/* walked it a bit at a time. Measured on derived-INTRECHO.pak: 7.0    */
/* bits a symbol over 295,185 symbols, and the tree read TEN times for */
/* all of them — so a table over the first bits is built once per      */
/* entry and paid back thousands of times. 98.2 % of that fixture's    */
/* symbols are ten bits or fewer.                                     */
/*                                                                    */
/* An entry is the code length in the top four bits and the symbol in  */
/* the low twelve; 0 means "longer than the table, walk it". The       */
/* window is indexed RAW: these readers are LSB-first, so the bit that */
/* leaves the stream first is bit 0 of both the window and the index   */
/* and nothing has to be turned round — unlike unc_canon_decode, whose */
/* codes are assembled MSB-first (DECISIONS.md 2026-08-27).            */
/*                                                                    */
/* The table is filled by RUNNING the walk, through the same step      */
/* functions the decoders use, over every window value. A thousand     */
/* short walks per tree is nothing against the two million steps it    */
/* saves, and a builder that CANNOT disagree with the walk is worth    */
/* more here than a clever one.                                       */
/* ------------------------------------------------------------------ */

#define ARC_TREE_LEAF  (-1)
#define ARC_TREE_BAD   (-2)

#define ARC_FAST_BITS  10
#define ARC_FAST_SIZE  (1u << ARC_FAST_BITS)
#define ARC_FAST_MASK  (ARC_FAST_SIZE - 1u)
#define ARC_OFF_BITS    8
#define ARC_OFF_SIZE   (1u << ARC_OFF_BITS)
#define ARC_OFF_MASK   (ARC_OFF_SIZE - 1u)


/* PAK's two methods, ARC_M_CRUSHED and ARC_M_DISTILLED: the entry's tables
 * allocated and read (d->in is the stream, d->al the allocator; what was
 * allocated is d->mem), and then up to `cap` bytes of its output, before
 * RLE90, into `out`. The count; fewer than `cap` and d->fillend says why
 * (-1 the end, -2 damage). */
int arc_pak_init(ArcDec *d, UncCtx *c);
int32_t arc_pak_fill(ArcDec *d, uint8_t *out, int32_t cap);

#endif
