/* ovlbox.h — what a harness asks of the mock Toolbox under tests/ovlbox/.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVLBOX_H
#define OVLBOX_H

#include <stddef.h>
#include "toolbox/Resources.h"

/* Register an 'OVLY' resource. The harness reads the image files the build
 * just wrote and hands the bytes over; GetResource then serves them to the
 * real loader. A copy is kept, so the caller may free its buffer. */
int  ovlbox_add_resource(short id, const void *bytes, size_t len);

/* Register every image a build just wrote, from a manifest of
 * "<decimal resource id> <path>" lines — which is what
 * tests/run_overlay_host.sh writes beside the images. Returns the count, or
 * -1. Both harnesses take the manifest's path from $OVLBOX_IMAGES so a test
 * main needs three lines rather than an argument. */
int  ovlbox_load_manifest(const char *path);

/* The low-memory global ROM85 lives at 0x028E on a Macintosh; off one it is
 * this. mac/ovl_reloc.c is compiled with
 * -DOVL_LOWMEM_ROM85=ovlbox_rom85() so the file itself needs no change. */
const void *ovlbox_rom85(void);
void ovlbox_set_rom85(short v);    /* after the flush route is latched */

/* Which flush route the mock offers: 1 _HWPriv (the default, the documented
 * one), 2 FlushCodeCache, 0 neither — a 64K ROM, where ovl_flush_code must
 * fall through without calling anything. */
void ovlbox_set_flush_route(int route);

/* Counters. Every one of these is a property no tier here can report:
 * `reads` is what says the eager lifetime reads the bundle ONCE and the lazy
 * one reads per format; `flushes` that the documented flush is reached at
 * both fixup sites; `moves` that the loader survives a heap that compacts. */
extern long ovlbox_reads;        /* GetResource calls that hit the "disk"   */
extern long ovlbox_flushes;      /* HWPriv/FlushCodeCache calls             */
extern long ovlbox_moves;        /* relocatable blocks moved by the mock    */
extern long ovlbox_handles;      /* handles currently allocated             */
extern long ovlbox_reserves;     /* ReserveMem calls                        */
extern long ovlbox_reserved;     /* ...and the size the last one asked for  */
extern long ovlbox_alerts;       /* StopAlert calls                         */
extern int  ovlbox_no_room;      /* 1: GetResource finds no memory; 2: none for
                                  * the bundle, but for its first image     */
extern long ovlbox_filereads;    /* reads of an image out of the file (more
                                  * than a directory's or a map's bytes)    */
extern long ovlbox_free;         /* the heap: what FreeMem answers and a block
                                  * can grow by is this less what is held   */
extern long ovlbox_above;        /* a new handle can grow by this in place  */
long ovlbox_resource_len(short id); /* a registered resource's size, or -1 */

/* Every relocatable (unlocked) block moves on every allocation. A real
 * Memory Manager compacts only when it must, so a loader that depends on an
 * unlocked handle staying put works on a Macintosh most of the time; here it
 * never does. Off only to measure what the shuffling itself costs. */
void ovlbox_set_shuffle(int on);

/* Guard pages sit immediately after every block, so a relocation or a
 * BlockMoveData past the image end faults rather than corrupting the heap.
 * This reports the sizes for a harness that wants to print them. */
void ovlbox_stats(long *live_bytes, long *peak_bytes);

#endif /* OVLBOX_H */
