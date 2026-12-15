#!/bin/sh
# make_dist.sh — assemble the "bootstrap" distribution for getting MacExtract
# onto a classic Mac that has no unarchiver yet (chicken-and-egg: you can't
# ship the tool as a .sit if you need the tool to open a .sit).
#
# Produces, under dist/:
#   MacExtract.bin  — the application as UNCOMPRESSED MacBinary. Drop it on any
#                    Mac with a MacBinary-aware transfer (ImportFl, most terminal
#                    programs, or a network mount); no unarchiver required.
#   MacExtract.sit  — the 800K floppy's MacExtract, Read Me and helpers
#                    folder in a "MacExtract" folder with its own icon, as a
#                    classic StuffIt archive StuffIt Expander opens
#                    (tools/make_sit.py; DECISIONS.md 2026-12-06, *the
#                    MacExtract folder as a StuffIt archive*).
#   MacExtract-800K.img — an 800K HFS floppy image holding the application,
#                    the helpers folder and a TeachText "Read Me" written
#                    for the floppy (docs/floppy-read-me.txt). Write it to
#                    a real 800K floppy, or mount it in Mini vMac /
#                    Basilisk / SheepShaver.
#   MacExtract-1440K.img — the same volume at 1.44 MB, for a USB floppy drive,
#                    which writes MFM only and so cannot make an 800K GCR disk;
#                    a SuperDrive Mac mounts it (DECISIONS.md 2026-10-14,
#                    *the floppy a USB drive can write*).
#   MacExtract-400K.img — a 400K MFS floppy, MacExtract, the "Read Me" and the
#                    helpers as MacExtract-Helpers.tar.gz, for a 64K-ROM
#                    Macintosh 512K with a Hard Disk 20.
#   MacExtract-*.dsk — each of the three as a Disk Copy 4.2 image
#                    (tools/mkdc42.py; DECISIONS.md 2026-11-07, *the floppies
#                    twice*).
#   MacExtract-Helpers.zip — the double-click helpers, one per creator
#                    (companion/helpers.tsv), in one zip MacExtract opens;
#                    also in a "MacExtract Helpers" folder on both disks.
#   README.txt     — the paragraphs above, for the download.
#
# Builds the application first (needs a Retro68 toolchain, and hfsutils for
# the 1.44 MB image and the round-trip check). Getting the result onto a real
# machine: MANUAL_TESTS.md, "Before you start".
#
# NOT REPRODUCIBLE, and that is not a bug: MacBinary carries the file's
# creation and modification dates, so two runs over identical code differ at
# offsets 93-98 and in the header CRC at 124-125. Everything from offset 128
# on — the application itself — is byte-identical. A diff in dist/ is
# therefore not evidence that the application changed; compare the payload.
set -e
cd "$(dirname "$0")/.."

# Checked before anything is built or written, so a machine without hfsutils
# stops here rather than leaving a dist/ with no 1.44 MB image in it.
for t in hformat hmount hcopy hattrib humount; do
    command -v "$t" >/dev/null 2>&1 || {
        echo "make_dist: $t not found — hfsutils is required" >&2; exit 1; }
done

# hfsutils keeps its current-volume state in $HOME/.hcwd; each use below
# gets a scratch HOME of its own rather than the user's.
HFS_TMP=$(mktemp -d)
trap 'rm -rf "$HFS_TMP"' EXIT

# Build rather than pick up whatever is lying around. The first version of
# this script copied an existing build/, and the distribution silently went
# stale by a whole sink rewrite: the shipped .bin and .dsk still staged each
# output fork in RAM long after the tree had moved to streaming writes.
sh tools/build_mac.sh

SRC=build/mac
if [ ! -f "$SRC/MacExtract.bin" ] || [ ! -f "$SRC/MacExtract.dsk" ]; then
    echo "make_dist: no Mac build at $SRC — a Retro68 toolchain is required"
    echo "make_dist: (tools/build_mac.sh says where to get one)"
    exit 1
fi

mkdir -p dist

VERSION=$(sed -n 's/^#define UNC_VERSION "\(.*\)"/\1/p' include/macextract.h)
[ -n "$VERSION" ] || { echo "make_dist: no UNC_VERSION in include/macextract.h" >&2; exit 1; }

cat > dist/README.txt <<TXT
MacExtract v$VERSION
==================

Which file to download, how to get it onto your Mac and what it opens: https://github.com/uzTools/MacExtract#readme. What earlier versions changed: CHANGES.md in the same place.

## New

- An archive with more than one file or folder at its top comes out in a folder of its own, named after the archive ("Foo.sit.hqx" gives "Foo", numbered "Foo~1" if a "Foo" is already there), as StuffIt Expander's "Create Surrounding Folder" does. An archive with one comes out as before.
- Read: hold Option in the window that asks where to extract, and Extract becomes Read. The archive is listed instead of extracted, every file and folder with its size, in the window that reports renamed and damaged files, which Save as Text keeps. A file wrapped around the archive (a .sit.hqx) is decoded into the chosen folder on the way and deleted afterwards.
- A new download, MacExtract.sit: MacExtract, its Read Me and its helpers in a folder with its own icon, as a classic StuffIt archive, for a Mac that already has StuffIt Expander. MacExtract.hqx is gone; take MacExtract.sit or MacExtract.bin instead.
- Three more double-click helpers, 24 in all: for btoa files (the btoa/atob Translator), for the MacBinary Translator 3.0 and for UUTool 2.3.2.
- A btoa file made by the btoa/atob Translator opens as the file inside it; before, it stopped at a 256-byte MacBinary.

## Also new

- MacExtract has about 6 KB more memory to extract with for most archives (3 to 5 KB for StuffIt, Compact Pro, DiskDoubler and what is wrapped around them); a split set has 4 to 5 KB less: the code that asks for a set's parts, and the code that joins them, no longer sit in memory for the other archives.
- On a Mac Plus, a 280 KB uuencode file comes out in 12 seconds, not 66; a 250 KB Compact Pro archive in 56, not 75; a 190 KB DiskDoubler archive in 10, not 30; a 200 KB base64 mail attachment in 26, not 118; a 300 KB BinHex file with a StuffIt archive inside in under 3 minutes, not 3 and a half. StuffIt's methods 3, 5, 6, 8 and 13 and tar are faster too.
- On a Mac with one floppy drive, extracting from floppy to floppy asks for a swap when the memory that holds the archive runs out, not at every file: at 1 MB, 4 to 6 swaps for the archives we counted, where it was 128 to 222 (counted on the emulator). A split set is held in memory, as much of it as fits, before anything is written, so each of its disks is asked for once: a four-part Compact Pro set on three floppies extracted onto the System disk took 4 swaps after Extract at 1 MB and at 4 MB, where it took 60. A Compact Pro set or a spanned zip asks first for the disk with its last part, which holds its directory.
- A spanned zip is joined up to part .z255, where it stopped at .z99.
- LZH archives carry the creation date OS/2's LHA wrote.
- The command-line version numbers a second file of the same name (NAME~1), as the application does.

## Fixed

- A file inside a file of the same name (the "Tekton Plus" in Apple's "Tekton Plus.bin") came out as "Tekton Plus~1"; it keeps its name now.
- Japanese (Shift-JIS) names in LZH archives were cut into folders where a character's second byte was a backslash; they come out as one name.
- On a Mac with one floppy drive, a split set extracted onto a floppy other than the System disk wrote nothing ("folder could not be created"): the window asking for a part took the destination disk away. It stays now; a 1.2 MB spanned zip on three floppies came out whole onto a fourth at 1 MB.
- The window asking for a split set's part names the set, "Big.zip" or "Education.cpt", not the part that was opened.
- The time left no longer counts the time spent waiting: swapping a split set's disks, or the System asking for one back, was added to the elapsed time, so Education.cpt on three floppies said "17 minutes" and then fell to 30 seconds. It now says "estimating" until the first two seconds of real extraction have gone by.

## Checked this time

- StuffIt Expander 5.5 on Mac OS 9.2 extracted all 32 real StuffIt 5 archives we have, and both forks of every file equal MacExtract's.
- StuffIt Deluxe 7.0.3's own installer, run on Mac OS 9.2, unpacked its 12 MB method-14 archive: every file it installed, both forks, equals MacExtract's.
- That installer's archive, and six of Apple's Installer files, are now test files.

## Current limitations

- On System 6 and 3.0, a program installed after the helpers shows the generic application icon instead of its own; System 7.6.1 keeps its own.
- On a Mac with one floppy drive, extracting from one floppy onto another still swaps the two disks now and then; extract onto a hard disk if you have one.
- With one floppy drive, opening MacExtract and choosing Open asks for fewer disks than double-clicking an archive.
- On a Mac with one floppy drive, when the System disk is the one in the drive, MacExtract sometimes cannot eject it by itself to ask for a set's next part; that is normal.
TXT
# Every disk's "Read Me" is its own short text, docs/floppy-read-me.txt, not
# README.txt (the maintainer, 2026-11-14: TeachText 1.2 refused README.txt
# on a Mac Plus); tools/mac_text.py converts it and refuses one over what
# TeachText opens. A MacBinary typed 'ttro'/'ttxt', TeachText's read-only
# document, as the Read Me on System 6.0.8's own disks, with a 'styl'
# resource SimpleText draws its headings from (the maintainer, 2026-11-16;
# DECISIONS.md 2026-11-16, *the Read Me in styles*).
python3 tools/mac_text.py docs/floppy-read-me.txt --markdown --disk HFS --name "Read Me" \
    -o "$HFS_TMP/readme-hfs.bin" >/dev/null
python3 tools/mac_text.py docs/floppy-read-me.txt --markdown --disk MFS --name "Read Me" \
    -o "$HFS_TMP/readme-mfs.bin" >/dev/null

cp "$SRC/MacExtract.bin" dist/MacExtract.bin
cp "$SRC/MacExtract.dsk" dist/MacExtract-800K.img

# Built from the MacBinary the way set_bundle_bit.py rebuilds the .dsk:
# `hcopy -m` carries the Finder flags, hasBundle included.
IMG=dist/MacExtract-1440K.img
rm -f "$IMG"
truncate -s 1474560 "$IMG"
HOME=$HFS_TMP hformat -l MacExtract "$IMG" >/dev/null
HOME=$HFS_TMP hmount "$IMG" >/dev/null
HOME=$HFS_TMP hcopy -m dist/MacExtract.bin ":"
HOME=$HFS_TMP humount >/dev/null
# The double-click helpers, one per creator companion/helpers.tsv lists: as
# one Finder-style zip, dist/MacExtract-Helpers.zip, which MacExtract itself
# opens, and in a "MacExtract Helpers" folder beside MacExtract on both
# disks (the maintainer, 2026-11-04; DECISIONS.md 2026-11-04, *the helpers
# in dist*). tools/check_helpers.py checks them;
# the toolchain is found as tools/build_mac.sh finds it, which has just
# succeeded.
if [ -n "$RETRO68" ] && [ -d "$RETRO68" ]; then
    TOOLCHAIN="$RETRO68"
elif command -v m68k-apple-macos-gcc >/dev/null 2>&1; then
    TOOLCHAIN="$(dirname "$(dirname "$(command -v m68k-apple-macos-gcc)")")"
else
    TOOLCHAIN=/opt/Retro68-build/toolchain
fi
cmake -B build/stub -S companion/stub \
    -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN/m68k-apple-macos/cmake/retro68.toolchain.cmake" >/dev/null
cmake --build build/stub >/dev/null
rm -rf dist/helpers
python3 companion/make_helpers.py build/stub/Stub.bin -o "$HFS_TMP/helpers" \
    --zip dist/MacExtract-Helpers.zip
# The floppy's own icon, which System 7 and later draw for the mounted disk:
# an invisible "Icon" + CR at the root holding mac/macextract_floppy_icon.r,
# and the root's has-custom-icon flag, set below (DECISIONS.md 2026-12-03,
# *the floppy's own icon*). System 6 and 3.0 draw the plain floppy.
python3 tools/icon/make_disk_icon.py "$HFS_TMP/icon.bin"
ICON_NAME=$(printf 'Icon\r')
for img in dist/MacExtract-800K.img "$IMG"; do
    HOME=$HFS_TMP hmount "$img" >/dev/null
    HOME=$HFS_TMP hcopy -m "$HFS_TMP/icon.bin" ":$ICON_NAME"
    HOME=$HFS_TMP hcopy -m "$HFS_TMP/readme-hfs.bin" ":Read Me"
    HOME=$HFS_TMP hmkdir ":MacExtract Helpers"
    for h in "$HFS_TMP"/helpers/*.bin; do
        HOME=$HFS_TMP hcopy -m "$h" ":MacExtract Helpers:$(basename "$h" .bin)"
    done
    # The Desktop file listing MacExtract and the helpers, so a Mac with
    # no hard disk finds them on this floppy with it ejected (DECISIONS.md
    # 2026-11-04, *the floppy that is ready*).
    DIRID=$(HOME=$HFS_TMP hls -i -a ":" | awk '$2 == "MacExtract" && $3 == "Helpers" {print $1}')
    python3 companion/make_helpers.py build/stub/Stub.bin --desktop "$HFS_TMP/Desktop.bin" \
        --app dist/MacExtract.bin --dirid "$DIRID"
    HOME=$HFS_TMP hcopy -m "$HFS_TMP/Desktop.bin" ":Desktop"
    HOME=$HFS_TMP humount >/dev/null
    # Every icon placed and every window set (DECISIONS.md 2026-11-14, *the
    # floppy that works locked*): uninited, the Finder stacked the 18
    # helpers in one column (the maintainer's Mac Plus) and ran "MacExtract
    # Helpers" into "MacExtract" (6.0.8); an inited folder with no window
    # rectangle bombed System 3.0's Finder, ID = 04, on opening (measured).
    # Inited applications are fine: their bundles are in the Desktop file.
    python3 - "$img" <<'PY'
import struct, sys
sys.path.insert(0, "tools/vmac")
import hfscat
img = sys.argv[1]
V, H = b"MacExtract", b"MacExtract Helpers"
INITED = 0x0100
# DInfo at +22 of a cdrDirRec: frRect (top, left, bottom, right, global)
# +0, frFlags +8, frLocation (v, h) +10, frView +14; FInfo at +4 of a
# cdrFilRec: fdFlags +8, fdLocation +10 (hfscat.py). frView 0x0100 is
# icon view, as on Apple's System 6.0.8 "System Tools" disk.
def folder(path, rect, at=None):
    hfscat.patch(img, path, 22, struct.pack(">hhhh", *rect))
    hfscat.patch(img, path, 22 + 14, struct.pack(">H", 0x0100))
    if at:
        hfscat.patch(img, path, 22 + 8, struct.pack(">H", INITED))
        hfscat.patch(img, path, 22 + 10, struct.pack(">hh", *at))
def place(path, at):
    rec = [r for r in hfscat.records(open(img, "rb").read()) if r["path"] == path][0]
    hfscat.patch(img, path, 4 + 8, struct.pack(">H", rec["flags"] | INITED))
    hfscat.patch(img, path, 4 + 10, struct.pack(">hh", *at))
# The root's has-custom-icon flag (kHasCustomIcon, $400: Inside Macintosh:
# Macintosh Toolbox Essentials, 7-16), its other flags kept; the root's
# window and position are the Finder's own, as before.
root = [r for r in hfscat.records(open(img, "rb").read()) if r["path"] == (V,)][0]
hfscat.patch(img, (V,), 22 + 8, struct.pack(">H", root["flags"] | 0x0400))
place((V, b"MacExtract"), (10, 20))
place((V, b"Read Me"), (10, 95))
names = sorted((r["path"][2] for r in hfscat.records(open(img, "rb").read())
                if len(r["path"]) == 3 and r["path"][1] == H), key=bytes.lower)
# Six across, alphabetical, 56 apart down: three rows showed in
# (110, 30)-(320, 428) with no scroll bars on 3.0, 6.0.8 and 7.0.1; each
# row past three moves the top up 56, the bottom kept (DECISIONS.md
# 2026-11-15, *the helpers for BinHex 4.0 and 5.0*).
rows = (len(names) + 5) // 6
folder((V, H), (110 - 56 * max(0, rows - 3), 30, 320, 428), at=(10, 175))
for i, n in enumerate(names):
    place((V, H, n), (10 + 56 * (i // 6), 20 + 62 * (i % 6)))
PY
done

# The 800K floppy's three items as a StuffIt archive, in a "MacExtract"
# folder carrying its own icon: an invisible "Icon" + CR holding
# mac/macextract_folder_icon.r, and the folder's has-custom-icon flag
# (the maintainer, 2026-12-06; DECISIONS.md 2026-12-06, *the MacExtract
# folder as a StuffIt archive*). Read back off the floppy, so the archive
# holds what the floppy holds; tools/check_helpers.py rebuilds it the same
# way and compares.
SIT_DIR="$HFS_TMP/sit/MacExtract"
mkdir -p "$SIT_DIR/MacExtract Helpers"
python3 tools/icon/make_disk_icon.py --folder "$SIT_DIR/$ICON_NAME.bin"
HOME=$HFS_TMP hmount dist/MacExtract-800K.img >/dev/null
HOME=$HFS_TMP hcopy -m ":MacExtract" "$SIT_DIR/MacExtract.bin"
HOME=$HFS_TMP hcopy -m ":Read Me" "$SIT_DIR/Read Me.bin"
HOME=$HFS_TMP hls -1 ":MacExtract Helpers" | while IFS= read -r h; do
    HOME=$HFS_TMP hcopy -m ":MacExtract Helpers:$h" "$SIT_DIR/MacExtract Helpers/$h.bin"
done
HOME=$HFS_TMP humount >/dev/null
python3 tools/make_sit.py dist/MacExtract.sit "$SIT_DIR" --flags MacExtract=0x0400

# A 400K MFS floppy for a Macintosh 512K with a Hard Disk 20: a 64K ROM reads
# only MFS floppies, and MFS has no folders, so the helpers go as one gzipped
# tar, typed 'Gzip' with MacExtract's creator to open in it: one stream of
# the twenty-five helpers compresses to about a tenth of the zip's bytes, on
# a floppy with 2 KB free (DECISIONS.md 2026-12-15, *the helpers as a tar on
# the 400K*). The zip stays the download. Written to HFS_TMP, not dist/: the
# floppy is its only copy, and tools/check_helpers.py rebuilds it the same way.
MFS=dist/MacExtract-400K.img
TARGZ="$HFS_TMP/MacExtract-Helpers.tar.gz"
python3 companion/make_helpers.py build/stub/Stub.bin --targz "$TARGZ" >/dev/null
# Its Desktop file carries MacExtract's bundle and no 'APPL' list, as the
# Finders write one on MFS: without one, a locked 400K is refused on 3.0
# and 6.0.8 (DECISIONS.md 2026-11-14, *the floppy that works locked*;
# 7.0.1 lists a locked 400K empty with or without it).
python3 companion/make_helpers.py build/stub/Stub.bin --desktop "$HFS_TMP/DesktopMFS.bin" \
    --app dist/MacExtract.bin --mfs
python3 tools/vmac/mkmfs.py "$MFS" --name MacExtract dist/MacExtract.bin \
    "$HFS_TMP/DesktopMFS.bin:Desktop" "$HFS_TMP/readme-mfs.bin:Read Me" \
    --data "$TARGZ" MacExtract-Helpers.tar.gz "GzipMExt" \
    --place MacExtract 10 20 --place "Read Me" 10 95 \
    --place MacExtract-Helpers.tar.gz 10 175 >/dev/null

# Each floppy again as a Disk Copy 4.2 image.
for k in 800K 1440K 400K; do
    python3 tools/mkdc42.py dist/MacExtract-$k.img dist/MacExtract-$k.dsk --name MacExtract
done

echo "make_dist: wrote dist/MacExtract.bin ($(wc -c < dist/MacExtract.bin) B),"
for k in 800K 1440K 400K; do
    echo "make_dist:       dist/MacExtract-$k.img ($(wc -c < dist/MacExtract-$k.img) B) and .dsk,"
done
echo "make_dist:       dist/MacExtract.sit ($(wc -c < dist/MacExtract.sit) B), dist/MacExtract-Helpers.zip, dist/README.txt"

# Cheap proof that the three artifacts carry the same application: each
# image's copy round-trips back to a MacBinary whose resource fork — which is
# the whole of an APPL — matches the one in dist/MacExtract.bin byte for byte,
# with hasBundle still set. hfsutils does that through the catalog; it is
# checked for at the top, because a machine without it used to reach this
# point and die AFTER writing dist/, which read as "the build failed" when
# the artifacts were in fact sitting there unverified (2026-08-15).
for img in dist/MacExtract-800K.img "$IMG"; do
    HOME=$HFS_TMP hmount "$img" >/dev/null
    HOME=$HFS_TMP hcopy -m "MacExtract:MacExtract" "$HFS_TMP/roundtrip.bin"
    HOME=$HFS_TMP hcopy -m "MacExtract:Read Me" "$HFS_TMP/readme.bin"
    HOME=$HFS_TMP humount >/dev/null
    python3 - "$HFS_TMP/readme.bin" "$HFS_TMP/readme-hfs.bin" "$img" <<'PY'
import sys
r, w = open(sys.argv[1], 'rb').read(), open(sys.argv[2], 'rb').read()
# Both forks, padded as the MacBinary pads them, and their lengths.
ok = r[65:73] == b'ttrottxt' and r[83:91] == w[83:91] and r[128:] == w[128:]
print(f"make_dist: {sys.argv[3]} Read Me: {r[65:73].decode('mac_roman')!r}, "
      f"{int.from_bytes(r[83:87], 'big')} B and a {int.from_bytes(r[87:91], 'big')} B "
      f"resource fork, {'identical' if ok else 'DIFFERENT'}")
sys.exit(0 if ok else 1)
PY
    python3 tools/mac_text.py --verify "$HFS_TMP/readme.bin" >/dev/null
    python3 - "$HFS_TMP/roundtrip.bin" "$img" <<'PY'
import sys
a = open(sys.argv[1], 'rb').read()
b = open('dist/MacExtract.bin', 'rb').read()
rl = int.from_bytes(b[87:91], 'big')
same = a[128:128 + rl] == b[128:128 + rl]
flags = (a[73] << 8) | a[101]
print(f"make_dist: {sys.argv[2]} round-trip: {rl} B resource fork, "
      f"{'identical' if same else 'DIFFERENT'} to the MacBinary, "
      f"Finder flags 0x{flags:04X}")
sys.exit(0 if same and flags & 0x2000 else 1)
PY
    rm -f "$HFS_TMP/roundtrip.bin"
done
# The same for the MFS floppy, read back by mkmfs.py's own reader, and its
# tar.gz byte for byte with its type and creator.
python3 tools/vmac/mkmfs.py "$MFS" --extract MacExtract "$HFS_TMP/roundtrip.bin" >/dev/null
python3 tools/vmac/mkmfs.py "$MFS" --extract MacExtract-Helpers.tar.gz "$HFS_TMP/tgz.bin" >/dev/null
python3 tools/vmac/mkmfs.py "$MFS" --extract "Read Me" "$HFS_TMP/readme.bin" >/dev/null
python3 - "$HFS_TMP/roundtrip.bin" "$HFS_TMP/tgz.bin" "$MFS" "$HFS_TMP/readme.bin" "$HFS_TMP/readme-mfs.bin" "$TARGZ" <<'PY'
import sys
a = open(sys.argv[1], 'rb').read()
b = open('dist/MacExtract.bin', 'rb').read()
z = open(sys.argv[2], 'rb').read()
want = open(sys.argv[6], 'rb').read()
r = open(sys.argv[4], 'rb').read()
rl = int.from_bytes(b[87:91], 'big')
same = a[128:128 + rl] == b[128:128 + rl]
flags = (a[73] << 8) | a[101]
zl = int.from_bytes(z[83:87], 'big')
zsame = z[65:73] == b'GzipMExt' and z[128:128 + zl] == want and zl == len(want)
w = open(sys.argv[5], 'rb').read()
rsame = r[65:73] == b'ttrottxt' and r[83:91] == w[83:91] and r[128:] == w[128:]
print(f"make_dist: {sys.argv[3]} round-trip: {rl} B resource fork, "
      f"{'identical' if same else 'DIFFERENT'} to the MacBinary, "
      f"Finder flags 0x{flags:04X}; helpers tar.gz {z[65:73].decode('mac_roman')!r}, "
      f"{'identical' if zsame else 'DIFFERENT'}; Read Me "
      f"{r[65:73].decode('mac_roman')!r}, {'identical' if rsame else 'DIFFERENT'}")
sys.exit(0 if same and flags & 0x2000 and zsame and rsame else 1)
PY
python3 tools/mac_text.py --verify "$HFS_TMP/readme.bin" >/dev/null
# And each Disk Copy image read back: its header, its checksum, and the raw
# disk it was made from.
for k in 800K 1440K 400K; do
    python3 tools/mkdc42.py --check dist/MacExtract-$k.dsk dist/MacExtract-$k.img
done
