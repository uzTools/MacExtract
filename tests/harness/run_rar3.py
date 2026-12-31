#!/usr/bin/env python3
"""run_rar3.py — RAR 3 to 7 (src/fmt_rar3.c, fmt_rar_ppm.c, fmt_rar5.c, the
AES keys, BLAKE2sp), against the programs that wrote it.

    run_rar3.py [--macextract BIN] [--manifests]

What grades it:

  made-r3-*, made-r5-*   packed by RAR 3.93 and 6.24 for Linux from
                      tools/rar_subjects.py's files, whose bytes are the
                      oracle, a switch for each part of the format
  the rest of its MATRIX  where the specimen cache has it (`made`): every
                      filter, PPMd at orders 8 to 63, windows of 64 KB and
                      4 MB under a 5 MB file, solid chains, ciphers, sets,
                      RAR 5.40's and 7.11's own
  BLAKE2sp            hashlib's BLAKE2s, its tree made by hand
  synthetic archives  containers written here, for shapes RAR does not make

Then memory: PPMd in less than the archive names must give the right bytes or
refuse. And what must be refused: cuts, changed bits, wrong passwords, a set
short of a part.

**What it cannot see.** What the Macintosh shell writes, or how it finds a
set's parts. Two filters over one stretch: refused, and RAR has not been seen
to write it. RAR 7's method for dictionaries past 4 GB: refused. A password
past ASCII.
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
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import cliexit  # noqa: E402
import rar_subjects as R  # noqa: E402
import synth_rar as S  # noqa: E402

FIX = os.path.join(ROOT, "fixtures")
CACHE = os.path.join(R.RARS, "made")
CORE = ("r3-small.rar", "r3-text.rar", "r3-two.rar", "r3-ia64.rar", "r3-rgb.rar",
        "r3-ppm.rar", "r3-hp.rar", "r3-vol.rar", "r5-small.rar", "r5-solid.rar",
        "r5-blake.rar", "r5-hp.rar", "r5-vol.rar")
MANIFESTS = ("r3-small.rar", "r3-text.rar", "r3-two.rar", "r5-small.rar",
             "r5-blake.rar")
FAILS = []
DATA = {k: v() for k, v in R.FILES.items() if k not in ("big.bin", "long.txt")}


def fail(msg):
    FAILS.append(msg)
    print("  FAIL", msg)


def run(cli, *args):
    return subprocess.run([cli, *args], capture_output=True, timeout=300)


def data(name):
    if name not in DATA:
        DATA[name] = R.FILES[name]()
    return DATA[name]


def files(name):
    """Where the archive (or the parts of the set) `name` is: [] if nowhere."""
    for where, pre in ((FIX, "made-"), (CACHE, "")):
        if os.path.isdir(where):
            got = R.parts(where, pre + name)
            if got:
                return [os.path.join(where, f) for f in got]
    return []


def extract(cli, path, tmp, pw=None, *more):
    out = tempfile.mkdtemp(dir=tmp)
    r = run(cli, "x", "--forks", "hidden", *(["-p", pw] if pw else []), *more,
            "-o", out, path)
    got = {}
    for d, _, names in os.walk(out):
        for f in names:
            p = os.path.join(d, f)
            if not f.startswith("._") and not f.endswith(".comment.txt"):
                got[os.path.relpath(p, out)] = open(p, "rb").read()
    shutil.rmtree(out)
    return r, got


def check(cli, path, tmp, want, pw=None):
    r, got = extract(cli, path, tmp, pw)
    if r.returncode:
        return "exit %d: %s" % (r.returncode, r.stderr.decode()[-200:])
    if got != want:
        return "files differ: got %s, want %s" % (
            {k: len(v) for k, v in got.items()}, {k: len(v) for k, v in want.items()})
    return None


# ---- RAR 5 containers -------------------------------------------------------

def vint(v):
    out = b""
    while v > 127:
        out += bytes([v & 127 | 128])
        v >>= 7
    return out + bytes([v])


def block5(kind, flags, body, extra=b"", blob=b""):
    h = vint(kind) + vint(flags | bool(extra) | (2 if blob else 0))
    if extra:
        h += vint(len(extra))
    if blob:
        h += vint(len(blob))
    h += body + extra
    h = vint(len(h)) + h
    return struct.pack("<I", zlib.crc32(h)) + h + blob


def record(kind, body):
    r = vint(kind) + body
    return vint(len(r)) + r


def member5(name, blob, crc=True, extra=b"", how=0, size=None, flags=0, has=0,
            kind=2):
    f = (4 if crc else 0) | has
    body = vint(f) + vint(len(blob) if size is None else size) + vint(0o100644)
    if crc:
        body += struct.pack("<I", zlib.crc32(blob))
    return block5(kind, flags, body + vint(how) + vint(1) + vint(len(name)) + name,
                  extra, blob)


def archive5(members, flags=0):
    return b"Rar!\x1a\x07\1\0" + block5(1, 0, vint(flags)) + b"".join(members) + \
        block5(5, 0, vint(0))


def blake2sp(b):
    leaf = [hashlib.blake2s(digest_size=32, fanout=8, depth=2, node_offset=i,
                            node_depth=0, inner_size=32, last_node=i == 7)
            for i in range(8)]
    for i in range(0, len(b), 64):
        leaf[i // 64 % 8].update(b[i:i + 64])
    root = hashlib.blake2s(digest_size=32, fanout=8, depth=2, node_offset=0,
                           node_depth=1, inner_size=32, last_node=True)
    for h in leaf:
        root.update(h.digest())
    return root.digest()


def wide(plain, name):
    """RAR 3's Unicode name behind the plain one, each of its four codings used
    where it can be."""
    high = 0x04
    ops, i = [], 0
    while i < len(name):
        run_ = 0
        while i + run_ < min(len(name), len(plain)) and run_ < 129 and \
                ord(name[i + run_]) == plain[i + run_]:
            run_ += 1
        c = ord(name[i])
        if run_ >= 2:
            ops.append((3, bytes([run_ - 2])))
            i += run_
            continue
        ops.append((0, bytes([c])) if c < 256 else
                   (1, bytes([c & 255])) if c >> 8 == high else
                   (2, struct.pack("<H", c)))
        i += 1
    out = bytes([high])
    for k in range(0, len(ops), 4):
        four = ops[k:k + 4]
        out += bytes([sum(o << (6 - 2 * j) for j, (o, _) in enumerate(four))])
        out += b"".join(b for _, b in four)
    return plain + b"\0" + out


def member3(name, blob, flags=0, more=b"", **kw):
    """A stored member as RAR 3 heads it: what goes behind the name."""
    m = S.member(name, blob, ver=29, host=kw.pop("host", 2), **kw)
    n = 32 + len(name)
    h = bytearray(m[2:n] + more)
    struct.pack_into("<H", h, 1, struct.unpack_from("<H", h, 1)[0] | flags)
    struct.pack_into("<H", h, 3, n + len(more))
    return struct.pack("<H", zlib.crc32(h) & 0xFFFF) + bytes(h) + m[n:]


def synthetic(cli, tmp):
    p = os.path.join(tmp, "s.rar")
    text = b"A stored member.\r\n" * 30
    uni = "файл and café •.txt"
    plain = uni.encode("ascii", "replace").replace(b"?", b"_")
    shapes = [
        ("RAR 5, nothing in it", archive5([]), {}),
        ("RAR 5, stored", archive5([member5(b"d/a", text), member5(b"e", b"")]),
         {"d/a": text, "e": b""}),
        ("RAR 5, a service with an unknown name between",
         archive5([member5(b"XYZ", b"12345", kind=3), member5(b"a", text)]),
         {"a": text}),
        ("RAR 5, a type to come between",
         archive5([block5(9, 4, b"\1\2\3", b"", b"data"), member5(b"a", text)]),
         {"a": text}),
        ("RAR 5, an unknown record", archive5([member5(b"a", text,
                                                       extra=record(77, b"zz"))]),
         {"a": text}),
        ("RAR 5, a link", archive5([
            member5(b"l", b"", extra=record(5, vint(1) + vint(0) + vint(1) + b"a")),
            member5(b"a", text)]), {"a": text}),
        ("a Unicode name in RAR 3's writing",
         S.archive([member3(wide(plain, uni), text, 0x200)]), {uni: text}),
        ("a UTF-8 name that says so",
         S.archive([member3(uni.encode(), text, 0x200)]), {uni: text}),
        ("a time behind the name",
         S.archive([member3(b"a", text, 0x1000, b"\0\xf0\1\2\3")]), {"a": text}),
    ]
    for n in (0, 1, 63, 64, 65, 448, 511, 512, 513, 1024, 1025, 40000):
        b = R.noise(n, n)
        shapes.append(("BLAKE2sp of %d bytes" % n, archive5(
            [member5(b"a", b, crc=False, extra=record(2, vint(0) + blake2sp(b)))]),
            {"a": b}))
    for what, blob, want in shapes:
        open(p, "wb").write(blob)
        bad = check(cli, p, tmp, want)
        if bad:
            fail("%s: %s" % (what, bad))
    good = member5(b"b", text)
    # To the member behind it, which RAR does not write, and before it.
    link = member5(b"a", b"", extra=record(5, vint(4) + vint(0) + vint(1) + b"b"))
    for ms in ([link, good], [good, link]):
        open(p, "wb").write(archive5(ms))
        r, got = extract(cli, p, tmp)
        if r.returncode or got.get("a") != text or got.get("b") != text:
            fail("a hard link: exit %d %r" % (r.returncode, r.stderr[-120:]))
    bad = record(2, vint(0) + blake2sp(text)[:-1] + b"\0")
    for what, m, why in (
            ("a BLAKE2sp that is another's",
             member5(b"a", text, crc=False, extra=bad), b"checksum"),
            ("no checksum at all", member5(b"a", text, crc=False), b"checksum"),
            ("RAR 7's method", member5(b"a", text, how=1 | 3 << 7), b"not"),
            ("a length of 5 GB", member5(b"a", text, size=5 << 30), b"not"),
            ("a length not known", member5(b"a", text, has=8), b"not"),
            ("a hard link to no file here", member5(b"a", b"", extra=record(
                5, vint(4) + vint(0) + vint(1) + b"c")), b"not"),
            ("a hard link to itself", member5(b"a", b"", extra=record(
                5, vint(4) + vint(0) + vint(1) + b"a")), b"not")):
        open(p, "wb").write(archive5([m, good]))
        r, got = extract(cli, p, tmp)
        if r.returncode == 0 or got.get("b") != text or why not in r.stderr:
            fail("%s, then a good member: exit %d %r" % (what, r.returncode,
                                                         r.stderr[-120:]))
    return len(shapes)


def sets(cli, tmp):
    """A set opened at each of its parts, and short of each."""
    n = 0
    for name in ("r3-vol.rar", "r5-vol.rar", "r3-volold.rar", "r3-volhp.rar",
                 "r5-volhp.rar"):
        paths = files(name)
        if not paths:
            continue
        _, _, packed, pw = R.MATRIX[name]
        want = {k: data(k) for k in packed}
        d = os.path.join(tmp, "set-" + name)
        os.makedirs(d)
        for x in paths:
            shutil.copy(x, d)
        here = sorted(os.listdir(d))
        for x in here:
            bad = check(cli, os.path.join(d, x), tmp, want, pw)
            n += 1
            if bad:
                fail("%s opened at %s: %s" % (name, x, bad))
        for x in here:
            os.rename(os.path.join(d, x), os.path.join(tmp, "away"))
            y = [y for y in here if y != x][0]
            r, _ = extract(cli, os.path.join(d, y), tmp, pw)
            if r.returncode == 0:
                fail("%s without %s: exit 0" % (name, x))
            os.rename(os.path.join(tmp, "away"), os.path.join(d, x))
    return n


def memory(cli, tmp):
    """PPMd in an arena smaller than the archive names, and windows."""
    ok = refused = 0
    for name in ("r3-text.rar", "r3-ppm.rar", "r3-ppmhi.rar", "r3-ppmbig.rar"):
        paths = files(name)
        if not paths:
            continue
        want = {k: data(k) for k in R.MATRIX[name][2]}
        for kb in (120, 200, 300, 400, 600, 900, 1400, 3000):
            r, got = extract(cli, paths[0], tmp, None, "--budget", "%dK" % kb)
            if cliexit.crash(r):
                fail("%s in %d KB: %s" % (name, kb, cliexit.crash(r)))
            if r.returncode == 0:
                ok += 1
                if got != want:
                    fail("%s in %d KB: exit 0 and other bytes" % (name, kb))
            else:
                refused += 1
                if b"memory" not in r.stderr:
                    fail("%s in %d KB: %r" % (name, kb, r.stderr[-120:]))
    if ok and not refused or refused and not ok:
        fail("every PPMd run went the same way: %d, %d" % (ok, refused))
    return ok, refused


def refusals(cli, tmp):
    p = os.path.join(tmp, "r.rar")
    rng = random.Random(30)
    for name in ("r3-small.rar", "r3-text.rar", "r5-small.rar", "r5-blake.rar",
                 "r3-hp.rar", "r5-hp.rar"):
        paths = files(name)
        if not paths:
            continue
        b = open(paths[0], "rb").read()
        _, _, packed, pw = R.MATRIX[name]
        want = {k: data(k) for k in packed}
        opt = ["-p", pw] if pw else []
        count = 6 if pw else 40             # a key is a tenth of a second
        for n in [rng.randrange(8, len(b) - 30) for _ in range(count)]:
            open(p, "wb").write(b[:n])
            r, got = extract(cli, p, tmp, pw)
            why = cliexit.crash(r)
            if why or (r.returncode == 0 and got == want):
                fail("%s cut at %d: %s" % (name, n, why or "exit 0, whole"))
        quiet = 0
        for _ in range(count * 3):
            q = bytearray(b)
            q[rng.randrange(8, len(q))] ^= 1 << rng.randrange(8)
            open(p, "wb").write(q)
            r, got = extract(cli, p, tmp, pw)
            why = cliexit.crash(r)
            if why:
                fail("%s with a bit changed: %s" % (name, why))
            if r.returncode == 0:
                quiet += 1
                if any(got.get(k, v) != v for k, v in want.items()):
                    fail("%s: other bytes came out, and exit 0" % name)
        print("  %s: %d bits changed one at a time, %d of them unnoticed"
              % (name, count * 3, quiet))
        del opt
    for name in ("r3-crypt.rar", "r3-cryptst.rar", "r3-hp.rar", "r5-crypt.rar",
                 "r5-hp.rar"):
        paths = files(name)
        for pw in (None, "hushnoW") if paths else ():
            r, _ = extract(cli, paths[0], tmp, pw)
            if r.returncode == 0 or b"password" not in r.stderr:
                fail("%s under %r: exit %d, %r" % (name, pw, r.returncode,
                                                   r.stderr[-90:]))


def manifest(name, path):
    def h(b):
        return hashlib.sha256(b).hexdigest()
    blob = open(path, "rb").read()
    return {
        "entries": [{"creator": "", "data_sha256": h(data(n)),
                     "data_size": len(data(n)), "finder_flags": 0, "name": n,
                     "rsrc_sha256": h(b""), "rsrc_size": 0, "type": ""}
                    for n in sorted(R.MATRIX[name][2])],
        "fixture": "made-" + name, "format": "RAR",
        "oracle": "the files RAR packed (tests/harness/run_rar3.py)",
        "sha256": h(blob), "size": len(blob)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build", "macextract"))
    ap.add_argument("--manifests", action="store_true")
    a = ap.parse_args()
    cli = os.path.abspath(a.macextract)
    have, core = 0, 0
    with tempfile.TemporaryDirectory(prefix="rar3-") as tmp:
        for name, (_, _, packed, pw) in R.MATRIX.items():
            paths = files(name)
            if not paths or paths[0].endswith(".sfx"):  # a Linux program
                if name in CORE:
                    print("  made-%s: not here" % name)
                continue
            have += 1
            core += name in CORE and paths[0].startswith(FIX)
            want = {k: data(k) for k in packed}
            bad = check(cli, paths[0], tmp, want, pw)
            if bad:
                fail("%s: %s" % (name, bad))
            if a.manifests and name in MANIFESTS:
                with open(os.path.join(FIX, "manifests", "made-" + name + ".json"),
                          "w") as f:
                    f.write(json.dumps(manifest(name, paths[0]), indent=1,
                                       sort_keys=True) + "\n")
        if not have:
            print("run_rar3: SKIP, no made-r3-*, made-r5-* fixture here")
            return 77
        # A control: the comparison must be able to fail.
        k = sorted(want)[0]
        want[k] += b"!"
        if not check(cli, paths[0], tmp, want, pw):
            fail("a changed expectation passed: control")
        shapes = synthetic(cli, tmp)
        opened = sets(cli, tmp)
        fit, short = memory(cli, tmp)
        refusals(cli, tmp)
    if FAILS:
        print("run_rar3: %d FAILED" % len(FAILS))
        return 1
    print("run_rar3: %d archives RAR wrote (%d of the %d fixtures) give back what "
          "they were made from, %d synthetic ones, a set opened at any part (%d); "
          "PPMd short of memory right %d times, refused %d"
          % (have, core, len(CORE), shapes, opened, fit, short))
    return 0


if __name__ == "__main__":
    sys.exit(main())
