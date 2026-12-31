#!/usr/bin/env python3
"""synth_maczip.py — a zip as Info-ZIP's MacZip lays one out, from files whose
every property is known.

Written from Info-ZIP's own Macintosh Zip 3.0 source and its field document
(reference/notes/zip_extrafld_infozip.txt, *Info-ZIP Macintosh Extra Field*):
a file's data fork is one record and its resource fork a second, named
"XtraStuf.mac/" + the path (macos/source/pathname.c, ResourceMark); a file
with no data fork has the second alone, one with neither fork the first
(recurse.c, ProcessFiles); and each carries the 0x334d field, its
attributes deflated where that is shorter.

    synth_maczip.py -o OUT [--password PW]

`SUBJECT` is what the archive must come out as: tests/harness/run_maczip.py
grades both forks and every property against it.
SPDX-License-Identifier: 0BSD
"""
import argparse
import os
import random
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

MARK = b"XtraStuf.mac/"
MADE, CHANGED = 3029529600, 3061065600      # 2000-01-01, 2001-01-01 (Mac time)
ZONE = -18000
# The field holds the file's whole path on the disk it was zipped from.
DISK = b"Macintosh HD:Desktop Folder:Projects 1998:To be sent:"


def _noise(n, seed):
    r = random.Random(seed)
    return bytes(r.getrandbits(8) for _ in range(n))


class Item:
    def __init__(self, name, data=b"", rsrc=b"", info=bytes(16), xinfo=bytes(16),
                 locked=False, comment=b"", folder=False, raw=False):
        self.name, self.data, self.rsrc = name, data, rsrc
        self.info, self.xinfo, self.locked = info, xinfo, locked
        self.comment, self.folder, self.raw = comment, folder, raw


def finfo(kind, maker, flags, v, h):
    return kind + maker + struct.pack(">HhhH", flags, v, h, 0)


def dinfo(rect, flags, v, h, view):
    return struct.pack(">4hHhhH", *rect, flags, v, h, view)


# Too varied to deflate: with it and the path the field passes 256 bytes,
# which this engine read no further than until 2026-12-31.
LONG = b"as long as the Finder takes: " + bytes(
    33 + b % 94 for b in _noise(170, 3))
SUBJECT = [
    # A folder with a window, a view and a custom icon (0x0400), and the
    # invisible Icon\r that draws it: a resource fork and nothing else.
    Item(b"Desk/", info=dinfo((50, 20, 350, 420), 0x0400, 64, 128, 0x0100),
         xinfo=struct.pack(">hhIhhI", 12, 34, 0, 0, 0, 0), comment=b"the desk",
         folder=True),
    Item(b"Desk/Icon\r", rsrc=_noise(700, 1),
         info=finfo(b"icon", b"MACS", 0x4000, -1, -1)),
    Item(b"Desk/Tool", data=b"data fork " * 90, rsrc=_noise(3000, 2),
         info=finfo(b"APPL", b"MExt", 0x240E, 90, 200), locked=True,
         comment=b"both forks, a label and a lock"),
    Item(b"Desk/Read Me", data=b"plain text\r" * 30,
         info=finfo(b"TEXT", b"ttxt", 0x0100, 10, 20), raw=True),
    Item(b"Desk/A Folder With A Long Name Too/Far", data=b"x" * 40,
         rsrc=b"fork" * 100, info=finfo(b"DATA", b"MExt", 0x0100, 5, 6),
         comment=LONG),
    Item(b"Desk/Empty", info=finfo(b"TEXT", b"ttxt", 0, 1, 2)),
]


def field(it, data_fork, central):
    i, x = it.info, it.xinfo
    attrs = struct.pack("<4H", *struct.unpack(">4H", i[8:16]))
    attrs += struct.pack("<4H", *struct.unpack(">4H", x[:8])) + x[8:10]
    attrs += struct.pack("<HI", *struct.unpack(">HI", x[10:16]))
    attrs += bytes(2) + struct.pack("<3I3i", MADE, CHANGED, 0, ZONE, ZONE, ZONE)
    attrs += bytes(2) + DISK + it.name.replace(b"/", b":") + b"\0"
    attrs += it.comment + b"\0"
    flags = 1 if data_fork else 0
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    packed = c.compress(attrs) + c.flush()
    if it.raw or len(packed) + 6 >= len(attrs):
        flags |= 4
        body = attrs
    else:
        body = struct.pack("<HI", 8, zlib.crc32(attrs)) + packed
    head = struct.pack("<IH", len(attrs), flags) + i[:8]
    if central:
        body = b""
    return struct.pack("<HH", 0x334D, len(head + body)) + head + body


def records(items):
    for it in items:
        if it.folder:
            yield it, it.name, b"", True
            continue
        if it.data or not it.rsrc:
            yield it, it.name, it.data, True
        if it.rsrc:
            yield it, MARK + it.name, it.rsrc, False


def build(items=None, password=None):
    import synth_crypt
    out, cd, n = b"", b"", 0
    for it, name, body, is_data in records(SUBJECT if items is None else items):
        c = zlib.compressobj(9, zlib.DEFLATED, -15)
        packed = c.compress(body) + c.flush()
        method = 8 if len(packed) < len(body) else 0
        packed = packed if method else body
        crc, flags = zlib.crc32(body), 0
        if password and not it.folder:
            flags = 1
            packed = synth_crypt.ZipCipher(password).encrypt(
                bytes(11) + bytes([crc >> 24]) + packed)
        time, date = 0, 0x2C21
        # UT, as MacZip writes before its own field.
        ut = struct.pack("<HHBI", 0x5455, 5, 1, 978307200)
        lx, cx = ut + field(it, is_data, False), ut + field(it, is_data, True)
        fixed = struct.pack("<HHHHHIII", 20, flags, method, time, date, crc,
                            len(packed), len(body))
        cd += (b"PK\1\2" + struct.pack("<BB", 23, 7) + fixed +
               struct.pack("<HHHHHII", len(name), len(cx), 0, 0, 0,
                           (0x10 if it.folder else 0) | it.locked, len(out)) +
               name + cx)
        out += (b"PK\3\4" + fixed + struct.pack("<HH", len(name), len(lx)) +
                name + lx + packed)
        n += 1
    return out + cd + b"PK\5\6" + struct.pack("<HHHHIIH", 0, 0, n, n, len(cd),
                                             len(out), 0)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("-o", "--output", required=True)
    ap.add_argument("--password")
    a = ap.parse_args()
    open(a.output, "wb").write(build(password=a.password and a.password.encode()))
    return 0


if __name__ == "__main__":
    sys.exit(main())
