/* fmt_shar_priv.h — what the shell-archive probe and its decoder share.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_FMT_SHAR_PRIV_H
#define UNC_FMT_SHAR_PRIV_H

#include "unc_internal.h"

#define SH_WORDS 10        /* the words kept of a command: `set` has nine */

/* One simple command of a line: its first words unquoted and ended with a
 * NUL, and where its input and output go. */
typedef struct ShCmd {
    uint8_t *w[SH_WORDS];
    uint8_t *in, *out;     /* `< F`, `> F` or `>> F`; 0 when absent       */
    uint8_t *here;         /* the word after `<<`; 0 when absent          */
    uint16_t dyn;          /* bit i: w[i] holds a live $ or backquote     */
    uint8_t  nw;
    uint8_t  outdyn;       /* the same of `out`                           */
    uint8_t  append;       /* `>>`                                        */
    uint8_t  hquoted;      /* the word was quoted: the text is literal    */
    uint8_t  hdash;        /* `<<-`: leading tabs are not text            */
    uint8_t  piped;        /* its output goes to the next command         */
} ShCmd;

/* The command at `p`, a line ended with a NUL, its words put in `w`, which
 * holds as much as the line and two bytes more. Returns where the next one
 * starts, or 0 when the line held no more. */
const uint8_t *unc_shar_cmd(const uint8_t *p, uint8_t *w, ShCmd *c);
int unc_shar_eq(const uint8_t *a, const char *b);
/* `sed SCRIPT` or `cat` reading a here-document: 1, and the script in
 * *script (0 for cat); else 0. */
int unc_shar_reads(const ShCmd *c, const uint8_t **script);

#endif
