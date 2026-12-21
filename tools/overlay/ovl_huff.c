/* ovl_huff.c — a shared image: the bit-serialized Huffman tree, src/unc_huff.inc, the second part of
 * src/unc_huffman.c. Everything else it does is tools/overlay/ovl_vector.h's.
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_huff.inc"
#define OVL_VECTOR_FILL OVL_EXPORTS_FILL_HUFF
#include "ovl_vector.h"
