/*
 * ovl_segrun.c — a segmented set's run-time shell code as an image of its
 * own: kept by a set when the bundle is given back (mac/release_plan.inc.c)
 * and given back with it by anything else. The code is mac/seg_run.inc.c,
 * which the resident control and the host tests compile into the program
 * (mac/macextract_mac.c, UNC_SHELL_IMAGES); here every resident name it
 * uses is the SegRunFns entry the application passes as `b`, and its two
 * CRCs are the shared images' (OVL_SEGRUN_HOST).
 *
 * SPDX-License-Identifier: 0BSD
 */
#define UNC_AT_OVERLAY 1     /* as the application: the shell finds the reader */
#include "overlay.h"
#include <Files.h>
#include "../../mac/fm_inline.h"
#include <Memory.h>
#include <Dialogs.h>
#include <Devices.h>
#include <Events.h>
#include <OSUtils.h>
#include <StandardFile.h>
#include <TextUtils.h>
#include <ToolUtils.h>
#include <Windows.h>
#include <LowMem.h>
#include "macextract.h"
#include "unc_internal.h"
#include "ovl_host_gen.h"
#include "../../mac/macextract_strings.h"
#include "../../mac/seg_types.h"

/* In .data, not .bss (mkoverlay.sh): set on every entry. */
static const SegRunFns *gR = (const SegRunFns *)1;

/* The host vector, for the two CRCs the joiner's hooks fold with
 * (src/unc_segment.c): the shared images CRCARC and CRCXM, which the shim
 * readies before it enters this image (UNC_IMAGE_USES) and which patch
 * themselves in there. A shell image is built with no forwards file, so
 * these two are written out, as ovl_forwards_gen.c writes them. */
static const OverlayHostFns *gF = (const OverlayHostFns *)1;
uint16_t unc_crc16_arc(uint16_t crc, const uint8_t *buf, int32_t len)
{
    return gF->crc16_arc(crc, buf, len);
}
uint16_t unc_crc16_xmodem(uint16_t crc, const uint8_t *buf, int32_t len)
{
    return gF->crc16_xmodem(crc, buf, len);
}

/* The joiner (src/unc_segment.c) is this image's too: only a set reaches it,
 * after the release plan has kept this image. What it calls in the engine
 * is a SegRunFns entry, and the sniffer's three hooks go through one. Its
 * statics that share a name with the set code's are renamed for the
 * length of the include. */
#define unc_run                 (gR->unc_run)
#define unc_read_at             (gR->unc_read_at)
#define unc_io_size32           (gR->unc_io_size32)
int unc_sitseg_emit(UncCtx *c, const UncSegmentDesc *desc, uint32_t base,
                    int data_first, const int *ioerr)
{
    OvlArgs g;
    g.obj = c; g.in = desc; g.len = base; g.pos = (uint32_t)data_first;
    g.out = (void *)ioerr;
    return (int)gR->ovl_call(OVL_ID_SNIFF, OVL_SITSEG_EMIT, &g, NULL);
}
int unc_ddseg_payload(const UncSegmentDesc *desc, const uint8_t *head,
                      int32_t len, int part, uint32_t size, uint32_t *payload)
{
    OvlArgs g;
    g.obj = (void *)desc; g.in = head; g.len = (uint32_t)len;
    g.pos = (uint32_t)part; g.extra = size; g.off_out = payload;
    return (int)gR->ovl_call(OVL_ID_SNIFF, OVL_DDSEG_PAYLOAD, &g, NULL);
}
/* A message/partial set keeps its reader's image and not the sniffer's, which
 * is where its header check and its part search are (ovl_text.c). */
int unc_mimeseg_head(const UncSegmentDesc *d, UncIO *io, int part,
                     uint32_t size, uint32_t *out)
{
    OvlArgs g;
    g.obj = (void *)d; g.in = io; g.pos = (uint32_t)part; g.extra = size;
    g.off_out = out;
    return (int)gR->ovl_call(OVL_ID_TEXT, OVL_MIMESEG_HEAD, &g, NULL);
}
/* Split & Join's and SplitIt!'s, in the sniffer's image: one function for the
 * joiner's two rows, since the descriptor says which. */
static int split_head(const UncSegmentDesc *d, UncIO *io, int part,
                      uint32_t size, uint32_t *out)
{
    OvlArgs g;
    g.obj = (void *)d; g.in = io; g.pos = (uint32_t)part; g.extra = size;
    g.off_out = out;
    return (int)gR->ovl_call(OVL_ID_SNIFF, OVL_SPLIT_HEAD, &g, NULL);
}
#define unc_asdgseg_head split_head
#define unc_fragseg_head split_head
static int describe_part(UncIO *io, UncFormat scheme, UncSegmentDesc *desc)
{
    OvlArgs g;
    int32_t r;
    if (scheme != UNC_FORMAT_MIMESEG)
        return gR->unc_segment_describe_as(io, scheme, desc);
    g.obj = desc; g.in = io; g.len = (uint32_t)scheme;
    r = gR->ovl_call(OVL_ID_TEXT, OVL_SEG_DESCRIBE, &g, NULL);
    /* Its reader's image is not there only under an envelope whose payload
     * named nothing (a part shorter than the peek's 512 bytes), whose layer
     * has the sniffer still: the release that follows reads the bundle again
     * for this set (mac/ovl_load_eager.c). */
    return r == UNC_ERR_MEM ? gR->unc_segment_describe_as(io, scheme, desc)
                            : (int)r;
}
#define seg_release  join_release
#define seg_part_size join_part_size
#include "../../src/unc_segment.c"
#undef seg_release
#undef seg_part_size

#define MyHCreate               (gR->MyHCreate)
#define MyHDelete               (gR->MyHDelete)
#define MyOpenFork              (gR->MyOpenFork)
#define PStrCat                 (gR->PStrCat)
#define PStrCatNum              (gR->PStrCatNum)
#define ShowNote                (gR->ShowNote)
#define WaitForFront            (gR->WaitForFront)
#define HideInvisible           (gR->HideInvisible)
#define unc_segment_describe_as describe_part
#define unc_segment_first_end   (gR->unc_segment_first_end)
#define unc_segment_match       (gR->unc_segment_match)
#define unc_segment_name_part   (gR->unc_segment_name_part)
#define fio_read                (gR->fio_read)
#define fio_seek                (gR->fio_seek)
#define fio_tell                (gR->fio_tell)
#define fio_size                (gR->fio_size)
#define cache_part              (gR->cache_part)
#define gC                      (*gR->cache)
#define StackSample() ((void)(gR->StackSample ? gR->StackSample(), 0 : 0))
#define gSegShort               (*gR->pSegShort)
#define gBackground             (*gR->pBackground)

#define SEG_DATA __attribute__((section(".data")))
#include "../../mac/seg_run.inc.c"

static const SegRunExports gX = {
    SegTmpOpen, SegRemember, SegScanDir, SegScanFamily, SegPartLength,
    SegPartOf,
#ifdef UNC_MAC_AUTOTEST
    NULL,
#else
    SegAskUser,
#endif
    seg_need, seg_part_size, seg_release, SegPeelClean, SegHoldVol,
    SegHoldDest, SegDriveOf,
    unc_extract_segments,
#ifdef UNC_MAC_AUTOTEST
    NULL,
#else
    SegShowSetName,
#endif
    SegGrow
};

int32_t ovl_main(const OverlayHost *host, int32_t which, void *a, void *b)
{
    (void)a;
    if (which == OVL_SEGRUN_HOST) {
        gF = host->fns;
        return 0;
    }
    if (which != OVL_SEGRUN_INIT) return 0;
    gR = (const SegRunFns *)b;
    /* Entered by hand with no host, so ask the shim to enter this image
     * once more: ovl_call readies the CRCs it calls and gives it the host
     * the vector is in (OVL_SEGRUN_HOST). The release has moved the images
     * since the last time (SegRun, mac/macextract_mac.c: asked for after
     * it), which is why this is done on every INIT. */
    if (gR->ovl_call(OVL_ID_SEGRUN, OVL_SEGRUN_HOST, NULL, NULL) != 0)
        return 0;
    return (int32_t)(long)&gX;
}
