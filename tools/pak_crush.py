#!/usr/bin/env python3
"""pak_crush.py — PAK's own Crushed reader, modelled, to measure against.

ARC method 10 as PAK 2.51's self-extractor decodes it (8086 code, stub
segment 0xa8 offset 0x0b3; docs/formats/arc-container-and-coders.md,
*Method 10, Crushed*), run over every Crushed member of the archives
given. For each member: whether the bytes match the stored CRC-16 and
length, and how often the places this reader and XADMaster's differ
are reached:

  beyond         a code naming a string past the last one numbered
                 (PAK's reader writes 0xFF; XADMaster reads it as the
                 string not yet in the table)
  onpath         a replaced entry on the current code's own chain
                 (XADMaster replaces before it decodes; PAK after)
  run_after_esc  an RLE90 run straight after an escaped 0x90, where
                 PAK's and ARC 5.21's filter repeat the byte before it
                 and unc_internal.h's repeats 0x90
  esc0           escaped 0x90s, for scale

Usage: tools/pak_crush.py ARCHIVE...   (exit 1 if any member is wrong)

What it cannot see: anything PAK did not write; the archives here are
tools/pak.py's seven and the corpus's arc2pak1.pak.

SPDX-License-Identifier: 0BSD
"""
import struct
import sys

FULL = 0x1EFF


def crc16(b):
    c = 0
    for x in b:
        c ^= x
        for _ in range(8):
            c = (c >> 1) ^ 0xA001 if c & 1 else c >> 1
    return c


def crush(data, stats):
    parent = [0] * (FULL + 1)
    char = [0] * (FULL + 1)
    usage = [0] * (FULL + 1)
    ring = [0] * 500
    width, bump, flagged = 1, 2, 1
    numsym, prev, ridx, strings, scan = 0, 0, 0, 0, 1
    pend, lastc, esc90 = 0, 0, 0
    pos, bit = 0, 0
    out = bytearray()

    def bits(n):
        nonlocal pos, bit
        v = 0
        for i in range(n):
            if pos >= len(data):
                raise EOFError
            v |= ((data[pos] >> bit) & 1) << i
            bit += 1
            if bit == 8:
                bit, pos = 0, pos + 1
        return v

    while True:
        try:
            if flagged:
                flag = bits(1)
                code = bits(width if flag else 8)
                if not flag:
                    code = -code - 1
            else:
                code = bits(width) - 0x100
        except EOFError:
            break
        if code == 0:
            break
        s, st = code, []
        if s > numsym:
            stats["beyond"] += 1
            s = 0
        while s > 0:
            usage[s] = 4
            st.append(char[s])
            s = parent[s]
        first = (-s - 1) & 0xFF
        st.append(first)
        for c in reversed(st):
            if pend:
                pend = 0
                if c == 0:
                    out.append(0x90)
                    stats["esc0"] += 1
                    esc90 = 1
                    continue
                if esc90:
                    stats["run_after_esc"] += 1
                out.extend(bytes([lastc]) * (c - 1))
            elif c == 0x90:
                pend = 1
            else:
                out.append(c)
                lastc, esc90 = c, 0
        if prev == 0:
            prev = code
            continue
        if ring[ridx]:
            strings -= 1
        ring[ridx] = 1 if code > 0 else 0
        if code > 0:
            strings += 1
        ridx = 0 if ridx == 499 else ridx + 1
        want = 1 if strings < 375 else 0
        if want != flagged:
            flagged = want
            bump = (1 << width) - (0 if flagged else 0x100)
        if numsym == FULL:
            si, best, ent = scan, 0x101, 0
            while True:
                si = 1 if si == FULL else si + 1
                if usage[si] < best:
                    ent, best = si, usage[si]
                usage[si] = (usage[si] - 1) & 0xFF
                if usage[si] == 0 or si == scan:
                    break
            scan = si
            p = code
            while p > 0:
                if p == ent:
                    stats["onpath"] += 1
                    break
                p = parent[p]
        else:
            numsym += 1
            ent = numsym
            if numsym >= bump:
                width += 1
                bump = (1 << width) - (0 if flagged else 0x100)
        parent[ent], char[ent], usage[ent] = prev, first, 2
        prev = code
    return bytes(out)


def members(path):
    d = open(path, "rb").read()
    off = 0
    while off + 29 <= len(d) and d[off] == 0x1A and d[off + 1] != 0:
        method = d[off + 1]
        name = d[off + 2:off + 15].split(b"\0")[0].decode("latin1")
        csize, _dt, _tm, crc = struct.unpack("<IHHH", d[off + 15:off + 25])
        usize = struct.unpack("<I", d[off + 25:off + 29])[0]
        yield method, name, crc, usize, d[off + 29:off + 29 + csize]
        off += 29 + csize


def main(paths):
    keys = ("beyond", "onpath", "run_after_esc", "esc0")
    tot = dict.fromkeys(keys, 0)
    bad = n = 0
    for p in paths:
        for method, name, crc, usize, body in members(p):
            if method != 0x0A:
                continue
            st = dict.fromkeys(keys, 0)
            out = crush(body, st)
            ok = len(out) == usize and crc16(out) == crc
            bad += not ok
            n += 1
            for k in keys:
                tot[k] += st[k]
            print("%-24s %-13s %7d %s" % (p.split("/")[-1], name, usize,
                                          "ok" if ok else "WRONG"))
    print("%d member(s), %d wrong; %s" % (
        n, bad, ", ".join("%s %d" % (k, tot[k]) for k in keys)))
    return 1 if bad or not n else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
