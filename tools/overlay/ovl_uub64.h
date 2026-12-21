/* ovl_uub64.h — uuencode and base64 in an image of their own, and MIME's
 * calls of it (ovl_uub64call.c), through the host's `call`. One structure
 * holds every call's arguments: base64's next run of decoded bytes (a buffer
 * of the input a call), and the four uuencode helpers a MIME part calls, one
 * a line or a "begin" line (src/unc_internal.h).
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_UUB64_H
#define OVL_UUB64_H

#include "overlay.h"
#include "ovl_host_gen.h"

typedef struct UuB64Args {
    UncB64        *b;       /* pull */
    UncBufIn      *in;      /* pull */
    uint8_t       *out;     /* pull, data_line */
    uint32_t       room;    /* pull */
    uint8_t       *line;    /* the uu helpers; data_line edits it */
    int32_t        len;
    int32_t        at;      /* mode_lock */
    int           *mask;    /* data_line */
    int32_t       *soff;    /* name_span */
    int32_t       *eoff;
} UuB64Args;

#endif
