/*
 * unc_images.h — the overlay images, and which of them a format's archive
 * keeps by what it names, as tables.
 *
 * Read by mac/release_plan.inc.c (what the eager release keeps) and, through
 * tools/unc_images.py, by the tools that model or check it
 * (tools/check_ovl_rows.py). Like src/unc_formats.h it is lists of rows
 * that expand into whatever each reader needs; nothing in it is code.
 *
 *   UNC_IMAGES(IMAGE)           IMAGE(name, id): every image of the bundle
 *   UNC_METHOD_GROUPS(GROUP)    GROUP(group, listed): a set of images that
 *                               one format's methods choose among
 *   UNC_METHOD_IMAGES(METHOD)   METHOD(group, image, mask): an image of a
 *                               group, and the method bits that keep it
 *
 * ids are the bundle's ABI: a run row names its image in five bits
 * (tools/check_ovl_rows.py checks that), the bundle's directory names each by
 * it, and a number given to an image is never given to another. They are
 * overlay.h's OVL_ID_* numbers, which stay the C code's names for them:
 * mac/release_plan.inc.c makes a build that disagrees fail to compile, and
 * check_ovl_rows.py fails a tree whose two lists differ.
 *
 * A format keeps a group by naming it in its src/unc_formats.h row
 * (KEEPG(flags, group)). The release keeps the group's images whose mask
 * meets the mask the archive's own headers give (`m`: a bit per method, as
 * mac/release_plan.inc.c's at_count answers), and all of them where the
 * mask is unknown (-1: an envelope, a count that did not finish). `listed`
 * says where the mask comes from:
 *   COUNT       the destination dialog's count, else a listing of the
 *               archive at the start of extraction;
 *   COUNT_ONLY  the dialog's count alone (PackIt's listing decodes every
 *               block to find where the next begins);
 *   ZIPSCAN     the directory walk the sniffer makes with the encryption
 *               check (src/unc_encinfo.c, unc_zip_scan).
 * A group with no images (PACKITENC) is a mask asked for and not acted on
 * but for the ciphers' release.
 *
 * What stays code, because it is a decision and not a row: the peek and its
 * layer, the encryption checks, the walk of a zip's directory, and StuffIt's
 * envelope tracker (mac/release_plan.inc.c: release_plan, release_layer).
 *
 * SPDX-License-Identifier: 0BSD
 */
#ifndef UNC_IMAGES_H
#define UNC_IMAGES_H

#define UNC_IMAGES(IMAGE) \
    IMAGE(CRYPT, 128) \
    IMAGE(SPACESAVER, 129) \
    IMAGE(CPT, 130) \
    IMAGE(LZH, 131) \
    IMAGE(ARC, 132) \
    IMAGE(NOW, 133) \
    IMAGE(SUPERDISK, 134) \
    IMAGE(PACKIT, 135) \
    IMAGE(TEXT, 136) \
    IMAGE(STUFFIT, 137) \
    IMAGE(EXO, 138) \
    IMAGE(CODECS, 139) \
    IMAGE(BINHEX, 140) \
    IMAGE(BTOA, 141) \
    IMAGE(SQP, 142) \
    IMAGE(TAR, 143) \
    IMAGE(SNIFF, 144) \
    IMAGE(DESTDLG, 145) \
    IMAGE(SEGSETUP, 146) \
    IMAGE(SEGRUN, 147) \
    IMAGE(YENC, 148) \
    IMAGE(NUFX, 149) \
    IMAGE(COMPRESSZ, 150) \
    IMAGE(SIT13, 151) \
    IMAGE(SIT14, 152) \
    IMAGE(ARSENIC, 153) \
    IMAGE(CCUBE, 154) \
    IMAGE(DD, 155) \
    IMAGE(MARTOME, 156) \
    IMAGE(ZIP, 157) \
    IMAGE(MACBIN, 158) \
    IMAGE(UUB64, 159) \
    IMAGE(SSALG, 160) \
    IMAGE(LZHDYN, 161) \
    IMAGE(ZIPOLD, 162) \
    IMAGE(SDLZ, 163) \
    IMAGE(ARCPAK, 164) \
    IMAGE(NUFXZ, 165)

/* The groups, in the order that numbers them in a format's keep word (1 up;
 * 0 is none). At most fifteen: the word has four bits for it. */
#define UNC_METHOD_GROUPS(GROUP) \
    GROUP(SITMETH, COUNT) \
    GROUP(NUFXZ, COUNT) \
    GROUP(SSALG, COUNT) \
    GROUP(LZHDYN, COUNT) \
    GROUP(ZIPOLD, ZIPSCAN) \
    GROUP(SDLZ, COUNT) \
    GROUP(ARCPAK, COUNT) \
    GROUP(PACKITENC, COUNT_ONLY)

/* A mask is a bit per method in what a listing of the archive answers, and
 * its images come out in this order.
 *   SITMETH   a StuffIt fork's method is its nibble (src/fmt_sit.c,
 *             unc_sit_decode_fork, which dispatches on it alone): 13, 14
 *             and 15, and 0x10000 for an entry that names a module, which
 *             keeps C-Cube (it decodes `JPEG Lossy`'s).
 *   NUFXZ     ShrinkIt's thread formats 6 (deflate) and 7 (bzip2).
 *   SSALG     SpaceSaver's methods 3 and 4 (a method byte's low seven bits).
 *   LZHDYN    LZH's method digit, which its listing reports: 2 and 3.
 *   ZIPOLD    zip's methods 1 (Shrink), 2 to 5 (Reduce) and 6 (Implode), the
 *             low four bits of the method its directory names; a method
 *             above 15 reads as one below it, and keeps the image it need
 *             not, which is the safe side.
 *   SDLZ      SuperDisk!'s methods 10 and 11, and any above: its listing
 *             reports the highest method a fork's blocks name, 15 for one
 *             past 15 (src/fmt_superdisk.c, sd_fork_span).
 *   ARCPAK    ARC's methods 10 (Crushed) and 11 (Distilled). A listing
 *             reports ARC 7's Trimmed, which shares the number 10, as 12
 *             (src/fmt_arc.c), and that needs no image; every other method
 *             byte is one the engine declines or one that needs none (the
 *             low four bits of 0x7f read as 15). */
#define UNC_METHOD_IMAGES(METHOD) \
    METHOD(SITMETH, SIT13, 0x2000L) \
    METHOD(SITMETH, SIT14, 0x4000L) \
    METHOD(SITMETH, ARSENIC, 0x8000L) \
    METHOD(SITMETH, CCUBE, 0x10000L) \
    METHOD(NUFXZ, NUFXZ, 0xC0L) \
    METHOD(SSALG, SSALG, 0x18L) \
    METHOD(LZHDYN, LZHDYN, 0x0CL) \
    METHOD(ZIPOLD, ZIPOLD, 0x7EL) \
    METHOD(SDLZ, SDLZ, 0xFC00L) \
    METHOD(ARCPAK, ARCPAK, 0x0C00L)

#endif
