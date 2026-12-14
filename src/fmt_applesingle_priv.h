/* fmt_applesingle_priv.h — what AppleSingle's probe and its reader share.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_FMT_APPLESINGLE_PRIV_H
#define UNC_FMT_APPLESINGLE_PRIV_H

#include "unc_internal.h"

/* RFC 1740's magics and version, big-endian as it has every header field. */
#define AS_MAGIC_SINGLE     0x00051600u
#define AS_MAGIC_DOUBLE     0x00051607u
#define AS_VERSION          0x00020000u

#endif
