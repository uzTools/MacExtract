/* ovl_sittrack.h — an envelope's reader, run with its sink watched for a
 * StuffIt archive's methods (tools/overlay/ovl_sittrack.c, in the
 * sniffer's image, which every envelope layer keeps). Included by each
 * envelope's image; an image that is not there is not watched.
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef OVL_SITTRACK_H
#define OVL_SITTRACK_H

static int32_t trk_extract(const OverlayHost *host, int (*fn)(UncCtx *),
                           UncCtx *c)
{
    int32_t r;
    host->call(OVL_ID_SNIFF, OVL_TRACK_WRAP, c, NULL);
    r = fn(c);
    host->call(OVL_ID_SNIFF, OVL_TRACK_DONE, c, (void *)(long)r);
    return r;
}

#endif
