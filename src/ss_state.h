/* ss_state.h — SpaceSaver's decoder state and the two helpers every method
 * shares, for fmt_spacesaver.c (stored, methods 1 and 2) and ss_alg.c
 * (methods 3 and 4, an image of their own since 2026-12-19: DECISIONS.md,
 * *SpaceSaver's Alg 3 and Alg 4, an image of their own*).
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_SS_STATE_H
#define UNC_SS_STATE_H

#include "unc_internal.h"
#include "fmt_spacesaver_priv.h"

#define SS_MAXWBITS 16                 /* 64 KB, the largest window the
                                        * module's own arithmetic allows */

struct SsA3;

/* One fork's record. Two of them sit in the header, data fork first;
 * their OFFSETS decide which stream comes first in the file. */

/* Decoder state for one fork. */
typedef struct SsState {
    UncForkOut out;     /* the sink, the fork, and the staging buffer  */
    uint8_t  sbuf[UNC_STAGE];
    uint8_t *win;       /* sliding window, circular                    */
    uint32_t wsize;
    uint32_t wmask;     /* wsize - 1: wsize is 1 << wbits, but it is a
                         * RUNTIME value, so gcc cannot turn the two
                         * circular `%` below into a mask and emits a
                         * call to __umodsi3 — once per copied byte on a
                         * machine with no divide instruction at all   */
    uint32_t wpos;      /* where the next produced byte goes           */
    uint32_t history;   /* bytes reachable behind wpos (preset + out)  */
    uint32_t produced;  /* method 2 only: the cursor its table indexes */
    struct SsA3 *a3;    /* method 3 only: its tables, all one allocation */
    uint32_t *m2tab;    /* method 2 only: 4,096 positions, or UNSET    */
    uint32_t m2slot;    /* method 2 only: the rotating slot, 0..7      */
} SsState;

/* ------------------------------------------------------------------ */
/* Output staging and the sliding window                               */
/* ------------------------------------------------------------------ */

/* One decoded byte: staged for the sink, and into the sliding window.
 * The staging half is shared (unc_fork_put); the window is SpaceSaver's
 * own and is why this is not just a call to it. */
static int ss_emit(SsState *s, uint8_t b)
{
    int e = unc_fork_put(&s->out, b);
    if (e != UNC_OK) return e;
    s->win[s->wpos] = b;
    if (++s->wpos == s->wsize) s->wpos = 0;
    if (s->history < s->wsize) s->history++;
    return UNC_OK;
}

/* Methods 3 and 4 (ss_alg.c): `f`'s stream decoded into `s`. In an image,
 * ovl_sscall.c defines these as calls to ovl_ssalg's. */
#ifdef OVL_IMAGE
int unc_ss_alg3(SsState *s, const SsFork *f, uint8_t *iobuf, uint32_t iocap);
int unc_ss_alg4(SsState *s, const SsFork *f, uint8_t *iobuf, uint32_t iocap);
#endif

#endif
