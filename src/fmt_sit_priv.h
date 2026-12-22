/* fmt_sit_priv.h — what StuffIt classic's container and its fork decoder
 * both need. They are compiled into different images (the container's and
 * ovl_sitdec's, DECISIONS.md 2026-12-22, *StuffIt's container and its
 * methods*); the container works out an entry's Optimizer treatment from
 * its header and unc_sit_decode_fork carries it out.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_FMT_SIT_PRIV_H
#define UNC_FMT_SIT_PRIV_H

#include "unc_internal.h"

/* MacPaint's header, which `MacPaint 1` throws away and its 'DCMP'
 * replaces with 512 bytes of its caller's stack. What this engine
 * writes there instead is zeros — as reproducible as the module's is
 * not, and as valid: the version long at offset 0 is then 0, which is
 * "no pattern data follows". Source: the module's 'COMP' copies the
 * fork from offset 512 and its 'DCMP' writes it back at 512, measured
 * both ways on a Macintosh (FORMATS.md, *What the data path does*). */
#define SIT_PNTG_HEADER 512
/* …behind a four-byte length the module's 'COMP' writes in front of the
 * remnant and its 'DCMP' reads back on its first data call. */
#define SIT_OPT_REMNANT_LEN 4

/* 0 refuse; 1 decode as stored; 2 undo a byte-wise delta, exactly;
 * 3 rebuild a MacPaint document, INEXACTLY. */
#define SIT_OPTDEC_REFUSE  0
#define SIT_OPTDEC_ASIS    1
#define SIT_OPTDEC_DELTA   2
#define SIT_OPTDEC_PNTG    3
#define SIT_OPTDEC_JPEG    4

#endif
