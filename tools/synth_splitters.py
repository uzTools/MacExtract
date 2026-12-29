#!/usr/bin/env python3
"""synth_splitters.py — cut a file as Split & Join 1.2.1, SplitIt! 2.0 or
SplitsVille 1.0.1 does.

For what the programs' own pieces do not show: any length, any fork, any
place for the cut. Written from the programs' code (src/fmt_asdgseg_probe.c,
src/fmt_fragseg_probe.c and src/fmt_svseg_probe.c name the places), and held to pieces they cut by
tests/harness/run_splitters.py, which makes the same cuts and compares.

  asdg(...), frag(...) and sv(...) return the pieces, a list of bytes.

SPDX-License-Identifier: 0BSD
"""
import struct

EPOCH = 0x7C255C20


def _chunk(tag, body):
    return tag + struct.pack(">I", len(body)) + body + b"\0" * (len(body) & 1)


def asdg(name, data, rsrc, size, type_=b"TEXT", creator=b"ttxt", flags=0,
         created=0, modified=0, cut=0x5A5A5A5A, iff=False):
    """Pieces of at most `size` bytes, or each of its own where `size` is a
    list: the program asks before every piece. With `iff`, an odd BODY is
    followed by the byte IFF has there and the program leaves for the end."""
    when = lambda t: t - EPOCH if t >= EPOCH else 0
    head = 118 + len(name) + (len(name) & 1)
    out, d, r = [], 0, 0
    while True:
        room = (size if isinstance(size, int) else size[len(out)]) - head - 16
        assert room > 1, "no room for a header"
        # The program counts both forks as even, and its room in one piece
        # with the odd byte in it.
        body = data[d:d + room]
        left = room - len(body) - (len(body) & 1)
        rest = rsrc[r:r + left] if d + len(body) == len(data) else b""
        last = d + len(body) == len(data) and r + len(rest) == len(rsrc)
        info = struct.pack(">7I", len(data), 0, d, len(out), when(modified),
                           0, 0)
        typ = (type_ + creator + struct.pack(">H5I", flags, when(created),
               len(rsrc), r, sum(rest) & 0xFFFFFFFF, cut))
        b = (_chunk(b"INFO", info) + _chunk(b"EOF ", struct.pack(">I", last)) +
             _chunk(b"CHKS", struct.pack(">I", sum(body) & 0xFFFFFFFF)) +
             _chunk(b"TYPE", typ) + _chunk(b"NAME", name) +
             b"BODY" + struct.pack(">I", len(body)) + body +
             b"\0" * (len(body) & iff) + _chunk(b"RSRC", rest) +
             b"\0" * (len(body) & 1 & (not iff)))
        out.append(b"FORM" + struct.pack(">I", len(b) + 0) + b"SPLT" + b)
        d += len(body)
        r += len(rest)
        if last:
            return out


def frag(data, rsrc, size, type_=b"TEXT", creator=b"ttxt"):
    """Pieces of `size` bytes, headers in it, and a last one."""
    left, out = data + rsrc, []
    while True:
        h = struct.pack(">H", len(out) + 1)
        if not out:
            h += struct.pack(">II", len(data), len(rsrc)) + creator + type_
        n = size - len(h)
        out.append(h + left[:n])
        # The program stops at the end of file, which it meets in the read
        # after the last byte: bytes that fill a piece exactly are followed
        # by a piece of nothing but its number.
        if len(left) < n:
            return out
        left = left[n:]


def frag_name(name, part):
    """The name SplitIt! gives a piece, MacRoman bytes: 31 at the most."""
    n = str(part).encode()
    if len(name) + 1 + len(n) <= 31:
        return name + b"." + n
    drop = max(2, len(name) + 2 + len(n) - 31)
    return name[:len(name) - drop] + b"\xc9." + n


STUB = 34834        # SV_Reassembler_1.0.1's resource fork, in the first piece


def sv(name, data, rsrc, size, type_=b"TEXT", creator=b"ttxt", created=0,
       modified=0, stub=STUB, attributes=0):
    """Data forks of the pieces. The first is `stub` bytes shorter: those are
    in its resource fork, which is the program that joins the set."""
    left, out = data + rsrc, []
    n, rest = divmod(len(left) + stub, size)
    n += 1
    if 76 * n > rest:       # its own sum, wrong where a piece is nearly full
        n += 1
    while True:
        room = size - 76 - (0 if out else stub)
        out.append(b"\1\0\1" + name.ljust(31, b"\0") +
                   struct.pack(">HHHIIIII", n, len(out) + 1, 0, size,
                               len(data), len(rsrc), modified, created) +
                   bytes((attributes, 0, 0, 0)) + creator + type_ +
                   b"\x4c\0\0\0" + left[:room])
        # As SplitIt!: a last piece that is full is followed by an empty one.
        if len(left) < room:
            return out
        left = left[room:]


def sv_name(name, part):
    """The name SplitsVille gives a piece."""
    return name[:26] + b"@%d" % part
