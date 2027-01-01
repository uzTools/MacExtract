#!/bin/sh
# fetch_references.sh — repopulate the read-only reference/ directory.
# reference/ is never committed; this script documents its provenance.
set -e
cd "$(dirname "$0")/.."
mkdir -p reference/notes

[ -d reference/XADMaster ] || \
    git clone --depth 1 https://github.com/MacPaw/XADMaster reference/XADMaster

# libxad (Dirk Stöcker, 1998-2005, LGPL-2.1-or-later) — the Amiga
# library XADMaster takes its older formats from. Four of this engine's
# carriers are libxad's code as XADMaster carries it unchanged
# (clients/StuffIt.c's SIT_14 and SIT_mw, clients/LhA.c's -lh2-/-lh3-
# coders, clients/DiskDoubler.c's DDAR records), and cite it. The
# SourceForge project no longer serves its files; this mirror is its
# CVS tree in one commit, byte-identical in clients/StuffIt.c to the
# two other mirrors checked 2026-11-06.
if [ ! -d reference/libxad ]; then
    git clone https://github.com/ashang/libxad reference/libxad
    git -C reference/libxad checkout -q dbe67a865207e49cd917ad9170a11b9eaa83998a
fi

# btoa 5.2.1 (Paul Rutter, Joe Orost & Stefan Parmark, 1996) — the only
# implementation of the format there is, and the one `atob.c` this
# project's src/fmt_btoa.c is transcribed from. Debian carried it in
# non-free until woody; archive.debian.org still has the tarball.
if [ ! -d reference/btoa ]; then
    mkdir -p reference/btoa
    curl -sL -o /tmp/btoa.tar.gz \
        "http://archive.debian.org/debian/pool/non-free/b/btoa/btoa_5.2.1.orig.tar.gz"
    tar xzf /tmp/btoa.tar.gz -C reference/btoa --strip-components=1
    rm -f /tmp/btoa.tar.gz
fi

# LHa for UNIX 1.14i (Yoshizaki/Oki/Watazaki/Okamoto) — the ORIGINAL
# LHA implementation, and the only encoder for the format this project
# can reach. Debian carried it in non-free until sarge.
if [ ! -d reference/lha ]; then
    mkdir -p reference/lha
    curl -sL -o /tmp/lha.tar.gz \
        "http://archive.debian.org/debian/pool/non-free/l/lha/lha_1.14i.orig.tar.gz"
    tar xzf /tmp/lha.tar.gz -C reference/lha --strip-components=1
    rm -f /tmp/lha.tar.gz
fi

# lhasa 0.4.0 (Simon Howard) — an INDEPENDENT reading of LZH/LHA, and
# more importantly ~160 test archives written by fourteen different LHA
# implementations, MacLHA 2.24 among them. Those specimens are what
# moved LZH from detect-only into scope (DECISIONS.md 2026-08-23);
# seven of them are fixtures (fixtures/SOURCES.md) and the rest are
# swept by tests/harness/run_lzh.py.
if [ ! -d reference/lhasa ]; then
    mkdir -p reference/lhasa
    curl -sL -o /tmp/lhasa.tar.xz \
        "http://deb.debian.org/debian/pool/main/l/lhasa/lhasa_0.4.0.orig.tar.xz"
    tar xJf /tmp/lhasa.tar.xz -C reference/lhasa --strip-components=1
    rm -f /tmp/lhasa.tar.xz
fi

# deark (Jason Summers) — the SECOND implementation of ARC/PAK method
# 0x0b (Distilled), independent of XADMaster and the only one that gets
# it right: its window starts full of spaces, XADMaster's starts at zero
# (DECISIONS.md). Also the reading src/fmt_arc.c follows for that method.
[ -d reference/deark ] || \
    git clone --depth 1 https://github.com/jsummers/deark reference/deark

# mpack/munpack 1.6 (John G. Myers, Carnegie Mellon University) — the
# reference for MIME (src/fmt_mime.c) and, built by tools/build_mpack.sh,
# the second implementation that suite grades against. Its tree carries
# the MACINTOSH port as well (macfile.c, macos.c, README.mac), which is
# where multipart/appledouble came from in the first place: the CMU
# licence is permissive, so unlike btoa this one may be transcribed.
# ftp.andrew.cmu.edu is long gone; Debian still ships the same tarball.
if [ ! -d reference/mpack ]; then
    mkdir -p reference/mpack
    curl -sL -o /tmp/mpack.tar.gz \
        "http://deb.debian.org/debian/pool/main/m/mpack/mpack_1.6.orig.tar.gz"
    tar xzf /tmp/mpack.tar.gz -C reference/mpack --strip-components=1
    rm -f /tmp/mpack.tar.gz
fi

# ARC 5.21q (SEA's ARC 5.21, Thom Henderson; the UNIX port Howard Chu
# keeps; GPL since 2003, LICENSE) — the source of the `arc` that
# tools/get_arc.sh installs. Read for ARC's garble only: arccode.c's
# setcode() and codebuf(), which arcpack.c and arcunp.c apply to the
# packed bytes, and arc.c's upper(arg[1]) before `g` takes the password
# (docs/formats/arc-container-and-coders.md, *The garble*). Facts only;
# no code of it is in this project.
if [ ! -d reference/arc ]; then
    mkdir -p reference/arc
    curl -sL -o /tmp/arc.tar.gz \
        "http://deb.debian.org/debian/pool/main/a/arc/arc_5.21q.orig.tar.gz"
    tar xzf /tmp/arc.tar.gz -C reference/arc --strip-components=1
    rm -f /tmp/arc.tar.gz
fi

if [ ! -d reference/macutils ]; then
    mkdir -p reference/macutils
    curl -sL -o /tmp/macutils.tar.gz \
        "http://deb.debian.org/debian/pool/main/m/macutils/macutils_2.0b3.orig.tar.gz"
    tar xzf /tmp/macutils.tar.gz -C reference/macutils --strip-components=1
    rm /tmp/macutils.tar.gz
fi

# SUMacC (Bill Croft, SUMEX, Stanford; June 1986 here) — the format
# macutils' hexbin calls "dl" came from it: cmd/tohex.c is the WRITER of
# `.dl`, cmd/fromhex.c its own UNIX reader, etc/fromhex.c and fromhex.p
# its Macintosh readers, etc/download.doc the description. Its sum is
# compared on 32 bits there, not on hexbin's 16 (DECISIONS.md 2026-10-25,
# *the writer that was in 4.3BSD*). tests/harness/run_hecx.py builds tohex and
# fromhex from here and grades against both. 4.3BSD's contributed
# software carries it as sumacc.tar.Z inside new.tar.gz; TUHS has the set.
if [ ! -d reference/sumacc ]; then
    mkdir -p reference/sumacc
    curl -sL -o /tmp/43new.tar.gz \
        "https://www.tuhs.org/Archive/Distributions/UCB/4BSD/4.3BSD/new.tar.gz"
    tar xzf /tmp/43new.tar.gz -O sumacc.tar.Z | uncompress -c | \
        tar xf - -C reference/sumacc --strip-components=1
    rm -f /tmp/43new.tar.gz
fi

# MAR (Hampa Hug, 2011-2021) — the format's author's two implementations:
# mac-utils, whose `mar` is the Unix reader and writer, and mar 0.2.0's own
# Macintosh source, published as a StuffIt archive and unpacked with `unar`.
# Both GPL-2.0-only, so READ for the format's facts and neither transcribed
# nor run (NOTICE); src/fmt_mar.c says which file gave which fact.
if [ ! -d reference/mar ]; then
    mkdir -p reference/mar/mac-utils
    curl -sL -o /tmp/mac-utils.tar.gz \
        "http://www.hampa.ch/pub/pce/misc/mac-utils-20210820-08c01f11.tar.gz"
    tar xzf /tmp/mac-utils.tar.gz -C reference/mar/mac-utils --strip-components=1
    rm -f /tmp/mac-utils.tar.gz
    curl -sL -o reference/mar/mar-0.2.0-src.sit \
        "http://www.hampa.ch/pub/pce/misc/mar-0.2.0-src.sit"
    unar -q -o reference/mar reference/mar/mar-0.2.0-src.sit >/dev/null
fi

# LZ4's frame and block formats (Yann Collet), and xxHash-32's, which the
# frame's checksums are: the published specifications src/fmt_lz4.c is
# written from. mar 0.2.0 reads a MAR inside an LZ4 frame. Their notices
# permit copying for any purpose.
for f in lz4_Frame_format lz4_Block_format; do
    [ -f reference/notes/$f.md ] || curl -sSfL -o reference/notes/$f.md \
        "https://raw.githubusercontent.com/lz4/lz4/v1.10.0/doc/$f.md"
done
[ -f reference/notes/xxhash_spec.md ] || curl -sSfL \
    -o reference/notes/xxhash_spec.md \
    "https://raw.githubusercontent.com/Cyan4973/xxHash/v0.8.2/doc/xxhash_spec.md"

# HFS Plus, Apple's Technical Note TN1150: the volume header, the B-trees,
# the catalog's file record and the HFS wrapper's embedding, which
# tools/hfsplus.py reads both forks of a file on the Mac OS 9 image by.
# Kept as text; the page's markup is not.
if [ ! -f reference/notes/tn1150_hfsplus.txt ]; then
    curl -sSfL -o /tmp/tn1150.html \
        "https://developer.apple.com/library/archive/technotes/tn/tn1150.html"
    python3 - <<'PY'
import re, html
t = open('/tmp/tn1150.html', encoding='utf-8', errors='replace').read()
t = re.sub(r'(?is)<(script|style).*?</\1>', '', t)
t = re.sub(r'(?i)<br\s*/?>|</p>|</pre>|</h\d>|</li>|</tr>', '\n', t)
t = html.unescape(re.sub(r'<[^>]+>', '', t))
open('reference/notes/tn1150_hfsplus.txt', 'w').write(re.sub(r'\n{3,}', '\n\n', t))
PY
    rm -f /tmp/tn1150.html
fi

# Inside Macintosh: Text, the font family resource and its association
# table (Text-269 and Text-271): the FOND layout src/fmt_tome.c reads an
# iFND's association table by. Kept as text, as TN1150 is.
if [ ! -f reference/notes/im_text_fond.txt ]; then
    for n in 269 271; do
        curl -sSfL -o /tmp/imtext-$n.html \
            "https://developer.apple.com/library/archive/documentation/mac/Text/Text-$n.html"
    done
    python3 - <<'PY'
import re, html
out = []
for n in (269, 271):
    t = open('/tmp/imtext-%d.html' % n, encoding='latin-1').read()
    t = re.sub(r'(?is)<(script|style).*?</\1>', '', t)
    t = re.sub(r'(?i)<br\s*/?>|</p>|</pre>|</h\d>|</li>|</tr>', '\n', t)
    out.append(html.unescape(re.sub(r'<[^>]+>', '', t)))
open('reference/notes/im_text_fond.txt', 'w').write(
    re.sub(r'\n{3,}', '\n\n', '\n'.join(out)))
PY
    rm -f /tmp/imtext-269.html /tmp/imtext-271.html
fi

# The Apple Installer Tome, as danifunker/rusty-backup issue 109 documents
# it (v2 of its tome-support.zip, MIT): the write-up src/fmt_tome.c is
# written from. Only the document is kept; the zip's Rust and Python
# decoders are neither kept nor run here.
if [ ! -f reference/notes/installer_tome.md ]; then
    curl -sSfL -o /tmp/tome-support.zip \
        "https://github.com/user-attachments/files/34523224/tome-support.zip"
    echo "e3c12a31adf75748f6f1156ab25102ab69c4422e3dd34715496b50c1e5e64c74  /tmp/tome-support.zip" \
        | sha256sum -c --quiet \
        && unzip -p /tmp/tome-support.zip tome-support/docs/installer_tome.md \
            > reference/notes/installer_tome.md
    rm -f /tmp/tome-support.zip
fi

# NOT `cd reference/notes`, which is what these blocks used to open with.
# Every block BELOW them names its file from the repository root, so the
# cd made all of those write into reference/notes/reference/notes/ — a
# directory that does not exist, so `set -e` killed the script at the
# zstd fetch and the last six references never arrived on a tree that
# did not already have them. Found 2026-09-09 by running this script on
# a populated tree for the first time in a while; nothing had, because
# every block is guarded by the file it fetches.
for p in StuffIt Compact_Pro PackIt BinHex MacBinary ArcMac; do
    [ -f "reference/notes/$p.md" ] || \
        curl -sL "http://fileformats.archiveteam.org/wiki/$p?action=raw" \
             -o "reference/notes/$p.md"
done
# ArcMac's own specification: the "ArcMac File Structure" section of the
# ARCMAC.DOC that ships with every ArcMac distribution. It is the only place
# that states the byte order of the two fork lengths ("Intel 80xxx byte sex");
# macutils' arc.h gives the offsets and not the order. Text, CR line endings.
if [ ! -f reference/notes/ArcMac.DOC ]; then
    curl -sL "https://www.sac.sk/download/pack/macarc.zip" -o /tmp/macarc.zip
    # 1988 zip, PKWARE-imploded: python3's zipfile cannot read it, unzip can.
    unzip -p /tmp/macarc.zip ARCMAC.DOC | tr '\r' '\n' > reference/notes/ArcMac.DOC
    rm -f /tmp/macarc.zip
fi

# Matthew Russotto's Arsenic (StuffIt method 15) spec; russotto.net may be
# unreachable — fall back to the Wayback Machine and strip the HTML.
if [ ! -f reference/notes/arsenic_russotto.md ]; then
    curl -sL "https://web.archive.org/web/2023/http://www.russotto.net/arseniccomp.html" \
        -o /tmp/arsenic.html
    python3 -c "
import html, re
raw = open('/tmp/arsenic.html').read()
raw = re.sub(r'<script.*?</script>|<style.*?</style>|<!--.*?-->', '', raw, flags=re.S)
text = html.unescape(re.sub(r'<[^>]+>', '', raw))
open('reference/notes/arsenic_russotto.md', 'w').write(re.sub(r'\n{3,}', '\n\n', text))
"
fi

# The two sources for Compact Pro SEGMENTED archives, which nothing in
# reference/ describes: XADMaster reads the three fields involved and
# marks all three "meaning not entirely clear", and macunpack stores one
# of them unused. Neither documents the scheme, so both of these are
# needed before a parser is written (OPEN_ITEMS.md section 4).
#
#   cpt_specs_theunarchiver.md  The Unarchiver's own format wiki, off the
#       Google Code archive the project moved out of. It is the source
#       XADCompactProParser.m was written from, and the place the three
#       unclear fields are named as unclear.
#   cpt_users_guide.txt         Compact Pro User's Guide 1.52 (Bill
#       Goodman, 1998) — the AUTHOR's manual, and the only documentation
#       of what a segmented archive promises: at most 255 segments, names
#       chosen freely because "Compact Pro saves information inside the
#       files to determine their proper ordering", and the FINAL segment
#       is the one you open. https is unusable (the certificate is for
#       another host), so this is fetched over http.
[ -f reference/notes/cpt_specs_theunarchiver.md ] || \
    curl -sL -o reference/notes/cpt_specs_theunarchiver.md \
    "https://storage.googleapis.com/google-code-archive/v2/code.google.com/theunarchiver/wiki/CompactProSpecs.wiki"

# The two pages that page's LAST LINE links to, and which nothing here
# fetched until 2026-09-20 — so the project had a full description of
# Compact Pro's coders one hop away from a file in reference/notes and
# did not have it. Together they document the whole format; what they
# get wrong is written up in docs/formats/compact-pro.md, which is
# what src/fmt_cpt.c cites.
[ -f reference/notes/cpt_lzh_theunarchiver.md ] || \
    curl -sL -o reference/notes/cpt_lzh_theunarchiver.md \
    "https://storage.googleapis.com/google-code-archive/v2/code.google.com/theunarchiver/wiki/CompactProLzhAlgorithm.wiki"
[ -f reference/notes/rle8182_theunarchiver.md ] || \
    curl -sL -o reference/notes/rle8182_theunarchiver.md \
    "https://storage.googleapis.com/google-code-archive/v2/code.google.com/theunarchiver/wiki/Rle8182Algorithm.wiki"

# And the rest of that wiki, which turned out to describe most of the
# Macintosh formats this project had recorded as undocumented. Its
# index is a JSON file — 40 pages, listed at
# .../theunarchiver/wikis.json — and reading it on 2026-09-20 is what
# turned "no description exists" into a fetch for StuffIt method 13,
# DiskDoubler's AD and DD, and the rest below. These are FACTS pages,
# not code; what each one gets wrong is written up in docs/formats/
# where this project has held it against the corpus, and a row that
# has not been held against the corpus says so.
for page_name in \
    "StuffItAlgorithm13:sit13" \
    "StuffItAlgorithm3:sit3" \
    "StuffItSpecs:sit_specs" \
    "StuffItFormat:sit_format" \
    "StuffIt5Format:sit5_format" \
    "StuffItArsenicAlgorithm:sit_arsenic" \
    "StuffIt5Format:sit5_specs" \
    "DiskDoublerSpecs:dd_specs" \
    "DiskDoublerAdAlgorithm:dd_ad" \
    "DiskDoublerDdAlgorithm:dd_dd" \
    "DiskDoublerAlgorithm2:dd_method2" \
    "Rle90Algorithm:rle90" \
    "LzwAlgorithm:lzw" \
    "MacBinarySpecs:macbinary_specs" ; do
    page=${page_name%%:*}
    name=${page_name##*:}
    [ -f "reference/notes/${name}_theunarchiver.md" ] || \
        curl -sL -o "reference/notes/${name}_theunarchiver.md" \
        "https://storage.googleapis.com/google-code-archive/v2/code.google.com/theunarchiver/wiki/${page}.wiki"
done

if [ ! -f reference/notes/cpt_users_guide.txt ]; then
    curl -sL -o /tmp/cpt_guide.pdf \
        "http://www.applefool.com/se30/files/Compact%20Pro%20User's%20Guide.pdf"
    # No poppler here, and the PDF is plain Flate-compressed text: pull the
    # show-string operands out of each stream and decode them as MacRoman,
    # which is what a 1998 Macintosh authoring tool wrote them in.
    python3 -c "
import re, zlib
d = open('/tmp/cpt_guide.pdf', 'rb').read()
out = []
for m in re.finditer(rb'stream\r?\n', d):
    end = d.find(b'endstream', m.end())
    if end < 0:
        continue
    try:
        s = zlib.decompress(d[m.end():end])
    except Exception:
        continue
    for t in re.finditer(rb'\((?:\\\\.|[^()\\\\])*\)', s):
        b = t.group()[1:-1]
        b = re.sub(rb'\\\\([()\\\\])', rb'\1', b)
        b = re.sub(rb'\\\\([0-7]{1,3})',
                   lambda o: bytes([int(o.group(1), 8) & 0xFF]), b)
        out.append(b.decode('mac_roman'))
    out.append('\n')
open('reference/notes/cpt_users_guide.txt', 'w').write(re.sub(r'\n{3,}', '\n\n', ''.join(out)))
"
    rm -f /tmp/cpt_guide.pdf
fi

# zstd — RFC 8878, the Zstandard frame format: the frame magic
# (0xFD2FB528, little-endian) and the skippable-frame range
# 0x184D2A50..5F, sections 3.1.1/3.1.2. Nothing in src/ reads it since
# 2026-10-18; it is the source of the Zstandard specimens
# tools/run_foreign.py and tests/unit_formats.c require to be NOT
# recognised (DECISIONS.md 2026-10-18, *the formats it only named*).
[ -f reference/notes/zstd_rfc8878.txt ] || \
    curl -sL -o reference/notes/zstd_rfc8878.txt \
        "https://www.rfc-editor.org/rfc/rfc8878.txt"

# DEFLATE — RFC 1951. Section 3.2.2 is the definition of a canonical
# code-length Huffman code and the algorithm that assigns the codes, which
# is what src/unc_canon.inc's unc_canon_build_ext follows. Nothing here
# reads a deflate stream with it — zlib does that — it is the SPEC for a
# code shape five of the Macintosh formats happen to use.
[ -f reference/notes/rfc1951.txt ] || \
    curl -sL -o reference/notes/rfc1951.txt \
        "https://www.rfc-editor.org/rfc/rfc1951.txt"

# puff.c (Mark Adler, zlib licence) — the reference deflate decoder that
# ships in zlib's contrib/. construct() and decode() are the counts-and-
# offsets build and the length walk in src/unc_canon.inc, and construct()
# is also where "an incomplete code is legal, not an error" is written
# down as a contract rather than as a remark about one encoder.
[ -f reference/notes/puff.c ] || \
    curl -sL -o reference/notes/puff.c \
        "https://raw.githubusercontent.com/madler/zlib/v1.3.1/contrib/puff/puff.c"

# brotli — RFC 7932, kept for what it does NOT contain. Section 9.1 is the
# whole stream header: 1 to 7 bits of WBITS and nothing else. There is no
# magic number, no signature, no version byte, so a raw brotli stream
# cannot be identified from its contents by anything (OPEN_ITEMS.md,
# part 1). This file is the evidence for that.
[ -f reference/notes/brotli_rfc7932.txt ] || \
    curl -sL -o reference/notes/brotli_rfc7932.txt \
        "https://www.rfc-editor.org/rfc/rfc7932.txt"

# lrzip (Con Kolivas) — `write_magic` and `get_magic` in lrzip.c are the
# format's header: "LRZI", a major and a minor version byte, in a 24-byte
# MAGIC_LEN block. The source of the lrzip specimens the same two tests
# require to be NOT recognised, as zstd's above.
if [ ! -d reference/lrzip ]; then
    mkdir -p reference/lrzip
    curl -sL -o /tmp/lrzip.tar.gz \
        "http://deb.debian.org/debian/pool/main/l/lrzip/lrzip_0.660.orig.tar.gz"
    tar xzf /tmp/lrzip.tar.gz -C reference/lrzip --strip-components=1
    rm -f /tmp/lrzip.tar.gz
fi

# libNeoAppleArchive (Snoolie K, MIT) — the only open reading of Apple
# Archive there is, and not a reimplementation of Apple's closed
# libAppleArchive but a from-scratch one. `libNeoAppleArchive_internal.h`
# carries the magics (AAR_MAGIC/YAA_MAGIC and the pbz* set) and
# `neo_aa_header.c` the six-byte header prologue and the closed set of
# field subtypes that corroborate it. Nothing in src/ reads it since
# 2026-10-18: tools/build_neoaa.sh builds its WRITER, whose four shapes
# tools/run_foreign.py requires to be NOT recognised.
[ -d reference/libNeoAppleArchive ] || \
    git clone --depth 1 https://github.com/0xilis/libNeoAppleArchive \
        reference/libNeoAppleArchive


# The archiveteam wiki's Apple Archive page, kept for the two codec bytes
# libNeoAppleArchive names but does not yet write: lzma `pbzx` (70627A78)
# and lz4 `pbz4` (70627A34), two of tests/unit_formats.c's specimens. Its own docs/NeoAAArchiveGeneric.md says
# both belong to the format and are "not yet added", so the wiki is what
# supplies the bytes. https is refused by that host; http works.
[ -f reference/notes/Apple_Archive.md ] || \
    curl -sL "http://fileformats.archiveteam.org/wiki/Apple_Archive?action=raw" \
        -o reference/notes/Apple_Archive.md

# ------------------------------------------------------------------
# The container formats' own specifications.
#
# Everything below documents a CONTAINER — a header, an entry table, a
# directory — rather than a compression method, and every one of them is
# public. They were fetched on 2026-09-19 so that src/fmt_binhex.c,
# fmt_macbinary.c, fmt_applesingle.c, fmt_exo.c, fmt_zipseg.c and
# fmt_sitseg.c could cite the document a fact is written in instead of
# citing XADMaster's reading of it (DECISIONS.md 2026-09-19, *the facts
# that were somebody else's to state*). None of them is a licence
# obligation and none is linked into anything shipped.
# ------------------------------------------------------------------

# An HTML page reduced to its text. Three of the documents below survive
# only as web pages; the rest are plain text and are taken as they are.
html_to_text() {
    python3 -c "
import html, re, sys
s = open(sys.argv[1], encoding='utf-8', errors='replace').read()
s = re.sub(r'(?is)<(script|style).*?</\1>', '', s)
s = re.sub(r'(?is)<br\s*/?>|</(p|div|tr|h[1-6]|pre|li)>', '\n', s)
s = re.sub(r'(?is)<[^>]+>', ' ', s)
s = html.unescape(s)
s = re.sub(r'[ \t]+', ' ', s)
s = re.sub(r'\n[ \t]+', '\n', s)
s = re.sub(r'\n{3,}', '\n\n', s)
open(sys.argv[2], 'w').write(s)
" "$1" "$2"
}

# Apple Backup: Doug Brown's description of the format (2013), the source of
# every offset src/fmt_abk.c reads, as text; and the two readers written from
# it that tests/harness/run_abk.py grades the engine against, RUN ONLY INSIDE
# tools/sandbox.py's box, never as they stand: Sidney S.M.'s unbak.py (a gist,
# no licence stated) and Em Adespoton's Kaitai Struct description with the
# Python parser compiled from it (MIT), plus the Kaitai runtime it imports
# (kaitaistruct 0.10, MIT, one file out of PyPI's wheel). siddhartha77's Apple
# Backup Extractor (no licence stated) is read for its facts, not run.
# Pinned to commits; none of it is linked into anything shipped.
if [ ! -f reference/applebackup/kaitaistruct.py ]; then
    mkdir -p reference/applebackup
    AB=reference/applebackup
    curl -sSfL -o $AB/downtowndougbrown-2013.html \
        "https://www.downtowndougbrown.com/2013/06/legacy-apple-backup-file-format-on-floppy-disks/"
    html_to_text $AB/downtowndougbrown-2013.html $AB/downtowndougbrown-2013.txt
    rm -f $AB/downtowndougbrown-2013.html
    curl -sSfL -o $AB/gist-unbak.py \
        "https://gist.githubusercontent.com/s4y/725955949a4cefe01fb253b1ec1d6c6c/raw/6c886685e0d25bdd25c287b667569349f7cc0b50/unbak.py"
    K=https://raw.githubusercontent.com/adespoton/kaitai-applebackup/37c7fa8503f1e6b8ac87d9d5e7068e836fa04daf
    curl -sSfL -o $AB/kaitai-applebackup.ksy "$K/applebackup.ksy"
    curl -sSfL -o $AB/kaitai-apple_backup.py "$K/python/apple_backup.py"
    curl -sSfL -o $AB/kaitai-LICENSE "$K/LICENSE"
    S=https://raw.githubusercontent.com/siddhartha77/apple-backup-extractor/master
    for f in AppleBackupSpec.c AppleBackupSpec.h README.md; do
        curl -sSfL -o "$AB/abe-$f" "$S/$f"
    done
    curl -sSfL -o /tmp/kaitaistruct.whl \
        "https://files.pythonhosted.org/packages/4e/bf/88ad23efc08708bda9a2647169828e3553bb2093a473801db61f75356395/kaitaistruct-0.10-py2.py3-none-any.whl"
    python3 -c "import zipfile,sys; z=zipfile.ZipFile(sys.argv[1]); open(sys.argv[2],'wb').write(z.read('kaitaistruct.py'))" \
        /tmp/kaitaistruct.whl $AB/kaitaistruct.py
    rm -f /tmp/kaitaistruct.whl
fi


# BinHex 4.0 — RFC 1741 for the MIME type and its Appendix A, and Peter
# N Lewis's "BinHex 4.0 Definition" (Aug 1991) for everything Appendix A
# leaves vague. BOTH are needed and the reason is worth knowing: the
# RFC's rendering of the 64-character alphabet contains a stray space
# and is 65 characters long, so the RFC alone cannot say what the
# alphabet is. Lewis's document has it right, and is also the only one
# that states the CRC (0x1021, initial register zero) and the rule that
# a run count of zero means a literal 0x90.
[ -f reference/notes/rfc1741.txt ] || \
    curl -sL -o reference/notes/rfc1741.txt \
        "https://www.rfc-editor.org/rfc/rfc1741.txt"
[ -f reference/notes/binhex40_lewis.txt ] || \
    curl -sL -o reference/notes/binhex40_lewis.txt \
        "http://files.stairways.com/other/binhex-40-specs-info.txt"

# MacBinary II (the 7/24/87 revision) and MacBinary III (December 1996).
# Between them they give the whole 128-byte header, the 128-byte fork
# padding, the CRC over bytes 0..123, the 'mBIN' signature at 102, and —
# this is the part nothing else writes down — the ORDER a reader is
# meant to decide the version in, along with the stricter tests that
# distinguish a MacBinary I header from noise. MacBinary III survives
# only as an archived web page.
[ -f reference/notes/macbinary_ii.txt ] || \
    curl -sL -o reference/notes/macbinary_ii.txt \
        "http://files.stairways.com/other/macbinaryii-standard-info.txt"
if [ ! -f reference/notes/macbinary_iii.txt ]; then
    curl -sL -o /tmp/mb3.html \
        "https://web.archive.org/web/20050305044255/http://www.lazerware.com:80/formats/macbinary/macbinary_iii.html"
    html_to_text /tmp/mb3.html reference/notes/macbinary_iii.txt
    rm -f /tmp/mb3.html
fi

# AppleSingle / AppleDouble — RFC 1740, appendices A and B. The magic
# numbers, the version, the 16 filler bytes, the entry count and the
# (id, offset, length) descriptors, the predefined entry ids, and the
# 2000-01-01 GMT epoch that entry 8's dates are counted from.
[ -f reference/notes/rfc1740.txt ] || \
    curl -sL -o reference/notes/rfc1740.txt \
        "https://www.rfc-editor.org/rfc/rfc1740.txt"

# gzip — RFC 1952, for the header src/fmt_exo.c walks.
[ -f reference/notes/rfc1952.txt ] || \
    curl -sL -o reference/notes/rfc1952.txt \
        "https://www.rfc-editor.org/rfc/rfc1952.txt"

# zip — PKWARE's APPNOTE.TXT 6.3.10, the format's own specification.
# Sections this engine reads: 4.3.12 and 4.3.16 (central directory and
# end-of-central-directory records), 4.3.14 and 4.3.15 (the Zip64
# records and their signatures), 4.4.4 (the general purpose bit flag),
# 4.5.3 (the Zip64 extra field, whose fields appear only for the
# central-directory values that carry the escape, in a fixed order),
# APPENDIX E (method 99 and the 0x9901 extra field), and section 8
# (splitting and spanning, including the 0x08074b50 marker at the front
# of a first segment).
[ -f reference/notes/zip_appnote.txt ] || \
    curl -sL -o reference/notes/zip_appnote.txt \
        "https://pkware.cachefly.net/webdocs/casestudies/APPNOTE.TXT"

# Info-ZIP's own extra-field catalogue, which is where the MACINTOSH
# extra fields are specified: APPNOTE.TXT lists 0x334d in its header-id
# table and gives no layout for it, while this document carries the
# whole of Dirk Haase's 'Mac3' field, central and local, and the five
# flag bits. Shipped in the zip source distribution as
# proginfo/extrafld.txt.
[ -f reference/notes/zip_extrafld_infozip.txt ] || \
    curl -sL -o reference/notes/zip_extrafld_infozip.txt \
        "https://raw.githubusercontent.com/LuaDist/zip/master/proginfo/extrafld.txt"

# 7-Zip's reader of zip's strong encryption (LGPL): read for what APPNOTE.TXT
# 7.2 leaves out, never copied (src/unc_crypt_ses.c).
[ -f reference/notes/7zip_ZipStrong.cpp ] || \
    curl -sL -o reference/notes/7zip_ZipStrong.cpp \
        "https://raw.githubusercontent.com/ip7z/7zip/main/CPP/7zip/Crypto/ZipStrong.cpp"

# GNU sharutils 4.15.2 (GPL), Debian's build, unpacked and not installed:
# tests/harness/run_shar.py runs its `shar` in the sandbox as a writer.
if [ ! -d "$HOME/.cache/macextract/sharutils-deb/bin" ] && command -v dpkg >/dev/null; then
    d=$(mktemp -d)
    (cd "$d" && apt-get download sharutils >/dev/null 2>&1 && dpkg -x sharutils_*.deb x &&
        mkdir -p "$HOME/.cache/macextract/sharutils-deb" &&
        cp -r x/usr/bin "$HOME/.cache/macextract/sharutils-deb/bin") ||
        echo "fetch_references: no sharutils package; run_shar.py does without"
    rm -rf "$d"
fi

# ship 1.1 (Mark Adler, November 1991; "Not copyrighted"), as Info-ZIP's
# UnZip 4.2 carried it: the one description of the format src/fmt_ship.c
# reads, and tests/harness/run_ship.py's encoder and decoder.
if [ ! -f reference/ship/ship.c ]; then
    mkdir -p reference/ship
    curl -sL -o reference/ship/ship.c \
        "https://discmaster.textfiles.com/file/1185/MEGACD_ROM2.cdr/utility/archive/unzip42.zip/ship.c"
    echo "17eb919595be6fa762a6ccf50fd76a39e8234ddf896c6236745cae27e473accd  reference/ship/ship.c" |
        sha256sum -c --quiet || rm -f reference/ship/ship.c
fi

# WinZip's AES specification, which APPENDIX E of APPNOTE.TXT names as
# the published layout of the 0x9901 extra field: the vendor version,
# the two-character vendor ID "AE", the strength byte (1, 2, 3 for 128,
# 192, 256 bits) and the real compression method behind method 99.
if [ ! -f reference/notes/winzip_aes.txt ]; then
    curl -sL -o /tmp/winzip_aes.html "https://www.winzip.com/en/support/aes-encryption/"
    html_to_text /tmp/winzip_aes.html reference/notes/winzip_aes.txt
    rm -f /tmp/winzip_aes.html
fi

# FIPS 46-3, the Data Encryption Standard as reaffirmed 1999-10-25 — the
# standard itself, and the source of every standard-DES table in
# src/crypt_tables.h since 2026-09-23: IP and IP^-1, PC-1, PC-2, the
# shift schedule, the eight selection functions of Appendix 1, and P.
# tools/gen_crypt_tables.py reads them out of the PDF's own text streams;
# it needs no PDF tool, only zlib. A PDF and not a text file because NIST
# publishes no text of it, and this machine has no extractor to convert
# one at fetch time.
[ -f reference/notes/fips46-3.pdf ] || \
    curl -sL -o reference/notes/fips46-3.pdf \
        "https://csrc.nist.gov/files/pubs/fips/46-3/final/docs/fips46-3.pdf"

# FIPS 197, the Advanced Encryption Standard (26 November 2001) — the
# document src/unc_crypt.c's AES cites since 2026-09-26, in place of
# Gladman's Crypto/aeskey.c and aescrypt.c, which state the same
# algorithm in a shape this engine's does not share. Section 5.2 and
# its Fig. 11 are the key expansion, 5.1 the round, 4.2.1 the xtime
# doubling that both Rcon and MixColumns are built from, 5.1.1 the S
# box tools/gen_crypt_tables.py constructs, and appendix C the
# known-answer vectors tools/synth_crypt.py asserts at import. Same
# host and same shape as FIPS 46-3 above, answered 2026-09-26; it is a
# PDF for the same reason, and its text streams are Flate too.
[ -f reference/notes/fips197.pdf ] || \
    curl -sL -o reference/notes/fips197.pdf \
        "https://csrc.nist.gov/files/pubs/fips/197/final/docs/fips-197.pdf"

# RFC 1321, the MD5 Message-Digest Algorithm — and since 2026-09-23 the
# source of MD5's three tables in src/crypt_tables.h: the per-step
# message-word index, rotation and constant, read out of the 64 round
# calls of the RFC's own reference implementation, with section 3.4's
# definition of the constants (the integer part of 4294967296*abs(sin(i)))
# asserted to reproduce the literals beside them.
[ -f reference/notes/rfc1321.txt ] || \
    curl -sL -o reference/notes/rfc1321.txt \
        "https://www.rfc-editor.org/rfc/rfc1321.txt"

# The other three primitives' own documents, cited by src/unc_crypt.c
# since 2026-09-23 in place of XADMaster's implementations of them:
# RFC 3174 for SHA-1 (sections 5 and 6.1 give the K constants, the five
# initial words and the round), RFC 2104 for HMAC's 0x36/0x5C pads over a
# 64-byte block, and RFC 2898 section 5.2 for PBKDF2.
for _rfc in 3174 2104 2898; do
    [ -f "reference/notes/rfc$_rfc.txt" ] || \
        curl -sL -o "reference/notes/rfc$_rfc.txt" \
            "https://www.rfc-editor.org/rfc/rfc$_rfc.txt"
done

# RC4's key schedule and stream, as draft-kaukonen-cipher-arcfour-03
# ("Arcfour", July 1999) states them. Its S2 array is the key repeated to
# 256 bytes, which is what src/unc_crypt.c's i % keylen indexing does.
[ -f reference/notes/arcfour_draft.txt ] || \
    curl -sL -o reference/notes/arcfour_draft.txt \
        "https://www.ietf.org/archive/id/draft-kaukonen-cipher-arcfour-03.txt"

# ustar — POSIX.1-2017 (The Open Group Base Specifications Issue 7), the
# pax utility page, whose "ustar Interchange Format" section carries the
# 512-octet header block table src/fmt_exo.c reads, the two zero records
# that end an archive, and the typeflag values.
if [ ! -f reference/notes/posix_ustar.txt ]; then
    curl -sL -o /tmp/pax.html \
        "https://pubs.opengroup.org/onlinepubs/9699919799/utilities/pax.html"
    html_to_text /tmp/pax.html reference/notes/posix_ustar.txt
    rm -f /tmp/pax.html
fi

# PackIt — R. Scott McGinnis's unPACKIT 1.0 manual (1986, freeware), whose
# appendices B and C are the only published description of the format this
# project has found: the four subfile type words, the 94-byte entry header
# field by field, and the note that a compressed entry codes that header
# into the same stream as its forks. `reference/notes/PackIt.md` names it,
# and that page had been here since the first fetch. Text, CR line endings.
if [ ! -f reference/notes/packit_unpackit.txt ]; then
    curl -sL -o /tmp/unpakit.zip \
        "http://cd.textfiles.com/simtel/simtel9510/disk1/DISC1/MAC/UNPAKIT.ZIP"
    unzip -p /tmp/unpakit.zip UNPACKIT.DOC | tr -d '\r' \
        > reference/notes/packit_unpackit.txt
    rm -f /tmp/unpakit.zip
fi

echo "references ready"

# ITU-T T.81 (1992), the JPEG standard, from the W3C's mirror — the
# published half of what `src/sit_ccube.c` decodes. The StuffIt 2.0
# `JPEG Lossy` Optimizer stores C-Cube's JPEG inside a TIFF, and its
# ENTROPY layer is T.81's: Annex F's procedure for turning BITS and
# HUFFVAL into MINCODE/MAXCODE/VALPTR (F.2.2.3, Figures F.15-F.16), the
# category-coded DC difference and AC run/size pairs, FF 00 stuffing
# (F.1.2.3) and the zig-zag order of Figure A.6. What is NOT in here is
# the part that had to be disassembled: C-Cube's own IDCT, its 3-MCU
# restart segments that do not reset the DC predictor, its padded tile
# rows, and the TIFF private tags 33604/33606/33607/33608 (FORMATS.md,
# *What an Optimizer did to the fork*).
[ -f reference/notes/itu-t81.pdf ] || \
    curl -sL -o reference/notes/itu-t81.pdf \
        "https://www.w3.org/Graphics/JPEG/itu-t81.pdf"

# The two writers of the AppleDouble sidecars Mac OS X leaves in archives
# (src/unc_sidecar.c). Apple's copyfile is what packs a file's Finder info,
# extended attributes and resource fork into `._name` — `copyfile_pack`,
# the header struct and its two entries — for the Finder's Compress and for
# bsdtar alike. libarchive 3.7.4 (the version installed here, which
# tools/run_meta.py drives through ctypes as the second oracle) is bsdtar:
# its pax writer puts `._name` before `name`, and its zip reader pairs
# `__MACOSX/` sidecars by name. Pinned, so the citations stay put.
# CoreFoundation's binary property list, CF-1153.18 (the tag's commit), for
# the one object the Spotlight comment is: CFBinaryPList.c's top-level
# checks and its ASCII and UTF-16 string cases, and ForFoundationOnly.h for
# the trailer's struct and the marker values.
for _f in copyfile.c:apple-oss-distributions/copyfile/9f91eb6ced021952278816cdc76ad68da8631ccb/copyfile.c \
          libarchive_write_set_format_pax.c:libarchive/libarchive/v3.7.4/libarchive/archive_write_set_format_pax.c \
          libarchive_read_support_format_zip.c:libarchive/libarchive/v3.7.4/libarchive/archive_read_support_format_zip.c \
          libarchive_read_support_format_tar.c:libarchive/libarchive/v3.7.4/libarchive/archive_read_support_format_tar.c \
          CFBinaryPList.c:apple-oss-distributions/CF/dc54c6bb1c1e5e0b9486c1d26dd5bef110b20bf3/CFBinaryPList.c \
          CF_ForFoundationOnly.h:apple-oss-distributions/CF/dc54c6bb1c1e5e0b9486c1d26dd5bef110b20bf3/ForFoundationOnly.h; do
    [ -f "reference/notes/${_f%%:*}" ] || \
        curl -sfL -o "reference/notes/${_f%%:*}" \
            "https://raw.githubusercontent.com/${_f#*:}"
done

# DiskDoubler's methods 2/5 and 7 (src/fmt_dd.c, since 2026-11-09). Stac
# LZS is ANSI X3.241-1994; RFC 1974 section 2.5.5 repeats its token grammar
# (literal, the two offset forms, the length code, the end marker). The
# splay-tree code is Douglas W. Jones's (CACM 31(8), 1988); minunsplay.c
# is his decoder, initsplay and uncompress being the tree, the path and the
# semi-splay, "may be used or copied for any purpose". What DiskDoubler
# adds to both is docs/formats/diskdoubler-splay-stac.md.
[ -f reference/notes/rfc1974.txt ] || \
    curl -sL -o reference/notes/rfc1974.txt \
        "https://www.rfc-editor.org/rfc/rfc1974.txt"
[ -f reference/notes/splay_jones_minunsplay.c ] || \
    curl -sL -o reference/notes/splay_jones_minunsplay.c \
        "https://homepage.cs.uiowa.edu/~dwjones/compress/minunsplay.c"

# BinHex before Lempereur's (src/fmt_hecx.c, davis_walk; docs/formats/
# binhex2.md, *William Davis's BinHex 1.0.0*): William B. Davis's MS-BASIC
# BinHex 1.0.0 of 16 April 1984, as Joel M. Heller posted it to INFO-MAC
# that June, in Tim Mann's copy (the same program, upper-cased, is
# Mac-Source July 1994's Basic/source/BINHEX.BAS); and Yves Lempereur's
# account to Tim Mann (1997) of BinHex 1.0 and 2.0 keeping BinHex 3.0's
# format.
[ -f reference/notes/binhex_davis_1984.txt ] || \
    curl -sSfL -o reference/notes/binhex_davis_1984.txt \
        "http://www.tim-mann.org/binhex/mac-1984"
[ -f reference/notes/binhex_lempereur_1997.txt ] || \
    curl -sSfL -o reference/notes/binhex_lempereur_1997.txt \
        "http://www.tim-mann.org/trs80/yves.txt"

# ... and Davis's BinHex 3.0.0 (December 1984; src/fmt_hecx.c, the '#' line
# of the type and creator and a "***DATA FORK" after it; docs/formats/
# binhex2.md, *William Davis's BinHex 3.0.0*): the same MS-BASIC program as
# Thomas Newton posted it to comp.sources.unix on 10 December
# 1984, "BinHex3.Bas", with Bob VanBurkleo's modifications (the page as served:
# the
# listing is its <pre>, `<` and `&` as entities).
[ -f reference/notes/binhex_davis_3.0.0_1984.txt ] || \
    curl -sSfL -o reference/notes/binhex_davis_3.0.0_1984.txt \
        "https://www.tuhs.org/Usenet/comp.sources.unix/1984-December/004968.html"

# yEnc (src/fmt_yenc.c): Jürgen Helbing's draft 1.3 (2002, public domain),
# and yEnc TZ 1.13's source (David Phillip Oster, Tony Nelson, 2004), the
# decoder a classic Mac had, from its author's site as the Wayback Machine
# kept it on 2005-11-09. Its YEncDecode.c is GPL: read for how it reads a
# file, never transcribed (fmt_yenc.c, NOTICE).
[ -f reference/notes/yenc_draft_1.3.txt ] || \
    curl -sSfL -o reference/notes/yenc_draft_1.3.txt \
        "http://www.yenc.org/yenc-draft.1.3.txt"
if [ ! -d reference/yenctz ]; then
    mkdir -p reference/yenctz
    curl -sSfL -o reference/yenctz/yenctzsrc.sit.hqx \
        "http://web.archive.org/web/20051109052312id_/http://www.turbozen.com:80/mac/yenc/yenctzsrc.sit.hqx"
    unar -q -o reference/yenctz reference/yenctz/yenctzsrc.sit.hqx >/dev/null
fi

# ShrinkIt / NuFX (src/fmt_nufx.c, fmt_nufx_bz2.c). NufxLib and NuLib2 3.1.0
# (Andy McFadden, BSD): the reference reader, built in tools/sandbox.py's
# box by tests/harness/shrinkit_build.sh; CiderPress II 1.2.0 (Apache-2.0):
# the three files its ProDOS-to-HFS type rule and NuFX option list are
# read from; bzip2 1.0.8 (Julian Seward, BSD-style): the decoder's source.
if [ ! -d reference/nulib2 ]; then
    mkdir -p reference/nulib2
    curl -sSfL "https://codeload.github.com/fadden/nulib2/tar.gz/refs/tags/v3.1.0" \
        | tar xz -C reference/nulib2 --strip-components=1
fi
if [ ! -d reference/ciderpress2 ]; then
    mkdir -p reference/ciderpress2
    for f in DiskArc/FileAttribs.cs DiskArc/Arc/NuFX_FileEntry.cs AppCommon/FileTypes.cs; do
        curl -sSfL -o "reference/ciderpress2/$(basename "$f")" \
            "https://raw.githubusercontent.com/fadden/CiderPress2/v1.2.0/$f"
    done
    # The thread kinds, comments among them (src/fmt_nufx.c).
    curl -sSfL -o reference/ciderpress2/NuFX-notes.md \
        "https://raw.githubusercontent.com/fadden/CiderPress2/v1.2.0/DiskArc/Arc/NuFX-notes.md"
fi
if [ ! -d reference/bzip2 ]; then
    mkdir -p reference/bzip2
    curl -sSfL "https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz" \
        | tar xz -C reference/bzip2 --strip-components=1
fi
