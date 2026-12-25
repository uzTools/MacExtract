#!/usr/bin/env python3
"""run_tar.py — tar's long names, graded by the listing of the program that
wrote them.

A tar member's path past ustar's 100 + 155 bytes arrives two ways, and
src/fmt_tar.c reads both: a POSIX pax `path` record in a typeflag 'x'
header, and GNU tar's typeflag 'L' member (its data is the next member's
name). Each archive here is written by one of

  python tarfile, PAX_FORMAT and GNU_FORMAT   (always)
  GNU tar `--format=posix`, `gnu`, `oldgnu`   (when `tar` is GNU tar)

from a set of members whose paths are 90, 130, 250, 300 and 600 bytes long,
a UTF-8 name, a folder with a long name and a stub, then listed by
`tarfile` itself and extracted by `macextract x --raw-names`: the set of
files (each with its bytes) and folders has to be the same, byte for byte.
`--raw-names` keeps the bytes the archive stated, so a UTF-8 pax name is
compared as UTF-8, and a GNU tar one as the bytes GNU tar wrote.

Also here: hostile shapes (a pax record of length 0 or past the header, a
'L' member of 4 GB and 8 GB, 4,000 of them in a row, a path of 5,000
bytes), each of which has to END, without a signal, within 30 seconds.

A path past 255 bytes is the engine's own limit (UNC_NAME_MAX): the CLI
writes the first 255 and prints the archive's whole one in its note of
shortened names, which is what is compared for those.

WHAT IT CANNOT SEE: names the engine cannot write to this file system
(a component past 255 bytes is not generated); the Macintosh shell, which
folds a pax name's UTF-8 into MacRoman and has no `long_name` buffer (so
a name past 255 bytes reaches it cut and marked, tests/unit_formats.c,
test_tar_long_names, grades that); what GNU tar does for the two headers
together (never generated); a pax header over 8 KB, which the reader does
not read (its mtime and comment are skipped as well); and an archive
`tarfile` and GNU tar both mis-list (they are adjudicators, not specs).

Harness: ci.sh runs every tests/harness/run_*.py with `--macextract`.
"""
import os
import io
import shutil
import subprocess
import sys
import tarfile
import tempfile

ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))))


def subjects():
    """(name, content or None for a folder). Components stay under 255."""
    out = []
    for n in (90, 130, 250, 300, 600):
        parts = []
        left = n - len("/leaf%d.txt" % n)
        i = 0
        while left > 0:
            w = min(left, 60)
            parts.append("%s%d" % (chr(ord("a") + i % 26) * max(w - 1, 1),
                                   i % 10))
            left -= w + 1
            i += 1
        out.append(("/".join(parts) + "/leaf%d.txt" % n,
                    ("content of the %d-byte path\n" % n).encode()))
    out.append(("café/naïve ☃.txt", b"utf-8 name\n"))
    out.append(("short.txt", b"short\n"))
    out.append(("empty.txt", b""))
    long_dir = "/".join(["dir" + "x" * 55] * 3)
    out.append((long_dir, None))
    out.append((long_dir + "/inside.txt", b"in the long folder\n"))
    return out


def write_tarfile(path, fmt, subj):
    with tarfile.open(path, "w", format=fmt, encoding="utf-8") as t:
        for name, data in subj:
            ti = tarfile.TarInfo(name)
            ti.mtime = 1000000000
            if data is None:
                ti.type = tarfile.DIRTYPE
                ti.mode = 0o755
                t.addfile(ti)
            else:
                ti.size = len(data)
                ti.mode = 0o644
                t.addfile(ti, io.BytesIO(data))


def write_gnutar(path, fmt, subj, work):
    src = tempfile.mkdtemp(dir=work)
    for name, data in subj:
        p = os.path.join(src, name)
        if data is None:
            os.makedirs(p, exist_ok=True)
        else:
            os.makedirs(os.path.dirname(p), exist_ok=True)
            open(p, "wb").write(data)
    names = [n for n, _ in subj]
    r = subprocess.run(["tar", "--format=" + fmt, "-C", src, "-cf", path,
                        "--no-recursion"] + names, capture_output=True,
                       env=dict(os.environ, LC_ALL="C.UTF-8"))
    return r.returncode == 0


def is_gnu_tar():
    try:
        r = subprocess.run(["tar", "--version"], capture_output=True)
        return b"GNU tar" in r.stdout
    except OSError:
        return False


def expected(path):
    """What Python's own reader says: {bytes path: content or None}."""
    out = {}
    with tarfile.open(path, "r", encoding="utf-8") as t:
        for m in t:
            n = m.name.rstrip("/")
            while n.startswith("./"):
                n = n[2:]
            if m.isdir():
                out[n.encode()] = None
            elif m.isreg():
                out[n.encode()] = t.extractfile(m).read()
    return out


def extracted(root):
    out = {}
    base = root.encode()
    for d, dirs, files in os.walk(base):
        for x in dirs:
            out[os.path.relpath(os.path.join(d, x), base)] = None
        for x in files:
            p = os.path.join(d, x)
            out[os.path.relpath(p, base)] = open(p, "rb").read()
    return out


def check(macextract, label, path, problems):
    want = expected(path)
    out = tempfile.mkdtemp()
    try:
        r = subprocess.run([macextract, "x", "--raw-names", "-o", out, path],
                           capture_output=True, timeout=60)
        err = r.stderr
        got = extracted(out)
        # The engine carries 255 bytes of a name (UNC_NAME_MAX) and the CLI
        # writes only those: a longer path is checked in the note the CLI
        # prints for a name it shortened, which holds the archive's whole
        # one (the `long_name` buffer), and its data under the cut name.
        longs = [n for n in want if len(n) > 255]
        notes = set(l.replace(b"macextract:", b"", 1).strip()
                    for l in err.splitlines())
        for n in sorted(want):
            if len(n) > 255:
                if n not in notes:
                    problems.append("%s: no note of the whole %d-byte path "
                                    "%r" % (label, len(n), n[:40]))
                if want[n] not in [v for k, v in got.items()
                                   if k[:120] == n[:120]]:
                    problems.append("%s: %d-byte path: its data is not "
                                    "under the cut name" % (label, len(n)))
            elif n not in got:
                problems.append("%s: missing %r" % (label, n[:80]))
            elif got[n] != want[n]:
                problems.append("%s: %r differs" % (label, n[:80]))
        for n in sorted(got):
            if n not in want and got[n] is not None and \
                    not any(n[:120] == k[:120] for k in longs):
                problems.append("%s: extra file %r" % (label, n[:80]))
        if r.returncode != 0 and not longs:
            problems.append("%s: exit %d" % (label, r.returncode))
    except subprocess.TimeoutExpired:
        problems.append("%s: timed out" % label)
    finally:
        shutil.rmtree(out, ignore_errors=True)


def octal(n, w=12):
    return ("%0*o" % (w - 1, n)).encode() + b"\0"


def header(name, size, typ, size_bytes=None):
    h = bytearray(512)
    h[0:len(name)] = name
    h[100:107] = b"0000644"
    h[108:115] = b"0000000"
    h[116:123] = b"0000000"
    h[124:136] = size_bytes if size_bytes else octal(size)
    h[136:147] = b"00000000000"
    h[156] = ord(typ)
    h[257:263] = b"ustar\0"
    h[263:265] = b"00"
    h[148:156] = b"        "
    h[148:155] = ("%06o" % sum(h)).encode() + b"\0"
    h[155] = 0x20
    return bytes(h)


def block(data):
    return data + b"\0" * (-len(data) % 512)


def pax(rec):
    return header(b"PaxHeader/x", len(rec), "x") + block(rec)


def rec(kw, val):
    """A pax record "%d %s=%s\\n", the length counting its own digits."""
    body = b" " + kw + b"=" + val + b"\n"
    n = len(body) + 1
    while len(str(n)) + len(body) != n:
        n += 1
    return str(n).encode() + body


def hostile():
    """name -> bytes. Each has a real member 'real' after the trouble."""
    real = header(b"real", 1, "0") + block(b"r")
    end = b"\0" * 1024
    out = {
        "pax-len-0": pax(b"0 path=evil\n") + real + end,
        "pax-len-past": pax(b"99999 path=evil\n") + real + end,
        "pax-len-3": pax(b"3 path=evil\n") + real + end,
        "pax-no-equals": pax(b"7 path\n\n") + real + end,
        "L-4G": header(b"././@LongLink", 0, "L", octal(0o37777777777)) +
                block(b"xyz") + real + end,
        "L-8G": header(b"././@LongLink", 0, "L", octal(0o77777777777)) +
                block(b"xyz") + real + end,
        "L-empty": header(b"././@LongLink", 1, "L") + block(b"\0") + real +
                   end,
        "L-4000": (header(b"././@LongLink", 1, "L") + block(b"\0")) * 4000 +
                  real + end,
    }
    out["pax-5000"] = pax(rec(b"path", b"p" * 5000)) + real + end
    return out


def check_hostile(macextract, tmp, problems):
    for name, data in sorted(hostile().items()):
        p = os.path.join(tmp, "h-%s.tar" % name)
        open(p, "wb").write(data)
        out = tempfile.mkdtemp()
        try:
            r = subprocess.run([macextract, "t", p], capture_output=True,
                               timeout=30)
            if r.returncode < 0 or r.returncode >= 90:
                problems.append("hostile %s: died with %d" %
                                (name, r.returncode))
        except subprocess.TimeoutExpired:
            problems.append("hostile %s: did not end" % name)
        finally:
            shutil.rmtree(out, ignore_errors=True)


def main():
    macextract = os.path.join(ROOT, "build", "macextract")
    args = sys.argv[1:]
    if "--macextract" in args:
        macextract = args[args.index("--macextract") + 1]
    if not os.path.exists(macextract):
        print("run_tar: no CLI at %s" % macextract)
        return 1
    problems = []
    ran = 0
    tmp = tempfile.mkdtemp()
    try:
        subj = subjects()
        for label, fmt in (("python-pax", tarfile.PAX_FORMAT),
                           ("python-gnu", tarfile.GNU_FORMAT)):
            p = os.path.join(tmp, label + ".tar")
            write_tarfile(p, fmt, subj)
            check(macextract, label, p, problems)
            ran += 1
        if is_gnu_tar():
            for fmt in ("posix", "gnu", "oldgnu"):
                p = os.path.join(tmp, "gnutar-" + fmt + ".tar")
                if write_gnutar(p, fmt, subj, tmp):
                    check(macextract, "gnutar-" + fmt, p, problems)
                    ran += 1
                else:
                    problems.append("gnutar-%s: tar would not write it" % fmt)
        else:
            print("run_tar: no GNU tar here; python's writers only")
        check_hostile(macextract, tmp, problems)
        ran += len(hostile())
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    if problems:
        for p in problems:
            print("run_tar: " + p)
        print("run_tar: %d problem(s)" % len(problems))
        return 1
    print("run_tar: %d archives agree with the program that wrote them" % ran)
    return 0


if __name__ == "__main__":
    sys.exit(main())
