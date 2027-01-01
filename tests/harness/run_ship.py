#!/usr/bin/env python3
"""run_ship.py — ship (src/fmt_ship.c), graded by ship.

    run_ship.py [--macextract BIN] [--corpus DIR | --no-corpus] [--selfcheck]

Mark Adler's ship 1.1 (reference/ship/ship.c, tools/fetch_references.sh) is
the encoder and the decoder. It is compiled here and run in
tools/sandbox.py, once, by a script that encodes every subject in both
codings, whole and cut in parts, and then decodes its own parts.

  - Every stream it writes is read here and compared with the file that went
    in: lengths that end each kind of group, every byte value, an empty file,
    standard input, several files in one stream.
  - The same parts joined backwards, shuffled, twice over, with mail around
    them, with CR and CR LF line ends, with blanks before every line.
  - Lengths swept so that a part ends at every place round the file's end.
    ship refuses some of its own sets (fmt_ship.c, COUNT): they must be read
    here, and the sweep must find some in each coding.
  - A file a part, part0001 and on, opened from the first, a middle one and the
    last, and with one gone.
  - Damage: a part missing at each place, a character changed, the end cut
    off: the file fails, and the one after it is read.
  - libxad's three sample files, from its own test set.
  - Without the reference, the streams run_ship.encode() writes, which the
    reference's are compared with byte for byte where it is there.

  - The posts of comp.sources.hp48 where they are on this machine (~/.cache/macextract/specimens/ship/posts;
    TESTING.md, *ship*): each as ship reads it, and all of them in one file,
    shuffled, where every file's CRC has to agree.

--selfcheck hands the comparison a wrong byte and must hear it.

What it CANNOT see: the fast coding in a file somebody sent, every post
found being base 85; the Macintosh.
"""
import argparse
import binascii
import os
import random
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import cliexit                                               # noqa: E402
import sandbox                                               # noqa: E402

SRC = os.path.join(ROOT, "reference", "ship", "ship.c")
XAD = os.path.join(ROOT, "reference", "libxad", "testfiles", "ASCII", "autogen")
POSTS = os.path.expanduser("~/.cache/macextract/specimens/ship/posts")
SAFE = (b"{\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ_"
        b"abcdefghijklmnopqrstuvwxyz}")
TEXT = b"ship was Mark Adler's answer to uuencode, in 1991.\n"


def encode(files, fast=False, k=0):
    """ship's own output for [(name, data)]: a list of parts. `k` is its
    -nnn, K bytes a part; 0 is one part."""
    most = 4 + k * 1024 // (81 if fast else 77) if k else 0
    mark = b"$ f\n" if fast else b"$\n"
    parts, cur, lines = [], [], 0

    def cut():
        nonlocal cur, lines
        parts.append(b"".join(cur))
        cur, lines = [], 0

    for name, data in files:
        whole = data + binascii.crc32(data).to_bytes(4, "little")
        if most and lines >= most - 5:
            cut()
        cur.append(mark + b"ship " + name + b"\n")
        lines += 2
        row, at, n, full = bytearray(), 0, 0, 79 if fast else 15

        def out(bs):
            nonlocal row, n, lines
            if not row and bs[:1] == b".":
                row += b" "
            row += bs
            n += 1
            if n == full:
                cur.append(bytes(row) + b"\n")
                row, n = bytearray(), 0
                lines += 1
                if most and lines >= most - 2:
                    cur.append(mark + b"more\n")
                    cut()
                    cur.append(mark + b"cont %d %s\n" % (min(at, len(data)),
                                                         name))
                    lines = 2

        if fast:
            d = j = 0
            for at, b in enumerate(whole, 1):
                d |= b << j
                j += 8
                for again in range(2):
                    if again and not (j >= 6 and d & 63 >= 22 or j >= 7):
                        break
                    if d & 63 >= 22:
                        out(SAFE[(d & 63) + 22:][:1])
                        d >>= 6
                        j -= 6
                    else:
                        out(SAFE[(d & 63) + (22 if d & 64 else 0):][:1])
                        d >>= 7
                        j -= 7
            if j:
                c = SAFE[d + (22 if d >= 22 else 0):][:1]
                row += (b" " if not row and c == b"." else b"") + c
        else:
            for i in range(0, len(whole), 4):
                g = whole[i:i + 4]
                at = i + len(g)
                v = int.from_bytes(g, "little")
                digs = bytes(SAFE[v // 85 ** e % 85] for e in range(len(g) + 1))
                if len(g) == 4:
                    out(digs)
                else:
                    row += (b" " if not row and digs[:1] == b"." else b"") + digs
        if row:
            cur.append(bytes(row) + b"\n")
            lines += 1
        cur.append(mark + b"end\n")
        lines += 2
    parts.append(b"".join(cur))
    return parts


def build(tmp):
    """ship.c compiled, its 32-bit integer being 32 bits; None without the
    reference."""
    if not os.path.exists(SRC):
        return None
    with open(SRC, encoding="latin-1") as f:
        s = f.read()
    old = "typedef unsigned long ulg;"
    if s.count(old) != 1:
        raise SystemExit("run_ship: reference/ship/ship.c is not ship 1.1")
    c = os.path.join(tmp, "ship.c")
    with open(c, "w", encoding="latin-1") as f:
        f.write(s.replace(old, "typedef unsigned int ulg;"))
    exe = os.path.join(tmp, "ship")
    r = subprocess.run(["gcc", "-w", "-O1", "-std=gnu89", "-fcommon", "-o", exe, c],
                       capture_output=True)
    if r.returncode:
        raise SystemExit("run_ship: ship.c does not compile: %s"
                         % r.stderr.decode("utf-8", "replace")[-400:])
    return exe


class Reader:
    def __init__(self, exe, tmp):
        self.exe, self.tmp, self.n = exe, tmp, 0

    def __call__(self, data, name="post.ship"):
        self.n += 1
        d = os.path.join(self.tmp, "r%d" % self.n)
        os.makedirs(d)
        src = os.path.join(d, name)
        with open(src, "wb") as f:
            f.write(data)
        out = os.path.join(d, "out")
        r = cliexit.guard(subprocess.run(
            [self.exe, "x", "-nr", "-o", out, src], capture_output=True), "run_ship")
        got = {}
        for base, _, names in os.walk(out):
            for x in names:
                with open(os.path.join(base, x), "rb") as f:
                    got[os.path.relpath(os.path.join(base, x), out)] = f.read()
        return r, got


def sample():
    """The fixture: three files, fast and base 85, in parts out of order
    with mail around them. Returns (stream, files)."""
    rnd = random.Random(1991)
    files = [(b"ship.txt", TEXT * 60), (b"ship.bin", rnd.randbytes(3001)),
             (b"every.byte", bytes(range(256)) * 4)]
    a = encode(files[:2], k=2)
    b = encode(files[2:], fast=True, k=1)
    parts = [a[1], a[0]] + a[2:] + b[::-1]
    return mailed(parts), files


def mailed(parts):
    return b"".join(
        b"From adler Mon Nov  4 12:00:%02d 1991\nTo: fred\nSubject: part%04d\n"
        b"\n$ ship -u p?\n$\n\n%s\n-- \n$5 a part, postage paid\n" % (i, i + 1, p)
        for i, p in enumerate(parts))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build", "macextract"))
    ap.add_argument("--corpus", default=POSTS)
    ap.add_argument("--no-corpus", action="store_true")
    ap.add_argument("--selfcheck", action="store_true")
    a = ap.parse_args()
    bad, cases = [], 0
    rnd = random.Random(85)
    subjects = {"text": TEXT * 400, "empty": b"", "zero": bytes(5000),
                "ones": b"\xff" * 5000, "all": bytes(range(256)) * 20,
                "noise": rnd.randbytes(40000)}
    for n in range(1, 10):
        subjects["n%d" % n] = rnd.randbytes(n)

    with tempfile.TemporaryDirectory(dir=os.path.join(ROOT, ".tmp")
                                     if os.path.isdir(os.path.join(ROOT, ".tmp"))
                                     else None) as tmp:
        ours = Reader(os.path.abspath(a.macextract), tmp)

        def same(what, data, want, ok=True):
            nonlocal cases
            cases += 1
            r, got = ours(data)
            if a.selfcheck and want:
                k = sorted(want)[0]
                want = dict(want, **{k: want[k] + b"!"})
            if (r.returncode == 0) != ok:
                bad.append("%s: exit %d %s" % (what, r.returncode, r.stderr[-160:]))
            for k in sorted(set(want) | set(got)):
                if want.get(k) != got.get(k):
                    bad.append("%s: %s differs (%s here, %s wanted)" % (
                        what, k, *("nothing" if x is None else len(x)
                                   for x in (got.get(k), want.get(k)))))
            return r

        # Every stream, and each way it can arrive.
        for fast in (False, True):
            f = " fast" if fast else ""
            for name, data in subjects.items():
                one = encode([(name.encode(), data)], fast)[0]
                same(name + f, one, {name: data})
            some = [(x.encode(), subjects[x]) for x in ("text", "noise", "n3", "all")]
            want = {x.decode(): y for x, y in some}
            parts = encode(some, fast, 3)
            if len(parts) < 15:
                bad.append("only %d parts%s" % (len(parts), f))
            mixed = parts[:]
            rnd.shuffle(mixed)
            whole = b"".join(parts)
            same("parts" + f, whole, want)
            same("backwards" + f, b"".join(parts[::-1]), want)
            same("shuffled" + f, b"".join(mixed), want)
            same("mailed" + f, mailed(parts), want)
            same("mailed, shuffled" + f, mailed(mixed), want)
            only = encode(some[1:2], fast, 3)
            same("later parts twice" + f,
                 b"".join(only[:1] + [p + p for p in only[1:]]),
                 {"noise": subjects["noise"]})
            same("CR" + f, whole.replace(b"\n", b"\r"), want)
            same("CR LF" + f, whole.replace(b"\n", b"\r\n"), want)
            same("blanks" + f, whole.replace(b"\n", b"  \n  "), want)
            # A line of blanks as long as the probe's buffer, where its first
            # version read on past the end.
            same("blank lines" + f, b"".join(b" " * k + b"\n" for k in
                                             range(1, 60)) + whole, want)
            same("aliases" + f, re.sub(
                rb"(?m)^(?!ship|cont|more|end|\$).*$",
                lambda m: m[0].replace(b"{", b"!").replace(b"+", b"|"), whole), want)
            # No part is missed in silence, and nothing beside it is lost.
            big = encode([(b"noise", subjects["noise"]), (b"n3", subjects["n3"])],
                         fast, 5)
            for i in range(len(big)):
                cases += 1
                r, got = ours(b"".join(big[:i] + big[i + 1:]))
                if r.returncode == 0 or got.get("noise") == subjects["noise"]:
                    bad.append("part %d missing%s, and not told of" % (i + 1, f))
                if i < len(big) - 1 and got.get("n3") != subjects["n3"]:
                    bad.append("part %d missing%s took n3 with it" % (i + 1, f))
            s = bytearray(one := encode([(b"text", subjects["text"]),
                                         (b"n3", subjects["n3"])], fast)[0])
            s[2000] = ord("a") if s[2000] != ord("a") else ord("b")
            for what, d, n3 in (("a wrong character", bytes(s), True),
                                ("cut off", one[:9000], False)):
                cases += 1
                r, got = ours(d)
                if r.returncode == 0 or (got.get("n3") == subjects["n3"]) != n3:
                    bad.append("%s%s: exit %d, %s" % (what, f, r.returncode,
                                                      sorted(got)))
        # A file a part, as ship -nnn names them: a set by name, opened from
        # any of them; and files of that kind of name that are not ship's.
        for fast in (False, True):
            files = [(x.encode(), subjects[x]) for x in ("text", "noise", "n3")]
            parts = encode(files, fast, 8)
            d = os.path.join(tmp, "set%d" % fast)
            os.makedirs(d)
            for i, x in enumerate(parts, 1):
                open(os.path.join(d, "part%04d" % i), "wb").write(x)
            for i in (1, 2, len(parts), 0):
                cases += 1
                if not i:                          # and one of them gone
                    os.rename(os.path.join(d, "part0002"), os.path.join(d, "gone"))
                o = os.path.join(d, "o%d" % i)
                r = cliexit.guard(subprocess.run(
                    [ours.exe, "x", "-o", o, os.path.join(d, "part%04d" % (i or 1))],
                    capture_output=True), "run_ship")
                got = {x: open(os.path.join(o, x), "rb").read()
                       for x in os.listdir(o)} if os.path.isdir(o) else {}
                if i and (r.returncode or got != {n.decode(): b for n, b in files}):
                    bad.append("the set from part %d: exit %d, %s" % (
                        i, r.returncode, r.stderr[-120:]))
                if not i and (r.returncode == 0 or b"part 2" not in r.stderr):
                    bad.append("a set without part 2: exit %d, %s" % (
                        r.returncode, r.stderr[-120:]))
        cases += 1
        for x in ("Photo1994", "Photo1995"):
            open(os.path.join(tmp, x), "wb").write(TEXT)
        r = subprocess.run([ours.exe, "x", "-o", os.path.join(tmp, "ph"),
                            os.path.join(tmp, "Photo1994")], capture_output=True)
        if r.returncode == 0:
            bad.append("two files called by years are joined")
        cases += 1
        r, got = ours(encode([(b"-", TEXT)])[0], "letter.ship")
        if r.returncode or list(got.values()) != [TEXT] or "-" in got:
            bad.append("from standard input: exit %d, %s" % (r.returncode, sorted(got)))
        # Text that only talks about it.
        cases += 1
        if ours(b"$\nthe ship sails\n$ ship -25 foo\n" + TEXT)[0].returncode == 0:
            bad.append("prose is taken for a ship file")
        st, files = sample()
        same("the fixture", st, {n.decode(): d for n, d in files})

        # libxad's three samples, each beside the file it is of.
        for name in ("allbytes", "hello", "zeroes"):
            d = os.path.join(XAD, name, name)
            if os.path.exists(d + ".ship"):
                same("libxad's %s.ship" % name, open(d + ".ship", "rb").read(),
                     {name: open(d, "rb").read()})

        # ship itself: what it writes, and what it makes of its own parts.
        exe = None if a.selfcheck else build(tmp)
        said = "no reference/ship, so no ship"
        if exe:
            src, out = os.path.join(tmp, "src"), os.path.join(tmp, "theirs")
            os.makedirs(src)
            os.makedirs(out)
            sweep = {"s%d" % n: rnd.randbytes(n) for n in range(700, 1000)}
            for name, data in dict(subjects, **sweep).items():
                with open(os.path.join(src, name), "wb") as fh:
                    fh.write(data)
            with open(os.path.join(src, "go"), "w") as fh:
                fh.write("""for m in 85 f; do [ $m = f ] && o=-f || o=
for n in %s; do
mkdir -p /o/$m/$n && cd /o/$m/$n || exit 1
case $n in s*) /t/ship -q $o -1 /in/$n;; *) /t/ship -q $o /in/$n > part0001;; esac
mkdir u && cd u && { /t/ship -u -q ../part* 2> ../said; echo $? > ../rc; }
done
mkdir /o/$m/many && cd /o/$m/many && /t/ship -q $o -3 %s
done
""" % (" ".join(list(subjects) + list(sweep)),
                    " ".join("/in/" + x for x in ("text", "noise", "n3", "all"))))
            r = sandbox.run(["sh", "/in/go"], ro=[(src, "/in"), (exe, "/t/ship")],
                            rw=(out, "/o"), capture_output=True)
            if r.returncode:
                bad.append("ship in the sandbox: %s" % r.stderr[-300:])
            refused = {"85": 0, "f": 0}
            sets = 0
            for m in ("85", "f"):
                for name, data in dict(subjects, **sweep, many=None).items():
                    d = os.path.join(out, m, name)
                    files = [(name.encode(), data)] if data is not None else some
                    parts = [open(os.path.join(d, x), "rb").read()
                             for x in sorted(os.listdir(d)) if x.startswith("part")]
                    k = 1 if name in sweep else 3 if data is None else 0
                    mine = encode(files, m == "f", k)
                    sets += 1
                    if mine != parts:
                        bad.append("%s %s: encode() is not ship's" % (m, name))
                    same("ship's %s %s" % (m, name), b"".join(parts[::-1]),
                         {n.decode(): x for n, x in files})
                    if data is not None:
                        rc = open(os.path.join(d, "rc")).read().strip()
                        got = os.path.join(d, "u", name)
                        if rc != "0":
                            refused[m] += 1
                            if b"wrong sequence" not in open(os.path.join(d, "said"),
                                                             "rb").read():
                                bad.append("%s %s: ship says something else" % (m, name))
                        elif open(got, "rb").read() != data:
                            bad.append("%s %s: ship read it wrong" % (m, name))
            if not refused["85"] or not refused["f"]:
                bad.append("ship refused none of its own sets: %s" % refused)
            said = ("%d streams by ship 1.1 the same as encode()'s, %d + %d of "
                    "which ship refuses and this reads" % (sets, refused["85"],
                                                            refused["f"]))
            # What people sent: each post, and then all of them at once.
            posts = [] if a.no_corpus or not os.path.isdir(a.corpus) else \
                sorted(os.listdir(a.corpus))
            if posts:
                out = os.path.join(tmp, "posts")
                os.makedirs(out)
                with open(os.path.join(src, "post"), "w") as fh:
                    fh.write('cd /p && for n in *; do mkdir /o/$n && cd /o/$n && '
                             '{ /t/ship -u -q /p/$n 2> /dev/null; echo $? > .rc; }\n'
                             'done; exit 0\n')
                r = sandbox.run(["sh", "/in/post"], ro=[
                    (src, "/in"), (exe, "/t/ship"), (a.corpus, "/p")],
                    rw=(out, "/o"), capture_output=True)
                if r.returncode:
                    bad.append("the posts in the sandbox: %s" % r.stderr[-300:])
                everything, read, apart = [], 0, 0
                for name in posts:
                    cases += 1
                    with open(os.path.join(a.corpus, name), "rb") as fh:
                        data = fh.read()
                    everything.append(data)
                    d = os.path.join(out, name)
                    rc = int(open(os.path.join(d, ".rc")).read())
                    want = {x: open(os.path.join(d, x), "rb").read()
                            for x in os.listdir(d) if x != ".rc"}
                    r, got = ours(data)
                    if (rc == 0) != (r.returncode == 0):
                        bad.append("%s: ship says %d, this %d" % (name, rc, r.returncode))
                    elif rc:
                        apart += 1
                    elif got != want:
                        bad.append("%s: not as ship reads it" % name)
                    else:
                        read += 1
                rnd.shuffle(everything)
                cases += 1
                r, got = ours(b"".join(everything))
                if r.returncode or len(got) <= read:
                    bad.append("the posts in one file: exit %d, %d files, %s" % (
                        r.returncode, len(got), r.stderr[-200:]))
                said += ("; %d posts of comp.sources.hp48 read as ship reads them, "
                         "%d parts of a file refused as it refuses them, %d files "
                         "from all of them shuffled" % (read, apart, len(got)))
    if a.selfcheck:
        print("run_ship: the wrong byte was %s" % ("heard" if bad else "NOT HEARD"))
        return 0 if bad else 1
    for b in bad[:40]:
        print("run_ship: " + b)
    print("run_ship: %d cases; %s; %d problem(s)" % (cases, said, len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
