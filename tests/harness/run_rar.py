#!/usr/bin/env python3
"""run_rar.py — RAR 1.3 to 2.x (src/fmt_rar.c), against the programs that wrote it.

    run_rar.py [--macextract BIN] [--manifests]

What grades it:

  made-macrar-*       packed by MacRAR 2.5.1 on Mac OS 9 (tools/vmac/macrar.py)
                      from synth_rar.subjects(), whose bytes are the oracle:
                      solid with multimedia blocks, both ways of storing a
                      resource fork, folders, a password, a self-extractor
  made-rar151-*       packed by RAR 1.51 for DOS in DOSBox from the same
                      subjects: method 1.5, its cipher, sets of four parts,
                      one of them opened by its .exe
  RAR 1.3's cipher    synth_rar.old13(): no archive that old and encrypted is
                      known. RAR 1.51 unpacked this one, byte for byte, and
                      refused it under another password (2026-12-30)
  synthetic archives  synth_rar's containers of stored members, for shapes
                      those files do not have

Then what must be refused: a cut anywhere, a changed byte (every member has
a checksum: nothing but a name, a date or an attribute may change unseen), a
wrong password, a set short of a part, and RAR 3.

**What it cannot see.** What the Macintosh shell writes, or how it finds a
set's parts. A 2.0 chain whose codes change right after a member's last byte:
no archive seen does it. Whether RAR 1.3 itself packs as 1.4 does.
"""
import argparse
import hashlib
import json
import os
import random
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import cliexit  # noqa: E402
import synth_rar as S  # noqa: E402

FIX = os.path.join(ROOT, "fixtures")
MAN = os.path.join(FIX, "manifests")
PW = "hushnow"
FAILS = []
SUBJ = {n: (t, c, d, r) for n, t, c, d, r in S.subjects()}


def fail(msg):
    FAILS.append(msg)
    print("  FAIL", msg)


def run(cli, *args):
    return subprocess.run([cli, *args], capture_output=True, timeout=300)


def tree(root):
    out = {}
    for d, _, names in os.walk(root):
        for f in names:
            if f.startswith("._"):
                continue
            p = os.path.join(d, f)
            side = os.path.join(d, "._" + f)
            out[os.path.relpath(p, root)] = (
                open(p, "rb").read(),
                open(side, "rb").read() if os.path.exists(side) else b"")
    return out


def extract(cli, path, tmp, pw=None):
    out = tempfile.mkdtemp(dir=tmp)
    r = run(cli, "x", "--forks", "hidden", *(["-p", pw] if pw else []),
            "-o", out, path)
    got = tree(out)
    shutil.rmtree(out)
    return r, got


def fixtures():
    """{fixture: ({name: (data, rsrc)}, password, {name: type and creator})}"""
    def mac(names, forks=True, ext=None):
        want, tc = {}, {}
        for n in names:
            s = SUBJ[n.split("/")[-1] if n.split("/")[-1] in SUBJ else "TwoForks"]
            k = n + (ext or {}).get(n, "")
            want[k] = (s[2], s[3] if forks else b"")
            tc[k] = s[0] + s[1]
        return want, tc
    two = ["Short", "TwoForks"]
    ext = {"Long": ".1st", "Short": ".1st", "Sound": ".arj", "TwoForks": ".1st"}
    out = {}
    for f, args, pw in (
            ("made-macrar-solidmm.rar", (list(SUBJ), False, ext), None),
            ("made-macrar-split.rar", (two,), None),
            ("made-macrar-macbin.rar", (two,), None),
            ("made-macrar-crypt.rar", (two,), PW),
            ("made-macrar-sfx.exe", (two,), None),
            ("made-macrar-box.rar", (["Box/Outer1", "Box/Inner/Deep"],), None)):
        want, tc = mac(*args)
        out[f] = (want, pw, tc)
    dos = {n.upper()[:8] + ".DAT": (s[2], b"") for n, s in SUBJ.items()}
    out["made-rar151-good.rar"] = (dos, None, {})
    out["made-rar151-crypt.rar"] = (
        {k: v for k, v in dos.items() if k != "SOUND.DAT"}, PW, {})
    out["made-rar151-solidcrypt.rar"] = (dos, PW, {})
    out["made-rar151-vol.rar"] = (dos, PW, {})
    out["made-rar151-sfxvol.exe"] = (dos, None, {})
    return out


def check(cli, path, tmp, want, pw=None, tc=None):
    r, got = extract(cli, path, tmp, pw)
    if r.returncode != 0:
        return "exit %d: %s" % (r.returncode, r.stderr.decode()[-200:])
    if got != want:
        return "forks differ: got %s, want %s" % (
            {k: (len(a), len(b)) for k, (a, b) in got.items()},
            {k: (len(a), len(b)) for k, (a, b) in want.items()})
    if tc:
        rows = run(cli, "l", "--meta", path).stdout.decode("utf-8", "replace")
        for n, t in tc.items():
            m = re.search(r"^m (\S+) .* - %s$" % re.escape(n), rows, re.M)
            # A member with type and creator and no Finder flags has no FInfo.
            if m and m.group(1) != "-" and \
                    not m.group(1).upper().startswith(t.encode().hex().upper()):
                return "%s: type and creator %s" % (n, m.group(1))
    return None


def sets(cli, tmp):
    """A set opened at each of its parts, by itself in a folder; short of
    each; and beside a program that only shares its name."""
    n = 0
    for first, pw in (("made-rar151-vol.rar", PW), ("made-rar151-sfxvol.exe", None)):
        stem, ext = first.rsplit(".", 1)
        names = [first] + ["%s.r%02d" % (stem, i) for i in range(3)]
        if not all(os.path.exists(os.path.join(FIX, x)) for x in names):
            continue
        want = fixtures()[first][0]
        d = os.path.join(tmp, "set-" + ext)
        os.makedirs(d)
        for i, x in enumerate(names):
            shutil.copy(os.path.join(FIX, x),
                        os.path.join(d, "ARC." + x.rsplit(".", 1)[1].upper()))
        here = sorted(os.listdir(d))
        if ext == "rar":
            open(os.path.join(d, "ARC.EXE"), "wb").write(b"MZ" + bytes(4000))
        for x in here:
            bad = check(cli, os.path.join(d, x), tmp, want, pw)
            n += 1
            if bad:
                fail("%s opened at %s: %s" % (first, x, bad))
        for x in here:
            os.rename(os.path.join(d, x), os.path.join(tmp, "away"))
            for y in here:
                if y == x:
                    continue
                r, _ = extract(cli, os.path.join(d, y), tmp, pw)
                if r.returncode == 0 or b"missing" not in r.stderr:
                    fail("%s without %s, opened at %s: exit %d %r"
                         % (first, x, y, r.returncode, r.stderr[-80:]))
                break
            os.rename(os.path.join(tmp, "away"), os.path.join(d, x))
    return n


def dos_table():
    """src/fmt_rar.c's rar_dos, made again from Python's codecs."""
    src = open(os.path.join(ROOT, "src", "fmt_rar.c")).read()
    have = [int(x, 16) for x in re.findall(
        r"0x([0-9A-F]{2})", re.search(r"rar_dos\[128\] = \{(.*?)\};", src,
                                      re.S).group(1))]
    want = []
    for b in range(128, 256):
        v = 0x5F
        for cp in ("cp850", "cp437"):
            try:
                v = bytes([b]).decode(cp).encode("mac_roman")[0]
                break
            except UnicodeError:
                pass
        want.append(v)
    if have != want:
        fail("rar_dos is not what the codecs make")


def synthetic(cli, tmp):
    p = os.path.join(tmp, "s.rar")
    text = b"A stored member.\r\n" * 30
    new, old = S.archive, S.archive13
    shapes = [
        ("empty file", new([S.member(b"NONE", b"")]), {"NONE": (b"", b"")}),
        ("no member", new([]), {}),
        ("DOS paths and an accent",
         new([S.member(b"D\\E\x82T\x90.TXT", text)]), {"D/EéTÉ.TXT": (text, b"")}),
        ("Unix paths", new([S.member(b"d/e.txt", text, host=3)]),
         {"d/e.txt": (text, b"")}),
        ("a comment block and a recovery record between",
         new([S.block(0x75, 0, b"\0" * 6), S.member(b"A", text),
              S.block(0x78, 0x8000, b"\x05\0\0\0" + b"\0" * 6, b"12345"),
              S.member(b"B", text)]), {"A": (text, b""), "B": (text, b"")}),
        ("RAR 1.4, a folder and a file in it",
         old([S.member13(b"DIR", b"", attr=0x10),
              S.member13(b"DIR\\F.TXT", text)]), {"DIR/F.TXT": (text, b"")}),
        ("RAR 1.4 behind a program",
         b"MZ" + b"RE~^" + bytes(5000) + old([S.member13(b"X", text)]),
         {"X": (text, b"")}),
        ("RAR 2.0 behind a program, its marker first in the code",
         b"MZ" + b"Rar!\x1a\x07\0" + bytes(70001) + new([S.member(b"X", text)]),
         {"X": (text, b"")}),
        ("a Macintosh file named .bin that is none",
         new([S.member(b"X.bin", text, host=4)]), {"X.bin": (text, b"")}),
        ("a lone Resource.FRK",
         new([S.member(b"Resource.FRK\\X", text, host=4)]),
         {"Resource.FRK/X": (text, b"")}),
    ]
    for what, blob, want in shapes:
        open(p, "wb").write(blob)
        bad = check(cli, p, tmp, want)
        if bad:
            fail("%s: %s" % (what, bad))
    open(p, "wb").write(S.old13())
    bad = check(cli, p, tmp, {n.decode(): (d, b"") for n, d in S.OLD13}, PW)
    if bad:
        fail("RAR 1.3's cipher: %s" % bad)
    r, _ = extract(cli, p, tmp, "wrong")
    if r.returncode == 0:
        fail("RAR 1.3's cipher: a wrong password taken")
    # A member is read though the one before it is not.
    open(p, "wb").write(new([S.member(b"A", text, crc=1), S.member(b"B", text)]))
    r, got = extract(cli, p, tmp)
    if r.returncode == 0 or got.get("B") != (text, b"") or b"checksum" not in r.stderr:
        fail("a bad checksum, then a good member: %r" % r.stderr)
    # RAR 3's archives keep the marker and are not claimed.
    for what, blob in (("a member for 2.9", new([S.member(b"A", text, ver=29)])),
                       ("encrypted headers", new([S.member(b"A", text)], 0x80))):
        open(p, "wb").write(blob)
        if run(cli, "sniff", p).stdout.strip() != b"unknown":
            fail("%s: claimed" % what)
    return len(shapes)


def refusals(cli, tmp):
    p = os.path.join(tmp, "r.rar")
    rng = random.Random(20)
    for name in ("made-macrar-split.rar", "made-rar151-good.rar", "amish.rar"):
        src = os.path.join(FIX, name)
        if not os.path.exists(src):
            continue
        b = open(src, "rb").read()
        whole = len(tree_names(cli, src))
        for n in list(range(20, 300)) + [rng.randrange(len(b)) for _ in range(60)]:
            open(p, "wb").write(b[:n])
            r = run(cli, "t", p)
            why = cliexit.crash(r)
            if why or (r.returncode == 0 and len(tree_names(cli, p)) >= whole):
                fail("%s cut at %d: %s" % (name, n, why or "exit 0, whole"))
        _, was = extract(cli, src, tmp)
        quiet = 0
        for _ in range(200):
            q = bytearray(b)
            q[rng.randrange(20, len(q))] ^= 1 << rng.randrange(8)
            open(p, "wb").write(q)
            r, got = extract(cli, p, tmp)
            why = cliexit.crash(r)
            if why:
                fail("%s with a bit changed: %s" % (name, why))
            if r.returncode == 0:
                quiet += 1
                if any(got.get(k, v)[0] != v[0] for k, v in was.items()):
                    fail("%s: other bytes came out, and exit 0" % name)
        print("  %s: 200 bits changed one at a time, %d of them unnoticed"
              % (name, quiet))
    for name in ("made-macrar-crypt.rar", "made-rar151-crypt.rar",
                 "made-rar151-solidcrypt.rar"):
        src = os.path.join(FIX, name)
        if os.path.exists(src):
            for pw in (None, "hushnoW", "x"):
                r, _ = extract(cli, src, tmp, pw)
                if r.returncode == 0 or b"wrong password" not in r.stderr:
                    fail("%s under %r: exit %d, %r"
                         % (name, pw, r.returncode, r.stderr[-90:]))


def tree_names(cli, path):
    return [ln for ln in run(cli, "l", path).stdout.splitlines()
            if ln.startswith(b"f ")]


def manifest(name, blob, want, tc):
    def h(b):
        return hashlib.sha256(b).hexdigest()

    def flags(n):
        # The Finder had seen the root's files (hasBeenInited); not the box's.
        # Where the resource fork was dropped, MacRAR dropped these with it.
        return 0x0100 if n in tc and "/" not in n and n != "TwoForks.1st" else 0
    return {
        "entries": [{
            "creator": tc[n][4:] if n in tc else "", "data_sha256": h(d),
            "data_size": len(d), "finder_flags": flags(n), "name": n,
            "rsrc_sha256": h(r), "rsrc_size": len(r),
            "type": tc[n][:4] if n in tc else ""}
            for n, (d, r) in sorted(want.items())],
        "fixture": name, "format": "RAR",
        "oracle": "the files MacRAR or RAR 1.51 packed (tests/harness/run_rar.py)",
        "sha256": h(blob), "size": len(blob)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build", "macextract"))
    ap.add_argument("--manifests", action="store_true")
    a = ap.parse_args()
    cli = os.path.abspath(a.macextract)
    have = 0
    with tempfile.TemporaryDirectory(prefix="rar-") as tmp:
        for name, (want, pw, tc) in fixtures().items():
            path = os.path.join(FIX, name)
            if not os.path.exists(path):
                print("  %s: not here" % name)
                continue
            have += 1
            bad = check(cli, path, tmp, want, pw, tc)
            if bad:
                fail("%s: %s" % (name, bad))
            # run_diff.py gives no password and joins no set.
            if a.manifests and not pw and "vol" not in name:
                with open(os.path.join(MAN, name + ".json"), "w") as f:
                    f.write(json.dumps(manifest(name, open(path, "rb").read(),
                                                want, tc), indent=1,
                                       sort_keys=True) + "\n")
        if not have:
            print("run_rar: SKIP, no made-*rar* fixture here")
            return 77
        # A control: the comparison must be able to fail.
        want = dict(want)
        k = sorted(want)[0]
        want[k] = (want[k][0] + b"!", want[k][1])
        if not check(cli, path, tmp, want, pw):
            fail("a changed expectation passed: control")
        dos_table()
        shapes = synthetic(cli, tmp)
        opened = sets(cli, tmp)
        refusals(cli, tmp)
    if FAILS:
        print("run_rar: %d FAILED" % len(FAILS))
        return 1
    print("run_rar: %d archives RAR and MacRAR wrote give back what they were "
          "made from, %d synthetic ones, a set opened at any part (%d)"
          % (have, shapes, opened))
    return 0


if __name__ == "__main__":
    sys.exit(main())
