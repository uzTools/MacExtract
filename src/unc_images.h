/*
 * unc_images.h — the overlay images, and which of them a format's archive
 * keeps by what it names, as tables.
 *
 * The ONE place an image is declared. tools/overlay/overlay.h takes its
 * OVL_ID_* from it, mac/CMakeLists.txt's rules are written from it
 * (tools/overlay/gen_images.py), the call shims of the method images come out
 * of it (tools/overlay/mkcalls.py), and mac/release_plan.inc.c, which reads
 * the method rows, and the tools that model or check the build
 * (tools/unc_images.py: check_ovl_rows.py, run_tiers.py, stack_depth.py,
 * tools/overlay/images.py) read the same rows. Like src/unc_formats.h it is
 * lists of rows that expand into whatever each reader needs; nothing in it
 * is code.
 *
 *   UNC_IMAGES(IMAGE)           IMAGE(name, id, role, "files"): every image
 *   UNC_CALL_ARGS(ARG)          ARG(struct, "declaration"): a field of the
 *                               structure a call passes to its image
 *   UNC_CALLS(CALL)             CALL(shim, image, function, ...): a call of
 *                               one image into another
 *   UNC_METHOD_GROUPS(GROUP)    GROUP(group, listed): a set of images that
 *                               one format's methods choose among
 *   UNC_METHOD_IMAGES(METHOD)   METHOD(group, image, mask): an image of a
 *                               group, and the method bits that keep it
 *   UNC_IMAGE_USES(USES)        USES(image, shared): the shared images
 *                               (VECTOR role) an image calls, as bits
 *
 * ids are the bundle's ABI: a run row names its image in seven bits
 * (tools/check_ovl_rows.py checks that), the bundle's directory names each by
 * it, and a number given to an image is never given to another, nor is one
 * ever renumbered. overlay.h's OVL_ID_* are these numbers (an enum made from
 * the list, with OVL_ID_BUNDLE, the id of the bundle's own resource, and
 * OVL_IMAGE_MAX, the count).
 *
 * `role` says what an image is for, and tools/overlay/gen_images.py and
 * tools/check_ovl_rows.py hold each to it:
 *   CONTAINER   a format's reader (or a pair that share a file), which a
 *               format's run row or keep row names;
 *   METHOD      a decoder of a method a container calls through the host's
 *               `call`, kept only by an archive that names the method: the
 *               images of UNC_METHOD_IMAGES, and no others;
 *   VECTOR      the shared images (the three CRCs and the five codecs),
 *               which patch themselves into the host vector:
 *               tools/overlay/mkforwards.py takes the symbols each exports
 *               from the engine files in its row, and writes the forwards
 *               of every other image to them. Not named by a format's run
 *               or keep row: an image keeps the ones it USES (UNC_IMAGE_USES);
 *   INFRA       what runs for every archive or for a format that keeps the
 *               whole bundle: the ciphers and the sniffer;
 *   SHELL       Toolbox code of the application's own (the destination
 *               dialog and a set's two), built with its switches and with
 *               no host forwards.
 *
 * `files` is what mkoverlay.sh links into the image, in this order, as
 * space-separated words: a bare `ovl_*.c` is in tools/overlay/, any other
 * bare name in src/, a word with a `/` is from the repository root, and
 * `$B/` is the build directory (what mkforwards.py and mkcalls.py write). A
 * `!` before a source takes it out of the resident link (the engine files
 * the application no longer carries: mac/CMakeLists.txt, and every image
 * that compiles the file says so alike; the probe files that stay resident
 * for what their readers share have none), and a `+` is a file the image
 * does not compile and depends on (what a shell image includes).
 *
 * A call shim is the engine's own name for a function that an image now
 * carries, defined as a call of that image (`ovl_*call.c`, which the file
 * list names). Where the shim is a fill of an argument structure and the
 * call, its CALL row has the rest (the op, the structure, the prototype and
 * the assignments, `field=expression` in the order they are made) and
 * mkcalls.py writes it, with the structure from the ARG rows. Where it is
 * more (a helper that two wrappers share, a result read back) the row ends
 * at the function, HAND, and the file is written by hand; stack_depth.py
 * follows the call through every row either way.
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
 * Notes on single images (what was in overlay.h beside their ids):
 *   CPT       Compact Pro, and its sets' match. DiskDoubler left it
 *             2026-12-19 (DD).
 *   CRYPT, CRYPTDES, CRYPTRC4, CRYPTCPT, CRYPTZIP, CRYPTAES   the ciphers,
 *             one image (CRYPT, id 128) until 2026-12-22 that every archive
 *             that might be encrypted kept whole: src/unc_crypt.c compiled
 *             by group (UNC_CRYPT_GROUPS), the entry of each in
 *             tools/overlay/ovl_cryptmain.h. CRYPT holds the password, the
 *             table's release and ARC's and PackIt PMa5's XOR, and passes
 *             every other entry on, through the host's `call`, to the image
 *             that holds it: DES (StuffIt classic's three, PackIt PMa6, and
 *             the 'MKey' walk), RC4 with MD5 (StuffIt 5, Private File),
 *             Compact Pro's, zip's traditional cipher (with the four-bit
 *             CRC-32) and WinZip's AES. A format keeps CRYPT and the one
 *             beside it that its entries can need (mac/release_plan.inc.c,
 *             gCipherSet); a zip's directory tells its own apart, and
 *             CRYPTSES, its strong encryption, which its reader calls
 *             without CRYPT (ovl_cryptses.c). CRYPT is
 *             also the image ovl_call answers a format with no run row
 *             from, whose self-test it keeps (id 128).
 *   TEXT      MIME. uuencode and base64 left it 2026-12-20 (UUB64): a MIME
 *             part may be either, and calls it through the host's `call`.
 *             A message keeps both and nothing else since 2026-12-23
 *             (KEEP_UUB64); it is no envelope, so nothing watches it for a
 *             StuffIt archive. So does a message/partial set, whose part
 *             search (unc_mimeseg_describe) and joiner's header check
 *             (unc_mimeseg_head) run from here, over the header scan the
 *             sniffer's probe has too (fmt_mimeseg_probe.c): they asked the
 *             sniffer's image, and so kept the whole bundle, until then.
 *   STUFFIT, SIT5, SITDEC   StuffIt classic's container, StuffIt 5's, and
 *             the fork decoders both call (src/fmt_sitdec.c: methods 0 to 8
 *             and the Optimizer treatments, and the dispatch to the method
 *             images). One image, STUFFIT, held all three until 2026-12-22,
 *             and each container kept the other's. SITDEC is entered
 *             through the host's `call` (the generated ovl_sitdeccall.c) and
 *             is the SITMETH group's first row, kept by any archive whose
 *             listing names a fork to decode. Private File's reader left
 *             STUFFIT for the sniffer's image 2026-12-15 (a format that
 *             kept the whole bundle ran from the image that was always in
 *             it, and keeps that image now: KEEP_UNDER_SIT, which also keeps
 *             both StuffIt readers).
 *   EXO       gzip, and zlib, which zip's reader (ZIP) calls into. Unix
 *             compress left it 2026-12-15 (COMPRESSZ), zip's reader
 *             2026-12-19.
 *   CRC32, CRCARC, CRCXM, BITIN, HUFF, CANON, LZW, LZAH   the shared
 *             images, one per CRC and per codec (DECISIONS.md 2026-12-21,
 *             *the shared images*): CRCXM is CRC-16/XMODEM, BITIN the bit
 *             readers, HUFF the bit-serialized Huffman tree and CANON the
 *             canonical codes, which read their bits through BITIN. They
 *             were one image, CODECS, id 139, until 2026-12-21; 139 is not
 *             given to another. Their ids are consecutive, 166 to 173 (a bit
 *             each), and in no run row, so they may pass 159; the images
 *             added after them (LZ4, ABK, TOME) have the ids past 173.
 *   BINHEX    BinHex 4. .hex, .hcx and .dl were here until 2026-12-23
 *             (HECX, id 185 after the ciphers', a run row names it in six
 *             bits), and MacBinary and AppleSingle/AppleDouble from
 *             2026-10-25 to 2026-12-19 (MACBIN).
 *   MACBIN, APPLESINGLE   MacBinary; and AppleSingle/AppleDouble, which left
 *             MACBIN 2026-12-23 and have the id past the ciphers' (184, a run
 *             row names it in six bits). Neither reads the other's code.
 *             BinHex and btoa stand alone: only MIME calls into uu and
 *             base64, and splitting them out means opening a .hqx loads
 *             ~3 KB rather than the 15,864 B the whole text group cost
 *             (measured by nm over the objects).
 *   BTOA      btoa/atob, which nothing calls into and which calls nothing.
 *   SQP       AppleLink packages. Its own image for the same reason: it
 *             calls into the shared LZW image and nothing calls into it.
 *   TAR       tar's reader and the Mac OS X sidecars it puts on a file (a
 *             copy of them is in ZIP). This was `ovl_zipold`, which held
 *             zip's Shrink, Reduce and Implode beside them until
 *             2026-12-19: the id stays with tar because a run row names its
 *             image in five bits (mac/ovl_shim.c, RUN), and those three
 *             moved to 162. MAR, the LZ4 frame, Apple Backup and the Tome
 *             left it 2026-12-19 (one image, `ovl_martome`, until 2026-12-22).
 *   MAR, LZ4, ABK, TOME   MAR, the LZ4 frame mar 0.2.0 reads, Apple Backup
 *             (with its set's match) and the Installer Tome: one image each
 *             since 2026-12-22, where each kept the other three in
 *             `ovl_martome`, id 156, which MAR keeps. They share no code of their
 *             own, only the engine helpers each calls through the host
 *             vector. The three new ids pass 159, which a run row could not
 *             name in five bits: it names six now (mac/ovl_shim.c, RUN).
 *             A `.mar.lz4` keeps LZ4 and MAR.
 *   SNIFF     the sniffer and every probe. Run from the bundle before the
 *             release and in no keep set but the ones that run from it:
 *             a peeked envelope's layer, and Private File, whose reader is in
 *             it (a probe decides which images a format keeps).
 *   DESTDLG   the destination dialog with its New Folder button: shell
 *             code, the only image that calls the Toolbox, run from the
 *             bundle before the release, in no keep set.
 *   SEGSETUP  a segmented set's setup, before the join (mac/seg_setup.inc.c).
 *   SEGRUN    a set's run-time shell code (mac/seg_run.inc.c): kept by a set.
 *   PIECES    the bundle's first image: relocates it at launch and, where
 *             memory is short, reads the others alone (mac/ovl_part.inc.c).
 *   PLAN      what the release keeps (mac/release_plan.inc.c); kept by an
 *             envelope and by a set that joins to a file, whose layer it
 *             releases.
 *   YENC      yEnc, which nothing calls into and which calls nothing: its
 *             own image, as btoa has, for the reader of the code
 *             (DECISIONS.md 2026-12-14, *the encoding Usenet took up*).
 *   SHAR      shell archives, the same (DECISIONS.md 2027-01-01, *the
 *             archive that is a program*).
 *   SHIP      ship, the same (DECISIONS.md 2027-01-01, *unship*).
 *   NUFX      ShrinkIt / NuFX, which nothing calls into and which calls
 *             nothing (DECISIONS.md 2026-12-15, *the Apple II's archive*).
 *   COMPRESSZ Unix compress, which calls only the shared LZW image and was kept
 *             with zlib's 30 KB until it left EXO (DECISIONS.md 2026-12-15,
 *             *the .Z that kept zlib*).
 *   RAR3, RARPPM, RAR5, RARC3, RARC5   RAR 3's method and its PPMd, RAR 5's
 *             with BLAKE2sp, and the key and AES of each. RAR has the walk of
 *             every version's container, with 1.x's and 2.x's methods and
 *             ciphers (DECISIONS.md 2026-12-30, *RAR 3 to 7 read*).
 *   SIT13, SIT14, ARSENIC, CCUBE   StuffIt's methods 13, 14, 15 and
 *             `JPEG Lossy`'s C-Cube decoder.
 */
#ifndef UNC_IMAGES_H
#define UNC_IMAGES_H

#define UNC_IMAGES(IMAGE) \
    IMAGE(CRYPT, 128, INFRA, "ovl_crypt.c !+unc_crypt.c") \
    IMAGE(SPACESAVER, 129, CONTAINER, "ovl_spacesaver.c ovl_sscall.c $B/ovl_forwards_gen.c " \
                                      "!fmt_spacesaver.c fmt_spacesaver_probe.c") \
    IMAGE(CPT, 130, CONTAINER, "ovl_cpt.c $B/ovl_forwards_gen.c !fmt_cpt.c fmt_cptseg.c") \
    IMAGE(LZH, 131, CONTAINER, "ovl_lzh.c ovl_lzhcall.c $B/ovl_forwards_gen.c !fmt_lzh.c") \
    IMAGE(ARC, 132, CONTAINER, "ovl_arc.c ovl_arcpakcall.c $B/ovl_forwards_gen.c !fmt_arc.c " \
                               "fmt_arc_probe.c") \
    IMAGE(NOW, 133, CONTAINER, "ovl_now.c $B/ovl_forwards_gen.c !fmt_now.c") \
    IMAGE(SUPERDISK, 134, CONTAINER, "ovl_superdisk.c ovl_sdlzcall.c $B/ovl_forwards_gen.c " \
                                     "!fmt_superdisk.c fmt_superdisk_probe.c") \
    IMAGE(PACKIT, 135, CONTAINER, "ovl_packit.c $B/ovl_forwards_gen.c !fmt_packit.c " \
                                  "fmt_packit_probe.c") \
    IMAGE(TEXT, 136, CONTAINER, "ovl_text.c ovl_uub64call.c $B/ovl_forwards_gen.c !fmt_mime.c " \
                                "fmt_mime_probe.c fmt_mimeseg_probe.c fmt_mimeseg.c") \
    IMAGE(STUFFIT, 137, CONTAINER, "ovl_stuffit.c $B/ovl_sitdeccall.c $B/ovl_forwards_gen.c " \
                                   "!fmt_sit.c fmt_sit_probe.c") \
    IMAGE(EXO, 138, CONTAINER, "ovl_exo.c $B/ovl_forwards_gen.c !fmt_exo.c !unc_inflate.c " \
                               "third_party/zlib/inflate.c third_party/zlib/inftrees.c " \
                               "third_party/zlib/inffast.c third_party/zlib/adler32.c " \
                               "third_party/zlib/crc32.c third_party/zlib/zutil.c") \
    IMAGE(BINHEX, 140, CONTAINER, "ovl_binhex.c $B/ovl_forwards_gen.c !fmt_binhex.c " \
                                  "fmt_binhex_probe.c") \
    IMAGE(BTOA, 141, CONTAINER, "ovl_btoa.c $B/ovl_forwards_gen.c !fmt_btoa.c fmt_btoa_probe.c") \
    IMAGE(SQP, 142, CONTAINER, "ovl_sqp.c $B/ovl_forwards_gen.c !fmt_sqp.c") \
    IMAGE(TAR, 143, CONTAINER, "ovl_tar.c $B/ovl_forwards_gen.c !fmt_tar.c fmt_tar_probe.c " \
                               "!unc_sidecar.c") \
    IMAGE(SNIFF, 144, INFRA, "ovl_sniff.c $B/ovl_forwards_sniff_gen.c ovl_sittrack.c " \
                             "!unc_sniff.c fmt_applesingle_probe.c fmt_arc_probe.c " \
                             "fmt_b64_probe.c fmt_binhex_probe.c fmt_btoa_probe.c " \
                             "fmt_yenc_probe.c fmt_nufx_probe.c fmt_yencseg_probe.c fmt_asdgseg_probe.c fmt_fragseg_probe.c fmt_svseg_probe.c " \
                             "fmt_cpt_probe.c fmt_cptseg_probe.c fmt_dd_probe.c " \
                             "fmt_ddseg_probe.c fmt_exo_probe.c fmt_lzh_probe.c " \
                             "fmt_macbinary_probe.c fmt_mar_probe.c fmt_abk_probe.c " \
                             "fmt_lz4_probe.c fmt_tome_probe.c fmt_mime_probe.c " \
                             "fmt_mimeseg_probe.c fmt_now_probe.c fmt_packit_probe.c " \
                             "fmt_pf_probe.c fmt_sit5_probe.c fmt_sit_probe.c " \
                             "fmt_sitseg_probe.c !fmt_sitseg_end.c !unc_encinfo.c " \
                             "!unc_peek.c fmt_spacesaver_probe.c fmt_sqp_probe.c " \
                             "fmt_superdisk_probe.c fmt_tar_probe.c fmt_uu_probe.c fmt_diamond_probe.c " \
                             "fmt_parer_probe.c fmt_rar_probe.c fmt_shar_probe.c fmt_shar_cmd.c fmt_ship_probe.c fmt_bzip2_probe.c " \
                             "fmt_zipseg_probe.c !unc_segid.c fmt_cptseg.c fmt_ddseg.c " \
                             "fmt_mimeseg.c fmt_sitseg.c fmt_abkset.c fmt_diamond_set.c !fmt_pf.c") \
    IMAGE(DESTDLG, 145, SHELL, "ovl_destdlg.c +mac/macextract_strings.h +mac/seg_setup.inc.c " \
                               "+mac/seg_run.inc.c +unc_segment.c +mac/release_plan.inc.c " \
                               "+unc_images.h +mac/seg_types.h +mac/fm_inline.h") \
    IMAGE(SEGSETUP, 146, SHELL, "ovl_segsetup.c +mac/macextract_strings.h +mac/seg_setup.inc.c " \
                                "+mac/seg_run.inc.c +unc_segment.c +mac/release_plan.inc.c " \
                                "+unc_images.h +mac/seg_types.h +mac/fm_inline.h") \
    IMAGE(SEGRUN, 147, SHELL, "ovl_segrun.c +mac/macextract_strings.h +mac/seg_setup.inc.c " \
                              "+mac/seg_run.inc.c +unc_segment.c +mac/release_plan.inc.c " \
                              "+unc_images.h +mac/seg_types.h +mac/fm_inline.h") \
    IMAGE(YENC, 148, CONTAINER, "ovl_yenc.c $B/ovl_forwards_gen.c !fmt_yenc.c") \
    IMAGE(NUFX, 149, CONTAINER, "ovl_nufx.c $B/ovl_nufxcall.c $B/ovl_forwards_gen.c !fmt_nufx.c") \
    IMAGE(COMPRESSZ, 150, CONTAINER, "ovl_compressz.c $B/ovl_forwards_gen.c !fmt_compressz.c") \
    IMAGE(SIT13, 151, METHOD, "ovl_sit13.c $B/ovl_forwards_gen.c !sit14.c") \
    IMAGE(SIT14, 152, METHOD, "ovl_sit14.c $B/ovl_forwards_gen.c !sit14.c") \
    IMAGE(ARSENIC, 153, METHOD, "ovl_arsenic.c $B/ovl_forwards_gen.c !sit_arsenic.c") \
    IMAGE(CCUBE, 154, METHOD, "ovl_ccube.c $B/ovl_forwards_gen.c !sit_ccube.c") \
    IMAGE(DD, 155, CONTAINER, "ovl_dd.c $B/ovl_forwards_gen.c !fmt_dd.c !fmt_cpt.c") \
    IMAGE(MAR, 156, CONTAINER, "ovl_mar.c $B/ovl_forwards_gen.c !fmt_mar.c fmt_mar_probe.c") \
    IMAGE(ZIP, 157, CONTAINER, "ovl_zip.c $B/ovl_zlibcall.c $B/ovl_zipoldcall.c $B/ovl_nufxcall.c " \
                               "$B/ovl_zipsescall.c $B/ovl_forwards_gen.c !fmt_exo.c !unc_sidecar.c") \
    IMAGE(MACBIN, 158, CONTAINER, "ovl_macbin.c $B/ovl_forwards_gen.c !fmt_macbinary.c") \
    IMAGE(UUB64, 159, CONTAINER, "ovl_uub64.c $B/ovl_forwards_gen.c !fmt_uu.c fmt_uu_probe.c " \
                                 "!fmt_b64.c fmt_b64_probe.c") \
    IMAGE(SSALG, 160, METHOD, "ovl_ssalg.c $B/ovl_forwards_gen.c !ss_alg.c") \
    IMAGE(LZHDYN, 161, METHOD, "ovl_lzhdyn.c $B/ovl_forwards_gen.c !unc_lzdyn.c") \
    IMAGE(ZIPOLD, 162, METHOD, "ovl_zipold.c $B/ovl_forwards_gen.c !unc_shrink.c !unc_reduce.c " \
                               "!unc_implode.c") \
    IMAGE(SDLZ, 163, METHOD, "ovl_sdlz.c $B/ovl_forwards_gen.c !fmt_superdisk_lz.c") \
    IMAGE(ARCPAK, 164, METHOD, "ovl_arcpak.c $B/ovl_forwards_gen.c !fmt_arc_pak.c") \
    IMAGE(NUFXZ, 165, METHOD, "ovl_nufxz.c $B/ovl_forwards_gen.c !fmt_nufx_defl.c " \
                              "!fmt_nufx_bz2.c !fmt_bzip2.c") \
    IMAGE(CRC32, 166, VECTOR, "ovl_crc32.c $B/ovl_forwards_crc32_gen.c !unc_crc_32.c") \
    IMAGE(CRCARC, 167, VECTOR, "ovl_crcarc.c $B/ovl_forwards_crcarc_gen.c !unc_crc_arc.c") \
    IMAGE(CRCXM, 168, VECTOR, "ovl_crcxm.c $B/ovl_forwards_crcxm_gen.c !unc_crc_xmodem.c") \
    IMAGE(BITIN, 169, VECTOR, "ovl_bitin.c $B/ovl_forwards_bitin_gen.c !+unc_huffman.c +unc_bitin.inc") \
    IMAGE(HUFF, 170, VECTOR, "ovl_huff.c $B/ovl_forwards_huff_gen.c !+unc_huffman.c +unc_huff.inc") \
    IMAGE(CANON, 171, VECTOR, "ovl_canon.c $B/ovl_forwards_canon_gen.c !+unc_huffman.c +unc_canon.inc") \
    IMAGE(LZW, 172, VECTOR, "ovl_lzw.c $B/ovl_forwards_lzw_gen.c !unc_lzw.c") \
    IMAGE(LZAH, 173, VECTOR, "ovl_lzah.c $B/ovl_forwards_lzah_gen.c !unc_lzah.c") \
    IMAGE(LZ4, 174, CONTAINER, "ovl_lz4.c $B/ovl_forwards_gen.c !fmt_lz4.c") \
    IMAGE(ABK, 175, CONTAINER, "ovl_abk.c $B/ovl_forwards_gen.c !fmt_abk.c fmt_abkset.c") \
    IMAGE(TOME, 176, CONTAINER, "ovl_tome.c $B/ovl_forwards_gen.c !fmt_tome.c") \
    IMAGE(SIT5, 177, CONTAINER, "ovl_sit5.c $B/ovl_sitdeccall.c $B/ovl_forwards_gen.c " \
                                "!fmt_sit5.c fmt_sit5_probe.c") \
    IMAGE(SITDEC, 178, METHOD, "ovl_sitdec.c ovl_sitcall.c $B/ovl_forwards_gen.c !fmt_sitdec.c") \
    IMAGE(CRYPTDES, 179, INFRA, "ovl_cryptdes.c !+unc_crypt.c") \
    IMAGE(CRYPTRC4, 180, INFRA, "ovl_cryptrc4.c !+unc_crypt.c") \
    IMAGE(CRYPTCPT, 181, INFRA, "ovl_cryptcpt.c !+unc_crypt.c") \
    IMAGE(CRYPTZIP, 182, INFRA, "ovl_cryptzip.c !unc_crypt_zip.c ovl_crcsmall.c !+unc_crypt.c") \
    IMAGE(CRYPTAES, 183, INFRA, "ovl_cryptaes.c !+unc_crypt.c") \
    IMAGE(APPLESINGLE, 184, CONTAINER, "ovl_applesingle.c $B/ovl_forwards_gen.c !fmt_applesingle.c") \
    IMAGE(HECX, 185, CONTAINER, "ovl_hecx.c $B/ovl_forwards_gen.c !fmt_hecx.c fmt_binhex_probe.c") \
    IMAGE(DIAMOND, 186, CONTAINER, "ovl_diamond.c $B/ovl_forwards_gen.c !fmt_diamond.c fmt_diamond_set.c") \
    IMAGE(PIECES, 187, SHELL, "ovl_pieces.c mac/ovl_reloc.c +mac/ovl_load.h +mac/ovl_part.inc.c") \
    IMAGE(PLAN, 188, SHELL, "ovl_plan.c +mac/ovl_load.h +mac/ovl_part_plan.inc.c " \
                            "+mac/release_plan.inc.c +unc_images.h +unc_formats.h") \
    IMAGE(PARER, 189, CONTAINER, "ovl_parer.c $B/ovl_forwards_gen.c !fmt_parer.c fmt_parer_probe.c") \
    IMAGE(RAR, 190, CONTAINER, "ovl_rar.c $B/ovl_forwards_gen.c !fmt_rar.c !fmt_rar_lz.c " \
                               "!fmt_rar_crypt.c !fmt_rar_head.c !fmt_rar_win.c fmt_rar_probe.c " \
                               "ovl_rarcall.c ovl_rarkeycall.c") \
    IMAGE(RAR3, 191, METHOD, "ovl_rar3.c ovl_rarppmcall.c $B/ovl_forwards_gen.c !fmt_rar3.c !fmt_rar_win.c " \
                             "+ovl_rarcall.h") \
    IMAGE(RARPPM, 192, METHOD, "ovl_rarppm.c $B/ovl_forwards_gen.c !fmt_rar_ppm.c !fmt_rar_win.c " \
                               "+ovl_rarcall.h") \
    IMAGE(RAR5, 193, METHOD, "ovl_rar5.c ovl_twin.c +ovl_twin.h +mac/dir_hash.inc.c +mac/seg_types.h +mac/fm_inline.h $B/ovl_forwards_gen.c !fmt_rar5.c !fmt_rar_blake.c " \
                             "!fmt_rar_win.c +ovl_rarcall.h") \
    IMAGE(RARC3, 194, METHOD, "ovl_rarc3.c $B/ovl_forwards_gen.c !fmt_rar_key3.c !fmt_rar_aes.c " \
                              "+unc_sha1.h +ovl_rarcall.h") \
    IMAGE(RARC5, 195, METHOD, "ovl_rarc5.c $B/ovl_forwards_gen.c !fmt_rar_key5.c !fmt_rar_aes.c " \
                              "+ovl_rarcall.h") \
    IMAGE(CRYPTSES, 196, INFRA, "ovl_cryptses.c $B/ovl_forwards_gen.c !unc_crypt_ses.c " \
                                "!fmt_rar_aes.c +unc_sha1.h") \
    IMAGE(SHAR, 197, CONTAINER, "ovl_shar.c $B/ovl_nufxcall.c $B/ovl_forwards_gen.c !fmt_shar.c fmt_shar_cmd.c") \
    IMAGE(SHIP, 198, CONTAINER, "ovl_ship.c $B/ovl_forwards_gen.c !fmt_ship.c")

/* What each image calls of the shared images (the VECTOR rows above), by
 * name: the release keeps those beside the image (mac/release_plan.inc.c),
 * and mac/ovl_shim.c patches them into the host vector before it enters the
 * image (its gUses). One row an image that calls any; the sniffer's and the
 * set's run-time code's are the CRCs, which they carried copies of until
 * 2026-12-22. The row is the set a reader of the image's sources finds, and
 * the list is closed: an image that uses HUFF lists BITIN, which HUFF's
 * own row says it calls. tools/overlay/images.py holds each row to its
 * sources, in both directions. A bit of a shared image is the one the
 * order of its VECTOR rows gives it. */
#define UNC_SHARED(name) (1u << (OVL_ID_##name - OVL_ID_CRC32))
#define UNC_IMAGE_USES(USES) \
    USES(CPT, UNC_SHARED(BITIN) | UNC_SHARED(CANON) | UNC_SHARED(CRC32)) \
    USES(LZH, UNC_SHARED(BITIN) | UNC_SHARED(CANON) | UNC_SHARED(LZAH) | UNC_SHARED(CRCARC)) \
    USES(ARC, UNC_SHARED(BITIN) | UNC_SHARED(LZW) | UNC_SHARED(LZAH) | UNC_SHARED(CRCARC)) \
    USES(NOW, UNC_SHARED(BITIN) | UNC_SHARED(CANON)) \
    USES(RAR, UNC_SHARED(BITIN) | UNC_SHARED(CANON) | UNC_SHARED(CRC32)) \
    USES(RAR3, UNC_SHARED(BITIN) | UNC_SHARED(CANON) | UNC_SHARED(CRC32)) \
    USES(RARPPM, UNC_SHARED(BITIN)) \
    USES(RAR5, UNC_SHARED(BITIN) | UNC_SHARED(CANON)) \
    USES(PACKIT, UNC_SHARED(BITIN) | UNC_SHARED(HUFF) | UNC_SHARED(CRCXM)) \
    USES(STUFFIT, UNC_SHARED(CRCARC)) \
    USES(SIT5, UNC_SHARED(CRCARC)) \
    USES(SITDEC, UNC_SHARED(BITIN) | UNC_SHARED(HUFF) | UNC_SHARED(LZW) | UNC_SHARED(LZAH) | \
                 UNC_SHARED(CRCARC)) \
    USES(EXO, UNC_SHARED(CRC32)) \
    USES(BINHEX, UNC_SHARED(CRCXM)) \
    USES(SQP, UNC_SHARED(LZW)) \
    USES(YENC, UNC_SHARED(CRC32)) \
    USES(SHIP, UNC_SHARED(CRC32)) \
    USES(SHAR, UNC_SHARED(LZW) | UNC_SHARED(CRC32)) \
    USES(NUFX, UNC_SHARED(LZW) | UNC_SHARED(CRCXM)) \
    USES(COMPRESSZ, UNC_SHARED(LZW)) \
    USES(SIT13, UNC_SHARED(BITIN) | UNC_SHARED(CANON)) \
    USES(SIT14, UNC_SHARED(BITIN) | UNC_SHARED(CANON)) \
    USES(ARSENIC, UNC_SHARED(CRC32)) \
    USES(CCUBE, UNC_SHARED(CRCARC)) \
    USES(DD, UNC_SHARED(BITIN) | UNC_SHARED(HUFF) | UNC_SHARED(CANON) | UNC_SHARED(LZW) | \
             UNC_SHARED(CRC32) | UNC_SHARED(CRCARC)) \
    USES(ZIP, UNC_SHARED(CRC32)) \
    USES(SSALG, UNC_SHARED(BITIN)) \
    USES(LZHDYN, UNC_SHARED(BITIN) | UNC_SHARED(CANON)) \
    USES(CRYPTSES, UNC_SHARED(CRC32)) \
    USES(ZIPOLD, UNC_SHARED(BITIN) | UNC_SHARED(CRC32)) \
    USES(ARCPAK, UNC_SHARED(BITIN)) \
    USES(NUFXZ, UNC_SHARED(BITIN) | UNC_SHARED(CANON)) \
    USES(HUFF, UNC_SHARED(BITIN)) \
    USES(SNIFF, UNC_SHARED(CRC32) | UNC_SHARED(CRCARC) | UNC_SHARED(CRCXM)) \
    USES(SEGRUN, UNC_SHARED(CRCARC) | UNC_SHARED(CRCXM))

/* The structures the generated call shims fill (mkcalls.py writes them to
 * ovl_calls_gen.h): one ARG row a field, in order. */
#define UNC_CALL_ARGS(ARG) \
    ARG(ZlibArgs, "UncBufIn *in") \
    ARG(ZlibArgs, "UncAlloc *al") \
    ARG(ZlibArgs, "uint8_t *obuf") \
    ARG(ZlibArgs, "uint32_t ocap") \
    ARG(ZlibArgs, "uint32_t maxout") \
    ARG(ZlibArgs, "uint32_t *produced") \
    ARG(ZlibArgs, "uint32_t *crc") \
    ARG(ZlibArgs, "int (*emit)(void *ctx, const uint8_t *p, int32_t n)") \
    ARG(ZlibArgs, "void *ectx") \
    ARG(ZipSesArgs, "UncCrypt *cr") \
    ARG(ZipSesArgs, "UncAlloc *al") \
    ARG(ZipSesArgs, "UncIO *io") \
    ARG(ZipSesArgs, "const uint8_t *pw") \
    ARG(ZipSesArgs, "uint32_t pwlen") \
    ARG(ZipSesArgs, "uint32_t crc") \
    ARG(ZipSesArgs, "uint32_t usize") \
    ARG(ZipSesArgs, "uint32_t csize") \
    ARG(ZipSesArgs, "uint32_t *used") \
    ARG(ZipOldArgs, "UncAlloc *al") \
    ARG(ZipOldArgs, "UncBufIn *in") \
    ARG(ZipOldArgs, "uint32_t p") \
    ARG(ZipOldArgs, "uint32_t usize") \
    ARG(ZipOldArgs, "uint32_t *crc") \
    ARG(ZipOldArgs, "uint32_t mmlbug") \
    ARG(ZipOldArgs, "uint8_t *obuf") \
    ARG(ZipOldArgs, "uint32_t ocap") \
    ARG(ZipOldArgs, "UncPutRun emit") \
    ARG(ZipOldArgs, "void *ectx") \
    ARG(NufxZArgs, "UncBufIn *in") \
    ARG(NufxZArgs, "UncAlloc *al") \
    ARG(NufxZArgs, "const uint8_t *h") \
    ARG(NufxZArgs, "uint32_t total") \
    ARG(NufxZArgs, "int (*emit)(void *ctx, const uint8_t *p, int32_t n)") \
    ARG(NufxZArgs, "void *ctx") \
    ARG(NufxZArgs, "uint8_t *stage") \
    ARG(NufxZArgs, "uint32_t cap") \
    ARG(SitDecArgs, "UncCtx *c") \
    ARG(SitDecArgs, "UncFork fork") \
    ARG(SitDecArgs, "uint32_t at") \
    ARG(SitDecArgs, "uint32_t complen") \
    ARG(SitDecArgs, "uint32_t outlen") \
    ARG(SitDecArgs, "int method") \
    ARG(SitDecArgs, "int optdec") \
    ARG(SitDecArgs, "uint16_t wantcrc") \
    ARG(SitDecArgs, "uint8_t *iobuf") \
    ARG(SitDecArgs, "uint32_t iocap") \
    ARG(SitDecArgs, "uint8_t *obuf") \
    ARG(SitDecArgs, "uint32_t ocap") \
    ARG(SitDecArgs, "UncCrypt *cr")

/* The calls of one image into another, a row a function: the shim file
 * (`ovl_<shim>.c`), the image it calls, the function it defines, and for a
 * generated one HAND's place taken by the op (overlay.h), the structure
 * (ARG rows), the prototype and the assignments. */
#define UNC_CALLS(CALL) \
    CALL(zlibcall, EXO, unc_inflate_raw, OVL_ZLIB_INFLATE, ZlibArgs, \
         "int unc_inflate_raw(UncBufIn *in, UncAlloc *al, uint8_t *obuf, " \
         "uint32_t ocap, uint32_t maxout, uint32_t *produced, " \
         "uint32_t *crc, int (*emit)(void *ctx, const uint8_t *p, " \
         "int32_t n), void *ectx)", \
         "in=in al=al obuf=obuf ocap=ocap maxout=maxout " \
         "produced=produced crc=crc emit=emit ectx=ectx") \
    CALL(zipsescall, CRYPTSES, unc_crypt_ses, OVL_CRYPT_SES, ZipSesArgs, \
         "int unc_crypt_ses(UncCrypt *cr, UncAlloc *al, UncIO *io, " \
         "const uint8_t *pw, uint32_t pwlen, uint32_t crc, " \
         "uint32_t usize, uint32_t csize, uint32_t *used)", \
         "cr=cr al=al io=io pw=pw pwlen=pwlen crc=crc usize=usize " \
         "csize=csize used=used") \
    CALL(zipoldcall, ZIPOLD, unc_shrink_decode, OVL_ZIPOLD_SHRINK, \
         ZipOldArgs, \
         "int unc_shrink_decode(UncAlloc *al, UncBufIn *in, " \
         "uint32_t usize, uint32_t *crc, uint8_t *obuf, uint32_t ocap, " \
         "UncPutRun emit, void *ectx)", \
         "al=al in=in p=0 usize=usize crc=crc mmlbug=0 obuf=obuf " \
         "ocap=ocap emit=emit ectx=ectx") \
    CALL(zipoldcall, ZIPOLD, unc_reduce_decode, OVL_ZIPOLD_REDUCE, \
         ZipOldArgs, \
         "int unc_reduce_decode(UncAlloc *al, UncBufIn *in, " \
         "uint32_t factor, uint32_t usize, uint32_t *crc, uint8_t *obuf, " \
         "uint32_t ocap, UncPutRun emit, void *ectx)", \
         "al=al in=in p=factor usize=usize crc=crc mmlbug=0 obuf=obuf " \
         "ocap=ocap emit=emit ectx=ectx") \
    CALL(zipoldcall, ZIPOLD, unc_implode_decode, OVL_ZIPOLD_IMPLODE, \
         ZipOldArgs, \
         "int unc_implode_decode(UncAlloc *al, UncBufIn *in, " \
         "uint32_t flags, uint32_t usize, uint32_t *crc, " \
         "uint32_t mmlbug, UncPutRun emit, void *ectx)", \
         "al=al in=in p=flags usize=usize crc=crc mmlbug=mmlbug " \
         "obuf=NULL ocap=0 emit=emit ectx=ectx") \
    CALL(nufxcall, NUFXZ, unc_nufx_inflate, OVL_NUFXZ_INFLATE, NufxZArgs, \
         "int unc_nufx_inflate(UncBufIn *in, UncAlloc *al, " \
         "const uint8_t h[2], uint32_t total, int (*emit)(void *ctx, " \
         "const uint8_t *p, int32_t n), void *ctx, uint8_t *stage, " \
         "uint32_t cap)", \
         "in=in al=al h=h total=total emit=emit ctx=ctx stage=stage " \
         "cap=cap") \
    CALL(nufxcall, NUFXZ, unc_bz2_decode, OVL_NUFXZ_BZ2, NufxZArgs, \
         "int unc_bz2_decode(UncBufIn *in, UncAlloc *al, uint32_t total, " \
         "int (*emit)(void *ctx, const uint8_t *p, int32_t n), " \
         "void *ctx, uint8_t *stage, uint32_t stagecap)", \
         "in=in al=al h=NULL total=total emit=emit ctx=ctx stage=stage " \
         "cap=stagecap") \
    CALL(sitdeccall, SITDEC, unc_sit_decode_fork, OVL_SITDEC_FORK, SitDecArgs, \
         "int unc_sit_decode_fork(UncCtx *c, UncFork fork, uint32_t at, " \
         "uint32_t complen, uint32_t outlen, int method, int optdec, " \
         "uint16_t wantcrc, uint8_t *iobuf, uint32_t iocap, uint8_t *obuf, " \
         "uint32_t ocap, UncCrypt *cr)", \
         "c=c fork=fork at=at complen=complen outlen=outlen method=method " \
         "optdec=optdec wantcrc=wantcrc iobuf=iobuf iocap=iocap obuf=obuf " \
         "ocap=ocap cr=cr") \
    CALL(sitcall, SIT13, unc_sit13_decode, HAND) \
    CALL(sitcall, SIT14, unc_sit14_decode, HAND) \
    CALL(sitcall, ARSENIC, unc_arsenic_decode, HAND) \
    CALL(sitcall, CCUBE, unc_ccube_decode, HAND) \
    CALL(sscall, SSALG, unc_ss_alg3, HAND) \
    CALL(sscall, SSALG, unc_ss_alg4, HAND) \
    CALL(lzhcall, LZHDYN, unc_lzdyn_decode, HAND) \
    CALL(lzhcall, LZHDYN, unc_lzst0_decode, HAND) \
    CALL(sdlzcall, SDLZ, sd_slowfastb, HAND) \
    CALL(sdlzcall, SDLZ, sd_slowfasta, HAND) \
    CALL(arcpakcall, ARCPAK, arc_pak_init, HAND) \
    CALL(arcpakcall, ARCPAK, arc_pak_fill, HAND) \
    CALL(uub64call, UUB64, unc_b64_pull, HAND) \
    CALL(uub64call, UUB64, unc_uu_data_line, HAND) \
    CALL(uub64call, UUB64, unc_uu_line_is_data, HAND) \
    CALL(uub64call, UUB64, unc_uu_mode_lock, HAND) \
    CALL(uub64call, UUB64, unc_uu_name_span, HAND) \
    CALL(rarcall, RAR3, unc_rar3_run, HAND) \
    CALL(rarcall, RAR3, unc_rar3_tables, HAND) \
    CALL(rarppmcall, RARPPM, unc_rar_ppm_open, HAND) \
    CALL(rarppmcall, RARPPM, unc_rar_ppm_run, HAND) \
    CALL(rarppmcall, RARPPM, unc_rar_ppm_byte, HAND) \
    CALL(rarcall, RAR5, unc_rar5_run, HAND) \
    CALL(rarcall, RAR5, unc_rar_blake_init, HAND) \
    CALL(rarcall, RAR5, unc_rar_blake_add, HAND) \
    CALL(rarcall, RAR5, unc_rar_blake_end, HAND) \
    CALL(rarkeycall, RARC3, unc_rar3_key, HAND) \
    CALL(rarkeycall, RARC3, unc_rar_aes, HAND) \
    CALL(rarkeycall, RARC5, unc_rar5_key, HAND) \
    CALL(rarkeycall, RARC5, unc_rar_aes, HAND) \
    CALL(rarkeycall, RARC5, unc_rar5_sum, HAND)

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
    GROUP(PACKITENC, COUNT_ONLY) \
    GROUP(RARMETH, COUNT) \
    GROUP(SHARPACK, COUNT_ONLY)

/* A mask is a bit per method in what a listing of the archive answers, and
 * its images come out in this order.
 *   SITMETH   a StuffIt fork's method is its nibble (src/fmt_sitdec.c,
 *             unc_sit_decode_fork, which dispatches on it alone): SITDEC
 *             for every method and module (0x3FFFF: a fork to decode at
 *             all), 13, 14 and 15 each its own, and 0x10000 for an entry
 *             that names a module, which keeps C-Cube (it decodes `JPEG
 *             Lossy`'s).
 *   NUFXZ     ShrinkIt's thread formats 6 (deflate) and 7 (bzip2).
 *   SSALG     SpaceSaver's methods 3 and 4 (a method byte's low seven bits).
 *   LZHDYN    LZH's method digit, which its listing reports: 2 and 3.
 *   ZIPOLD    zip's methods 1 (Shrink), 2 to 5 (Reduce) and 6 (Implode), and
 *             in ShrinkIt's image 9 (Deflate64) and 12 (bzip2): the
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
 *             low four bits of 0x7f read as 15).
 *   RARMETH   RAR's, as its listing groups them (src/fmt_rar.c, rar_images):
 *             7 and 9 packed by RAR 3 or 4, 11 and 13 by RAR 5, 8 and 9 and
 *             12 and 13 encrypted. Whether a RAR 3 member is PPMd's is said
 *             only inside it, so its image goes with the method's. An archive
 *             whose headers are encrypted lists nothing, and keeps all.
 *   SHARPACK  a shell archive's files packed by gzip and bzip2, numbered as
 *             NUFXZ's. The destination dialog's count or nothing: a listing
 *             of its own would read the whole archive once more. */
#define UNC_METHOD_IMAGES(METHOD) \
    METHOD(SITMETH, SITDEC, 0x3FFFFL) \
    METHOD(SITMETH, SIT13, 0x2000L) \
    METHOD(SITMETH, SIT14, 0x4000L) \
    METHOD(SITMETH, ARSENIC, 0x8000L) \
    METHOD(SITMETH, CCUBE, 0x10000L) \
    METHOD(NUFXZ, NUFXZ, 0xC0L) \
    METHOD(SSALG, SSALG, 0x18L) \
    METHOD(LZHDYN, LZHDYN, 0x0CL) \
    METHOD(ZIPOLD, ZIPOLD, 0x7EL) \
    METHOD(ZIPOLD, NUFXZ, 0x1200L) \
    METHOD(SDLZ, SDLZ, 0xFC00L) \
    METHOD(ARCPAK, ARCPAK, 0x0C00L) \
    METHOD(RARMETH, RAR3, 0x0280L) \
    METHOD(RARMETH, RARPPM, 0x0280L) \
    METHOD(RARMETH, RAR5, 0x2800L) \
    METHOD(RARMETH, RARC3, 0x0300L) \
    METHOD(RARMETH, RARC5, 0x3000L) \
    METHOD(SHARPACK, NUFXZ, 0xC0L)

#endif
