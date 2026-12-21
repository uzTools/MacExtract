/* ovl_probe.c — the smallest overlay that can prove the mechanism works:
 * one blob, loaded from a resource, called through a locked handle, with one
 * entry that answers from its own PC-relative data (it had a second that
 * called back through the host vector, a CRC-32, until 2026-12-21). If this
 * runs on a 68000, the hard parts (position independence, the handle call)
 * are done and the rest is porting decoders in behind it. */
#include "overlay.h"

/* Deliberately a TABLE, not a constant: a table forces the PC-relative data
 * reference that is the whole question. */
static const uint8_t ovl_marker[8] = { 0x4F, 0x4B, 0, 0, 0, 0, 0, 0 };

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b);
int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)b;
    switch (which) {
    case OVL_SELFTEST:
        return ((int32_t)ovl_marker[0] << 8) | (int32_t)ovl_marker[1];
    default:
        return -1;
    }
}
