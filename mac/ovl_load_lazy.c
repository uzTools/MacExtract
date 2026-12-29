/* ovl_load_lazy.c — one image per format, read when a format turns out to
 * want it, and kept for the rest of the run.
 *
 * The other lifetime is mac/ovl_load_eager.c, which is the shipped one; both
 * answer mac/ovl_load.h and the dispatch shims cannot tell which is linked.
 * This was the branch `selective-loading` until 2026-09-25.
 *
 * What it buys and what it costs, measured at 1 MB on System 6.0.8
 * (FORMATS.md, *Overlays*): 894 B-10.7 KB MORE budget than eager for a format
 * that must keep the ciphers, because nothing is ever copied and nothing is
 * held that this archive cannot want — against **one disk access per format,
 * after the archive has been chosen**. On a Mac Plus with one drive that is
 * the moment the application's own floppy may have been swapped out for the
 * archive's, which is the whole reason eager is the default.
 *
 * Each image is its own 'OVLY' resource here, numbered by the OVL_ID_* the
 * build passes (tools/overlay/ovlid.py); the eager build bundles the same
 * images into one resource instead. Nothing else about them differs — 21 of
 * the 24 files under tools/overlay/ were byte-identical between the two
 * branches this file and its sibling came from.
 */
#include "ovl_load.h"
#include <Resources.h>

/* An image is the resource itself, which stays where it is once it is
 * read and locked: GetResource answers the same handle every time, and a
 * locked one is a fixed-up one (nothing else here locks an OVLY). That is
 * how this was a table of handles, 4 B an image of the application's
 * globals, until 2026-12-19 (DECISIONS.md, *zip's reader and gzip's, an image each*),
 * when it grew by 28 B for seven more images and was cut instead. A missing
 * image is asked for again each time, which costs the Resource Manager's
 * lookup and nothing else. */
/* Nothing is held while a dialog is up, so nothing is lent. */
short gOvlCut;
void ovl_lend(void) { }
int ovl_back(int sniff) { (void)sniff; return 1; }

void ovl_preload(void)
{
}

void ovl_release_if_unwanted(UncFormat fmt, UncIO *io)
{
    (void)fmt; (void)io;
}

OverlayEntry ovl_image_q(short id, int expected)
{
    Handle h;
    (void)expected;      /* nothing here is ever released, so no caller can
                          * find an image gone — `wa` cannot fire under this
                          * lifetime and the quiet form costs nothing. */
    h = GetResource('OVLY', id);
    if (h == NULL || *h == NULL) return NULL;
    /* The lock bit. HGetState is the 128K ROM's (Inside Macintosh IV-79);
     * on a 64K ROM it bombed this build at launch (DECISIONS.md
     * 2026-12-24, *the calls a 64K ROM lacks, grepped*). That ROM
     * addresses in 24 bits, and the flags are the master pointer's high
     * byte, the lock its bit 7 (Inside Macintosh II, The Memory Manager);
     * read there, the build launched. Elsewhere the trap, which is right
     * under 32-bit addressing too. */
    if ((*(const short *)OVL_LOWMEM_ROM85 > 0 ? (signed char)HGetState(h)
                                              : *(const signed char *)h) >= 0) {
        HLock(h);
        /* AFTER HLock: the fixup writes the address the image will run
         * at, so the image must not move afterwards. Relocating by its
         * own address, which is what the eager loader's delta form
         * reduces to when an image runs where it was read. */
        ovl_fixup((unsigned char *)*h, (unsigned long)GetHandleSize(h),
                  (long)*h);
        /* Executable bytes were just written as data. Inside Macintosh:
         * Memory requires the flush here exactly as it does for the
         * bundle (*Stale Instructions*). */
        ovl_flush_code();
    }
    return (OverlayEntry)(void *)*h;
}

OverlayEntry ovl_image(short id) { return ovl_image_q(id, 0); }

/* Nothing is ever given back, so any format can still be opened. */
int ovl_spent(void)
{
    return 0;
}

int ovl_reload(void)
{
    return 1;
}
