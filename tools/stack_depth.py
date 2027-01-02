#!/usr/bin/env python3
"""stack_depth.py — the deepest call chains through the engine, and their frames.

CLAUDE.md's 68000 rule is "no recursion, call depth <= 4 KB — measure it, do
not assume it". This measures it: every function's frame and every call edge
come from the compiler itself (`-fcallgraph-info=su`, which writes the call
graph GCC actually emitted, after inlining, with each function's
`-fstack-usage` figure on its node), and the worst path is a longest-path sum
over that graph.

Two configurations:

  --config shipped (default)  what dist/ ships: the resident engine and shell
                              with mac/CMakeLists.txt's flags, every decoder
                              in the 'OVLY' image tools/overlay/mkoverlay.sh
                              builds it into, with mkoverlay's flags, and the
                              forwards and shims between them (mac/ovl_shim.c,
                              the generated ovl_forwards*_gen.c) as the real
                              frames they are.
  --config host               FORMATS.md *Stack*'s one command, `-Os
                              -std=c99`, every src/*.c in one namespace.

What a chain's bytes are: each function's `-fstack-usage` figure (locals,
saved registers and the most argument bytes it has pushed at once), plus 4
for the return address its caller's JSR pushed, plus 4 more when it opens
with LINK, whose saved frame pointer `-fstack-usage` does not count (both
measured on this compiler; see `--selftest`). The pushed-argument share is
the function's MAXIMUM, not what is pushed at the call taken, so a chain is
an upper bound by up to that much per level. A tail call (JRA/JMP to another
function) charges the callee in place of the caller's frame, not on top.

Indirect calls are resolved, not dropped. GCC reports every call through a
pointer with its source position; the callee expression found there (its
last member, `->write`, `->seek`, `emit`...) names a CLASS in the table
below, and each class lists the functions that can be behind it: the
per-format extract table, the probe table, the segment schemes, the UncIO
implementations the engine wraps itself in, the put/emit callbacks a
decoder hands a codec, and the shell's sink, IO, allocator, progress and
password callbacks. Two checks make the table fail rather than go stale:
an indirect call whose callee expression is in no class is an error, and so
is a function whose address is taken anywhere (a relocation to it outside a
call instruction, or from a data section) that no class lists.

A class alone over-approximates into paths the code cannot take — a
decoder reading through a joined set's stream when no set is open, the
envelope peek decoding DiskDoubler, a cipher in a format that has none —
and two of them are cycles (a wrapping stream under itself). EDGE_RULES
carries the facts that rule those out, each with the source it rests on,
and check_rules() re-reads the two that are lists. A cycle that survives
them is an error: recursion, or a class wider than the code.

"The engine's deepest chain" starts at the engine's own entry points
(unc_extract, unc_extract_segments...) and counts the shell's callbacks
(sink, file IO, progress, allocator) as nothing: those frames are the
shell's. --shell adds them, and the shell's own frames above the engine.

What it CANNOT see:

  * inline asm and Toolbox traps. A trap is one A-line word to this
    tool; the ROM's own frames under it (the File Manager inside
    FSWrite, the Dialog Manager inside ModalDialog) are not here at all.
    FORMATS.md *Stack*'s SAMPLE/PAINT measure those, on the machine.
  * alloca and variable-length arrays: a frame GCC reports as `dynamic`
    (unbounded) is printed with a warning and counted at its static
    part. None exists today; the run says so if one appears.
  * calls the call graph does not show: a function reached only through
    a pointer that is stored where the address-taken scan cannot see it
    (built by arithmetic, or passed in from outside the objects built
    here), and the precision of the class table itself — a class lists
    every function that CAN be behind its pointer, so a chain may
    combine a call site with a target that site never reaches.
  * library code: memcpy, memset and libgcc's arithmetic (__mulsi3,
    __divsi3...) are charged the frames in LIBRARY below, read off
    their disassembly, not compiled here.
  * the shell images (ovl_destdlg, ovl_segsetup, ovl_segrun, ovl_pieces,
    ovl_plan): the dialogs, the set code, the reader of the others and the
    release's plan run from the shell, not under the
    engine, and are not compiled here; the run lists the calls into them it did not follow.
  * a fact EDGE_RULES gets wrong. Each rule removes paths; a wrong one
    removes real ones, and nothing here can tell.

Usage:
    tools/stack_depth.py [--config shipped|host] [--top N] [--shell]
                         [--limit BYTES] [--extra-frame FUNC=BYTES]
                         [--extra-edge CALLER=CALLEE] [--selftest]
--limit makes the exit status 1 when the engine's deepest chain exceeds
it (CLAUDE.md's 4,096). --extra-frame and --extra-edge inject a frame or
an edge, so the tool can be shown to fail (TESTING.md, *The 68000
call depth*).
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools", "overlay"))
import mkforwards  # noqa: E402  (SHARED: who the vector points at)
sys.path.insert(0, os.path.join(ROOT, "tools"))
import unc_formats  # noqa: E402
import unc_images  # noqa: E402

# Which shared image a vector entry points into: the image whose engine
# sources define the symbol (tools/overlay/mkforwards.py).
SHARED_OWNER = {s: n.lower() for n, syms in mkforwards.SHARED.items()
                for s in syms}

TOOL = os.path.join(os.environ.get("RETRO68", "/opt/Retro68-build/toolchain"),
                    "bin", "m68k-apple-macos-")

# The resident link's flags, as build/mac/CMakeFiles/.../flags.make has them
# for a Release build (tools/build_mac.sh): CMake's Release -O3 -DNDEBUG, then
# target_compile_options, whose -Os wins. check_flags() fails if
# mac/CMakeLists.txt's unconditional options stop matching this list.
RESIDENT_FLAGS = ["-O3", "-DNDEBUG", "-mcpu=68000", "-Os", "-Wno-multichar",
                  "-fno-tree-loop-distribute-patterns",
                  "-freorder-blocks-algorithm=simple", "-fipa-icf",
                  "-ffunction-sections", "-DUNC_AT_OVERLAY"]
# tools/overlay/mkoverlay.sh's ovl_cc(); check_flags() compares.
OVERLAY_FLAGS = ["-Os", "-mcpu=68000", "-mpcrel", "-DOVL_IMAGE=1",
                 "-ffunction-sections",
                 "-fdata-sections", "-fno-builtin",
                 "-fno-tree-loop-distribute-patterns"]
# ... and what ovl_cc() adds for third_party/zlib alone.
OVERLAY_ZLIB_FLAGS = ["-DZ_TESTW=0", "-DNO_GZIP"]
# FORMATS.md *Stack*'s command. -ffunction-sections changes no frame (checked
# 2026-11-09 on every src/*.c) and puts every call behind a relocation.
HOST_FLAGS = ["-mcpu=68000", "-Os", "-std=c99", "-ffunction-sections"]

# src/unc_segment.c's own functions, which ovl_segrun.c includes (its
# statics that share a name with the set code's are renamed by #define
# there: JOINER_RENAMED, source name -> object name).
JOINER_RENAMED = {"seg_release": "join_release",
                  "seg_part_size": "join_part_size"}
JOINER_NAMES = set(re.findall(
    r"^(?:static )?[\w ]+?[ *](\w+)\([^;]*$",
    open(os.path.join(ROOT, "src", "unc_segment.c")).read(), re.M))
JOINER_NAMES = {JOINER_RENAMED.get(n, n) for n in JOINER_NAMES} | \
    {"jn_crc_arc", "jn_crc_xmodem", "seg_size"}

SHELL_SRC = ["mac/macextract_mac.c", "mac/mac_start.c"]
# The shell image the engine calls into: a set's code (mac/seg_run.inc.c),
# whose seg_need is the joiner's `need`. Compiled with --shell, as the
# image is; the other two shell images run before the engine.
SHELL_IMAGES = {"segrun": ["tools/overlay/ovl_segrun.c", "src/unc_crc_arc.c",
                                   "src/unc_crc_xmodem.c"]}
# What it calls in the shell, by the names it uses (ovl_segrun.c's
# defines, each a SegRunFns entry).
SEGRUN_CALLS = ["MyOpenFork", "MyHCreate", "MyHDelete", "PStrCat",
                "PStrCatNum", "ShowNote", "WaitForFront", "fio_read",
                "fio_seek", "fio_tell", "fio_size", "cache_part"]
GLUE_SRC = ["mac/ovl_shim.c", "mac/ovl_reloc.c", "mac/ovl_load_eager.c"]
# mac/ovl_shim.c's helpers that call an image for several shims. Each maps
# a shim to the (image, function) pairs it reaches; a shim not named
# reaches the one image defining its own name.
# unc_segment_match reaches the sniffer's own, and every RUN_MATCH scheme's
# match in the image its run row names (src/unc_formats.h).
_MATCH = {i: m for i, _d, m in unc_formats.segids() if m}
SHARED_SHIMS = {
    "ovl_run": {},
    "seg_id": {"unc_segment_match": [("sniff", "unc_segment_match")] + [
        (f.run[0][len("OVL_ID_"):].lower(), _MATCH[f.id])
        for f in unc_formats.formats()
        if f.run and "RUN_MATCH" in f.run[2] and f.id in _MATCH]},
}

# Library routines the resident link takes from Retro68 (an image links
# tools/overlay/ovl_rt.c's own, which is compiled here). Bytes are the
# -fstack-usage equivalent (saved registers and pushes; the return address
# is added as for every function), read off `objdump -dr` of the
# toolchain's libgcc.a and m68k-apple-macos/lib/libc.a on 2026-11-09.
LIBRARY = {
    "memcpy": (0, []), "memmove": (32, []), "memset": (4, []),
    "memcmp": (12, []), "strlen": (0, []),
    "__mulsi3": (0, []), "__udivsi3": (4, []),
    "__divsi3": (12, ["__udivsi3"]),
    "__umodsi3": (8, ["__udivsi3", "__mulsi3"]),
    "__modsi3": (8, ["__divsi3", "__mulsi3"]),
}

# Indirect-call classes. Key: the callee expression's last identifier at the
# call site (`c->sink->write(` -> "write"). Value: the functions behind it,
# each "name" (a global anywhere) or "file.c:name" (a static). A class whose
# targets are all the shell's is empty in --config host and engine-only
# figures, which is what "the engine's deepest chain" means: the sink's own
# frames are the shell's, and counted only with --shell.
SH = "SHELL:"
CLASSES = {
    # UncIO (include/macextract.h): the engine's own streams, then the shell's
    "read": ["unc_segment.c:seg_read", "unc_peek.c:pw_read",
             # RAR's packed bytes, one stream across a set's parts
             "fmt_rar.c:rar_pull",
             # what uudecode makes of a shell archive's packed file
             "fmt_shar.c:sh_pull",
             "unc_peek.c:ph_read", SH + "macextract_mac.c:fio_read"],
    "seek": ["unc_segment.c:seg_seek", "unc_peek.c:pw_seek",
             "unc_peek.c:ph_seek", SH + "macextract_mac.c:fio_seek"],
    # what RAR's comments need, asked by its PPMd
    "spare": ["fmt_rar.c:rar_spare"],
    "tell": ["unc_segment.c:seg_tell", "unc_peek.c:pw_tell",
             "unc_peek.c:ph_tell", SH + "macextract_mac.c:fio_tell"],
    "size": ["unc_segment.c:seg_size", "unc_peek.c:pw_size",
             "unc_peek.c:ph_size", SH + "macextract_mac.c:fio_size",
             # a MacBinary header inside a ZipIt entry: the entry's length
             # (unc_internal.h, unc_len_io)
             # and inside a MacRAR one
             "fmt_exo.c:unc_len_size", "fmt_rar.c:unc_len_size"],
    # UncSink
    "begin_entry": ["unc_peek.c:ph_begin", SH + "macextract_mac.c:sink_begin"],
    "write": ["unc_peek.c:ph_write",
              # a RAR 5 member hashed on its way to the caller's sink
              "fmt_rar.c:rar_hashed", SH + "macextract_mac.c:sink_write"],
    "end_entry": ["unc_peek.c:ph_end", SH + "macextract_mac.c:sink_end"],
    "comment": [SH + "macextract_mac.c:sink_comment"],
    "set_info": [SH + "macextract_mac.c:sink_set_info"],
    # UncAlloc, and zlib's own pair (unc_inflate.c installs unc_z*)
    # The release's peek allocator is an image's since 2026-11-11, the
    # plan's now (tools/overlay/ovl_plan.c), which is not compiled here; it
    # runs before the engine, and calls NewPtr and nothing else.
    "alloc": [SH + "macextract_mac.c:mal_alloc"],
    "free": [SH + "macextract_mac.c:mal_free"],
    "ZALLOC": ["unc_inflate.c:unc_zalloc", "zutil.c:zcalloc"],
    "ZFREE": ["unc_inflate.c:unc_zfree", "zutil.c:zcfree"],
    # UncProgress, UncPasswordAsk, UncVolumeSource
    "tick": ["fmt_mime.c:mime_relay", SH + "macextract_mac.c:prog_tick"],
    "ask": [SH + "macextract_mac.c:MacAskPassword"],
    "need": [SH + "ovl_segrun.c:seg_need"],
    "release": [SH + "ovl_segrun.c:seg_release"],
    "vs.size": [SH + "ovl_segrun.c:seg_part_size"],
    # SegHost's (mac/seg_types.h): the set code's, called by the shell
    "fill": [SH + "ovl_segrun.c:SegFill"],
    "reopen": [SH + "ovl_segrun.c:SegReopen"],
    "SegShowSetName": [SH + "ovl_segrun.c:SegShowSetName"],
    # UncForkOut's checksum, named by the caller (UNC_CK_*, unc_internal.h)
    "ck": ["unc_ck_arc", "unc_crc32", "fmt_rar.c:rar_sum13"],
    # the segment map a joined set hands its decoder (src/unc_internal.h)
    "seek_part": ["unc_segment.c:seg_seek_part"],
    "skip": ["unc_segment.c:seg_skip_fwd"],
    "part_size": ["unc_segment.c:seg_part_size"],
    # unc_segid.c's table (src/unc_formats.h, UNC_SEGIDS)
    "describe": [d for _i, d, _m in unc_formats.segids()],
    "match": [m for _i, _d, m in unc_formats.segids() if m],
    "payload": ["unc_ddseg_payload"],
    "stored_crc": ["unc_sitseg_stored_crc", "unc_ddseg_stored_crc",
                   "unc_segment.c:asdg_stored_sum"],
    "crc_fold": ["unc_crc16_arc", "unc_crc16_xmodem",
                 "unc_segment.c:asdg_sum"],
    # in the set code's image both of the splitters' are its split_head, and
    # in the sniffer's, where they are, one entry picks between them
    "hdr": ["unc_mimeseg_head", "unc_asdgseg_head", "unc_fragseg_head",
            SH + "ovl_segrun.c:split_head"],
    # the per-format extract table (unc_engine.c) and the schemes' own
    # (unc_segment.c): every unc_*_extract whose address each file takes,
    # filled in by resolve()
    "extract": [],
    "scheme.extract": [],
    # unc_sniff.c's probe tables: every unc_*_probe* taken there
    "order": [],
    # callbacks a decoder hands a codec
    "emit": ["fmt_exo.c:exo_emit", "fmt_exo.c:zip_emit", "fmt_exo.c:zip_put",
             "fmt_exo.c:zip_attr_emit", "fmt_exo.c:zip_new_emit",
             "fmt_nufx.c:nf_emit", "fmt_bzip2.c:bzf_emit",
             "fmt_shar.c:sh_emit"],
    "put": ["fmt_lzh.c:lzh_put_run", "fmt_sitdec.c:sit_put_run",
            "fmt_arc.c:arc_trim_put"],
    "rd": ["fmt_exo.c:zip_scan_read", "zs_io_read_at",
           "unc_encinfo.c:zip_read_at", "fmt_rar.c:rar_get",
           "fmt_rar_probe.c:rar_probe_read"],
}
for _op in ("read", "seek", "tell", "size"):
    # what a wrapping stream (PeekWin, a joined set's current part) wraps:
    # the file the shell opened, never another wrapper
    CLASSES["base." + _op] = [SH + "macextract_mac.c:fio_" + _op]
# Callbacks that wrap another of their own kind: a joined set's stream and
# the envelope peek's window wrap an UncIO, MIME's relay wraps the
# progress callback. A path never has one under itself (bit per file).
WRAPPERS = {"unc_segment.c": 1, "unc_peek.c": 2, "fmt_mime.c": 4,
            "fmt_rar.c": 4096, "fmt_shar.c": 32768}
WRAPPED = ("read", "seek", "tell", "size", "tick", "seek_part", "skip",
           "part_size", "write")
# Which callbacks a path can meet depends on how it got there, and these
# rules say so (src/unc_segment.c's seg_schemes[] and unc_extract_segments;
# src/unc_peek.c's unc_envelope_peek). A joined set's stream (seg_read...)
# exists only under unc_extract_segments, which hands it to the scheme's
# extract — the MIME walk for message/partial, the only scheme with a
# hdr(); Compact Pro or zip, the two `addressed` schemes and the only ones
# given a segment map — or, for StuffIt's, DiskDoubler's and plain splits,
# to unc_sitseg_emit, which copies it out and is the only reader of their
# payload(), stored_crc() and crc_fold(). The peek's window and head exist
# only under unc_envelope_peek.
# The envelope peek decodes only an envelope (unc_sniff_envelope's
# answer), and input is decrypted (unc_bufin_next_slow -> unc_crypt_apply)
# only in a format that sets a cipher up: the files that call one of
# unc_crypt_zip/sit/cpt/packit_*/rc4/xor/pf/winzip_aes. check_rules()
# fails if either list stops matching the source.
ENVELOPES = sorted({f.extract[len("unc_"):-len("_extract")]
                    for f in unc_formats.formats() if f.kind == "ENVELOPE"})
CIPHER_FILES = {"fmt_arc.c": "arc", "fmt_cpt.c": "cpt", "fmt_exo.c": "zip",
                "fmt_sit5.c": "sit5", "fmt_packit.c": "packit",
                "fmt_pf.c": "pf", "fmt_sit.c": "sit"}
CIPHERED = sorted(CIPHER_FILES.values())
# Each rule: (edge kind: None any, "" direct, "*" any indirect, or a
# class; caller's file; caller regex; target's file; target regex; bits
# it sets; bits of which it needs one; bits it may not have).
JOINSET, MIMESET, ADDRSET, PEEKSET, CRYPTSET, MIMEWALK, REOPEN, PROBE = \
    8, 16, 32, 64, 128, 256, 512, 1024
ENVSET = 2048
RARSET = 8192
SHARSET = 16384
ANYSET = JOINSET | MIMESET | ADDRSET
EDGE_RULES = [
    ("scheme.extract", None, None, None, r"^unc_mime_extract$",
     MIMESET, 0, 0),
    ("scheme.extract", None, None, None, r"^unc_(cpt|zip|rar)_extract$",
     ADDRSET, 0, 0),
    # RAR's packed stream exists only under its reader, and its search for a
    # marker reads through the caller's own
    (None, None, None, None, r"^unc_rar_extract$", RARSET, 0, 0),
    ("read", None, None, "fmt_rar.c", r"^rar_pull$", 0, RARSET, 0),
    # so for a shell archive's
    (None, None, None, None, r"^unc_shar_extract$", SHARSET, 0, 0),
    ("read", None, None, "fmt_shar.c", r"^sh_pull$", 0, SHARSET, 0),
    ("write", None, None, "fmt_rar.c", r"^rar_hashed$", 0, RARSET, 0),
    ("rd", None, None, "fmt_rar.c", r"^rar_get$", 0, RARSET, 0),
    ("rd", None, None, "fmt_rar_probe.c", r"^rar_probe_read$", 0, 0, RARSET),
    ("", "unc_segment.c", r"^unc_extract_segments$", None,
     r"^unc_sitseg_emit$", JOINSET, 0, 0),
    ("hdr", None, None, None, None, 0, MIMESET, 0),
    ("seek_part", None, None, None, None, 0, ADDRSET, PROBE),
    ("skip", None, None, None, None, 0, ADDRSET, PROBE),
    ("part_size", None, None, None, None, 0, ADDRSET, PROBE),
    ("payload", None, None, None, None, 0, JOINSET, 0),
    ("stored_crc", None, None, None, None, 0, JOINSET, 0),
    ("crc_fold", None, None, None, None, 0, JOINSET, 0),
    # the set code's probes read a file it opened, through fio_read only
    (None, None, None, "ovl_segrun.c", r"^SegPartOf$", PROBE, 0, 0),
    (None, "ovl_segrun.c", r"^seg_need$", None, r"^unc_segment_first_end$",
     PROBE, 0, 0),
    ("*", None, None, "unc_segment.c", r"^seg_(read|seek|tell|size)$", 0,
     ANYSET, PROBE),
    ("", "unc_peek.c", r"^unc_envelope_peek$", None, None, PEEKSET, 0, 0),
    ("*", None, None, "unc_peek.c", r"^p[hw]_", 0, PEEKSET, 0),
    ("extract", None, None, None,
     r"^unc_(?!(%s)_extract$)" % "|".join(ENVELOPES), 0, 0, PEEKSET),
    (None, None, None, None, r"^unc_(%s)_extract$" % "|".join(CIPHERED),
     CRYPTSET, 0, 0),
    ("", None, r"^unc_bufin_next_slow$", None, r"^unc_crypt_apply$", 0,
     CRYPTSET, 0),
    # The sniffer's watch is an envelope reader's sink only
    # (tools/overlay/ovl_sittrack.h wraps only those)
    (None, None, None, None, r"^unc_(%s)_extract$" % "|".join(ENVELOPES),
     ENVSET, 0, 0),
    ("*", None, None, "ovl_sittrack.c", r"^w_", 0, ENVSET, 0),
    # MIME's relay is the progress callback only under the MIME walk
    (None, None, None, None, r"^unc_mime_extract$", MIMEWALK, 0, 0),
    ("tick", None, None, "fmt_mime.c", None, 0, MIMEWALK, 0),
    # fio_read opens a held part again (SegReopen) only for the set's own
    # stream; the probes under it (SegPartOf...) read files they opened
    ("reopen", None, None, None, None, REOPEN, 0, REOPEN | PROBE),
]

# Call sites whose class is not their last member's: (file, expression).
SITE_CLASS = {
    ("unc_peek.c", "w->io->read"): "base.read",
    ("unc_peek.c", "w->io->seek"): "base.seek",
    ("unc_peek.c", "w->io->tell"): "base.tell",
    ("unc_peek.c", "io->seek"): "base.seek",   # unc_envelope_peek's own io
    ("unc_peek.c", "hio.seek"): "peekhead.seek",
    ("unc_segment.c", "sc->reader"): "scheme.extract",
    ("unc_segment.c", "j->cur.read"): "base.read",
    ("unc_segment.c", "j->cur.seek"): "base.seek",
    ("fmt_rar.c", "s->reopen"): "sink.reopen",
}
# UncSink.reopen, not SegHost's
CLASSES["sink.reopen"] = [SH + "macextract_mac.c:sink_reopen"]
CLASSES["peekhead.seek"] = ["unc_peek.c:ph_seek"]
# The sniffer's watch on an envelope layer's sink (tools/overlay/
# ovl_sittrack.c): its five wrappers stand in the sink's place, and each
# calls the sink it wraps, the layer's or the envelope peek's.
for _op, _ph, _sh in (("begin_entry", "ph_begin", "sink_begin"),
                      ("write", "ph_write", "sink_write"),
                      ("end_entry", "ph_end", "sink_end"),
                      ("comment", None, "sink_comment"),
                      ("set_info", None, "sink_set_info")):
    _w = {"begin_entry": "w_begin", "write": "w_write", "end_entry": "w_end",
          "comment": "w_comment", "set_info": "w_info"}[_op]
    CLASSES[_op].append("ovl_sittrack.c:" + _w)
    CLASSES["wrapped." + _op] = ([("unc_peek.c:" + _ph)] if _ph else []) + \
        [SH + "macextract_mac.c:" + _sh]
    SITE_CLASS[("ovl_sittrack.c", "T.orig->" + _op)] = "wrapped." + _op
for _n in SEGRUN_CALLS:
    CLASSES[_n] = [SH + "macextract_mac.c:" + _n]
# RAR 5's reading back of a file it wrote (tools/overlay/ovl_twin.c), by the
# application's own functions
for _n in ("Utf8ToMacRoman", "ComponentToStr63", "EnsureDir"):
    CLASSES[_n] = [SH + "macextract_mac.c:" + _n]
CLASSES["seg_release"] = CLASSES["release"]
CLASSES["SegPeelClean"] = [SH + "ovl_segrun.c:SegPeelClean"]
CLASSES["SegDriveOf"] = [SH + "ovl_segrun.c:SegDriveOf"]
# and the engine's, through the same table
# what the joiner (in ovl_segrun) calls through SegRunFns, and the shell
# calls through SegRunExports
# Readers whose source two images compile: the image that keeps each.
# The shim files, and the (image, function) each defines: the table's.
CALL_SHIMS = {}
for _c in unc_images.calls():
    CALL_SHIMS.setdefault("ovl_%s.c" % _c.shim, []).append(
        (_c.image.lower(), _c.func))
# The cipher images (src/unc_images.h, CRYPT and the CRYPT* rows): every
# shim in mac/ovl_shim.c that enters them enters CRYPT, whose ovl_main holds
# the XOR ciphers and passes every other entry on through the host's `call`
# to the image that holds it (tools/overlay/ovl_cryptmain.h). One image's
# ovl_main is each one's own, so the call chain is the shim, CRYPT's
# ovl_main, ovl_call, that image's ovl_main and the function.
CRYPT_SHIMS = frozenset((
    "unc_crypt_apply", "unc_crypt_packit_xor", "unc_crypt_rc4",
    "unc_crypt_xor", "unc_crypt_cpt", "unc_crypt_packit_des",
    "unc_crypt_free", "unc_crypt_zip", "unc_crypt_sit", "unc_crypt_pf",
    "unc_crypt_sit5_key", "unc_crypt_winzip_aes", "unc_hmac_final",
    "unc_password", "unc_resfork_find"))
# What each shim passes on, by the image that holds it. CALL_SHIMS below is
# the union, for ovl_main's own call site; a shim's chain is its own entry.
CRYPT_FWD = {
    "unc_crypt_apply": [(i, "unc_crypt_apply") for i in
                        ("cryptdes", "cryptrc4", "cryptcpt", "cryptzip",
                         "cryptaes")] + [("cryptses", "unc_crypt_ses_run")],
    "unc_crypt_sit": [("cryptdes", "unc_crypt_sit")],
    "unc_crypt_packit_des": [("cryptdes", "unc_crypt_packit_des")],
    "unc_resfork_find": [("cryptdes", "unc_resfork_find")],
    "unc_crypt_rc4": [("cryptrc4", "unc_crypt_rc4")],
    "unc_crypt_pf": [("cryptrc4", "unc_crypt_pf")],
    "unc_crypt_sit5_key": [("cryptrc4", "unc_crypt_sit5_key")],
    "unc_crypt_cpt": [("cryptcpt", "unc_crypt_cpt")],
    "unc_crypt_zip": [("cryptzip", "unc_crypt_zip")],
    "unc_crypt_winzip_aes": [("cryptaes", "unc_crypt_winzip_aes")],
    "unc_hmac_final": [("cryptaes", "unc_hmac_final")]}
CALL_SHIMS["ovl_crypt.c"] = [
    ("cryptdes", "unc_crypt_apply"), ("cryptdes", "unc_crypt_sit"),
    ("cryptdes", "unc_crypt_packit_des"), ("cryptdes", "unc_resfork_find"),
    ("cryptrc4", "unc_crypt_apply"), ("cryptrc4", "unc_crypt_rc4"),
    ("cryptrc4", "unc_crypt_pf"), ("cryptrc4", "unc_crypt_sit5_key"),
    ("cryptcpt", "unc_crypt_apply"), ("cryptcpt", "unc_crypt_cpt"),
    ("cryptzip", "unc_crypt_apply"), ("cryptzip", "unc_crypt_zip"),
    ("cryptaes", "unc_crypt_apply"), ("cryptaes", "unc_crypt_winzip_aes"),
    ("cryptaes", "unc_hmac_final"), ("cryptses", "unc_crypt_ses_run")]
SHARED_READER = {"unc_gzip_extract": "exo", "unc_zip_extract": "zip",
                 "unc_cpt_extract": "cpt", "unc_dd_extract": "dd"}
# A reader no image defines any more, whose run row (src/unc_formats.h) still
# names one: the shim is an entry to that image, which answers it -1. Only
# DiskDoubler's SPLT part read alone, since the sniffer image dropped
# unc_ddseg_extract (the shell joins every SPLT part, as a set).
ROW_ONLY = {"unc_ddseg_extract": "sniff"}
# ovl_call (mac/ovl_shim.c): an image entered by id. Its targets are its
# callers' (indirect(), clone_decoder_shims()), never a class's.
CLASSES["ovl_call"] = ["ovl_shim.c:ovl_call"]
CLASSES["unc_run"] = ["ovl_shim.c:unc_run"]
CLASSES["unc_extract_segments"] = ["unc_segment.c:unc_extract_segments"]
for _n in ("unc_read_at", "unc_io_size32", "unc_crc16_arc",
           "unc_crc16_xmodem"):
    CLASSES[_n] = [_n]
for _n in ("unc_segment_describe_as", "unc_segment_first_end",
           "unc_segment_match", "unc_segment_name_part"):
    CLASSES[_n] = [_n]
# Direct calls that stand for a class: in the shipped build every reader is
# one dispatch on UncCtx.fmt (mac/ovl_shim.c), so the engine's two calls
# through a pointer are calls to ovl_run, from unc_run_file (a format read
# as a file) and from unc_run (a set's reader, an alias). Each is followed
# as the class its pointer was: (file, caller, callee) -> class.
DIRECT_CLASS = {
    ("ovl_shim.c", "unc_run_file", "ovl_run"): "extract",
    ("ovl_shim.c", "unc_run", "ovl_run"): "scheme.extract",
}
# Indirect calls this tool knows it does not follow, by callee expression.
NOT_FOLLOWED = {
    "RETRO68_RELOCATE": "the startup relocation, before main",
    "e@macextract_mac.c": "the shell's dialog images (ovl_destdlg, "
                          "ovl_segsetup), not compiled here, and the set "
                          "code's table (ovl_segrun's OVL_SEGRUN_INIT)",
    "StackSample@ovl_segrun.c": "the stack probe's sample, NULL but in "
                                "UNC_AT_STACK builds",
    "HideInvisible@ovl_segrun.c": "a Standard File filter, handed to the "
                                  "ROM, not called",
    "OverlayEntry@ovl_load_eager.c": "the image that relocates the bundle and "
                          "reads it in pieces (ovl_pieces), not compiled "
                          "here; it runs before the engine, or under the "
                          "plan's listing of an archive's headers",
}
# Address-taken functions no class needs to list: (file the address is
# taken in, regex on the function's name, why).
TAKEN_OK = [
    ("ovl_shim.c", r".", "the host vector gOvlFns: the forwards' targets"),
] + [("ovl_%s.c" % n.lower(), r".", "a shared image's exports, patched into "
     "the vector") for n in mkforwards.SHARED] + [
    ("macextract_mac.c", r"^(Seg|My|unc_)",
     "gSegSetupFns: the set-up dialog image's host table"),
    ("macextract_mac.c", r"^[A-Z0-9]+$", "a Toolbox filter or user-item "
     "proc (pascal, upper case): called by the ROM, not modelled"),
    ("ovl_load_eager.c", r"^OVL_GROW$", "the grow zone procedure: called by "
     "the Memory Manager while a dialog is up, before the engine runs"),
    ("mac_start.c", r".", "the startup's own entry"),
    ("ovl_segrun.c", r"^(Seg|seg_|unc_extract_segments)", "gX: the set code's exports to the "
     "application and the setup image"),
    ("ovl_segrun.c", r"^[A-Z0-9]+$", "a Toolbox filter or hook proc "
     "(pascal): called by the ROM, not modelled"),
    ("ovl_segrun.c", r"^jn_crc_", "the joiner's hook table: its crc "
     "folds, calling the engine's through SegRunFns"),
    ("macextract_mac.c", r"^(My|PStr|ShowNote|WaitForFront|HideInvisible|"
     r"fio_|unc_|ovl_call|StackSample)", "gSegRunFns: the set code image's host table"),
]

def die(msg):
    sys.stderr.write("stack_depth: %s\n" % msg)
    sys.exit(2)


def run(cmd, **kw):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                       universal_newlines=True, **kw)
    if r.returncode:
        die("%s failed:\n%s" % (" ".join(cmd[:3]), r.stderr[-2000:]))
    return r.stdout


# ---------------------------------------------------------------- the build
def check_rules():
    """ENVELOPES and CIPHER_FILES are facts about the source; re-read them.
    ENVELOPES is the ENVELOPE rows' extractors, and the probes flagged
    ENVELOPE must name the same formats."""
    got = [p[len("unc_"):-len("_probe")].replace("applesingle", "appledouble")
           for p, answers in unc_formats.probes() if answers == "ENVELOPE"]
    if "binhex" in got:      # its probe names .hex, .hcx and .dl as well,
        got.append("hecx")   # whose reader is its own since 2026-12-23
    if sorted(got) != sorted(ENVELOPES):
        die("src/unc_formats.h's ENVELOPE probes are %s; its ENVELOPE rows' "
            "extractors are %s" % (sorted(got), sorted(ENVELOPES)))
    setup = re.compile(r"\bunc_crypt_(zip|sit|cpt|packit_des|packit_xor|rc4|"
                       r"xor|pf|winzip_aes)\s*\(")
    files = sorted(f for f in os.listdir(os.path.join(ROOT, "src"))
                   if f.endswith(".c") and f not in ("unc_crypt.c", "unc_crypt_zip.c") and
                   setup.search(open(os.path.join(ROOT, "src", f)).read()))
    if files != sorted(CIPHER_FILES):
        die("the files that set a cipher up are %s; CIPHER_FILES says %s"
            % (files, sorted(CIPHER_FILES)))


def check_flags():
    """The flag lists above must still be what the build passes."""
    t = open(os.path.join(ROOT, "mac", "CMakeLists.txt")).read()
    m = re.search(r"target_compile_options\(MacExtract PRIVATE(.*?)\)\n", t,
                  re.S)
    got = [w for line in m.group(1).splitlines()
           for w in [line.split("#")[0].strip()] if w
           for w in w.split() if w.startswith("-") and "$" not in w]
    want = [f for f in RESIDENT_FLAGS
            if f not in ("-O3", "-DNDEBUG", "-DUNC_AT_OVERLAY")]
    if got != want:
        die("mac/CMakeLists.txt's options are %s, this tool builds with %s"
            % (got, want))
    s = open(os.path.join(ROOT, "tools", "overlay", "mkoverlay.sh")).read()
    m = re.search(r'ovl_cc\(\) \{\n(.*?)\n\}', s, re.S)
    body = m.group(1)
    z = re.search(r'\*third_party/zlib/\*\) zdefs="([^"]*)"', body)
    got = z.group(1).split() if z else []
    if got != OVERLAY_ZLIB_FLAGS or "$zdefs" not in body:
        die("mkoverlay.sh's ovl_cc gives zlib %s, this tool builds it with %s"
            % (got, OVERLAY_ZLIB_FLAGS))
    body = re.sub(r'zdefs="[^"]*"', "", body)
    got = [w for w in body.replace("\\\n", " ").split()
           if w.startswith("-") and not w.startswith("-I")
           and w not in ("-c", "-o")]
    if got != OVERLAY_FLAGS:
        die("mkoverlay.sh's ovl_cc passes %s, this tool builds with %s"
            % (got, OVERLAY_FLAGS))


def overlay_images():
    """image -> [sources], from src/unc_images.h's rows for the decoders'
    images (what mac/CMakeLists.txt's rules, written from them, compile)."""
    out = {}
    for im in unc_images.image_rows():
        if im.role != "SHELL":
            out[im.name.lower()] = [("GEN/" + f.path) if f.build else f.path
                                    for f in im.files if not f.dep]
    if len(out) < 17:
        die("found %d overlay images in src/unc_images.h, expected 17"
            % len(out))
    return out


def resident_engine():
    """src/*.c minus every file the images take out of the link (a `!` in
    src/unc_images.h)."""
    gone = {n[:-2] for n in unc_images.resident_out()}
    srcs = sorted(f for f in os.listdir(os.path.join(ROOT, "src"))
                  if f.endswith(".c"))
    if not gone:
        die("no resident exclusions found in src/unc_images.h")
    # unc_segment.c stays in the link for the two leaves the shell calls
    # (its scratch size, its stats); the joiner is ovl_segrun's, and
    # --gc-sections drops the resident copy (nothing resident calls it).
    return ["src/" + f for f in srcs
            if f[:-2] not in gone and f != "unc_segment.c"]


class Unit:
    def __init__(self, image, src, flags, inc, out):
        self.image, self.src, self.flags, self.inc = image, src, flags, inc
        base = "%s__%s" % (image, os.path.basename(src)[:-2])
        self.obj = os.path.join(out, base + ".o")
        self.ci = os.path.join(out, base + ".ci")
        self.out, self.base = out, base


def compile_unit(u, gen):
    src = u.src.replace("GEN/", gen + "/")
    src = src if os.path.isabs(src) else os.path.join(ROOT, src)
    cmd = [TOOL + "gcc", "-c"] + u.flags + ["-I" + os.path.join(ROOT, i)
                                            for i in u.inc]
    cmd += ["-I" + gen, "-fcallgraph-info=su", "-dumpdir", u.out + "/",
            "-dumpbase", u.base, src, "-o", u.obj]
    run(cmd, cwd=ROOT)


def build(config, out, with_shell):
    if os.path.isdir(out):
        shutil.rmtree(out)
    os.makedirs(out)
    gen = os.path.join(out, "gen")
    os.makedirs(gen)
    run([sys.executable, os.path.join(ROOT, "tools", "overlay",
                                      "mkforwards.py"), gen])
    units = []
    if config == "host":
        for f in sorted(os.listdir(os.path.join(ROOT, "src"))):
            if f.endswith(".c"):
                units.append(Unit("engine", "src/" + f, HOST_FLAGS,
                                  ["include", "src"], out))
        for f in ("inflate", "inftrees", "inffast", "adler32", "crc32",
                  "zutil"):
            units.append(Unit("engine", "third_party/zlib/%s.c" % f,
                              HOST_FLAGS, ["include", "src"], out))
        images = {}
    else:
        check_flags()
        images = overlay_images()
        inc = ["tools/overlay", "include", "src", "third_party/zlib"]
        for s in resident_engine() + GLUE_SRC + (
                SHELL_SRC if with_shell else []):
            units.append(Unit("resident", s, RESIDENT_FLAGS, inc, out))
        # The joiner (src/unc_segment.c) is compiled into ovl_segrun.c, so
        # that image is built in every shipped run; only --shell counts the
        # set code (is_shell) beside it.
        shell_images = SHELL_IMAGES
        for img, srcs in sorted(list(images.items()) +
                                list(shell_images.items())):
            for s in srcs + ["tools/overlay/ovl_rt.c"]:
                zl = OVERLAY_ZLIB_FLAGS if "third_party/zlib/" in s else []
                units.append(Unit(img, s, OVERLAY_FLAGS + zl,
                                  ["tools/overlay", "include", "src"], out))
    with ThreadPoolExecutor(max_workers=os.cpu_count() or 2) as ex:
        list(ex.map(lambda u: compile_unit(u, gen), units))
    return units, images


# ------------------------------------------------------------ the reading
NODE = re.compile(r'^node: \{ title: "([^"]+)" label: "([^"]*)"(.*)\}$')
EDGE = re.compile(r'^edge: \{ sourcename: "([^"]+)" targetname: "([^"]+)"'
                  r'(?: label: "([^"]*)")? \}$')


class Fn:
    __slots__ = ("key", "image", "unit", "name", "su", "kind", "link",
                 "calls", "tail", "indirect")

    def __init__(self, key, image, unit, name):
        self.key, self.image, self.unit, self.name = key, image, unit, name
        self.su, self.kind, self.link = 0, "static", False
        self.calls, self.tail, self.indirect = [], set(), []

    def frame(self):
        return self.su + 4 + (4 if self.link else 0)


def read_unit(u):
    """Functions defined in one object: frames, edges, indirect sites."""
    fns, local = {}, {}
    ext_edges = []
    for line in open(u.ci):
        m = NODE.match(line.strip())
        if m:
            title, label, rest = m.groups()
            if "ellipse" in rest:
                continue
            name = title.split(":")[-1]
            f = Fn(None, u.image, u, name)
            mm = re.search(r"\\n(\d+) bytes \(([^)]*)\)", label)
            if mm is None and "triangle" in rest:
                # An alias: another name for a function defined here, with
                # no frame of its own (mac/ovl_shim.c's decoder names, each
                # ovl_run since 2026-11-11). Its one edge is a tail call.
                f.kind = "alias"
            else:
                f.su, f.kind = int(mm.group(1)), mm.group(2)
            fns[title] = f
            local[name] = title
            continue
        m = EDGE.match(line.strip())
        if m:
            ext_edges.append(m.groups())
        elif line.startswith("edge:"):
            die("%s: cannot read %r" % (u.ci, line))
    for s, t, loc in ext_edges:
        f = fns.get(s)
        if f is None:
            die("%s: edge from undefined %s" % (u.ci, s))
        if t == "__indirect_call":
            if not loc:
                die("%s: an indirect call in %s with no source position"
                    % (u.ci, s))
            f.indirect.append(loc)
        else:
            f.calls.append(t)
    # LINK, tail calls and address-taken functions come from the object.
    dis = run([TOOL + "objdump", "-dr", u.obj])
    cur, sec, first = None, "", 0
    jsr_to, jmp_to = {}, {}
    taken = []
    ins = ops = ""
    for line in dis.splitlines():
        if line.startswith("Disassembly of section"):
            sec = line.split()[-1].rstrip(":")
            cur = None
            continue
        if "macsbug" in sec:
            continue
        m = re.match(r"^[0-9a-f]+ <(.+)>:$", line)
        if m:
            cur, first = m.group(1), 0
            continue
        m = re.match(r"^\s+[0-9a-f]+:\t[0-9a-f ]+\t(\S+)\s*(.*)$", line)
        if m and cur:
            ins, ops = m.group(1), m.group(2)
            if first < 2 and ins == "linkw" and cur in local:
                fns[local[cur]].link = True
            first += 1
            continue
        m = re.match(r"^\s+[0-9a-f]+: (R_68K_\w+)\s+(\S+)$", line)
        if m and cur:
            sym = m.group(2).split("+")[0]
            sym = sym[len(".text."):] if sym.startswith(".text.") else sym
            if ins in ("jsr", "jbsr", "bsrw", "bsrl", "bsrs"):
                jsr_to.setdefault(cur, set()).add(sym)
            elif ins in ("jmp", "jra", "braw", "bral", "bras"):
                jmp_to.setdefault(cur, set()).add(sym)
            elif re.search(r",%(a[0-7]|fp|d[0-7])$", ops) and \
                    ins in ("lea", "moveal", "movel"):
                taken.append((cur, sym, "reg"))   # a call through a register?
            elif re.search(r",%(sp|fp)@", ops) and ins == "movel":
                taken.append((cur, sym, "stack"))  # or kept on the stack
            else:
                taken.append((cur, sym, "mem"))
    for f in fns.values():
        for t in f.calls:
            n = t.split(":")[-1]
            if f.kind == "alias" or (n in jmp_to.get(f.name, ()) and
                                     n not in jsr_to.get(f.name, ())):
                f.tail.add(t)
    # data sections: relocations from initialised tables
    for line in run([TOOL + "objdump", "-r", u.obj]).splitlines():
        m = re.match(r"RELOCATION RECORDS FOR \[(.*)\]:", line)
        if m:
            sec = m.group(1)
            continue
        m = re.match(r"^[0-9a-f]+ (R_68K_\w+)\s+(\S+)$", line)
        if m and not sec.startswith(".text") and "debug" not in sec \
                and "macsbug" not in sec:
            sym = m.group(2).split("+")[0]
            sym = sym[len(".text."):] if sym.startswith(".text.") else sym
            taken.append(("<%s>" % sec, sym, "mem"))
    return fns, taken


def source_readers():
    """The extractors src/unc_formats.h's FILE and ENVELOPE rows name, and
    the readers its JOIN_READ columns name."""
    fmts = unc_formats.formats()
    files = [f.extract for f in fmts if f.kind != "PART"]
    sets = [f.join[2] for f in fmts if f.join and f.join[0] == "READ"]
    if len(files) < 30 or len(sets) < 4:
        die("source_readers: %d extractors and %d set readers — the list "
            "changed shape" % (len(files), len(sets)))
    return files, sets


def callee_expr(loc):
    """The callee expression of the indirect call at file:line:col."""
    path, line, col = loc.rsplit(":", 2)
    p = path if os.path.isabs(path) else os.path.join(ROOT, path)
    with open(p) as fh:
        text = fh.readlines()[int(line) - 1][int(col) - 1:]
    # SX(f)(...): the shell's call to the set code image's export f
    # (mac/macextract_mac.c), read as a call to f
    text = re.sub(r"^SX\((\w+)\)", r"\1", text)
    m = re.match(r"\(?\s*\*?\s*([A-Za-z_][\w.\->\[\]]*)\s*\)?\s*\(", text)
    if not m:
        die("cannot read the callee at %s: %r" % (loc, text[:60]))
    expr = m.group(1)
    last = re.split(r"->|\.", re.sub(r"\[[^\]]*\]", "", expr))[-1]
    return expr, last


# ------------------------------------------------------------ the graph
class Graph:
    def __init__(self, config, units, images):
        self.config = config
        self.fns = {}            # key -> Fn; key = (image, .ci title)
        self.by_name = {}        # name -> [keys]
        self.calls_pending = []  # ovl_call clones (call_clone)
        self.taken = []          # (image, unit file, function, sym, how)
        self.notes = set()       # what was met and not followed
        self.edges = {}          # key -> [(key, tail?, why)]
        self.unresolved = set()
        for u in units:
            fns, taken = read_unit(u)
            for title, f in fns.items():
                f.key = (u.image, title)
                self.fns[f.key] = f
                self.by_name.setdefault(f.name, []).append(f.key)
            for g, sym, how in taken:
                self.taken.append((u.image, os.path.basename(u.src), g,
                                   sym, how))
        for name, (su, calls) in LIBRARY.items():
            f = Fn(("lib", name), "lib", None, name)
            f.su, f.calls = su, calls
            self.fns[f.key] = f
            self.by_name.setdefault(name, []).append(f.key)

    # -- naming
    @staticmethod
    def file_of(f):
        """The file a function was written in: the joiner's functions are
        src/unc_segment.c's though ovl_segrun.c includes them."""
        if f.unit and f.unit.src in SHELL_IMAGES["segrun"] and \
                f.name in JOINER_NAMES:
            return "unc_segment.c"
        return os.path.basename(f.unit.src) if f.unit else ""

    def is_shell(self, f):
        # the joiner is the engine's, though ovl_segrun's image carries it
        return f.unit is not None and f.name not in JOINER_NAMES and (
            f.unit.src in SHELL_SRC or
            any(f.unit.src in v for v in SHELL_IMAGES.values()))

    def is_forward(self, f):
        return f.unit is not None and "ovl_forwards" in f.unit.src

    def label(self, k):
        f = self.fns[k]
        img = "" if f.image in ("engine", "resident", "lib") else f.image + ":"
        return img + f.name

    def lookup(self, spec, image):
        """Keys for a class target or a call: "name" or "file.c:name"."""
        shell = spec.startswith(SH)
        spec = spec[len(SH):] if shell else spec
        fname, _, name = spec.rpartition(":")
        if fname == "unc_segment.c" and name in JOINER_RENAMED and \
                self.config == "shipped":
            name = JOINER_RENAMED[name]
        keys = [k for k in self.by_name.get(name, ())
                if not fname or self.file_of(self.fns[k]) == fname]
        keys = [k for k in keys if not self.is_forward(self.fns[k])]
        same = [k for k in keys if k[0] == image]
        return same or keys

    def defining(self, name, image):
        """Where a global call from `image` lands, inside its own link."""
        k = (image, name)
        if k in self.fns:
            return [k]
        if ("lib", name) in self.fns:
            return [("lib", name)]
        return []

    # -- edges
    def resolve(self, with_shell):
        # The two auto-filled classes.
        for img, fil, g, sym, how in self.taken:
            if how != "mem":
                continue
            if re.match(r"unc_\w+_extract$", sym):
                if fil == "unc_engine.c":
                    CLASSES["extract"].append(sym)
                elif fil == "unc_segment.c":
                    CLASSES["scheme.extract"].append(sym)
            if fil == "unc_sniff.c" and re.match(r"unc_\w+_probe", sym):
                CLASSES["order"].append(sym)
        # The rows themselves, which the shipped build no longer takes the
        # addresses of (DIRECT_CLASS).
        CLASSES["extract"] += source_readers()[0]
        CLASSES["scheme.extract"] += source_readers()[1]
        for k in CLASSES:
            CLASSES[k] = sorted(set(CLASSES[k]))
        listed = set()
        for k, targets in CLASSES.items():
            for t in targets:
                if t.startswith(SH) and not with_shell:
                    continue
                found = self.lookup(t, None)
                glue = t.split(":")[0] in [os.path.basename(x)
                                           for x in GLUE_SRC]
                if not found and not ((t.startswith(SH) or glue) and
                                      self.config == "host"):
                    die("class %r names %s, which no object defines"
                        % (k, t))
                listed.update(found)
        self.check_taken(listed)
        clones = {}
        for key, f in list(self.fns.items()):
            out = []
            for t in f.calls:
                tail = t in f.tail
                cls = DIRECT_CLASS.get((self.file_of(f), f.name,
                                        t.split(":")[-1]))
                if cls:
                    for tt in CLASSES[cls]:
                        out += [(x, tail, cls)
                                for x in self.lookup(tt, f.image)]
                    continue
                if ":" in t:
                    out.append(((f.image, t), tail, ""))
                    continue
                d = self.defining(t, f.image)
                if not d:
                    if f.image == "lib":
                        d = [("lib", t)]
                    else:
                        self.unresolved.add(t)
                        continue
                out += [(x, tail, "") for x in d]
            for loc in f.indirect:
                out += [(x, False, why) for x, why in
                        self.indirect(f, loc, with_shell)]
            self.edges[key] = out
        self.fill_call_clones()
        self.clone_decoder_shims()
        self.fill_call_clones()

    def check_taken(self, listed):
        bad = []
        for img, fil, g, sym, how in self.taken:
            keys = [k for k in self.by_name.get(sym, ())
                    if k[0] == img and k[0] != "lib"
                    and not self.is_forward(self.fns[k])]
            if not keys:
                continue           # data, a function of another image, or
                                   # a forward: the vector's, whose target
                                   # is the shared image's (class `ck`)
            caller = [k for k in self.by_name.get(g, ()) if k[0] == img]
            if how in ("reg", "stack") and any(sym in [c.split(":")[-1] for c in
                                            self.fns[c0].calls]
                                    for c0 in caller):
                continue           # loaded into a register to be called
            if any(k in listed for k in keys):
                continue
            if any(fil == ok[0] and re.search(ok[1], sym)
                   for ok in TAKEN_OK):
                continue
            if self.is_shell(self.fns[keys[0]]) and not self.with_shell:
                continue
            bad.append("%s's %s takes the address of %s" % (fil, g, sym))
        if bad:
            die("address-taken functions no class lists:\n  " +
                "\n  ".join(sorted(set(bad))))

    def indirect(self, f, loc, with_shell):
        expr, last = callee_expr(loc)
        fil = self.file_of(f)
        if self.is_forward(f):
            # g_ovl_fns->X: the vector entry for the forward's own name.
            n = f.name
            img = SHARED_OWNER.get(n, "resident")
            if img == f.image:
                img = "resident"
            k = (img, n)
            if k not in self.fns:
                die("forward %s in %s: no %s in %s" % (n, f.image, n, img))
            return [(k, "vector")]
        if fil == "ovl_shim.c" and f.name == "ovl_call":
            return []              # per caller: call_clone()
        if fil == "ovl_segrun.c" and last == "ovl_call" and \
                f.name in ("describe_part", "SegPartOf"):
            # SegPartOf's probe (describe_part, inlined into it) of a
            # message/partial or yEnc part enters the text image's describe
            # and no other hook: the joiner's sitseg_emit is not under it
            return [(self.call_clone("segrun.describe", [
                ("text", "unc_mimeseg_describe")]), "image")]
        if fil == "ovl_segrun.c" and last == "ovl_call":
            # the sniffer's hooks, which the joiner (ovl_segrun) calls
            return [(self.call_clone("segrun", [
                ("sniff", n) for n in ("unc_sitseg_emit", "unc_ddseg_payload",
                                       "unc_asdgseg_head", "unc_fragseg_head")
            ] + [("text", n) for n in ("unc_mimeseg_head",
                                       "unc_mimeseg_describe")]), "image")]
        if "ovl_sittrack.h" in loc and last == "fn":
            # the envelope reader that image runs, watched: its own
            out = []
            for env in unc_formats.formats():
                if env.kind != "ENVELOPE" or not env.extract:
                    continue
                out += [(k, "extract") for k in self.by_name.get(env.extract, ())
                        if k[0] == f.image and not self.is_forward(self.fns[k])]
            return out
        if "ovl_sittrack.h" in loc and last == "call":
            # an envelope's image asking the sniffer's to watch its sink
            # (tools/overlay/ovl_sittrack.h)
            return [(self.call_clone("track", [("sniff", "ovl_sittrack")]),
                     "image")]
        if last == "SITMETH_IMAGE_LIBGCC":
            # an image's __mulsi3/__udivsi3, forwarded to the application's
            # (tools/overlay/ovl_sitmeth.h): libgcc's own, charged as such
            return [(("lib", n), "libgcc") for n in ("__mulsi3", "__udivsi3")
                    if ("lib", n) in self.fns]
        # StuffIt's methods, zip's zlib and old methods, ShrinkIt's deflate
        # and bzip2, SpaceSaver's methods 3 and 4, LZH's -lh2- and -lh3-,
        # SuperDisk!'s methods 10 and 11, ARC's Crushed and Distilled, and
        # MIME's calls into uuencode and base64: each in images of their
        # own, called through the host's `call` by the shim file the table's
        # CALL rows name (src/unc_images.h).
        if last == "call" and fil in CALL_SHIMS:
            return [(self.call_clone(fil[len("ovl_"):-len(".c")],
                                     CALL_SHIMS[fil]), "image")]
        if fil == "ovl_shim.c" and f.name == "ovl_ready" and last == "sh":
            # the shared images, entered at OVL_EXPORTS to patch the vector
            return [(self.dispatch(img, None), "export")
                    for img in sorted(set(SHARED_OWNER.values()))]
        if fil == "ovl_shim.c" and last in ("e", "OVL_CALL", "VOID_KEYED",
                                            "INT_KEYED_AL"):
            if f.name in SHARED_SHIMS:
                return []          # per shim: clone_decoder_shims()
            if f.name in CRYPT_SHIMS:
                return [(self.crypt_entry(f.name), "image")]
            return [(self.dispatch(self.image_of(f.name), f.name), "image")]
        for nf in (last + "@" + fil, last):
            if nf in NOT_FOLLOWED:
                self.notes.add("%s at %s: %s" % (expr, loc, NOT_FOLLOWED[nf]))
                return []
        parts = re.split(r"->|\.", re.sub(r"\[[^\]]*\]", "", expr))
        key = parts[-2] + "." + last if len(parts) > 1 and \
            parts[-2] + "." + last in CLASSES else last
        key = SITE_CLASS.get((fil, expr), key)
        if key not in CLASSES:
            die("indirect call `%s(` at %s is in no class" % (expr, loc))
        out = []
        for t in CLASSES[key]:
            if t.startswith(SH) and not with_shell:
                continue
            out += [(x, key) for x in self.lookup(t, f.image)]
        return out

    def image_of(self, name):
        imgs = sorted(set(k[0] for k in self.by_name.get(name, ())
                          if k[0] not in ("resident", "lib")
                          and not self.is_forward(self.fns[k])))
        # A source linked into two images (fmt_exo.c in zip's and gzip's,
        # fmt_cpt.c in Compact Pro's and DiskDoubler's, fmt_spacesaver.c's
        # and fmt_nufx.c's pieces) defines both formats' readers in both
        # objects, and --gc-sections keeps one: the one the format's run row
        # names (src/unc_formats.h).
        if len(imgs) > 1 and name in SHARED_READER:
            imgs = [SHARED_READER[name]]
        if not imgs and name in ROW_ONLY:
            imgs = [ROW_ONLY[name]]
        if len(imgs) != 1:
            die("shim %s: defined in images %s" % (name, imgs))
        return imgs[0]

    def dispatch(self, img, name):
        """ovl_main of `img`, as called for `name` (None: the export call)."""
        k = ("dispatch", img, name or "")
        if k in self.fns:
            return k
        base = self.fns.get((img, "ovl_main"))
        if base is None:
            die("image %s has no ovl_main" % img)
        f = Fn(k, img, base.unit, "ovl_main")
        f.su, f.link, f.kind = base.su, base.link, base.kind
        self.fns[k] = f
        self.edges[k] = [((img, name), False, "")] if name else []
        return k

    def crypt_entry(self, name):
        """CRYPT's ovl_main as entered for the shim `name`: its own frame,
        then the function where CRYPT holds it, and ovl_call into the image
        that holds it where it does not (tools/overlay/ovl_cryptmain.h)."""
        ck = ("clone", "crypt_main", name)
        if ck in self.fns:
            return ck
        base = self.fns[("crypt", "ovl_main")]
        c = Fn(ck, "crypt", base.unit, "ovl_main")
        c.su, c.link, c.kind = base.su, base.link, base.kind
        self.fns[ck] = c
        es = []
        if ("crypt", name) in self.fns:
            es.append((("crypt", name), False, ""))
        if name in CRYPT_FWD:
            es.append((self.call_clone("crypt:" + name, CRYPT_FWD[name]),
                       False, "image"))
        self.edges[ck] = es
        return ck

    def call_clone(self, tag, targets):
        """ovl_call (mac/ovl_shim.c), as called by `tag`: its own frame
        and calls, then ovl_main of each image it can enter there."""
        ck = ("clone", "ovl_call", tag)
        if ck in self.fns:
            return ck
        run = [k for k in self.by_name.get("ovl_call", ())
               if k[0] == "resident"]
        if not run:
            die("no ovl_call in the resident link")
        base = self.fns[run[0]]
        c = Fn(ck, "resident", base.unit, "ovl_call")
        c.su, c.link, c.kind = base.su, base.link, base.kind
        self.fns[ck] = c
        # ovl_call's own edges may not be resolved yet: filled in after
        # (resolve(), self.calls_pending).
        self.calls_pending.append((ck, run[0], [
            (self.dispatch(img, name), False, "image")
            for img, name in targets]))
        return ck

    def fill_call_clones(self):
        for ck, run, extra in self.calls_pending:
            self.edges[ck] = list(self.edges[run]) + extra
        self.calls_pending = []

    def clone_decoder_shims(self):
        """DECODER(fn): fn -> ovl_run -> ovl_main -> fn in its image, and
        the same for every helper in SHARED_SHIMS: a clone of the helper
        per shim that calls it, ending in the image(s) that shim reaches."""
        for helper in SHARED_SHIMS:
            runs = [k for k in self.by_name.get(helper, ())
                    if k[0] == "resident"]
            if not runs:
                continue
            run = runs[0]
            for key, f in list(self.fns.items()):
                if self.file_of(f) != "ovl_shim.c" or key == run:
                    continue
                es = self.edges.get(key, [])
                if not any(e[0] == run for e in es):
                    continue
                ck = ("clone", helper, f.name)
                c = Fn(ck, "resident", self.fns[run].unit, helper)
                base = self.fns[run]
                c.su, c.link, c.kind = base.su, base.link, base.kind
                self.fns[ck] = c
                targets = SHARED_SHIMS[helper].get(f.name) or \
                    [(self.image_of(f.name), f.name)]
                # ovl_run enters its image through ovl_call: the image hangs
                # under a clone of that, for this shim.
                calls = [k for k in self.by_name.get("ovl_call", ())
                         if k[0] == "resident"]
                if calls and any(e[0] == calls[0] for e in self.edges[run]):
                    oc = self.call_clone(f.name, targets)
                    self.edges[ck] = [(oc if e[0] == calls[0] else e[0],
                                       e[1], e[2]) for e in self.edges[run]]
                else:
                    self.edges[ck] = list(self.edges[run]) + [
                        (self.dispatch(img, name), False, "image")
                        for img, name in targets]
                self.edges[key] = [(ck if e[0] == run else e[0], e[1], e[2])
                                   for e in es]

    # -- depth
    def step(self, mask, k, c, why):
        """The context bits after following k -> c, or None if the path is
        one the code cannot take: a wrapping callback under itself, or a
        scheme's callback in a set of another scheme (EDGE_RULES)."""
        fk, fc = self.fns[k], self.fns[c]
        for cls, kfil, krx, cfil, crx, sets, needs, forbids in EDGE_RULES:
            if cls == "*":
                if not why:
                    continue
            elif cls is not None and why != cls:
                continue
            if (kfil and self.file_of(fk) != kfil) or \
                    (krx and not re.search(krx, fk.name)) or \
                    (cfil and self.file_of(fc) != cfil) or \
                    (crx and not re.search(crx, fc.name)):
                continue
            if (needs and not mask & needs) or mask & forbids:
                return None
            mask |= sets
        g = WRAPPERS.get(self.file_of(self.fns[c])) \
            if why in WRAPPED else None
        if g is None:
            return mask
        if mask & g:
            return None
        return mask | g

    def depth(self):
        """Longest path, over (function, wrappers open) states."""
        memo, best, state = {}, {}, {}
        for root in list(self.fns):
            if (root, 0) in memo:
                continue
            stack = [((root, 0), 0)]
            while stack:
                st, i = stack.pop()
                k, mask = st
                if i == 0:
                    if st in memo:
                        continue
                    state[st] = 1
                es = self.edges.get(k, [])
                if i < len(es):
                    stack.append((st, i + 1))
                    c, tail, why = es[i]
                    if c not in self.fns:
                        continue
                    m2 = self.step(mask, k, c, why)
                    if m2 is None:
                        continue
                    if state.get((c, m2)) == 1:
                        die("a cycle: %s -> %s (recursion, or a class "
                            "wider than the code)" % (self.label(k),
                                                      self.label(c)))
                    if (c, m2) not in memo:
                        stack.append(((c, m2), 0))
                    continue
                f = self.fns[k]
                d, via = f.frame(), None
                for c, tail, why in es:
                    m2 = self.step(mask, k, c, why) if c in self.fns else None
                    if m2 is None or (c, m2) not in memo:
                        continue
                    v = memo[(c, m2)] + (0 if tail else f.frame())
                    if v > d:
                        d, via = v, ((c, m2), tail, why)
                memo[st], best[st], state[st] = d, via, 2
        self.memo = {k: memo[(k, 0)] for k in self.fns if (k, 0) in memo}
        self.smemo, self.best = memo, best

    def chain(self, k):
        out, st = [], (k, 0)
        while st is not None:
            out.append(st)
            v = self.best.get(st)
            st = v[0] if v else None
        return out

    def show(self, k, indent="  "):
        lines = []
        for st in self.chain(k):
            x = st[0]
            f = self.fns[x]
            v = self.best.get(st)
            how = ""
            if v and v[1]:
                how = "  (tail call: frame not kept)"
            elif v and v[2]:
                how = "  (through %s)" % v[2]
            lines.append("%s%-40s %5d B  [su %d%s]%s" % (
                indent, self.label(x), f.frame(), f.su,
                "+link" if f.link else "", how))
        return "\n".join(lines)


SELFTEST_C = """
int ext(int, int, int);
int leaf(int a) { return a + 1; }
int pushes(int a) { volatile char b[8]; b[0] = a; return ext(b[a], 1, 2); }
int linked(int a) { int x[4]; x[0] = a; return ext(a, (int)x, 3) + 1; }
int noargs(void);
int tail(void) { return noargs(); }
"""


def selftest(out):
    """What a frame's bytes are made of, on this compiler, re-measured:
    -fstack-usage counts locals and pushed arguments, not the return
    address and not the frame pointer a LINK saves. If GCC ever starts
    counting either, this fails rather than double-counting."""
    os.makedirs(out, exist_ok=True)
    src = os.path.join(out, "selftest.c")
    with open(src, "w") as fh:
        fh.write(SELFTEST_C)
    u = Unit("engine", src, HOST_FLAGS, [], out)
    compile_unit(u, out)
    fns, _ = read_unit(u)
    got = {f.name: (f.su, f.link, sorted(f.tail)) for f in fns.values()}
    want = {"leaf": (0, False, []),       # rts only: return address not in
            "pushes": (20, False, []),    # 8 B of locals + 3 pushes
            "linked": (28, True, []),     # LINK #-16 + 3 pushes; FP not in
            "tail": (0, False, ["noargs"])}  # a JRA, no frame of its own
    for k, v in want.items():
        if got.get(k) != v:
            die("selftest: %s is %s, expected %s" % (k, got.get(k), v))
    print("stack_depth: selftest passed (%s)" % ", ".join(
        "%s su %d%s" % (k, v[0], " +link" if v[1] else "")
        for k, v in sorted(want.items())))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--selftest", action="store_true",
                    help="re-measure what -fstack-usage counts, then exit")
    ap.add_argument("--config", choices=("shipped", "host"),
                    default="shipped")
    ap.add_argument("--shell", action="store_true",
                    help="add the Mac shell and its callbacks (shipped)")
    ap.add_argument("--top", type=int, default=12)
    ap.add_argument("--limit", type=int, default=0,
                    help="exit 1 if the engine's deepest chain exceeds this")
    ap.add_argument("--extra-frame", action="append", default=[],
                    metavar="FUNC=BYTES")
    ap.add_argument("--extra-edge", action="append", default=[],
                    metavar="CALLER=CALLEE")
    ap.add_argument("--out", default=os.path.join(ROOT, ".tmp",
                                                  "stack_depth"))
    a = ap.parse_args()
    if a.selftest:
        selftest(os.path.join(a.out, "selftest"))
        return 0
    if a.shell and a.config != "shipped":
        die("--shell needs --config shipped")
    check_rules()
    out = os.path.join(a.out, a.config + ("-shell" if a.shell else ""))
    units, images = build(a.config, out, a.shell)
    g = Graph(a.config, units, images)
    g.with_shell = a.shell
    for spec in a.extra_frame:
        name, b = spec.split("=")
        ks = g.by_name.get(name)
        if not ks:
            die("--extra-frame: no function %s" % name)
        for k in ks:
            g.fns[k].su += int(b)
    g.resolve(a.shell)
    for spec in a.extra_edge:
        x, y = spec.split("=")
        xs, ys = g.by_name.get(x), g.by_name.get(y)
        if not xs or not ys:
            die("--extra-edge: %s or %s not found" % (x, y))
        for k in xs:
            g.edges[k].append((ys[0], False, "injected"))
    g.depth()

    engine = [k for k, f in g.fns.items()
              if not g.is_shell(f) and f.image != "lib"]
    top = max(engine, key=lambda k: g.memo.get(k, 0))
    print("stack_depth: --config %s%s, %d functions, %d objects"
          % (a.config, " --shell" if a.shell else "", len(g.fns), len(units)))
    print("\nThe engine's deepest chain: %d B" % g.memo[top])
    print(g.show(top))
    su_sum = sum(g.fns[x[0]].su for x in g.chain(top))
    print("  (-fstack-usage figures alone: %d B, the way FORMATS.md *Stack* "
          "summed them)" % su_sum)

    print("\nEach format's extractor, from its own entry:")
    ext = {}
    for k, f in g.fns.items():
        if re.match(r"unc_(\w+_extract|extract_segments)$", f.name) and not g.is_forward(f) \
                and f.unit and "ovl_shim" not in f.unit.src and k[0] != "dispatch":
            ext[f.name] = max(ext.get(f.name, (0, None)), (g.memo[k], k))
    for name, (d, k) in sorted(ext.items(), key=lambda x: -x[1][0])[:a.top]:
        ch = g.chain(k)
        print("  %-28s %5d B  %s" % (name, d, " > ".join(
            g.fns[x[0]].name for x in ch[1:5]) + (" ..." if len(ch) > 5 else "")))

    print("\nLargest single frames:")
    seen = set()
    for k in sorted(engine, key=lambda k: -g.fns[k].frame()):
        f = g.fns[k]
        if (f.name, f.su) in seen or k[0] in ("clone", "dispatch"):
            continue
        seen.add((f.name, f.su))
        print("  %-40s %5d B  %s" % (g.label(k), f.frame(), g.file_of(f)))
        if len(seen) >= a.top:
            break
    if a.shell:
        shell = [k for k, f in g.fns.items() if g.is_shell(f)]
        for name in ("RunExtract", "ExtractOne", "main"):
            ks = [k for k in shell if g.fns[k].name.split(".")[0] == name]
            for k in ks:
                print("\nFrom the shell's %s: %d B" % (g.fns[k].name,
                                                       g.memo[k]))
                print(g.show(k))
        big = [k for k in shell if g.fns[k].frame() >= 256]
        print("\nShell frames of 256 B or more:")
        for k in sorted(big, key=lambda k: -g.fns[k].frame()):
            print("  %-40s %5d B" % (g.label(k), g.fns[k].frame()))
    dyn = [g.label(k) for k, f in g.fns.items()
           if "dynamic" in f.kind and "bounded" not in f.kind]
    if dyn:
        print("\nWARNING: unbounded (alloca/VLA) frames: %s" % ", ".join(dyn))
    if g.unresolved:
        print("\nCalls to code not built here (charged nothing): %s"
              % ", ".join(sorted(g.unresolved)))
    if g.notes:
        print("\nIndirect calls not followed:")
        for n in sorted(g.notes):
            print("  " + n)
    if a.limit and g.memo[top] > a.limit:
        print("\nstack_depth: FAILED — %d B exceeds --limit %d"
              % (g.memo[top], a.limit))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
