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

/* Loaded images, by id. Sized from OVL_IMAGE_MAX so adding an image cannot
 * silently overflow it; the branch this came from kept a Handle and a `tried`
 * flag beside every CALL SITE instead, which meant two shims wanting the same
 * image each carried their own pair. */
/* Each image's handle by its id less OVL_ID_CRYPT (the ids are dense,
 * overlay.h): NULL until it is asked for, NOT_THERE once a read found
 * nothing, so that it is not read again. Was two tables searched in turn,
 * 6 B an image; this is 4 and no search. */
#define NOT_THERE ((Handle)1)
static Handle gImage[OVL_IMAGE_MAX];

void ovl_preload(void)
{
}

void ovl_release_if_unwanted(UncFormat fmt, UncIO *io)
{
    (void)fmt; (void)io;
}

OverlayEntry ovl_image_q(short id, int expected)
{
    Handle h, *p;
    unsigned i = (unsigned short)(id - OVL_ID_CRYPT);
    (void)expected;      /* nothing here is ever released, so no caller can
                          * find an image gone — `wa` cannot fire under this
                          * lifetime and the quiet form costs nothing. */
    if (i >= OVL_IMAGE_MAX) return NULL;
    p = &gImage[i];
    if (*p == NULL) {
        h = GetResource('OVLY', id);
        if (h != NULL && *h != NULL) {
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
        } else {
            h = NOT_THERE;
        }
        *p = h;
    }
    return *p != NOT_THERE ? (OverlayEntry)(void *)**p : NULL;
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
