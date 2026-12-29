#!/usr/bin/env python3
"""run_splitters.py — Split & Join's, SplitIt!'s and SplitsVille's pieces
(src/fmt_asdgseg_probe.c, src/fmt_fragseg_probe.c, src/fmt_svseg_probe.c).

    run_splitters.py [--macextract BIN]

Nothing else reads any of the three programs' pieces. What grades the engine:

  made-asdg-*, made-splitit-*   pieces Split & Join 1.2.1 (System 6.0.8) and
                    SplitIt! 2.0 (System 7.0.1) cut on Mini vMac from files
                    made here, whose bytes are the oracle
                    (specimens/splitters/truth in the cache).
  made-splitsville-*   the same of SplitsVille 1.0.1 (System 7.0.1;
                    specimens/splitsville/truth): a set whose header counts a
                    piece too few, one that counts one too many, one whose
                    last piece is empty, one without the reassembler.
  the writer        tools/synth_splitters.py, written from the programs'
                    code, has to make those same pieces, byte for byte; what
                    it makes after that stands for the programs.
  sets made by it   random forks, empty and odd ones too, cut into 1 to 256
                    pieces, opened at any piece or, SplitIt!'s, the first.

Then what must not pass for a whole file: a piece missing, a byte changed
(Split & Join's sums; in the other two, which have none, it is counted and
printed), a piece of the wrong length, and beside SplitIt!'s pieces those of
another file cut alike, which are only told apart by name.

**What it cannot see.** The Macintosh's part search and dialogs
(tools/vmac/interactive.py). Pieces Split & Join's Amiga original wrote, if
it wrote any: none is known here, and the probe asks for the Macintosh's
order of chunks. A SplitIt! piece of the right number, length and name out
of another set. SplitsVille's pieces from its PowerPC half, which was not
run. What a SplitsVille piece carries is graded by its length alone.

SPDX-License-Identifier: 0BSD
"""
import argparse
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import synth_splitters as S  # noqa: E402

FIX = os.path.join(ROOT, "fixtures")
TRUTH = os.path.expanduser("~/.cache/macextract/specimens/splitters/truth")
SV_TRUTH = os.path.expanduser(
    "~/.cache/macextract/specimens/splitsville/truth")
DATE = 0xA5000000
FAILS = []


def fail(msg):
    FAILS.append(msg)
    print("  FAIL", msg)


def put(d, stem, pieces, wide=False):
    """The pieces as files, SplitIt!'s NAME.1 or Split & Join's NAME.001."""
    os.makedirs(d, exist_ok=True)
    out = []
    for i, p in enumerate(pieces):
        out.append(os.path.join(d, f"{stem}.{i + 1:0{3 if wide else 1}d}"))
        with open(out[-1], "wb") as f:
            f.write(p)
    return out


def put_sv(d, name, pieces):
    os.makedirs(d, exist_ok=True)
    out = [os.path.join(d, S.sv_name(name, i + 1).decode("mac_roman"))
           for i in range(len(pieces))]
    for f, p in zip(out, pieces):
        with open(f, "wb") as o:
            o.write(p)
    return out


def extract(cli, path, tmp, *args):
    """(exit, {name: (data, rsrc)}, stderr)."""
    o = os.path.join(tmp, "out")
    shutil.rmtree(o, True)
    r = subprocess.run([cli, "x", "--forks", "visible", "-o", o, *args, path],
                       capture_output=True, timeout=300)
    got = {}
    for d, _, fs in os.walk(o):
        for f in fs:
            p = os.path.join(d, f)
            base, _, ext = f.rpartition(".")
            k = 1 if ext == "rsrc" else 0
            e = got.setdefault(base if k else f, [b"", b""])
            e[k] = open(p, "rb").read()
    return r.returncode, got, r.stderr.decode("utf-8", "replace")


def made(kind, rng, d, r, size, name=b"My file"):
    if kind == "asdg":
        return S.asdg(name, d, r, size, created=DATE, modified=DATE + 77,
                      flags=0x2100, cut=rng.randrange(1 << 32),
                      iff=rng.randrange(3) == 0)
    return S.frag(d, r, size)


def sets(cli, tmp):
    rng = random.Random(20261227)
    blob = lambda n: bytes(rng.randrange(256) for _ in range(n))
    n = most = 0
    for k in range(150):
        d = blob(rng.choice((0, 1, 2, 99, 500, 501, 3000)))
        r = blob(rng.choice((0, 1, 2, 77, 500, 2001)))
        size = rng.choice((200, 257, 400, 1024, 9000))
        for kind in ("asdg", "frag"):
            ps = made(kind, rng, d, r, size)
            if not d and not r or len(ps) > 256:
                continue
            w = os.path.join(tmp, "set")
            shutil.rmtree(w, True)
            fs = put(w, "My file", ps, kind == "asdg")
            at = rng.randrange(len(fs)) if kind == "asdg" else 0
            rc, got, err = extract(cli, fs[at], tmp)
            if rc or got != {"My file": [d, r]}:
                fail(f"{kind} {len(d)}+{len(r)} in {len(ps)} of {size}, "
                     f"opened at {at + 1}: exit {rc} {err[:200]}")
            n += 1
            most = max(most, len(ps))
    # Bytes that end where a piece does: the program goes on to one of
    # nothing but its number, which nobody has to have.
    d = blob(200 - 18 + 2 * 198)
    ps = S.frag(d, b"", 200)
    if len(ps) != 4 or ps[3] != b"\0\4":
        fail("the writer's piece of nothing")
    for k in (4, 3):
        fs = put(os.path.join(tmp, f"full{k}"), "F", ps[:k])
        if extract(cli, fs[0], tmp)[1] != {"F": [d, b""]}:
            fail(f"a last piece that is full, {k} of 4 pieces there")
    # Names the number does not fit after, cut shorter from the tenth on,
    # beside a set cut alike whose name differs before the cut.
    for ln in (26, 27, 28, 29, 30, 31):
        nm = bytes(rng.randrange(97, 123) for _ in range(ln))
        d, d2 = blob(2300), blob(2300)
        w = os.path.join(tmp, f"long{ln}")
        os.makedirs(w)
        for who, b in ((b"0" + nm[1:], d2), (nm, d)):
            for i, p in enumerate(S.frag(b, b"", 200)):
                f = os.path.join(w, S.frag_name(who, i + 1).decode("mac_roman"))
                with open(f, "wb") as o:
                    o.write(p)
        f = os.path.join(w, S.frag_name(nm, 1).decode("mac_roman"))
        rc, got, err = extract(cli, f, tmp)
        if rc or [v[0] for v in got.values()] != [d]:
            fail(f"a name of {ln}: exit {rc} {err[:200]}")
    # The most a set may have.
    d = blob(18 + 254 * 28 - 5)
    fs = put(os.path.join(tmp, "most"), "M", S.frag(d, b"", 30))
    if len(fs) > 256 or extract(cli, fs[0], tmp)[1] != {"M": [d, b""]}:
        fail(f"{len(fs)} pieces")
    return n, max(most, len(fs))


def refusals(cli, tmp):
    rng = random.Random(7)
    blob = lambda n: bytes(rng.randrange(256) for _ in range(n))
    d, r = blob(1501), blob(900)
    silent = tried = 0
    for kind in ("asdg", "frag"):
        ps = made(kind, rng, d, r, 700)
        wide = kind == "asdg"
        w = os.path.join(tmp, "bad")

        def case(what, pieces, want=None, *args):
            shutil.rmtree(w, True)
            fs = put(w, "My file", pieces, wide)
            for i, p in enumerate(pieces):
                if p is GONE:
                    os.remove(fs[i])
            rc, got, err = extract(cli, fs[0], tmp, *args)
            if rc == 0 or want and want not in err:
                fail(f"{kind}, {what}: exit {rc}, {err[:200]!r}")

        class Gone(bytes):
            pass
        GONE = Gone()
        for i in range(1, len(ps)):
            case(f"piece {i + 1} missing", ps[:i] + [GONE] + ps[i + 1:])
        case("a piece short", [ps[0], ps[1][:-1]] + ps[2:])
        case("a piece long", ps[:-1] + [ps[-1] + b"x"] if kind == "frag"
             else ps[:-1] + [ps[-1][:-1]])
        # A changed byte, of the header or of what it carries.
        for _ in range(60):
            i = rng.randrange(len(ps))
            at = rng.randrange(len(ps[i]))
            b = bytearray(ps[i])
            b[at] ^= 1 << rng.randrange(8)
            shutil.rmtree(w, True)
            fs = put(w, "My file", ps[:i] + [bytes(b)] + ps[i + 1:], wide)
            rc, got, _ = extract(cli, fs[0], tmp)
            if rc == 0 and got != {"My file": [d, r]}:
                if kind == "asdg" and at >= 118 + 8:
                    fail(f"asdg, byte {at} of piece {i + 1} changed: exit 0")
                silent += 1
            tried += 1
        # Another file cut alike in the same folder.
        d2, r2 = blob(1501), blob(900)
        shutil.rmtree(w, True)
        put(w, "Another", made(kind, rng, d2, r2, 700), wide)
        fs = put(w, "My file", ps, wide)
        # The names are the one thing that tells two SplitIt! sets apart, so
        # one that begins as this one's does, and is shorter, is there too.
        os.remove(fs[1])
        put(w, "My fil", made(kind, rng, d2, r2, 700), wide)
        if extract(cli, fs[0], tmp)[0] == 0:
            fail(f"{kind}: a shorter name's piece filled a gap")
        put(w, "My file", ps, wide)
        if extract(cli, fs[0], tmp)[1] != {"My file": [d, r]}:
            fail(f"{kind}: another set beside it was taken for this one")
        # Split & Join's NAME.001 is not a plain split.
        s = subprocess.run([cli, "l", fs[0]], capture_output=True, text=True)
        if s.returncode or "Split file" in s.stdout + s.stderr:
            fail(f"{kind}: listed as {s.stdout + s.stderr!r}")
        os.remove(fs[1])
        if extract(cli, fs[0], tmp)[0] == 0:
            fail(f"{kind}: another set's piece filled a gap")
    # Named by the user, a SplitIt! piece under any name.
    fs = put(os.path.join(tmp, "named"), "My file", S.frag(d, r, 700))
    alt = os.path.join(tmp, "elsewhere")
    os.rename(fs[1], alt)
    if extract(cli, fs[0], tmp, "--part", alt)[1] != {"My file": [d, r]}:
        fail("a piece named with --part was not taken")
    # A later SplitIt! piece says nothing of what it is.
    s = subprocess.run([cli, "sniff", fs[2]], capture_output=True)
    if s.returncode == 0:
        fail(f"a later piece alone sniffs as {s.stdout!r}")
    return silent, tried


def truth(name, where=TRUTH):
    return [open(os.path.join(where, f"{name}.{x}"), "rb").read()
            for x in ("data", "rsrc")]


def unpadded(b):
    """A Split & Join piece with its padding bytes made 0."""
    b = bytearray(b)
    n = int.from_bytes(b[114:118], "big")
    at = 118 + n
    if n & 1:
        b[at] = 0
        at += 1
    for tag in (b"BODY", b"RSRC"):
        assert b[at:at + 4] == tag
        at += 8 + int.from_bytes(b[at + 4:at + 8], "big")
    assert 0 <= len(b) - at <= 2
    b[at:] = bytes(len(b) - at)
    return bytes(b)


def real(cli, tmp):
    """The programs' own pieces: -> how many."""
    groups = {}
    for f in sorted(os.listdir(FIX)):
        m = re.fullmatch(r"(made-(asdg|splitit)-(\w+))\.(\d+)", f)
        if m:
            groups.setdefault((m[1], m[2], m[3]), []).append(f)
    n = 0
    for (stem, kind, which), fs in groups.items():
        fs.sort(key=lambda f: int(f.rpartition(".")[2]))
        blobs = [open(os.path.join(FIX, f), "rb").read() for f in fs]
        d, r = truth(which)
        n += len(fs)
        opened = fs if kind == "asdg" else fs[:1]
        for f in opened:
            rc, got, err = extract(cli, os.path.join(FIX, f), tmp)
            if rc or list(got.values()) != [[d, r]]:
                fail(f"{f}: exit {rc}, not the file that was cut {err[:200]}")
        h = blobs[0]
        if kind == "asdg":
            u = lambda at: int.from_bytes(h[at:at + 4], "big")
            nl = u(114)
            # What was asked for each, in K; the last is what was left.
            again = S.asdg(h[118:118 + nl], d, r,
                           [len(b) for b in blobs[:-1]] + [1 << 20],
                           h[80:84], h[84:88],
                           u(88) >> 16, u(90) + S.EPOCH, u(36) + S.EPOCH,
                           u(106))
            # The bytes that pad are whatever was in memory or on the disk.
            blobs, again = ([unpadded(b) for b in x] for x in (blobs, again))
        else:
            again = S.frag(d, r, len(h), h[14:18], h[10:14])
        if again != blobs:
            fail(f"{stem}: the writer here cuts it differently")
    return n


def splitsville(cli, tmp):
    """-> pieces the program cut, sets made here, silent, tried."""
    groups = {}
    for f in sorted(os.listdir(FIX)):
        m = re.fullmatch(r"made-splitsville-(\w+)@(\d)", f)
        if m:
            groups.setdefault(m[1], []).append(f)
    n = 0
    counts = {}
    for which, fs in groups.items():
        blobs = [open(os.path.join(FIX, f), "rb").read() for f in fs]
        d, r = truth(which, SV_TRUTH)
        n += len(fs)
        for f in fs:
            rc, got, err = extract(cli, os.path.join(FIX, f), tmp)
            if rc or list(got.values()) != [[d, r]]:
                fail(f"{f}: exit {rc}, not the file that was cut {err[:200]}")
        h = blobs[0]
        u = lambda at: int.from_bytes(h[at:at + 4], "big")
        counts[which] = (u(34) >> 16) - len(fs)
        again = S.sv(h[3:34].rstrip(b"\0"), d, r, u(40), h[68:72], h[64:68],
                     u(56), u(52), u(40) - len(h))
        if again != blobs:
            fail(f"made-splitsville-{which}: the writer here cuts it "
                 "differently")
    if groups and counts != {"data": -1, "small": 1, "long": -1, "plain": 0}:
        fail(f"SplitsVille's miscounts are not in the fixtures: {counts}")

    rng = random.Random(20261229)
    blob = rng.randbytes
    made = silent = tried = 0
    room = 64000 - 76
    for k in range(60):
        stub = rng.choice((0, S.STUB))
        size = rng.choice((64000, 64001, 70000, 100000))
        # Around the places where a piece fills and where the count is wrong.
        total = max(1, rng.choice((1, 2, 3, 5)) * (size - 76) - stub +
                    rng.choice((-200, -1, 0, 1, 90, 5000)))
        dl = rng.choice((0, total, rng.randrange(total + 1),
                         min(total, size - 76 - stub)))
        d, r = blob(dl), blob(total - dl)
        name = bytes(rng.randrange(97, 123) for _ in range(rng.randrange(1, 32)))
        ps = S.sv(name, d, r, size, created=DATE, modified=DATE + 9, stub=stub)
        w = os.path.join(tmp, "sv")
        shutil.rmtree(w, True)
        fs = put_sv(w, name, ps)
        rc, got, err = extract(cli, rng.choice(fs), tmp)
        if rc or got != {name.decode(): [d, r]}:
            fail(f"SplitsVille {dl}+{total - dl} in {len(ps)} of {size}, "
                 f"stub {stub}: exit {rc} {err[:200]}")
        made += 1

    d, r = blob(90000), blob(60000)
    ps = S.sv(b"My file", d, r, 64000, created=DATE)
    plain = S.sv(b"My file", d, r, 64000, created=DATE, stub=0)
    other = S.sv(b"My file", blob(90000), r, 64000, created=DATE + 1)
    want = {"My file": [d, r]}
    w = os.path.join(tmp, "svbad")

    def run(pieces, at=0, *args):
        shutil.rmtree(w, True)
        fs = put_sv(w, b"My file", [p or b"" for p in pieces])
        for f, p in zip(fs, pieces):
            if p is None:
                os.remove(f)
        return extract(cli, fs[at], tmp, *args)

    for what, pieces, at in (
            ("piece 1 missing", [None] + ps[1:], 1),
            ("piece 2 missing", [ps[0], None, ps[2]], 0),
            ("piece 3 missing", ps[:2] + [None], 0),
            ("a piece short", [ps[0], ps[1][:-1], ps[2]], 0),
            ("a piece long", [ps[0], ps[1] + b"x", ps[2]], 0),
            ("the last long", ps[:2] + [ps[2] + b"x"], 0),
            ("another cut's piece", [ps[0], other[1], ps[2]], 0),
            ("a first piece cut without the reassembler", [plain[0]] + ps[1:], 0)):
        rc, _, err = run(pieces, at)
        if rc == 0:
            fail(f"SplitsVille, {what}: exit 0")
    for _ in range(60):
        i = rng.randrange(len(ps))
        at = rng.randrange(76) if rng.randrange(2) else rng.randrange(len(ps[i]))
        b = bytearray(ps[i])
        b[at] ^= 1 << rng.randrange(8)
        rc, got, _ = run(ps[:i] + [bytes(b)] + ps[i + 1:])
        tried += 1
        # In the header: the version, the count's low bits, the lock, a
        # creator; or a byte carried.
        if rc == 0 and got != want:
            if at < 76:
                fail(f"SplitsVille, header byte {at} of piece {i + 1}: exit 0")
            silent += 1
    # The first piece as it travels: an application in MacBinary.
    sys.path.insert(0, os.path.join(ROOT, "tools", "vmac"))
    import arcmac
    shutil.rmtree(w, True)
    fs = put_sv(w, b"My file", ps)
    app = blob(S.STUB)
    with open(fs[0] + ".bin", "wb") as o:
        o.write(arcmac.macbinary("My file@1", "APPL", "KDT3", ps[0], app))
    os.remove(fs[0])
    # Opened itself it comes out as the application it is, and the chain
    # stops there (DECISIONS.md 2026-10-16, *the installer that was a layer*).
    for f, then in ((fs[1], want), (fs[0] + ".bin", {"My file@1": [ps[0], app]})):
        rc, got, err = extract(cli, f, tmp)
        if rc or got != then:
            fail(f"SplitsVille, piece 1 in MacBinary, opened at "
                 f"{os.path.basename(f)}: exit {rc} {err[:200]}")
    return n, made, silent, tried


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract",
                    default=os.path.join(ROOT, "build", "macextract"))
    cli = ap.parse_args().macextract
    with tempfile.TemporaryDirectory(prefix="splitters-") as tmp:
        n = real(cli, tmp)
        if not n:
            print("run_splitters: SKIP, no made-asdg-* or made-splitit-* here")
            return 77
        count, most = sets(cli, tmp)
        silent, tried = refusals(cli, tmp)
        vn, vmade, vsilent, vtried = splitsville(cli, tmp)
    if FAILS:
        print(f"run_splitters: {len(FAILS)} FAILED")
        return 1
    print(f"run_splitters: {n} pieces the two programs cut, joined into what "
          f"was cut and made again by the writer here; {count} sets of its "
          f"own, up to {most} pieces; of {tried} changed bytes {silent} pass "
          "for a good file, all SplitIt!'s or a name or date")
    print(f"run_splitters: {vn} pieces SplitsVille cut and {vmade} sets made "
          f"as it does; of {vtried} changed bytes {vsilent} pass, all in what "
          "a piece carries")
    return 0


if __name__ == "__main__":
    sys.exit(main())
