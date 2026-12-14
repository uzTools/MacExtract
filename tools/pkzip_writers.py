#!/usr/bin/env python3
"""pkzip_writers.py — what PKZIP 1.01, 1.02 and 1.10 themselves WRITE.

Runs the three PKZIP.EXE binaries, taken out of their own distributions
(`fixtures/pkz101.exe` and `tools/specimens/implode.tsv`'s PKZ102/PKZ110),
under a headless DOSBox, and reads back the central directory of what
they wrote. Three questions, all about PKWARE's programs rather than about any
reader of ours:

  1. **Which Implode flag combinations does each version write?** Every
     file of the three distributions, plus a few generated shapes, is
     zipped by each version, and each entry's dictionary size and tree
     count is tabulated. A combination where APPNOTE.TXT 5.3.4 and the
     1.01/1.02 minimum match length disagree (flags 0x0002 and 0x0004)
     is reported by name.
  2. **Does a later version restamp the records it did not write?**
     A 1.02 archive is updated by 1.10 with -a, -u and -f, a 1.10
     archive by 1.02 with -a, and PKZ101.EXE itself by 1.10 with -a;
     every record's *version made by* is printed. The last one is then
     extracted by `macextract` and compared with the files that went in.
  3. **Which minimum match length does each version READ by?** Each
     PKUNZIP.EXE tests PKZ101.EXE, PKZIP 1.10's output from step 1 and
     the six shapes `tools/synth_implode.py` writes. This is the only
     place the 1.01/1.02 rule is observable in a shipped program,
     because step 1 finds their writers never use a combination where
     it matters.
  4. **What PKUNZIP reads differently from 5.3, in minimal cases**, each
     beside a control that differs in the one feature: a match at
     distance operand 0, which no PKZIP writer emits (step 1 counts
     them) and which 1.01/1.02 decode as its first byte and then
     garbage; and a literal 0x80 or 0xFF with an 8-bit code, which no
     PKZIP literal tree gives either (step 1 checks that every one they
     store is `synth_implode.PKZIP_LITERAL_TREE`). DECISIONS.md
     2026-10-09, *the run PKZIP never codes at distance one*.
  5. **The fixture, extracted by its own extractor.** `pkz101.exe` is
     PKSFX 1.01: run as itself, every file it writes is compared, by
     sha256 as a multiset, with the fixture's manifest — the three
     entries both Info-ZIP UnZips misread included (TESTING.md, *Zip
     against Info-ZIP's UnZip*).

    tools/pak.py --setup                    # DOSBox, no root
    tools/fetch_specimens.py --only implode
    tools/pkzip_writers.py --macextract build/rel/macextract

Measured 2026-10-08: DECISIONS.md, *the key that survives and has nothing
to separate*.

WHAT IT CANNOT SEE. It runs the binaries that were SHIPPED, in one
emulator, with the switches their manuals document. It cannot reach the
build that wrote PKZ101.EXE's own three 4 K/three-tree entries, which
none of these three reproduces, nor whatever wrote the spec-1.1 MS-DOS
archives in the wild at those combinations (`CPUTEST.ZIP`, below in the
entry); those writers are not on this disk. A run that reports no
disagreeing combination is a fact about these three binaries on these
inputs, not about PKZIP; so is a count of zero operand-0 matches. Step 3
reports a pass or a CRC failure per archive, not which token failed:
it is evidence about the minimum match length only because step 4 shows
the generator's streams hold no other token 1.01/1.02 misread, and only
for as long as the generator keeps it that way. It is not in `ci.sh`:
DOSBox is not a build dependency.

Every step's answer is ASSERTED, from what DECISIONS.md records, and the
run exits 1 on any difference; until 2026-10-09 it printed counts and
exited 0 whatever they said, so a changed row was caught only by a reader.
"""
import argparse
import hashlib
import json
from collections import Counter
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pak  # noqa: E402
import synth_implode  # noqa: E402

SHAPES = ["4k-2trees", "8k-3trees", "4k-3trees", "8k-2trees",
          "4k-3trees-mmlbug", "8k-2trees-mmlbug"]
REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SPEC = os.path.expanduser("~/.cache/macextract/vmac/specimens/implode")
DISTS = {
    "101": os.path.join(REPO, "fixtures", "pkz101.exe"),
    "102": os.path.join(SPEC, "implode-PKZ102.exe"),
    "110": os.path.join(SPEC, "implode-PKZ110.exe"),
}


def central(path):
    """[(name, version made by, method, flags)] from the central directory.
    Source: APPNOTE.TXT 4.3.12 (central header) and 4.3.16 (end record)."""
    d = open(path, "rb").read()
    e = d.rfind(b"PK\x05\x06")
    n, _, off = struct.unpack("<HII", d[e + 10:e + 20])
    # A PKSFX 1.x self-extractor's offsets are relative to the zip, which
    # starts where the directory's own stated position says it should.
    base = e - struct.unpack("<I", d[e + 12:e + 16])[0] - off
    p, out = base + off, []
    for _ in range(n):
        vm, _, fl, meth = struct.unpack("<HHHH", d[p + 4:p + 12])
        nl, xl, cl = struct.unpack("<HHH", d[p + 28:p + 34])
        out.append((d[p + 46:p + 46 + nl].decode("latin-1"), vm, meth, fl))
        p += 46 + nl + xl + cl
    return out


def tokens_and_trees(path):
    """(matches, matches at distance operand 0, literal trees stored,
    of which `synth_implode.PKZIP_LITERAL_TREE`) over a zip's Implode
    entries, read with `synth_implode.decode`. PKZIP 1.x writes no data
    descriptor, so the local headers are walked in order.
    Source: APPNOTE.TXT 4.3.7 (local header), 5.3.7 (a stored tree, its
    first byte the count less one), 5.3.9 (the token stream)."""
    d = open(path, "rb").read()
    p, ops, lit, pk = 0, [], 0, 0
    while d[p:p + 4] == b"PK\x03\x04":
        fl, meth = struct.unpack("<HH", d[p + 6:p + 10])
        cs, us = struct.unpack("<II", d[p + 18:p + 26])
        nl, xl = struct.unpack("<HH", d[p + 26:p + 30])
        s = p + 30 + nl + xl
        if meth == 6:
            synth_implode.decode(d, s, cs, us, bool(fl & 2), bool(fl & 4),
                                 matches=ops)
            if fl & 4:
                lit += 1
                pk += d[s:s + d[s] + 2] == synth_implode.PKZIP_LITERAL_TREE
        p = s + cs
    return len(ops), sum(1 for dist, _ in ops if dist == 0), lit, pk


def one_entry(path, dictsize, three, tokens, litlen=None):
    """A zip of one Implode entry coded from `tokens`, version needed
    1.0 so PKUNZIP 1.0x reads it. Source: APPNOTE.TXT 4.3.7, 4.3.12, 4.3.16."""
    body = bytearray()
    stream = synth_implode.encode_tokens(dictsize, three, tokens, body,
                                         litlen=litlen)
    fl = (2 if dictsize == 8192 else 0) | (4 if three else 0)
    crc = zlib.crc32(bytes(body)) & 0xFFFFFFFF
    loc = struct.pack("<IHHHHHIIIHH", 0x04034B50, 10, fl, 6, 0, 0x1421, crc,
                      len(stream), len(body), 5, 0) + b"T.DAT" + stream
    cen = struct.pack("<IHHHHHHIIIHHHHHII", 0x02014B50, 10, 10, fl, 6, 0,
                      0x1421, crc, len(stream), len(body), 5, 0, 0, 0, 0, 0,
                      0) + b"T.DAT"
    open(path, "wb").write(loc + cen + struct.pack(
        "<IHHHHIIH", 0x06054B50, 0, 0, 1, 1, len(cen), len(loc), 0))


def combo(meth, fl):
    if meth != 6:
        return "method %d" % meth
    k8, t3 = bool(fl & 2), bool(fl & 4)
    tag = "%s/%dT" % ("8K" if k8 else "4K", 3 if t3 else 2)
    return tag + (" DISAGREE" if k8 != t3 else "")


def dosbox(work, lines):
    """One DOSBox session, from a conf file. tools/pak.py finds the binary,
    root-less or not; its own `-c` runner hung here on these commands."""
    conf = os.path.join(work, "..", "dosbox.conf")
    with open(conf, "w") as f:
        f.write("[sdl]\noutput=surface\n[cpu]\ncycles=max\n[autoexec]\n")
        f.write("mount c %s\nc:\n" % work)
        for ln in lines:
            f.write(ln + "\n")
        f.write("exit\n")
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy")
    lib = os.path.join(pak.ROOTFS, "usr", "lib", "x86_64-linux-gnu")
    if os.path.isdir(lib):
        env["LD_LIBRARY_PATH"] = lib
    subprocess.run([pak.dosbox_bin(), "-conf", conf, "-noconsole"], env=env,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                   timeout=600, check=True)


def generated(r):
    """A few shapes the distributions do not hold: binary-heavy, long
    distance repeats, text in sizes either side of the 4 K/8 K split."""
    words = b"the quick brown fox jumps over lazy dog archive".split()
    out = {}
    for n in (1000, 3000, 6000, 20000, 100000):
        s = b""
        while len(s) < n:
            s += b" ".join(r.choice(words) for _ in range(12)) + b"\r\n"
        out["GT%d.DAT" % (n // 1000)] = s[:n]
        out["GB%d.DAT" % (n // 1000)] = bytes(
            r.choice([0, 0, 0, 1, 2, 255, r.randrange(256)]) for _ in range(n))
    blk = bytes(r.choice(b"abcdefgh") for _ in range(6000))
    out["GR6.DAT"] = (blk * 6)[:30000]
    return out


# Which PKUNZIP versions (1.01, 1.02, 1.10) FAIL each subject of steps 3
# and 4 — DECISIONS.md 2026-10-09, *the run PKZIP never codes at distance
# one*. A subject absent here must pass in all three.
FAILS = {
    "MIX.ZIP": ("110",),                       # 3 entries, below
    "G2.ZIP": ("101", "102"), "G3.ZIP": ("101", "102"),     # 4K/3T, 8K/2T
    "G4.ZIP": ("110",), "G5.ZIP": ("110",),                 # the -mmlbug pair
    "M00.ZIP": ("101", "102"), "M10.ZIP": ("101", "102"),   # operand 0
    "L801.ZIP": ("101",),                      # 0x80, an 8-bit code
    "LFF1.ZIP": ("101", "102", "110"),         # 0xFF, an 8-bit code
}
MIX_110_BAD = 3     # README.DOC, ORDER.DOC, OMBUDSMN.ASP


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(REPO, "build", "rel", "macextract"))
    a = ap.parse_args()
    if not pak.dosbox_bin():
        sys.exit("pkzip_writers: no dosbox; run tools/pak.py --setup")
    for v, p in DISTS.items():
        if not os.path.exists(p):
            sys.exit("pkzip_writers: %s missing (tools/fetch_specimens.py --only implode)" % p)

    problems = []
    top = tempfile.mkdtemp(prefix="pkzw-")
    work = os.path.join(top, "c")
    os.mkdir(work)
    inputs = {}
    for v, p in DISTS.items():
        d = os.path.join(top, "d" + v)
        subprocess.run([a.macextract, "x", "-o", d, p], stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
        shutil.copy(os.path.join(d, "PKZIP.EXE"), os.path.join(work, "PK%s.EXE" % v))
        for nm in sorted(os.listdir(d)):
            src = os.path.join(d, nm)
            if os.path.isfile(src) and not nm.endswith(".txt") and len(nm) <= 12:
                stem, _, ext = nm.partition(".")
                inputs["%s%s.%s" % (stem[:5], v, ext[:3] or "DAT")] = open(src, "rb").read()
    inputs.update(generated(random.Random(1)))
    os.mkdir(os.path.join(work, "IN"))
    for nm, data in inputs.items():
        open(os.path.join(work, "IN", nm), "wb").write(data)

    # 1. what each version writes over the same inputs
    dosbox(work, ["PK%s.EXE W%s.ZIP IN\\*.* > W%s.LOG" % (v, v, v) for v in DISTS])
    disagree = 0
    for v in DISTS:
        tally = {}
        for _, _, meth, fl in central(os.path.join(work, "W%s.ZIP" % v)):
            c = combo(meth, fl)
            tally[c] = tally.get(c, 0) + 1
            disagree += "DISAGREE" in c
        tt = tokens_and_trees(os.path.join(work, "W%s.ZIP" % v))
        print("PKZIP %s over %d inputs: %s; %d matches, %d at distance operand 0; "
              "%d literal trees, %d of them PKZIP_LITERAL_TREE" % (
                  (v, len(inputs), ", ".join("%s %d" % kv for kv in sorted(tally.items())))
                  + tt))
        if tt[0] == 0 or tt[1] != 0 or tt[2] == 0 or tt[3] != tt[2]:
            problems.append("PKZIP %s: operand 0 or a literal tree other "
                            "than PKZIP_LITERAL_TREE" % v)

    # 2. who restamps whom
    open(os.path.join(work, "ADD.TXT"), "wb").write(b"added by another version\r\n" * 200)
    shutil.copy(DISTS["101"], os.path.join(work, "MIX.ZIP"))
    dosbox(work, [
        "PK102.EXE A.ZIP IN\\GT1.DAT IN\\GT6.DAT IN\\GB3.DAT > A.LOG",
        "copy A.ZIP F.ZIP", "copy A.ZIP U.ZIP",
        "PK110.EXE -a A.ZIP ADD.TXT > A2.LOG",
        "PK110.EXE -u U.ZIP IN\\GT20.DAT > U.LOG",
        "PK110.EXE -f F.ZIP > F.LOG",
        "PK110.EXE B.ZIP IN\\GT1.DAT IN\\GB3.DAT > B.LOG",
        "PK102.EXE -a B.ZIP ADD.TXT > B2.LOG",
        "PK110.EXE -a MIX.ZIP ADD.TXT > M.LOG",
    ])
    for z, what in (("A", "1.02 archive, then 1.10 -a"), ("U", "1.02 archive, then 1.10 -u"),
                    ("F", "1.02 archive, then 1.10 -f"), ("B", "1.10 archive, then 1.02 -a"),
                    ("MIX", "PKZ101.EXE, then 1.10 -a")):
        recs = central(os.path.join(work, z + ".ZIP"))
        print("%s: %s" % (what, ", ".join(
            "%s 0x%04x %s" % (n, vm, combo(m, f)) for n, vm, m, f in recs
            if z != "MIX" or vm != 0x000a or "DISAGREE" in combo(m, f))))
        # Each record keeps the stamp of the version that wrote it.
        for n, vm, _m, _f in recs:
            later = "ADD.TXT" in n or "GT20" in n
            if z == "B":
                want = 0x000a if later else 0x000b
            else:
                want = 0x000b if later else 0x000a
            if vm != want:
                problems.append("%s: %s stamped 0x%04x, not 0x%04x"
                                % (what, n, vm, want))

    out = os.path.join(top, "mixout")
    rc = subprocess.run([a.macextract, "x", "-o", out, os.path.join(work, "MIX.ZIP")],
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode
    same = sum(open(os.path.join(out, n), "rb").read() ==
               open(os.path.join(top, "d101", n), "rb").read()
               for n in ("README.DOC", "ORDER.DOC", "OMBUDSMN.ASP"))
    same += open(os.path.join(out, "ADD.TXT"), "rb").read() == \
        open(os.path.join(work, "ADD.TXT"), "rb").read()
    print("macextract on PKZ101.EXE + 1.10: exit %d, %d of 4 checked entries byte-exact"
          % (rc, same))
    print("disagreeing combinations written by the shipped binaries: %d" % disagree)
    if rc != 0 or same != 4:
        problems.append("macextract on the mixed PKZ101.EXE")
    if disagree:
        problems.append("a shipped PKZIP wrote a disagreeing combination")

    # 3. what each version's READER does with the other readings. Our own
    # generator's streams go in too, with version-needed lowered to 1.0
    # (the only bytes touched) so PKUNZIP 1.0x does not refuse them unread.
    for v in DISTS:
        shutil.copy(os.path.join(top, "d" + v, "PKUNZIP.EXE"),
                    os.path.join(work, "PU%s.EXE" % v))
    for shape in SHAPES:
        z = os.path.join(work, "G%d.ZIP" % SHAPES.index(shape))
        subprocess.run([sys.executable, os.path.join(REPO, "tools", "synth_implode.py"),
                        "--only", shape, "-o", z], stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL, check=True)
        d = bytearray(open(z, "rb").read())
        for sig, at, val in ((b"PK\x03\x04", 4, b"\x0a\x00"),
                             (b"PK\x01\x02", 4, b"\x0a\x00\x0a\x00")):
            i = d.find(sig)
            while i >= 0:
                d[i + at:i + at + len(val)] = val
                i = d.find(sig, i + 1)
        open(z, "wb").write(d)
    # 4. the minimal cases, each beside its control, at the two
    # combinations where both minimum-match-length rules agree
    lits = [("L", b) for b in b"abcdefgh"]
    pktree = synth_implode.read_stored_tree(synth_implode.PKZIP_LITERAL_TREE, 0, 256)[0]
    flat = synth_implode.flat_lengths(256, 8)
    minimal = []
    for ds, three in ((4096, False), (8192, True)):
        mml = 3 if three else 2
        for dist, what in ((0, "operand 0"), (1, "operand 1, the control")):
            z = "M%d%d.ZIP" % (three, dist)
            one_entry(os.path.join(work, z), ds, three, lits + [("M", dist, mml + dist)],
                      pktree if three else None)
            minimal.append((z, "8 literals + %s match, %dK/%dT"
                            % (what, ds // 1024, 2 + three)))
    for b in (0x80, 0xFF):
        for tree, what in ((flat, "an 8-bit code"), (pktree, "PKZIP's tree, the control")):
            z = "L%02X%d.ZIP" % (b, tree is flat)
            one_entry(os.path.join(work, z), 8192, True, [("L", b)], tree)
            minimal.append((z, "literal 0x%02X, %s, 8K/3T" % (b, what)))
    subjects = [("MIX.ZIP", "PKZ101.EXE"), ("W110.ZIP", "PKZIP 1.10's output")] + \
        [("G%d.ZIP" % i, "synth " + sh) for i, sh in enumerate(SHAPES)] + minimal
    dosbox(work, ["PU%s.EXE -t %s > %s.T%s" % (v, z, z[:-4], v[2])
                  for z, _ in subjects for v in DISTS])
    for z, what in subjects:
        row = []
        for v in DISTS:
            log = open(os.path.join(work, "%s.T%s" % (z[:-4], v[2])), "rb").read()
            log = log.decode("latin-1")
            ok, bad = log.count(" OK"), log.count("fails CRC")
            row.append("%s %d ok/%d bad" % (v, ok, bad))
            # A log with neither word is PKUNZIP saying something else —
            # refusing the archive unread, say — and is a failure too.
            fails = v in FAILS.get(z, ())
            if ok + bad == 0 or bool(bad) != fails or \
                    (z == "MIX.ZIP" and v == "110" and bad != MIX_110_BAD):
                problems.append("PKUNZIP %s on %s: %d ok/%d bad, expected %s"
                                % (v, what, ok, bad,
                                   "a failure" if fails else "no failure"))
        print("PKUNZIP on %s: %s" % (what, ", ".join(row)))
    # 5. PKZ101.EXE run as itself: PKSFX 1.01's bytes against the manifest.
    sfx = os.path.join(top, "s")
    os.mkdir(sfx)
    shutil.copy(DISTS["101"], os.path.join(sfx, "PKZ101.EXE"))
    dosbox(sfx, ["PKZ101.EXE > SFX.LOG"])
    got = Counter(hashlib.sha256(open(os.path.join(sfx, f), "rb").read()).hexdigest()
                  for f in os.listdir(sfx) if f not in ("PKZ101.EXE", "SFX.LOG"))
    man = json.load(open(os.path.join(REPO, "fixtures", "manifests", "pkz101.exe.json")))
    want = Counter(e["data_sha256"] for e in man["entries"] if e.get("data_sha256"))
    print("PKSFX 1.01 on PKZ101.EXE: %d files, %s the manifest"
          % (sum(got.values()), "equal to" if got == want else "DIFFERENT from"))
    if got != want:
        problems.append("PKSFX 1.01's own extraction of PKZ101.EXE")
    shutil.rmtree(top)
    for p in problems:
        print("pkzip_writers: FAIL %s" % p)
    print("pkzip_writers: %s" % ("%d problem(s)" % len(problems)
                                 if problems else "every answer as recorded"))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
