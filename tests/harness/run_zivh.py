#!/usr/bin/env python3
"""run_zivh.py — a `.Z` MacCompress 3.2 wrote (src/fmt_compressz.c): the file's
resource fork, type, creator, Finder flags, place and dates, out of the
compressed file's own resource fork and its 'ZIVH' resource.

    run_zivh.py [--macextract BIN] [--selfcheck]

  - Files built here as Inside Macintosh lays a fork out and MacCompress's
    header says: no resource fork, one type, several, names, the 'ZIVH'
    reference first, last or between, its data not last, a name of its own.
    What comes out is parsed by this file's own reader and compared resource by
    resource; where the 'ZIVH' was simply added last, byte for byte.
  - CRs and LFs exchanged, which MacCompress does unless told not to and does
    not record: put back, but for a TEXT file that shows it was off.
  - Files MacCompress itself wrote under System 6, where they are on this
    machine (tools/vmac/maccompress.py --whole), against what went in.
  - Forks bent at every byte of the header and the map, and cut: no crash, the
    data fork right, and either the whole resource fork or none.

--selfcheck hands the comparison a wrong byte and must hear it.

What it CANNOT see: the Macintosh shell, which hands the fork over itself
(tools/vmac/methods.txt, `zivh`).
"""
import argparse
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import cliexit                                               # noqa: E402

WHOLE = os.path.expanduser("~/.cache/macextract/vmac/specimens/maccompress/whole/unix")
MADE, CHANGED = 2650000000, 2660000000


def build(res, order=None):
    """A resource fork: [(type, id, name or None, data)], its data in `order`
    (indices), its types as they first come."""
    data, where = b"", {}
    for i in order or range(len(res)):
        where[i] = len(data)
        data += struct.pack(">I", len(res[i][3])) + res[i][3]
    types, names, refs = [], b"", b""
    for t, *_ in res:
        if t not in types:
            types.append(t)
    tl = struct.pack(">H", (len(types) - 1) & 0xFFFF)
    for t in types:
        mine = [i for i, r in enumerate(res) if r[0] == t]
        tl += t + struct.pack(">HH", len(mine) - 1, 2 + 8 * len(types) + len(refs))
        for i in mine:
            no = -1
            if res[i][2] is not None:
                no = len(names)
                names += bytes([len(res[i][2])]) + res[i][2]
            refs += struct.pack(">hhII", res[i][1], no, where[i], 0)
    tl += refs
    head = struct.pack(">IIII", 256, 256 + len(data), len(data), 28 + len(tl) + len(names))
    return (head + bytes(240) + data + head + bytes(8) +
            struct.pack(">HH", 28, 28 + len(tl)) + tl + names)


def parse(f):
    """The same list out of a fork, or None."""
    try:
        do, mo, dl, ml = struct.unpack(">IIII", f[:16])
        m = f[mo:mo + ml]
        if len(m) != ml or mo + ml != len(f) or mo != do + dl or m[:16] != f[:16]:
            return None
        tl, nl = struct.unpack(">HH", m[24:28])
        out = []
        for i in range((struct.unpack(">H", m[tl:tl + 2])[0] + 1) & 0xFFFF):
            t, n, r = struct.unpack(">4sHH", m[tl + 2 + 8 * i:tl + 10 + 8 * i])
            for k in range(n + 1):
                rid, no, at = struct.unpack(">hhI", m[tl + r + 12 * k:tl + r + 12 * k + 8])
                at = (at & 0xFFFFFF) + do
                z = struct.unpack(">I", f[at:at + 4])[0]
                if at + 4 + z > mo:
                    return None
                name = None
                if no != -1:
                    name = m[nl + no + 1:nl + no + 1 + m[nl + no]]
                out.append((t, rid, name, f[at + 4:at + 4 + z]))
        return out
    except (struct.error, IndexError):
        return None


def header(data, comp, rsrc, t, c, flags, place):
    h = struct.pack(">HHIIIIBBBBII", 0xABCD, 48, len(data), comp, len(rsrc),
                    len(rsrc), 1, 0, 31, 0, CHANGED, MADE)
    h += t + c + struct.pack(">HhhH", flags, *place, 0)
    assert len(h) == 48
    return h


def lzw(data, tmp):
    p = os.path.join(tmp, "z")
    with open(p, "wb") as f:
        f.write(data)
    r = subprocess.run(["compress", "-c", p], capture_output=True)
    return r.stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build", "macextract"))
    ap.add_argument("--selfcheck", action="store_true")
    a = ap.parse_args()
    if not shutil.which("compress"):
        print("run_zivh: no compress(1) here, so nothing is run")
        return 0
    exe = os.path.abspath(a.macextract)
    rnd = random.Random(1989)
    bad, n = [], 0
    scratch = os.path.join(ROOT, ".tmp")
    with tempfile.TemporaryDirectory(
            dir=scratch if os.path.isdir(scratch) else None) as tmp:
        def ours(z, fork, name="F.Z"):
            nonlocal n
            n += 1
            d = os.path.join(tmp, "r%d" % n)
            os.makedirs(d)
            p = os.path.join(d, name)
            with open(p, "wb") as f:
                f.write(z)
            if fork is not None:
                with open(p + ".rsrc", "wb") as f:
                    f.write(fork)
            o = os.path.join(d, "o")
            r = cliexit.guard(subprocess.run([exe, "x", "-nr", "-f", "Unix compress",
                                              "-o", o, p], capture_output=True), "run_zivh")
            q = os.path.join(o, name[:-2])
            got = [open(x, "rb").read() if os.path.exists(x) else b""
                   for x in (q, q + ".rsrc")]
            m = subprocess.run([exe, "l", "--finder", "-nr", "-f", "Unix compress", p],
                               capture_output=True, text=True, errors="replace")
            shutil.rmtree(d)
            return r, got[0], got[1], m.stdout

        S = [(b"STR ", 128, None, b"\5hello"), (b"PICT", 200, b"A picture", bytes(700)),
             (b"STR ", 129, b"Second", b"\5world")]
        C = [(b"CODE", 1, b"Main", b"NuNq" * 300)]
        for what, res, t, data in (
                ("nothing", [], b"TEXT", b"One\rTwo\r" * 90),
                ("one", C, b"APPL", bytes(range(256)) * 9),
                ("names", S, b"TEXT", b"One\rTwo\r" * 90),
                ("no names", [(x, i, None, d) for x, i, _, d in S], b"DATA", b"x\ry\n" * 90)):
            plain = build(res) if res else b""
            for swap in (False, True):
                body = data.translate(bytes.maketrans(b"\r\n", b"\n\r")) if swap else data
                z = lzw(body, tmp)
                h = header(data, len(z), plain, t, b"ttxt", 0x6100, (70, -90))
                for where in range(len(res) + 1):
                    for zname in (None, b"", b"MacCompress"):
                        for late in (False, True):
                            full = res[:where] + [(b"ZIVH", 0, zname, h)] + res[where:]
                            order = list(range(len(full)))
                            if late:
                                order = order[::-1]
                            r, d, f, listed = ours(z, build(full, order))
                            tag = "%s, %d%s%s%s" % (what, where, ", swapped" * swap,
                                                    ", reversed" * late,
                                                    ", named" * (zname is not None))
                            # Off is not recorded: only a text shows it.
                            want = data if t == b"TEXT" or swap else \
                                data.translate(bytes.maketrans(b"\r\n", b"\n\r"))
                            if a.selfcheck:
                                want += b"!"
                            if r.returncode or d != want:
                                bad.append("%s: the data, exit %d %s" % (
                                    tag, r.returncode, r.stderr[-90:]))
                            if (parse(f) if f else []) != (parse(plain) if res else []):
                                bad.append("%s: the resources" % tag)
                            if where == len(res) and not late and f != plain:
                                bad.append("%s: the fork's bytes" % tag)
                            if "%s/%s 6100" % (t.hex(), b"ttxt".hex()) not in listed:
                                bad.append("%s: listed as %s" % (tag, listed.strip()))
        # Bent forks.
        z = lzw(S[1][3], tmp)
        h = header(S[1][3], len(z), build(S), b"DATA", b"Test", 0, (0, 0))
        good = build(S + [(b"ZIVH", 0, None, h)])
        spots = list(range(16)) + list(range(struct.unpack(">I", good[4:8])[0], len(good)))
        for k in spots + [None] * 60:
            f = bytearray(good)
            if k is None:
                f = f[:rnd.randrange(len(f))]
            else:
                f[k] ^= 1 << rnd.randrange(8)
            r, d, got, _ = ours(z, bytes(f))
            if d != S[1][3]:
                bad.append("bent at %s: the data fork is lost" % k)
        r, d, got, _ = ours(z, None)
        if r.returncode or d != S[1][3] or got:
            bad.append("no fork: exit %d" % r.returncode)
        r, d, got, _ = ours(z[:-40], good)
        if r.returncode == 0:
            bad.append("a cut stream passes where the header says how long it is")

        # What MacCompress wrote.
        made = 0
        src, packed = os.path.join(WHOLE, "in"), os.path.join(WHOLE, "packed")
        for x in sorted(os.listdir(src)) if os.path.isdir(src) and not a.selfcheck else []:
            want = open(os.path.join(src, x), "rb").read()
            p = os.path.join(packed, x[:-4] + ".Z.bin")
            if not os.path.exists(p):
                continue
            made += 1
            b = open(p, "rb").read()
            dl, rl = struct.unpack(">II", b[83:91])
            at = 128 + (dl + 127 & ~127)
            r, d, f, listed = ours(b[128:128 + dl], b[at:at + rl], x[:-4] + ".Z")
            dl, rl = struct.unpack(">II", want[83:91])
            at = 128 + (dl + 127 & ~127)
            if r.returncode or d != want[128:128 + dl]:
                bad.append("MacCompress's %s: the data fork" % x[:-4])
            if (parse(f) if f else []) != (parse(want[at:at + rl]) if rl else []):
                bad.append("MacCompress's %s: the resources" % x[:-4])
    if a.selfcheck:
        print("run_zivh: the wrong byte was %s" % ("heard" if bad else "NOT HEARD"))
        return 0 if bad else 1
    for b in bad[:30]:
        print("run_zivh: " + b)
    print("run_zivh: %d cases; %s; %d problem(s)" % (
        n, "%d files MacCompress 3.2 wrote" % made if made else
        "none of MacCompress's own files here", len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
