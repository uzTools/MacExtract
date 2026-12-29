/* fmt_parer_priv.h — what The Parer's reader and its probe share.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef FMT_PARER_PRIV_H
#define FMT_PARER_PRIV_H
#include "unc_internal.h"

#define PAR_HDR 660u            /* everything ahead of the code stream */
#define PAR_MARK 54             /* the banner's length */

/* Is this version 1.5's banner? The writer puts it on every pared file.
 * Source: The Parer 1.5, CODE 1 @0x0a0c (the write), @0x3e19 (the text). */
int unc_parer_mark(const uint8_t *p);

#endif
