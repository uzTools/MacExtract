#!/usr/bin/env python3
"""synth_parer.py — The Parer's three file shapes, read and written.

Everything here was read out of The Parer 1.5's own 68000 code (CODE 1 of
the application, Micro Technologies 1986; offsets below are into that
resource). It shares no code with src/fmt_parer.c.

A PARED FILE of version 1.5 (type MTIS, creator MTI1), all in its data fork:

    64   "This file must be converted with The Parer Version 1.5", padded
    64   the original name, a Pascal string (the writer copies 64 bytes)
    16   the original FInfo; the reader restores its first ten bytes, the position after them kept
    512  256 big-endian words, indexed by byte value: that byte's rank by
         frequency, from 1, or 0 for a byte that does not occur
    4    how many symbols the code stream holds
    ...  the code stream: per symbol the static prefix code of its rank
         (tables at 0x3fac and 0x43ac), code bits from the most significant
         down, filling each byte from its LOW bit up

The symbols are 8 bytes (data fork length, resource fork length) and then
each non-empty fork run-length encoded: a control byte n < 0x80 and n
literal bytes, or 0x80 | n and one byte repeated n times.

The version before (byte 37 is 'E', which is all 1.5 tests, at 0xf9c):

    52   its banner
    64   the name
    16   the FInfo
    ...  the data fork, squeezed, when it is not empty; and the resource
         fork, squeezed the same way, in the RESOURCE fork of the pared
         file, behind 132 bytes of its own. That half is a hypothesis: the
         code for it (0x231a) is there and nothing reaches it, and 1.5
         gave back the data fork alone of two such files written here

    squeezed: 512  the rank table, as above
              3    B, N, S: B == 8 means the bytes that follow are stored
              4    how many bytes the fork holds
              ...  per byte: a count q of zero bits, a one bit, N - 1 bits
                   from the most significant down; its rank is the
                   value + q * S (both read low bit of the byte first)

A LIBRARY (MTIL/MTI1): a long count, then per entry a long length and that
many bytes, the data fork of a pared file.

There is no checksum in any of them.

SPDX-License-Identifier: 0BSD
"""
import random
import struct
import sys

# (length, first code, last code), in rank order: the 256 entries of the
# tables at 0x3fac/0x43ac, which are consecutive inside each row.
CODE_RUNS = [(3, 0x2, 0x2), (4, 0x6, 0x7), (5, 0x10, 0x13), (6, 0x28, 0x2F),
             (7, 0x60, 0x6B), (8, 0xD8, 0xF4), (9, 0x1EA, 0x1FF),
             (9, 0x000, 0x04D), (10, 0x09C, 0x0FF)]
CODES = [(n, c) for n, a, b in CODE_RUNS for c in range(a, b + 1)]
assert len(CODES) == 256
HDR = 660                                           # ahead of the code stream
BANNER15 = b"This file must be converted with The Parer Version 1.5".ljust(64)
# 1.5 tests byte 37 alone; the real banner of the older version is unknown.
BANNER_OLD = b"Synthetic Parer file of the version before 1.5".ljust(37)[:37] \
    + b"E" + b" " * 14


class BitsOut:
    def __init__(self):
        self.out, self.cur, self.n = bytearray(), 0, 0

    def bit(self, b):
        self.cur |= b << self.n
        self.n += 1
        if self.n == 8:
            self.out.append(self.cur)
            self.cur = self.n = 0

    def msb(self, v, n):
        for i in range(n - 1, -1, -1):
            self.bit(v >> i & 1)

    def done(self):
        if self.n:
            self.out.append(self.cur)
        return bytes(self.out)


class BitsIn:
    def __init__(self, b):
        self.b, self.i = b, 0

    def bit(self):
        v = self.b[self.i >> 3] >> (self.i & 7) & 1
        self.i += 1
        return v


def ranks(data):
    """The rank table and the symbols in rank order."""
    count = [0] * 256
    for c in data:
        count[c] += 1
    order = sorted((c for c in range(256) if count[c]), key=lambda c: -count[c])
    table = [0] * 256
    for i, c in enumerate(order):
        table[c] = i + 1
    return struct.pack(">256H", *table), order


def order_of(table):
    t = struct.unpack(">256H", table)
    order = [0] * 256
    for c, r in enumerate(t):
        if r:
            order[r - 1] = c
    return order


def rle(data):
    out, i, lit = bytearray(), 0, bytearray()

    def flush():
        if lit:
            out.append(len(lit))
            out.extend(lit)
            lit.clear()
    while i < len(data):
        n = 1
        while n < 127 and i + n < len(data) and data[i + n] == data[i]:
            n += 1
        if n >= 2:
            flush()
            out += bytes((0x80 | n, data[i]))
        else:
            lit.append(data[i])
            if len(lit) == 127:
                flush()
        i += n
    flush()
    return bytes(out)


def pare(name, finfo, data, rsrc):
    body = struct.pack(">II", len(data), len(rsrc)) + rle(data) + rle(rsrc)
    table, order = ranks(body)
    rank = {c: i for i, c in enumerate(order)}
    w = BitsOut()
    for c in body:
        n, v = CODES[rank[c]]
        w.msb(v, n)
    return (BANNER15 + bytes((len(name),)) + name.ljust(63, b"\0") + finfo
            + table + struct.pack(">I", len(body)) + w.done())


def squeeze(data, nbits=4, step=None, stored=False):
    if not data:
        return b""
    table, order = ranks(data)
    if stored:
        return table + bytes((8, 0, 0)) + struct.pack(">I", len(data)) + data
    step = step or 1 << (nbits - 1)
    rank = {c: i for i, c in enumerate(order)}
    w = BitsOut()
    for c in data:
        q, r = divmod(rank[c], step)
        for _ in range(q):
            w.bit(0)
        w.bit(1)
        w.msb(r, nbits - 1)
    return table + bytes((0, nbits, step)) + struct.pack(">I", len(data)) + w.done()


def pare_old(name, finfo, data, rsrc, **kw):
    """(data fork, resource fork) of the version before 1.5."""
    head = (BANNER_OLD + bytes((len(name),)) + name.ljust(63, b"\0") + finfo)
    return head + squeeze(data, **kw), (head + squeeze(rsrc, **kw)) if rsrc else b""


def library(files):
    return struct.pack(">I", len(files)) + b"".join(
        struct.pack(">I", len(f)) + f for f in files)


def unpare(b):
    """(name, finfo, data, rsrc) of a 1.5 file."""
    name = b[65:65 + b[64]]
    order = order_of(b[144:656])
    n, = struct.unpack(">I", b[656:660])
    lut = {c: i for i, c in enumerate(CODES)}
    r, out = BitsIn(b[660:]), bytearray()
    for _ in range(n):
        ln = v = 0
        while (ln, v) not in lut:
            v = v << 1 | r.bit()
            ln += 1
            if ln > 10:
                raise ValueError("no such code")
        out.append(order[lut[ln, v]])
    dl, rl = struct.unpack(">II", out[:8])
    i, forks = 8, []
    for want in (dl, rl):
        f = bytearray()
        while len(f) < want:
            c = out[i]
            if c & 0x80:
                f += out[i + 1:i + 2] * (c & 0x7F)
                i += 2
            else:
                f += out[i + 1:i + 1 + c]
                i += 1 + c
        if len(f) != want:
            raise ValueError("run past the end of a fork")
        forks.append(bytes(f))
    if i != len(out):
        raise ValueError("%d symbols left over" % (len(out) - i))
    return name, b[128:144], forks[0], forks[1]


def unlibrary(b):
    n, = struct.unpack(">I", b[:4])
    i, out = 4, []
    for _ in range(n):
        ln, = struct.unpack(">I", b[i:i + 4])
        out.append(b[i + 4:i + 4 + ln])
        i += 4 + ln
    return out


def unsqueeze(b):
    if not b:
        return b""
    order = order_of(b[:512])
    mode, nbits, step = b[512:515]
    n, = struct.unpack(">I", b[515:519])
    if mode == 8:
        return b[519:519 + n]
    r, out = BitsIn(b[519:]), bytearray()
    for _ in range(n):
        q = v = 0
        while not r.bit():
            q += 1
        for _ in range(nbits - 1):
            v = v << 1 | r.bit()
        out.append(order[v + q * step & 255])
    return bytes(out)


def make_rsrc(text):
    """A resource fork holding one 'STR ' resource, id 128."""
    data = struct.pack(">I", len(text)) + text
    types = struct.pack(">H", 0) + b"STR " + struct.pack(">HH", 0, 10)
    refs = struct.pack(">HhBBHI", 128, -1, 0, 0, 0, 0)
    nl = 28 + len(types) + len(refs)
    hdr = struct.pack(">IIII", 256, 256 + len(data), len(data), nl)
    return (hdr + b"\0" * 240 + data + hdr + b"\0" * 4
            + struct.pack(">HHHH", 0, 0, 28, nl) + types + refs)


def subjects():
    """name -> (type, creator, data, rsrc): what tools/vmac/parer.py gives
    The Parer to pack. Between them every length in the code table, both
    kinds of run, runs over 127, and each fork empty."""
    rnd = random.Random(1986)
    spread = bytes(int(rnd.expovariate(.02)) & 255 for _ in range(12000))
    return {
        "Both": ("TEXT", "ttxt", b"The data fork of a pared file.\r" * 60
                 + b"\0" * 700 + bytes(range(256)),
                 make_rsrc(b"\x14ArcMac fork-order test")),
        "Codes": ("Junk", "Test", spread + bytes(range(256)) * 2, b""),
        "Rsrc": ("rsrc", "RSED", b"", make_rsrc(b"\x40" + b"r" * 64)),
    }


def selftest():
    rnd = random.Random(1986)
    fi = b"TEXTttxt\x01\x00" + b"\0" * 6
    forks = [b"", b"a", b"ab" * 300, bytes(range(256)) * 9, b"\0" * 5000,
                bytes(int(rnd.expovariate(.05)) & 255 for _ in range(30000))]
    for d in forks:
        for r in forks:
            assert unpare(pare(b"Name", fi, d, r)) == (b"Name", fi, d, r)
        for kw in ({}, {"nbits": 1}, {"nbits": 8}, {"nbits": 5, "step": 16},
                   {"stored": True}):
            a, b = pare_old(b"Name", fi, d, d, **kw)
            assert unsqueeze(a[132:]) == d and unsqueeze(b[132:]) == d, kw
    two = [pare(b"A", fi, b"one", b""), pare(b"B", fi, b"", b"two")]
    assert unlibrary(library(two)) == two
    print("synth_parer: %d subjects round-trip in every shape" % len(forks))


if __name__ == "__main__":
    if sys.argv[1:] == ["--selftest"]:
        selftest()
    else:
        print(__doc__.strip())
