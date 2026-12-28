#!/usr/bin/env python3
"""synth_diamond.py — a second reading of Diamond's format, both ways.

`read()` is a reader written from Diamond 5.6's code before the engine's
(docs/formats/diamond.md) and `pack_block()`/`archive()` write what it reads:
the shapes the files Diamond itself packed do not reach. Used by
tests/harness/run_diamond.py; not a tool that makes archives for anybody.

What the writer makes is this repository's reading of the format. Diamond's
own files are what grade that.

SPDX-License-Identifier: 0BSD
"""
import struct

BLOCK = 32767


class Bad(Exception):
    pass


def unpack_block(b):
    """One packed block -> its bytes (Diamond 5.6, 'CODE' 1, 0x23E4)."""
    if len(b) < 4:
        raise Bad("short block")
    p = len(b) - 2
    n = b[p] << 8 | b[p + 1]
    if n == 0xFFFF:
        p -= 2
        n = (b[p] << 8 | b[p + 1]) + 65535
    if p < 1:
        raise Bad("no byte under the last word")
    m = bytearray(n + 1)
    p -= 1
    m[n] = b[p]
    base = n - (n >> 3)

    def bit(k):
        return m[base + (k >> 3)] >> (7 - (k & 7)) & 1
    zero = bit(n)
    for k in range(n - 1, -1, -1):
        if not zero:
            p -= 1
            if p < 0:
                raise Bad("bytes run out")
            m[k] = b[p]
        zero ^= bit(k)
    if base % 6:
        raise Bad("not whole tokens")
    words, ntok = base // 2, base // 6
    w = [0] * words
    for i in range(words):
        v = 0
        for plane in range(16):
            at = plane * words + i
            v = v << 1 | (m[at >> 3] >> (7 - (at & 7)) & 1)
        w[i] = v
    ln, lit, dist = w[:ntok], w[ntok:2 * ntok], w[2 * ntok:]
    cls = [min(x, 4) for x in ln]
    at = [sum(1 for c in cls if c < v) for v in range(5)]
    out, s = bytearray(), 0
    for i in range(ntok):
        d = dist[at[cls[i]]]
        at[cls[i]] += 1
        if s + lit[i] > p:
            raise Bad("literals run out")
        out += b[s:s + lit[i]]
        s += lit[i]
        a = len(out) - d - ln[i] - 1
        if a < 0:
            raise Bad("match before the block")
        out += out[a:a + ln[i] + 1]
    out += b[s:p]
    if len(out) > BLOCK:
        raise Bad("block too long")
    return bytes(out)


def pack_block(tokens, tail):
    """[(literals, match length, distance)] and the block's last literals ->
    a packed block. `distance` is as stored: a match starts distance + length
    back."""
    ln = [t[1] - 1 for t in tokens]
    dist = [d for c in range(5) for (_, l, d) in tokens if min(l - 1, 4) == c]
    w = ln + [len(t[0]) for t in tokens] + dist
    bits = "".join("1" if v >> (15 - plane) & 1 else "0"
                   for plane in range(16) for v in w)
    body = bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))
    size = len(body)
    # The map is a bit for every byte, its own bytes included.
    total = size + 1
    while total - size != (total + 7) // 8:
        total += 1
    m = bytearray(body) + bytes(total - size)
    n = total - 1

    def wants_zero(k):              # is byte k made by the zero run?
        return k != n and m[k] == 0
    for q in range(total - size):   # upwards: each byte asks about lower ones
        v = 0
        for k in range(8 * q, min(8 * q + 8, total)):
            if k and wants_zero(k) != wants_zero(k - 1):
                v |= 0x80 >> (k & 7)
        m[size + q] = v
    # A map byte that came out zero changed what its neighbours asked: settle.
    for _ in range(64):
        again = False
        for q in range(total - size):
            v = 0
            for k in range(8 * q, min(8 * q + 8, total)):
                if k and wants_zero(k) != wants_zero(k - 1):
                    v |= 0x80 >> (k & 7)
            if m[size + q] != v:
                m[size + q] = v
                again = True
        if not again:
            break
    else:
        raise Bad("the map does not settle")
    kept = bytes(m[k] for k in range(total) if not wants_zero(k))
    lits = b"".join(t[0] for t in tokens) + tail
    if n >= 0xFFFF:
        last = struct.pack(">HH", n - 0xFFFF, 0xFFFF)
    else:
        last = struct.pack(">H", n)
    return lits + kept + last


def frame(b, packed):
    return struct.pack(">h", len(b) if packed else -len(b)) + b


def xor(b, key):
    n = len(b) & ~3
    return bytes(c ^ key[i & 3] for i, c in enumerate(b[:n])) + b[n:]


def read(b, password=None):
    """-> [entry dicts] in the archive's order; raises Bad."""
    pos = 1
    f = b[0]

    def block(crypt):
        nonlocal pos
        if pos + 2 > len(b):
            raise Bad("no block")
        n = struct.unpack(">h", b[pos:pos + 2])[0]
        pos += 2
        d = b[pos:pos + abs(n)]
        pos += abs(n)
        if len(d) != abs(n) or not n:
            raise Bad("block cut")
        if crypt and f & 8:
            d = xor(d, password)
        return unpack_block(d) if n > 0 else d

    d = b"".join(block(False) for _ in range((f & 7) + 1))
    p = 0
    body = []
    while pos < len(b):
        body.append(block(True))

    def take(n):
        nonlocal p
        if p + n > len(d):
            raise Bad("directory cut")
        p += n
        return d[p - n:p]

    out, path, counts = [], [], []
    root = take(20) if f & 0x80 and f & 0x40 else b""
    if f & 0x80:
        out.append({"dir": True, "path": (), "info": root})
    while p < len(d):
        e = take(1)[0]
        if e & 0x80:
            up = 1
            if e & 0x40:
                up += (e & 31) + 1
                e = take(1)[0]
            if up > len(path):
                raise Bad("left the root")
            del path[len(path) - up:]
        if e & 0x20:
            path.append(take(e & 31))
            out.append({"dir": True, "path": tuple(path),
                        "info": take(20) if f & 0x40 else b""})
            continue
        name = (take(take(1)[0]),) if f & 0x80 else ()
        r = {"dir": False, "path": tuple(path) + name, "tc": take(8),
             "dates": take(8) if e & 0x10 else b"",
             "info": take(6) if f & 0x40 else b""}
        for fork, has, one in (("data", 8, 2), ("rsrc", 4, 1)):
            c = 0
            if e & has:
                c = 1
                if not e & one:
                    c = take(1)[0]
                    if c > 127:
                        c = 0x10000 - (c << 8 | take(1)[0])
                    c += 1
            counts.append((r, fork, c))
        out.append(r)
    # Diamond counts a block too many for a fork of n * 32,767 bytes. Which
    # forks those are is found by trying: a fork of c blocks is c - 1 full ones
    # and a short one, or, counted too high, c - 1 full ones.
    full = [len(x) == BLOCK for x in body]
    todo = [(0, 0, ())]
    ways = []
    while todo:
        i, at, got = todo.pop()
        if i == len(counts):
            if at == len(body):
                ways.append(got)
            continue
        c = counts[i][2]
        if c == 0:
            todo.append((i + 1, at, got + (0,)))
            continue
        if not all(full[at:at + c - 1]) or at + c - 1 > len(body):
            continue
        if at + c <= len(body) and not full[at + c - 1]:
            todo.append((i + 1, at + c, got + (c,)))
        if c > 1:
            todo.append((i + 1, at + c - 1, got + (c - 1,)))
    if len(ways) != 1:
        raise Bad(f"{len(ways)} ways to share out the blocks")
    at = 0
    for (r, fork, _), c in zip(counts, ways[0]):
        r[fork] = b"".join(body[at:at + c])
        at += c
    return out


def archive(files, flags=0x80, key=None, pack=None, meta=None):
    """[(folder path tuple, name, data, rsrc)] -> an archive. `pack(bytes)`
    returns a packed block or None to store it; `meta(n)` returns n bytes for
    each Finder info and pair of dates, which are not kept without it."""
    d, body, cwd = meta(20) if meta else b"", b"", ()

    def blocks(x):
        r = b""
        for i in range(0, len(x), BLOCK):
            c = x[i:i + BLOCK]
            z = pack(c) if pack else None
            c, packed = (z, True) if z and len(z) < len(c) else (c, False)
            r += frame(xor(c, key) if key else c, packed)
        return r
    for folder, name, data, rsrc in files:
        same = 0
        while same < min(len(cwd), len(folder)) and cwd[same] == folder[same]:
            same += 1
        up = len(cwd) - same
        pre = b""
        if up > 1:
            pre = bytes([0xC0 | (up - 2)])
        todo = [bytes([0x20 | len(x)]) + x + (meta(20) if meta else b"")
                for x in folder[same:]]
        e, tail = 0x10 if meta else 0, b""
        for x, has, one in ((data, 8, 2), (rsrc, 4, 1)):
            if x:
                e |= has
                c = len(x) // BLOCK       # as Diamond counts, see read()
                if c == 0:
                    e |= one
                elif c <= 127:
                    tail += bytes([c])
                else:
                    tail += struct.pack(">H", 0x10000 - c)
        todo.append(bytes([e]) + bytes([len(name)]) + name + b"TEXTttxt" +
                    (meta(8) + meta(6) if meta else b"") + tail)
        if up == 1:
            todo[0] = bytes([todo[0][0] | 0x80]) + todo[0][1:]
        d += pre + b"".join(todo)
        cwd = folder
        body += blocks(data) + blocks(rsrc)
    if key:
        flags |= 8
    if meta:
        flags |= 0x40
    head = b""
    n = 0
    for i in range(0, len(d), BLOCK):
        head += frame(d[i:i + BLOCK], False)
        n += 1
    return bytes([flags | (n - 1)]) + head + body


def cut(blob, room, later=None):
    """An archive as the disks of a set, `room` bytes a disk (`later`, where
    given, every one but the first), as Diamond cuts:
    a block that does not fit goes whole to the next disk, its length word
    staying behind where that did fit."""
    disks = [bytearray([blob[0] | 0x30])]
    at = 1
    while at < len(blob):
        n = abs(struct.unpack(">h", blob[at:at + 2])[0])
        for piece in (blob[at:at + 2], blob[at + 2:at + 2 + n]):
            if len(disks[-1]) + len(piece) > (
                    later if later and len(disks) > 1 else room):
                disks.append(bytearray([blob[0] | 0x10, len(disks) - 1]))
            disks[-1] += piece
        at += 2 + n
    return [bytes(d) for d in disks]
