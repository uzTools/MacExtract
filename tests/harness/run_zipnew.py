#!/usr/bin/env python3
"""run_zipnew.py — zip methods 9 (Deflate64) and 12 (bzip2), as 7-Zip writes
them (src/fmt_nufx_defl.c, src/fmt_nufx_bz2.c, src/fmt_exo.c).

    run_zipnew.py [--macextract BIN] [--selfcheck]

7-Zip compresses files whose bytes are known, so the grade is the bytes
themselves; `unar`, a second reader, opens the same archives where it is
here. Each file is there for a shape: a match longer than deflate's 258 and
one from past its 32 KB window, bytes that do not compress, one byte, none,
the runs of four that bzip2's first pass counts, and more than one of its
blocks. Each method is then written encrypted, by the traditional cipher and
by WinZip's AES, and split in parts; and each archive has one bit of its data
turned at each of forty places, which must be refused or read right.

--selfcheck hands the comparison a wrong byte and must hear it.

What it CANNOT see:
  - PKZIP's, WinZip's or Windows' own Deflate64: 7-Zip is the only writer
    here, and no archive from the others is;
  - the Macintosh: that its images are there when the method needs them is
    tests/run_overlay_host.sh's and tools/run_crypt.py's to say;
  - bzip2's "randomised" blocks, which 7-Zip does not write
    (tests/harness/run_bzip2.py has them);
  - how long either takes.
"""
import argparse
import os
import random
import shutil
import subprocess
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import cliexit                                               # noqa: E402

METHODS = {"Deflate64": 9, "BZip2": 12}
PW = "a pass phrase"


def files():
    r = random.Random(1231)
    noise = bytes(r.getrandbits(8) for _ in range(60000))
    words = [bytes(r.choice(b"etaoinshrdlu") for _ in range(r.randrange(2, 9)))
             for _ in range(900)]
    return {
        "far": noise + b"q" * 70000 + noise + noise[:40000],
        "text": b" ".join(r.choice(words) for _ in range(30000)),
        "runs": b"".join(bytes([r.randrange(4)]) * r.choice((3, 4, 5, 8, 259, 700))
                         for _ in range(1500)),
        "fours": b"aaaabbbbccccdddd" * 5000,
        "noise": noise[:20000],
        "one": b"x",
        "none": b"",
    }


def extract(cli, path, tmp, *more):
    out = tempfile.mkdtemp(dir=tmp)
    # A crash is no refusal (tools/cliexit.py).
    r = cliexit.guard(subprocess.run(
        [cli, "x", "-nr", *more, "-o", out, path], capture_output=True,
        timeout=300), "run_zipnew")
    got = {}
    for d, _, names in os.walk(out):
        for f in names:
            got[f] = open(os.path.join(d, f), "rb").read()
    shutil.rmtree(out)
    return r, got


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build", "macextract"))
    ap.add_argument("--selfcheck", action="store_true")
    a = ap.parse_args()
    cli = os.path.abspath(a.macextract)
    if not shutil.which("7z"):
        print("run_zipnew: no 7z, skipped")
        return 0
    bad, n, refused, same = [], 0, 0, 0
    want = files()
    with tempfile.TemporaryDirectory() as tmp:
        src = os.path.join(tmp, "src")
        os.mkdir(src)
        for name, body in want.items():
            open(os.path.join(src, name), "wb").write(body)

        def make(label, *args):
            z = os.path.join(tmp, label + ".zip")
            subprocess.run(["7z", "a", "-tzip", *args, z, *want], cwd=src,
                           check=True, stdout=subprocess.DEVNULL)
            return z

        def check(label, path, *more):
            r, got = extract(cli, path, tmp, *more)
            if a.selfcheck:
                got["one"] = b"y"
            if r.returncode or got != want:
                bad.append("%s: exit %d, wrong: %s %s" % (
                    label, r.returncode,
                    [k for k in want if got.get(k) != want[k]],
                    r.stderr.decode("utf-8", "replace")[-200:]))

        for m, number in METHODS.items():
            shapes = [("", []), ("-fast", ["-mx=1"]), ("-best", ["-mx=9"])]
            if m == "BZip2":
                shapes.append(("-blocks", ["-md=100k"]))
            for tag, args in shapes:
                z = make(m + tag, "-mm=" + m, *args)
                named = {i.filename: i.compress_type
                         for i in zipfile.ZipFile(z).infolist()}
                if named["far"] != number or named["text"] != number:
                    bad.append("%s%s: 7-Zip did not use the method: %s"
                               % (m, tag, named))
                check(m + tag, z)
                n += 1
            if shutil.which("unar"):
                out = tempfile.mkdtemp(dir=tmp)
                subprocess.run(["unar", "-q", "-D", "-o", out, z], check=True,
                               stdout=subprocess.DEVNULL)
                for k, body in want.items():
                    if open(os.path.join(out, k), "rb").read() != body:
                        bad.append("%s: unar reads %s otherwise" % (m, k))
            for em in ("ZipCrypto", "AES256", "AES128"):
                z = make(m + em, "-mm=" + m, "-mem=" + em, "-p" + PW)
                check("%s in %s" % (m, em), z, "-p", PW)
                r, _ = extract(cli, z, tmp, "-p", "nope")
                if not r.returncode:
                    bad.append("%s in %s: a wrong password is taken" % (m, em))
                n += 2

            # Spanned, the last part opened.
            if shutil.which("zip"):
                whole = make(m + "-span", "-mm=" + m)
                d = os.path.join(tmp, m + "-parts")
                os.mkdir(d)
                part = os.path.join(d, "set.zip")
                r = subprocess.run(["zip", "-q", "-s", "64k", whole, "--out", part],
                                   capture_output=True)
                if r.returncode or len(os.listdir(d)) < 2:
                    bad.append("%s: zip made no set: %s" % (m, r.stderr[-200:]))
                else:
                    check(m + " in parts", part)
                    n += 1

            # One bit of an entry's data: a CRC sees it, or nothing changed.
            z = make(m + "-bent", "-mm=" + m)
            raw = open(z, "rb").read()
            rng = random.Random(number)
            infos = [i for i in zipfile.ZipFile(z).infolist()
                     if i.compress_type == number]
            for k in range(40):
                i = infos[k % len(infos)]
                at = i.header_offset + 30 + len(i.filename) + \
                    rng.randrange(i.compress_size if k & 1
                                  else min(i.compress_size, 60))
                b = bytearray(raw)
                b[at] ^= 1 << rng.randrange(8)
                p = os.path.join(tmp, "bent.zip")
                open(p, "wb").write(b)
                r, got = extract(cli, p, tmp)
                n += 1
                if r.returncode:
                    refused += 1
                    wrong = [q for q in want if q != i.filename
                             and got.get(q) != want[q]]
                    if wrong:
                        bad.append("%s bent at %d: %s lost with it"
                                   % (m, at, wrong))
                elif got != want:
                    bad.append("%s bent at %d: wrong bytes, no error" % (m, at))
                else:
                    same += 1
    # A file's comment in UTF-8 is told as such (`U` after its hex), marked or
    # not, whole characters only where it is cut; no other is.
    acute = "é".encode()
    for what, host, bit, text, want in (
            ("bit 11", 0, 8, acute, acute.hex() + "U"),
            ("a Unix's", 3, 0, acute, acute.hex() + "U"),
            ("DOS's", 0, 0, acute, acute.hex() + "U"),
            ("a Unix's Latin-1", 3, 0, b"\xe9", "e9"),
            ("ASCII", 3, 8, b"plain", b"plain".hex()),
            ("a long one", 3, 0, b"a" + acute * 200, None)):
        n += 1
        with tempfile.TemporaryDirectory() as tmp:
            p = os.path.join(tmp, "c.zip")
            with zipfile.ZipFile(p, "w") as z:
                i = zipfile.ZipInfo("a")
                i.create_system, i.comment = host, text
                z.writestr(i, b"x")
            b = bytearray(open(p, "rb").read())
            b[b.find(b"PK\1\2") + 9] = bit
            open(p, "wb").write(b)
            r = subprocess.run([a.macextract, "l", "--meta", p],
                               capture_output=True, text=True)
        row = [x.split()[5] for x in r.stdout.splitlines() if x.startswith("m ")]
        if want is None:
            good = len(row) == 1 and row[0].endswith("U") and \
                bytes.fromhex(row[0][:-1]).decode("utf-8", "replace") in text.decode() \
                and len(row[0]) > 300
        else:
            good = row == [want]
        if not good:
            bad.append("comment, %s: %r, exit %d" % (what, row, r.returncode))
    if a.selfcheck:
        print("run_zipnew: the wrong byte was %s" % ("heard" if bad else "NOT HEARD"))
        return 0 if bad else 1
    for b in bad:
        print("run_zipnew: " + b)
    print("run_zipnew: %d checks, %d bent archives refused and %d unchanged, "
          "%d problem(s)" % (n, refused, same, len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
