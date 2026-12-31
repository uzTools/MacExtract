#!/usr/bin/env python3
"""run_rarmeta.py — what RAR keeps of a file beside its bytes (src/fmt_rar.c).

    run_rarmeta.py [--macextract BIN] [--manifests]

Comments, dates, and a Macintosh's Finder information, graded by what was put
in, in archives RAR itself wrote here (docs/formats/rar.md, *Comments* and
*MacRAR*; fixtures/SOURCES.md):

  made-rar14-*, -rar151-*, -rar204-*   RAR 1.40.2, 1.51 and 2.04 for DOS, in
                  DOSBox. The archive's comment was a file's text (`c`), and
                  RAR 1.4's own `cw` gave it back the same; the files' were
                  typed into `cf`
  made-r3-*       RAR 3.93's `cf` and `c`: solid, 16 bits a character, headers
                  encrypted, a stored file cut across three parts
  made-r5-*, r7   RAR 5.40 and 7.11: a UTF-8 comment; the times where 7 puts
                  them, which is not where 5 does
  made-macrar-fold.rar   a folder and four files whose every catalog field was
                  set by hand on the volume MacRAR 2.5.1 read. What it does not
                  keep (the lock, comments, a backup date) is not asked for.

  made-r5-hard, -r7-twins*   hard links and files kept once (`-oh`, `-oi`)
  made-*-pw*      a password past ASCII: 16-bit characters for RAR 3, UTF-8 for
                  5 and 7, the DOS code page's bytes before

The creation dates of Windows are graded on the Linux archives with the host
changed and the header summed again: no Windows here.

**What it cannot see**: whether the Macintosh keeps the image a comment needs
(tests/unit_formats.c, test_rar), the comment in the Finder's own window, or a
folder's window drawn (the shell writes both as it does for any format). On
System 7.0.1 PBDTGetComment gave seven of these archives' comments back
(2026-12-31, `run.py -D UNC_AT_DTCOMMENT --out-kb 4096`); a comment longer
than Get Info holds, but for its cut.
"""
import argparse
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FIX = os.path.join(ROOT, "fixtures")
PW = "hushnow"
LONG = b"".join(b"Line %d of a longer comment, with words that come again and "
                b"again.\r\n" % i for i in range(40))
HELLO = "Hello from the file comment\ra second line"
UNI = "café € uni\n"
TYPED = {"ONE.TXT": HELLO, "TWO.TXT": "The other one"}
READ = {"ONE.TXT": HELLO + "\r", "TWO.TXT": "plain secret note\r"}

# name: the archive's comment (its bytes), the files' ('' none), a password
WANT = {
    "made-rar14-cmt.rar": (LONG, {"ONE.TXT": "", "TWO.TXT": ""}, None),
    "made-rar14-notes.rar": (None, TYPED, None),
    "made-rar151-notes.rar": (LONG, TYPED, None),
    "made-rar204-notes.rar": (LONG, TYPED, None),
    "made-r3-notes.rar": (None, READ, None),
    "made-r3-notessolid.rar": (None, READ, None),
    "made-r3-notesuni.rar": (UNI.encode(), {"ONE.TXT": UNI.replace("\n", "\r")}, None),
    "made-r3-noteshp.rar": (None, {"ONE.TXT": HELLO + "\r", "TWO.TXT": ""}, PW),
    "made-r3-notesstored.rar": ((HELLO + "\r").replace("\r", "\n").encode(), READ, None),
    "made-r3-notesppm.rar": (None, {"P1.TXT": "", "P2.TXT": HELLO + "\r",
                                    "P3.TXT": "plain secret note\r"}, None),
    "made-r3-notesvol.part1.rar": (None, {"BIG.BIN": HELLO + "\r", "ONE.TXT": ""}, None),
    "made-r3-cmthp.rar": (b"plain secret note\n", {"ONE.TXT": ""}, PW),
    "made-r5-cmtuni.rar": (UNI.encode(), {"ONE.TXT": ""}, None),
    "made-r5-cmthp.rar": (UNI.encode(), {"ONE.TXT": ""}, PW),
}
# The catalog as it was set: created, changed, DInfo or FInfo.
FOLD = {
    "Fold": (0xB1B2B3B4, 0xB2C3D4E5,
             struct.pack(">hhhhHhhH", 61, 52, 343, 434, 0x07E6, 55, 66, 0x0107)),
    "Fold/Lockd": (0xB4A1B2C3, 0xB5C1D2E3,
                   b"TEXTttxt" + struct.pack(">Hhhh", 0x1D0C, 71, 82, 0)),
    "Fold/Plain": (0xB4A1B2C4, 0xB5C1D2E4,
                   b"TEXTttxt" + struct.pack(">Hhhh", 0x0100, 72, 83, 0)),
}
# ONE.TXT was changed at 2026-12-30 23:31:09 UTC, as `stat` had it.
CHANGED = 1798673469 + 2082844800
# Files kept once for two or more: name, a password, which are hard links.
ONE, BIG, TWO = "c2501fd3acd84fc0", "c73a391d7ba87725", "2e85dc12e30c6725"          # SHA-256, the first 16
SAME = {"a.txt": ONE, "h.txt": ONE, "s.txt": ONE, "sub/b.txt": ONE,
        "sub/h2.txt": ONE, "big1.txt": BIG, "sub/big2.txt": BIG, "z.txt": TWO}
TWINS = {
    "made-r5-hard.rar": (None, {"a.txt", "h.txt", "sub/h2.txt"}, False),
    "made-r7-twins.rar": (None, {"h.txt", "s.txt", "sub/h2.txt"}, True),
    "made-r7-twinshp.rar": ("secret", {"h.txt", "a.txt", "sub/h2.txt"}, False),
}
# Passwords past ASCII, as a terminal has them and as a Macintosh does.
WORDS = {
    "made-rar14-pwdos.rar": "h\u00e9ll\u00f6", "made-rar151-pwdos.rar": "h\u00e9ll\u00f6",
    "made-rar204-pwdos.rar": "h\u00e9ll\u00f6", "made-r3-pwuni.rar": "h\u00e9llo",
    "made-r5-pwuni.rar": "\u20acuro \u00f1",
}
FAILS = []


def fail(msg):
    FAILS.append(msg)
    print("  FAIL", msg)


def meta(cli, path, pw):
    """{name: [created, changed, info, comment]} of `l --meta`."""
    r = subprocess.run([cli, "l", "--meta", *(["-p", pw] if pw else []), path],
                       capture_output=True, timeout=120)
    got = {}
    for line in r.stdout.decode("utf-8", "replace").split("\n"):
        w = line.split(" ")
        if w[0] == "m" and len(w) >= 7:
            c = w[5].rstrip("U+")
            raw = b"" if c == "-" else bytes.fromhex(c)
            got[" ".join(w[6:])] = [
                None, None, b"" if w[1] == "-" else bytes.fromhex(w[1]),
                raw.decode("utf-8" if "U" in w[5] else "mac-roman")]
        elif w[0] == "t" and len(w) >= 4 and " ".join(w[3:]) in got:
            got[" ".join(w[3:])][:2] = w[1:3]
    return got


def date(s):
    return None if s in (None, "-") else int(s.rstrip("Z"), 16)


def comments(cli, path, want, tmp):
    text, files, pw = want
    out = tempfile.mkdtemp(dir=tmp)
    r = subprocess.run([cli, "x", *(["-p", pw] if pw else []), "-o", out, path],
                       capture_output=True, timeout=120)
    if r.returncode != 0:
        return "extracts with %d" % r.returncode
    p = os.path.join(out, os.path.basename(path) + ".comment.txt")
    got = open(p, "rb").read() if os.path.exists(p) else None
    if got != text:
        return "the archive's comment is %r" % (got and got[:60])
    m = meta(cli, path, pw)
    if {n: v[3] for n, v in m.items()} != files:
        return "the files' comments are %r" % {n: v[3] for n, v in m.items()}
    return None


def fold(cli, path):
    m = meta(cli, path, None)
    for n, (made, changed, info) in FOLD.items():
        if n not in m:
            return "no %s in %r" % (n, sorted(m))
        v = m[n]
        if date(v[0]) != made:
            return "%s created %s" % (n, v[0])
        if date(v[1]) != changed & ~1:          # MS-DOS's, two seconds apart
            return "%s changed %s" % (n, v[1])
        if v[2][:16] != info:
            return "%s: %s for %s" % (n, v[2].hex(), info.hex())
    return None


def short(cli, path, pw, tmp):
    """At every memory the files come out in, a comment comes out or is said
    to be lost: (budgets where one was lost, a failure or None)."""
    lost = 0
    names = set(WANT[os.path.basename(path)][1])
    said = b"its comment could not be read"
    full = None
    for kb in [512] + list(range(8, 96)):
        out = tempfile.mkdtemp(dir=tmp)
        r = subprocess.run([cli, "x", "--budget", str(kb * 1024), "-o", out, path],
                           capture_output=True, timeout=120)
        if r.returncode != 0:
            continue
        if not names <= set(os.listdir(out)):
            return 0, "%d KB: %r" % (kb, os.listdir(out))
        if full is None:
            full = r.stderr.count(said)
            if full:
                return 0, "a comment is lost with memory enough"
        lost += r.stderr.count(said) > 0
    return lost, None


def crowded(cli, path, tmp):
    """PPMd short of its memory leaves a comment's: none is lost at any."""
    whole = 0
    for kb in range(600, 1200, 12):
        out = tempfile.mkdtemp(dir=tmp)
        r = subprocess.run([cli, "x", "--budget", str(kb * 1024), "-o", out, path],
                           capture_output=True, timeout=120)
        whole += r.returncode == 0
        if r.returncode == 0 and b"comment could not be read" in r.stderr:
            return "%d KB" % kb
    return None if whole > 20 else "only %d sizes were enough" % whole


def digests(out):
    got = {}
    for d, _, names in os.walk(out):
        for n in names:
            p = os.path.join(d, n)
            got[os.path.relpath(p, out)] = (
                hashlib.sha256(open(p, "rb").read()).hexdigest()[:16],
                os.stat(p).st_nlink)
    return got


def twins(cli, path, want, tmp):
    pw, hard, solid = want
    first = {"made-r5-hard.rar": "s.txt", "made-r7-twins.rar": "a.txt",
             "made-r7-twinshp.rar": "s.txt"}[os.path.basename(path)]
    for trap in (False, True):
        # Another file has the first one's name already: it must not be copied.
        out = tempfile.mkdtemp(dir=tmp)
        if trap:
            with open(os.path.join(out, first), "wb") as f:
                f.write(b"x" * 340)
        r = subprocess.run([cli, "x", *(["-p", pw] if pw else []), "-o", out, path],
                           capture_output=True, timeout=120)
        said = {ln.split(": ")[1] for ln in r.stderr.decode().split("\n")
                if "hard link replaced" in ln}
        got = digests(out)
        if any(n != 1 for _, n in got.values()):
            return "a link was made"
        if not trap:
            if r.returncode or {k: v[0] for k, v in got.items()} != SAME:
                return "exit %d, %r" % (r.returncode, got)
            if said != hard:
                return "hard links said of %r" % said
        elif any(v[0] != SAME[k] for k, v in got.items() if k != first):
            return "another file was copied: %r" % got
        elif not solid and len(got) != len(SAME):
            return "not unpacked again: %r" % sorted(got)
    r = subprocess.run([cli, "t", *(["-p", pw] if pw else []), path],
                       capture_output=True, timeout=120)
    return "test says %d" % r.returncode if r.returncode else None


def words(cli, path, word):
    for enc in ("utf-8", "mac_roman"):
        r = subprocess.run([cli, "t", "-p", word.encode(enc), path],
                           capture_output=True, timeout=120)
        if r.returncode:
            return "refused in %s" % enc
    r = subprocess.run([cli, "t", "-p", "hello", path], capture_output=True, timeout=120)
    return None if r.returncode else "opened by another"


def roman():
    """src/fmt_rar_head.c's MacRoman, against Python's."""
    s = open(os.path.join(ROOT, "src", "fmt_rar_head.c")).read()
    t = re.search(r"rar_roman\[128\] = \{(.*?)\};", s, re.S).group(1)
    got = [int(x, 16) for x in re.findall(r"0x([0-9A-F]+)", t)]
    return got == [ord(bytes([i]).decode("mac_roman")) for i in range(128, 256)]


def damaged(cli, path, tmp):
    """The first file's comment with a byte changed: the file, and a word."""
    b = bytearray(open(path, "rb").read())
    at = b.rindex(b"CMT")                       # the last file's, its data next
    b[at + 6] ^= 0x55
    p = os.path.join(tmp, "damaged.rar")
    with open(p, "wb") as f:
        f.write(b)
    out = tempfile.mkdtemp(dir=tmp)
    r = subprocess.run([cli, "x", "-o", out, p], capture_output=True, timeout=120)
    if r.returncode or r.stderr.count(b"its comment could not be read") != 1:
        return "exit %d, %r" % (r.returncode, r.stderr[:200])
    return None


def windows(name, b):
    """The archive as Windows would have written it: the host, and the sums."""
    b = bytearray(b)
    if name == "made-r3-times.rar":
        at = 20
        b[at + 15] = 2
        n = struct.unpack_from("<H", b, at + 5)[0]
        struct.pack_into("<H", b, at, zlib.crc32(bytes(b[at + 2:at + n])) & 0xFFFF)
    else:
        i = b.index(b"\x01\x07ONE.TXT")         # host, the name's length, it
        b[i] = 0
        at = 8
        at += 4 + 1 + b[at + 4]                 # past the archive's own block
        n = b[at + 4]
        struct.pack_into("<I", b, at, zlib.crc32(bytes(b[at + 4:at + 5 + n])))
    return bytes(b)


def times(cli, path, tmp):
    name = os.path.basename(path)
    v = meta(cli, path, None).get("ONE.TXT")
    if not v or date(v[1]) != CHANGED:
        return "changed %s" % (v and v[1])
    if v[0] != "-":
        return "a Unix file has a creation date, %s" % v[0]
    if name != "made-r3-times.rar" and not v[1].endswith("Z"):
        return "an instant that does not say it is one"
    if name == "made-r7-times.rar":
        return None                             # it has no second time
    p = os.path.join(tmp, name)
    with open(p, "wb") as f:
        f.write(windows(name, open(path, "rb").read()))
    v = meta(cli, p, None).get("ONE.TXT")
    if not v or date(v[0]) is None or abs(date(v[0]) - CHANGED) > 1:
        return "created on Windows %s" % (v and v[0])
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build", "macextract"))
    ap.add_argument("--manifests", action="store_true")
    cli = os.path.abspath(ap.parse_args().macextract)
    have = 0
    with tempfile.TemporaryDirectory(prefix="rarmeta-") as tmp:
        def each(name, f):
            nonlocal have
            path = os.path.join(FIX, name)
            if not os.path.exists(path):
                print("  %s: not here" % name)
                return
            have += 1
            bad = f(path)
            if bad:
                fail("%s: %s" % (name, bad))
        for name, want in WANT.items():
            each(name, lambda p: comments(cli, p, want, tmp))
        each("made-macrar-fold.rar", lambda p: fold(cli, p))
        for name in ("made-r3-times.rar", "made-r5-times.rar", "made-r7-times.rar"):
            each(name, lambda p: times(cli, p, tmp))
        for name, want in TWINS.items():
            each(name, lambda p: twins(cli, p, want, tmp))
        for name, word in WORDS.items():
            each(name, lambda p: words(cli, p, word))
        if not roman():
            fail("the MacRoman table is not Python's")
        path = os.path.join(FIX, "made-r3-notessolid.rar")
        if os.path.exists(path):
            lost, bad = short(cli, path, None, tmp)
            if bad or not lost:
                fail("short of memory: %s" % (bad or "no comment was ever lost"))
            bad = damaged(cli, path, tmp)
            if bad:
                fail("a damaged comment: %s" % bad)
        path = os.path.join(FIX, "made-r3-notesppm.rar")
        if os.path.exists(path):
            bad = crowded(cli, path, tmp)
            if bad:
                fail("PPMd leaves a comment no room: %s" % bad)
        if not have:
            print("run_rarmeta: SKIP, none of its archives here")
            return 77
        # A control: a changed expectation must not pass.
        path = os.path.join(FIX, "made-r3-notes.rar")
        if os.path.exists(path) and not comments(
                cli, path, (None, dict(READ, **{"TWO.TXT": "x"}), None), tmp):
            fail("a changed expectation passed: control")
    if FAILS:
        print("run_rarmeta: %d FAILED" % len(FAILS))
        return 1
    print("run_rarmeta: %d archives give back their comments, dates, Finder "
          "information and twins, and open by their passwords" % have)
    return 0


if __name__ == "__main__":
    sys.exit(main())
