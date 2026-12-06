#!/usr/bin/env python3
"""The floppy's custom icon file, for tools/make_dist.sh: a MacBinary II of
an invisible file named "Icon" + CR holding mac/macextract_floppy_icon.r's
family at -16455, which `hcopy -m` puts at a floppy's root. With --folder,
the same file holding mac/macextract_folder_icon.r's family instead, which
make_dist.sh puts in the "MacExtract" folder of dist/MacExtract.sit
(DECISIONS.md 2026-12-06, *the MacExtract folder as a StuffIt archive*);
a folder's icon file is the same file as a disk's (Apple's samples, below).

    python3 tools/icon/make_disk_icon.py OUT.bin [--folder]

Laid out as System 7.5.5's Finder writes it when a floppy's icon is pasted
in Get Info (measured 2026-12-03; DECISIONS.md, *the floppy's own icon*):
no data fork, type and creator four zero bytes each, Finder flags 0x4000
(invisible), the six members at -16455 with no names and no attributes.
The root's has-custom-icon flag is make_dist.sh's to set. Source for the
ID and the flag: Inside Macintosh: Macintosh Toolbox Essentials, 7-16
(kCustomIconResource = -16455, kHasCustomIcon = $400); for the file's
name, Apple's SetCustomIcon and CreateDirWCustIcon samples ("\\pIcon\\r").
"""
import argparse, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(ROOT, "tools", "vmac"))
import make_archive_icon as A                                 # noqa: E402
import deskclaim as D                                         # noqa: E402

SRC = os.path.join(ROOT, "mac", "macextract_floppy_icon.r")
FOLDER_SRC = os.path.join(ROOT, "mac", "macextract_folder_icon.r")
CUSTOM = -16455
INVISIBLE = 0x4000
ORDER = (b"ICN#", b"icl8", b"icl4", b"ics#", b"ics8", b"ics4")   # the Finder's own order


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("--folder", action="store_true",
                    help="the MacExtract folder's icon, not the floppy's")
    a = ap.parse_args()
    fam = A.resources(FOLDER_SRC if a.folder else SRC, CUSTOM)
    rsrc = D.rsrc_write([(t, CUSTOM, 0, None, fam[t]) for t in ORDER], 0)
    name = b"Icon\r"
    h = bytearray(128)
    h[1] = len(name)
    h[2:2 + len(name)] = name
    # type and creator stay zero, as the Finder writes them
    h[73], h[101] = INVISIBLE >> 8, INVISIBLE & 0xFF
    h[122] = h[123] = 129           # MacBinary II, which hcopy requires
    open(a.out, "wb").write(D.macbin_join(bytes(h), b"", rsrc))


if __name__ == "__main__":
    main()
