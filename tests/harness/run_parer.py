#!/usr/bin/env python3
"""run_parer.py — The Parer (src/fmt_parer.c), against files The Parer packed.

    run_parer.py [--macextract BIN] [--manifests]

No other tool reads the format and it holds no checksum. What grades it:

  made-parer-*.mti, .mtl  pared and packed into a library by The Parer 1.5
                       itself on a Macintosh 512K (tools/vmac/parer.py) from
                       synth_parer.subjects(), whose bytes are the oracle
  the second reader    tools/synth_parer.py, written from the program's code
                       before the engine. The Parer unpacked a file that
                       module wrote, byte for byte (parer.py --back), so its
                       writer is evidence too
  synthetic files      its writer, for shapes those files do not have: empty
                       files, one byte value, 256 of them, long runs, output
                       past every buffer, long and accented names

Then what must be refused: a cut at every length (never exit 0), a byte
changed (no crash; how many went unnoticed is printed, because the format
cannot know), and in a library a file of the version before 1.5: named,
refused, and its neighbours read.

**What it cannot see.** A changed byte that decodes: there is no checksum.
Files of the version before 1.5 beyond their refusal. What the Macintosh
shell writes: tests/mac_sink_test.c and the emulator.
"""
import argparse
import hashlib
import json
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import cliexit  # noqa: E402,F401
import synth_parer as P  # noqa: E402

FIX = os.path.join(ROOT, "fixtures")
MAN = os.path.join(FIX, "manifests")
FI = b"TEXTttxt\x01\x00\0\x30\0\x50\0\0"
# Where the three files lay in the window The Parer pared them in: v, h.
AT = {"Both": (0x14, 0x154), "Codes": (0x5A, 0x28), "Rsrc": (0x5A, 0xBE)}
FAILS = []


def fail(msg):
    FAILS.append(msg)
    print("  FAIL", msg)


def run(cli, *args):
    return subprocess.run([cli, *args], capture_output=True, timeout=300)


def fixtures():
    """{fixture: [(name, finfo's first fourteen bytes, data, rsrc)]}"""
    s = P.subjects()

    def want(n):
        t, c, d, r = s[n]
        return n, (t + c).encode() + b"\0\0" + struct.pack(">hh", *AT[n]), d, r
    out = {"made-parer-%s.mti" % n.lower(): [want(n)] for n in s}
    out["made-parer-library.mtl"] = [want(n) for n in s]
    return out


def tree(root):
    out = {}
    for f in os.listdir(root):
        if f.startswith("._"):
            continue
        side = os.path.join(root, "._" + f)
        rs = open(side, "rb").read() if os.path.exists(side) else b""
        out[f] = (open(os.path.join(root, f), "rb").read(), rs)
    return out


def extract(cli, path, tmp):
    out = tempfile.mkdtemp(dir=tmp)
    r = run(cli, "x", "--forks", "hidden", "-o", out, path)
    got = tree(out)
    shutil.rmtree(out)
    return r, got


def check(cli, path, tmp, items):
    """`x` against the items' forks, `l --meta` against their FInfo."""
    r, got = extract(cli, path, tmp)
    want = {n.replace("/", ":"): (d, rs) for n, _, d, rs in items}
    if r.returncode != 0:
        return "exit %d: %s" % (r.returncode, r.stderr.decode()[-200:])
    if got != want:
        return "forks differ: got %s, want %s" % (
            {k: (len(a), len(b)) for k, (a, b) in got.items()},
            {k: (len(a), len(b)) for k, (a, b) in want.items()})
    rows = [ln for ln in run(cli, "l", "--meta", path).stdout.decode()
            .splitlines() if ln.startswith("m")]
    for (n, fi, _, _), row in zip(items, rows):
        if fi.hex().upper() not in row.upper().replace(" ", ""):
            return "%s: FInfo %s not in %r" % (n, fi.hex(), row)
    return None if len(rows) == len(items) else "%d meta rows" % len(rows)


def synthetic(cli, tmp):
    rnd = random.Random(15)
    noise = bytes(rnd.randrange(256) for _ in range(20000))
    shapes = [
        ("empty", b"", b""), ("one", b"\0", b""), ("same", b"\7" * 100000, b""),
        ("noise", noise, noise[::-1]),
        ("skew", bytes(int(rnd.expovariate(.1)) & 255 for _ in range(30000)),
         b"R" * 126 + b"S" * 127 + b"T" * 128),
        ("runs", b"".join(bytes((i & 255,)) * i for i in range(1, 300)), b"x"),
        ("café " + "n" * 58, b"long name", b""),
    ]
    files, all_items = [], []
    for name, d, r in shapes:
        blob = P.pare(name.encode("mac_roman"), FI, d, r)
        if P.unpare(blob)[2:] != (d, r):
            fail("%s: the second reader cannot read its own" % name)
        p = os.path.join(tmp, "s.mti")
        open(p, "wb").write(blob)
        item = (name, FI[:14], d, r)
        bad = check(cli, p, tmp, [item])
        if bad:
            fail("synthetic %s: %s" % (name, bad))
        files.append(blob)
        all_items.append(item)
    p = os.path.join(tmp, "s.mtl")
    open(p, "wb").write(P.library(files))
    bad = check(cli, p, tmp, all_items)
    if bad:
        fail("synthetic library: %s" % bad)
    print("  %d synthetic files, and the library of them" % len(shapes))


def refusals(cli, fx, tmp):
    p = os.path.join(tmp, "r.mti")
    a = P.pare(b"a", FI, b"abcabc" * 9 + b"\0" * 300, b"rsrc")
    old = P.pare_old(b"before", FI, b"data", b"")[0]
    old += b" " * (P.HDR - len(old))
    lib = P.library([a, a])
    for what, blob in (("file", a), ("library", lib)):
        for n in range(len(blob)):
            open(p, "wb").write(blob[:n])
            r = run(cli, "t", p)
            if r.returncode == 0 or r.returncode < 0:
                fail("%s cut at %d of %d: exit %d"
                     % (what, n, len(blob), r.returncode))
    print("  every cut of a file (%d) and a library (%d) refused"
          % (len(a), len(lib)))
    quiet = 0
    for at in range(54, len(a)):
        open(p, "wb").write(a[:at] + bytes((a[at] ^ 0x21,)) + a[at + 1:])
        r = run(cli, "t", p)
        if r.returncode < 0:
            fail("byte %d changed: signal %d" % (at, -r.returncode))
        quiet += r.returncode == 0
    print("  %d bytes changed one at a time, %d of them unnoticed"
          % (len(a) - 54, quiet))
    open(p, "wb").write(P.library([a, old, a.replace(b"\x01a", b"\x01c", 1)]))
    r, got = extract(cli, p, tmp)
    if r.returncode == 0 or sorted(k for k, v in got.items() if v[0]) != ["a", "c"]:
        fail("a library with an older file: exit %d, %s"
             % (r.returncode, sorted(got)))
    if b"before" not in run(cli, "l", p).stdout:
        fail("a file of the version before is not named")
    # The same in a library The Parer packed: Rsrc, an older-style file
    # written here (tools/vmac/parer.py, Old4), Rsrc again.
    p = os.path.join(fx, "made-parer-mixed.mtl")
    if os.path.exists(p):
        r = run(cli, "l", p).stdout.decode()
        t = run(cli, "t", p)
        if r.count(" Rsrc") != 2 or "Old4.out" not in r or t.returncode == 0 \
                or b"1 of 3 entries failed" not in t.stderr:
            fail("made-parer-mixed.mtl: exit %d, %r" % (t.returncode, r))


def manifest(name, blob, items):
    def h(b):
        return hashlib.sha256(b).hexdigest()
    return {
        "entries": [{
            "creator": fi[4:8].decode("mac_roman"), "data_sha256": h(d),
            "data_size": len(d), "finder_flags": int.from_bytes(fi[8:10], "big"),
            "name": n, "rsrc_sha256": h(r), "rsrc_size": len(r),
            "type": fi[:4].decode("mac_roman")} for n, fi, d, r in items],
        "fixture": name, "format": "The Parer",
        "oracle": "the files The Parer packed (tests/harness/run_parer.py)",
        "sha256": h(blob), "size": len(blob)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build", "macextract"))
    ap.add_argument("--fixtures", default=FIX)
    ap.add_argument("--manifests", action="store_true")
    a = ap.parse_args()
    cli = os.path.abspath(a.macextract)
    tmp = tempfile.mkdtemp(prefix="parer-")
    try:
        have = 0
        for name, items in fixtures().items():
            path = os.path.join(a.fixtures, name)
            if not os.path.exists(path):
                print("  %s: not here" % name)
                continue
            have += 1
            blob = open(path, "rb").read()
            if a.manifests:
                with open(os.path.join(MAN, name + ".json"), "w") as f:
                    f.write(json.dumps(manifest(name, blob, items), indent=1,
                                       sort_keys=True) + "\n")
            bad = check(cli, path, tmp, items)
            if bad:
                fail("%s: %s" % (name, bad))
            for f, (n, fi, d, r) in zip(P.unlibrary(blob) if name.endswith(".mtl")
                                        else [blob], items):
                if P.unpare(f)[2:] != (d, r) or f[128:142] != fi:
                    fail("%s: the second reader differs on %s" % (name, n))
            # The control: an expectation changed has to fail.
            n, fi, d, r = items[0]
            if not check(cli, path, tmp, [(n, fi, d + b"!", r)] + items[1:]):
                fail("a changed expectation passed: control")
        print("  %d of The Parer's own files" % have)
        synthetic(cli, tmp)
        refusals(cli, a.fixtures, tmp)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("run_parer: %s" % ("FAILED (%d)" % len(FAILS) if FAILS else "OK"))
    return 1 if FAILS else 0


if __name__ == "__main__":
    sys.exit(main())
