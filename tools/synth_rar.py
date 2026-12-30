#!/usr/bin/env python3
"""synth_rar.py — RAR containers written from docs/formats/rar.md.

A module for tests/harness/run_rar.py: archives of stored or ready-packed
members in either container, with the 1.3 cipher, for shapes the archives
RAR and MacRAR made do not have. It packs nothing.

    synth_rar.py --old13 OUT.RAR    the encrypted 1.4 archive RAR 1.51 read
"""
import base64
import math
import struct
import sys
import zlib

DATE = (46 - 40 + 12) << 25 | 7 << 21 | 4 << 16 | 12 << 11   # 1998-07-04 12:00


# The resource fork of `TwoForks`, as tools/vmac/arcmac.py makes one.
RSRC = zlib.decompress(base64.b64decode(
    "eNpjYGBkYGBglAYSIGzEMPKAuJhvYnKQY5BCWn5Rtm5xQU5miUJJanEJA66gkQGxg0OC"
    "FIBsLoaG//9hEgC/vAzy"))


def sound():
    """Two channels of 16-bit samples: what the multimedia method is for."""
    out = bytearray()
    for i in range(12000):
        a = int(9000 * math.sin(i / 17.0) + 5000 * math.sin(i / 5.3))
        b = int(8000 * math.sin(i / 23.0) + 3000 * math.sin(i / 3.1))
        out += struct.pack("<hh", a, b)
    return bytes(out)


def subjects():
    """What MacRAR (tools/vmac/macrar.py) and RAR 1.51 packed:
    (name, type, creator, data fork, resource fork)"""
    text = b"".join(b"Line %05d of a text longer than 64 KB: %08x.\r"
                    % (i, (i * 2654435761) & 0xffffffff) for i in range(2600))
    return [
        ("TwoForks", "TEXT", "ttxt", b"The data fork of a MacRAR subject.\r"
         * 60, RSRC),
        ("Sound", "BINA", "????", sound(), b""),
        ("Long", "TEXT", "ttxt", text, b""),
        ("Short", "TEXT", "ttxt", text[:3000], b""),
    ]


def crypt13(pw, data):
    """RAR 1.3's cipher, forwards."""
    a = b = c = 0
    for ch in pw:
        a = (a + ch) & 255
        b ^= ch
        c = (c + ch) & 255
        c = (c << 1 | c >> 7) & 255
    out = bytearray()
    for ch in data:
        b = (b + c) & 255
        a = (a + b) & 255
        out.append((ch + a) & 255)
    return bytes(out)


def sum13(data):
    v = 0
    for b in data:
        v = (v + b) & 0xFFFF
        v = (v << 1 | v >> 15) & 0xFFFF
    return v


def member13(name, data, packed=None, method=0, flags=0, attr=0x20, ver=2,
             pw=None, total=None, check=None):
    """`packed` is what is stored; `data` what it unpacks to."""
    p = data if packed is None else packed
    if pw:
        p = crypt13(pw, p)
        flags |= 4
    return struct.pack("<IIHHIBBBBB", len(p),
                       len(data) if total is None else total,
                       sum13(data) if check is None else check,
                       21 + len(name), DATE, attr, flags, ver, len(name),
                       method) + name + p


def archive13(members, flags=0x80, extra=b""):
    return b"RE~^" + struct.pack("<HB", 7 + len(extra), flags) + extra + \
        b"".join(members)


def block(kind, flags, body, data=b""):
    """A 1.5 block; `body` starts behind the size, `data` follows it."""
    h = struct.pack("<BHH", kind, flags, 7 + len(body)) + body
    return struct.pack("<H", zlib.crc32(h) & 0xFFFF) + h + data


def member(name, data, packed=None, method=0x30, flags=0, host=0, ver=20,
           attr=0x20, dict_bits=0, total=None, crc=None):
    p = data if packed is None else packed
    body = struct.pack("<IIBIIBBHI", len(p),
                       len(data) if total is None else total, host,
                       zlib.crc32(data) if crc is None else crc, DATE, ver,
                       method, len(name), attr) + name
    return block(0x74, 0x8000 | dict_bits << 5 | flags, body, p)


def macinfo(ftype, creator, flags=None, place=(0, 0)):
    """The block MacRAR writes behind a member."""
    more = b"" if flags is None else \
        b"\x19\0" + struct.pack(">HHH", flags, *place) + b"\0" * 11
    return block(0x77, 0x8000, struct.pack("<IHB", len(more), 0x0102, 0) +
                 ftype[::-1] + creator[::-1], more)


def archive(members, flags=0):
    return b"Rar!\x1a\x07\0" + block(0x73, flags, b"\0" * 6) + b"".join(members)


OLD13 = [(b"FIRST.TXT", b"Under RAR 1.3's cipher.\r\n" * 40),
         (b"SECOND.BIN", bytes(range(256)) * 9)]


def old13():
    return archive13([member13(n, d, pw=b"hushnow") for n, d in OLD13])


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--old13":
        open(sys.argv[2], "wb").write(old13())
    else:
        print(__doc__.strip())
