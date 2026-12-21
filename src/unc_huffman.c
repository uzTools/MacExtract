/*
 * unc_huffman.c — MSB-first bit reader, bit-serialized Huffman trees,
 * and canonical (code-length) Huffman codes.
 *
 * Three unrelated things share this translation unit because they share the
 * bit reader, and they have different sources: unc_bitin.inc, unc_huff.inc
 * and unc_canon.inc, each with its own header, and each an image of its own
 * on the Macintosh (src/unc_images.h). Everything but the images compiles
 * them together, here.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"
#include "unc_bitin.inc"
#include "unc_huff.inc"
#include "unc_canon.inc"
