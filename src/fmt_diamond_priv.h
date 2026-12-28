/* fmt_diamond_priv.h — what fmt_diamond.c and its probe share.
 *
 * Source: Diamond 5.6's own code (fmt_diamond.c's header comment says
 * where each fact is).
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_FMT_DIAMOND_PRIV_H
#define UNC_FMT_DIAMOND_PRIV_H

#include "unc_internal.h"

/* The archive's first byte. */
#define DIA_DIRBLOCKS 0x07u   /* blocks of directory, less one           */
#define DIA_CRYPT     0x08u   /* file blocks under the password          */
#define DIA_SET       0x10u   /* one disk of several...                  */
#define DIA_FIRST     0x20u   /* ...and the first                        */
#define DIA_FINFO     0x40u   /* "Keep finder info"                      */
#define DIA_TREE      0x80u   /* a folder or a volume; else a lone file  */

/* A directory entry's first byte. */
#define DIA_POP       0x80u   /* leave a folder first...                 */
#define DIA_POPS      0x40u   /* ...and (low five bits + 1) more, the
                               * entry's own byte following              */
#define DIA_FOLDER    0x20u   /* a folder, its name's length below       */
#define DIA_DATES     0x10u   /* "Keep dates"                            */
#define DIA_DATA      0x08u   /* has a data fork                         */
#define DIA_RSRC      0x04u   /* has a resource fork                     */
#define DIA_DATA1     0x02u   /* the data fork is one block: no count    */
#define DIA_RSRC1     0x01u   /* the resource fork is                    */

/* What a set's disk after the first opens with: the archive's first byte
 * less DIA_FIRST, and the disk's number, 0 for the second. */
#define DIA_SET_HEAD  2u

/* A fork is cut into blocks of this many bytes, the last one shorter. */
#define DIA_BLOCK     32767u

#endif
