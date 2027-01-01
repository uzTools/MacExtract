#!/usr/bin/env python3
"""run_shar.py — shell archives (src/fmt_shar.c), graded by a shell.

    run_shar.py [--macextract BIN] [--corpus DIR | --no-corpus] [--selfcheck]

A shell archive is a program, so what it holds is whatever running it makes.
Each archive is run by this machine's /bin/sh inside tools/sandbox.py (no
network, no home directory, one folder to write in), and every file and
folder it leaves is compared, name and bytes, with what `macextract x` makes
of the same archive.

  - Archives written here (cases()), one for each form src/fmt_shar.c reads,
    their files' bytes known: the shell and the engine must both give them.
  - Archives GNU shar 4.15.2 writes on the spot, where Debian's package is in
    ~/.cache/macextract/sharutils-deb (tools/fetch_references.sh): its dates
    and locks too, and a set in parts joined and apart.
  - The archives kept off Discmaster's CD-ROMs, where they are on this
    machine (~/.cache/macextract/discmaster/shar, TESTING.md, *Shell
    archives*). KNOWN names each one that differs, and why; any other
    difference fails, and so does a known one that stops differing.
  - Damage: a file a byte short, a file with no end, a live `$`; each must be
    refused, and the files beside it read.
  - Names that climb out of the folder; scripts that are no archive.

--selfcheck hands the comparison a wrong byte and must hear it.

What it CANNOT see:
  - a command that writes a file and that neither list above uses;
  - the Macintosh: how its line ends look there, and its free-space check;
  - an MD5 a GNU archive states: nothing here reads it.
"""
import argparse
import concurrent.futures
import datetime
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import cliexit                                               # noqa: E402
import sandbox                                               # noqa: E402

CACHE = os.path.expanduser("~/.cache/macextract")
GNU = os.path.join(CACHE, "sharutils-deb", "bin")
CORPUS = os.path.join(CACHE, "discmaster", "shar", "files")

# What a writer leaves for itself: cshar's marks, shar 3.49's and GNU's work
# files where a part ends in the middle of a file.
OWN = re.compile(r"(.*/)?(ark\d+isdone|_?shar\w*\.tmp|_sh\d+(/.*)?)$")

KNOWN = {
    "32231bca0e": "a uuencoded file cut by the part's end is given, and told of",
    "44d26f14bf": "the script joins two parts of a file with cat; one is here",
    "5819632992": "`touch 0 F` makes a file called 0",
    "79eea313b1": "its folder is absolute, and the shell cannot make it",
    "abc5cbdd75": "a touch that takes no date makes files named by theirs",
    "b662380416": "a compressed file is given as F.Z, not unpacked",
    "bf39a377ae": "a mail header before the script stops the shell",
    "cde69dc07c": "a file above the folder, which the sandbox refuses",
    "d8118209d2": "the script stops where an earlier part's folder is missing",
}


def uu(name, data):
    out = [b"begin 644 " + name]
    for i in range(0, len(data), 45):
        c = data[i:i + 45]
        line = bytes([32 + len(c)])
        c += b"\0" * (-len(c) % 3)
        for j in range(0, len(c), 3):
            v = int.from_bytes(c[j:j + 3], "big")
            line += bytes(32 + (v >> s & 63) or 32 for s in (18, 12, 6, 0))
        out.append(line.replace(b" ", b"`"))
    return b"\n".join(out + [b"`", b"end", b""])


TEXT = b"Shell archives hold text.\nX marks a line.\n\n\ttabs, 'quotes' and $HOME\n"
BIN = bytes(range(256)) * 3


def body(data, pre=b"X"):
    return b"".join(pre + l for l in data.splitlines(True))


def sample():
    """One archive with each common writer's way of giving a file: the fixture
    synth-os9-shar.shar (tools/synth_os9.py)."""
    return (
        b"From: someone\nSubject: sources\n\nCut here.\n#! /bin/sh\n"
        b"# This is a shell archive.  Remove anything before this line.\n"
        b"if test ! -d 'src'\nthen\n\tmkdir 'src'\nfi\ncd 'src'\n"
        b"if test -f 'main.c'\nthen\n\techo shar: will not over-write 'main.c'\n"
        b"else\nsed 's/^X//' << \\SHAR_EOF > 'main.c'\n" + body(TEXT) +
        b"SHAR_EOF\nif test %d -ne \"`wc -c < 'main.c'`\"\nthen\n"
        b"\techo shar: error transmitting 'main.c'\nfi\nfi\ncd ..\n" % len(TEXT) +
        b"echo shar: Extracting \\\"'READ ME'\\\" \\(%d characters\\)\n" % len(TEXT) +
        b"sed \"s/^X//\" >'READ ME' <<'END_OF_FILE'\n" + body(TEXT) +
        b"END_OF_FILE\nif test %d -ne `wc -c <'READ ME'`; then\n"
        b"    echo shar: \\\"'READ ME'\\\" unpacked with wrong size!\nfi\n" % len(TEXT) +
        b"chmod +x 'READ ME'\n"
        b"  sed 's/^X//' << 'SHAR_EOF' > 'dated' &&\n" + body(TEXT) + b"SHAR_EOF\n"
        b"  (set 19 94 12 07 14 56 18 'dated'; "
        b"eval 'touch -am -t $1$2$3$4$5$6.$7 \"$8\"') &&\n"
        b"  chmod 0444 'dated' ||\n  echo 'restore of' 'dated' 'failed'\n"
        b"sed 's/^X//' << 'SHAR_EOF' | uudecode &&\n" + uu(b"picture", BIN) +
        b"SHAR_EOF\ntrue\n> 'empty' &&\ntrue\nexit 0\n-- \nsomeone\n",
        {"src": None, "src/main.c": TEXT, "READ ME": TEXT, "dated": TEXT,
         "picture": BIN, "empty": b""})


def cases():
    """(label, archive, what it holds or None for what the shell says)."""
    H = b"#!/bin/sh\n# This is a shell archive.\n"
    yield ("the fixture",) + sample()
    for label, cmd, pre in (
            ("cat, backslash", b"cat > f <<\\EOF", b""),
            ("cat, quoted, spaces", b"cat << 'E O F' > f", b""),
            ("cat -", b"cat - >f <<'E'", b""),
            ("sed -e", b"sed -e 's/^X//' > f << 'E'", b"X"),
            ("sed, two", b"sed 's/^XX//' > f << 'E'", b"XX"),
            ("sed, any", b"sed s/.// >f <<'E'", b"-"),
            ("sed, @ and commas", b"sed 's,^@,,' >f <<'E'", b"@"),
            ("sed, tab and X", b"sed 's/^\tX//' >f <<'E'", b"\tX"),
            ("after &&", b"true && cat >f <<'E'", b""),
            ("2> beside", b"cat 2>/dev/null >f <<'E'", b""),
            ("dot slash", b"cat >./f <<'E'", b""),
            ("name joined", b"cat >\"f\"'' <<'E'", b"")):
        end = b"E O F" if b"E O F" in cmd else b"EOF" if b"EOF" in cmd else b"E"
        yield label, H + cmd + b"\n" + body(TEXT, pre) + end + b"\n", {"f": TEXT}
    yield ("<<- drops tabs", H + b"cat >f <<-'E'\n\t\ta\n\tb\nc\n\tE\n",
           {"f": b"a\nb\nc\n"})
    yield ("end word unquoted", H + b"cat >f <<E\na\\$b \\\\ \\`c\\`\nd\\\ne $ 5\\n\nE\n",
           {"f": b"a$b \\ `c`\nde $ 5\\n\n"})
    yield ("lines with no prefix", H + b"sed 's/^X//' >f <<'E'\nXa\nb\nXXc\nE\n",
           {"f": b"a\nb\nXc\n"})
    yield ("end word inside", H + b"sed 's/^X//' >f <<'E'\nXE\nX E\nE \nE\n",
           {"f": b"E\n E\nE \n"})
    yield ("a variable", H + b"OUT=f\nsed 's/^X//' > $OUT <<'E'\nXa\nE\n", {"f": b"a\n"})
    yield ("a long line", H + b"sed 's/^X//' >f <<'E'\nX" + b"ab" * 4000 + b"\nE\n",
           {"f": b"ab" * 4000 + b"\n"})
    yield ("a line of 1024", H + b"cat >f <<'E'\n" + b"a" * 1024 + b"\n" +
           b"b" * 1023 + b"\nE\n", {"f": b"a" * 1024 + b"\n" + b"b" * 1023 + b"\n"})
    yield ("folders", H + b"mkdir a\nmkdir -p a/b/c\ncd a/b\ncat >f <<'E'\n1\nE\n"
           b"cd ..\ncat >g <<'E'\n2\nE\ncd b\ncat >../h <<'E'\n3\nE\n",
           None)
    yield ("uudecode, later", H + b"sed 's/^X//' >t.uu <<'E'\n" +
           body(uu(b"bin", BIN)) + b"E\nuudecode t.uu\nrm t.uu\n", {"bin": BIN})
    yield ("uudecode, cat", H + b"cat >t.uu <<'E'\n" + uu(b"bin", BIN) +
           b"E\ncat t.uu | uudecode\nrm t.uu\n", {"bin": BIN})
    yield ("uudecode <<", H + b"uudecode <<'E'\n" + uu(b"bin", BIN) + b"E\n"
           b"cat >f <<'E'\na\nE\n", {"bin": BIN, "f": b"a\n"})
    yield ("uudecode, renamed", H + b"sed 's/^X//' <<'E' | uudecode\n" +
           body(uu(b"xYz", BIN)) + b"E\nmv xYz bin\n", {"bin": BIN})
    yield ("a uuencoded file kept", H + b"cat >t.uu <<'E'\n" + uu(b"bin", BIN) +
           b"E\n", {"t.uu": uu(b"bin", BIN)})
    yield ("a here-document between", H + b"cat >f <<'E'\na\nE\ncat <<'Q' >/dev/null\n"
           b"cat >no <<'E'\nE\nQ\ncat >g <<'E'\nb\nE\n", {"f": b"a\n", "g": b"b\n"})
    yield ("appended", H + b"cat >f <<'E'\na\nE\necho 'File' 'f' 'is continued in part' '2'"
           b"\n#!/bin/sh\ncat >>f <<'E'\nb\nE\ntest 4 -eq \"`wc -c < f`\" || echo no\n",
           {"f": b"a\nb\n"})


class Grader:
    def __init__(self, cli, tmp):
        self.cli, self.tmp = cli, tmp

    def ours(self, path, *more):
        out = tempfile.mkdtemp(dir=self.tmp)
        r = cliexit.guard(subprocess.run(
            [self.cli, "x", "-nr", *more, "-o", out, path],
            capture_output=True, timeout=120), "run_shar")
        t = tree(out)
        shutil.rmtree(out)
        return r, t

    def shell(self, data, folders=(), ends=True):
        """What /bin/sh makes of `data` from its first comment line on, in a
        folder that already has `folders` (an earlier part's). `ends`: its
        line ends made the shell's first."""
        w = tempfile.mkdtemp(dir=self.tmp)
        out = os.path.join(w, "out")
        os.mkdir(out)
        for d in folders:
            os.makedirs(os.path.join(out, d), exist_ok=True)
        lines = (unix(data) if ends else data).split(b"\n")
        for i, l in enumerate(lines):
            if l[:1] in (b"#", b":"):
                lines = lines[i:]
                break
        with open(os.path.join(w, "in"), "wb") as f:
            f.write(b"\n".join(lines))
        ro = [(os.path.join(w, "in"), "/in.shar")]
        if os.path.isdir(GNU):
            ro.append((GNU, "/t"))
        r = subprocess.run(sandbox.command(
            ["/bin/sh", "-c", "PATH=/t:/usr/bin:/bin; exec sh /in.shar </dev/null"],
            ro=ro, rw=(out, "/w"), cwd="/w"), capture_output=True, timeout=180)
        t = {k: v for k, v in tree(out).items() if not OWN.match(k)}
        shutil.rmtree(w, ignore_errors=True)
        return t, r.stdout + r.stderr


def unix(b):
    return b.replace(b"\r\n", b"\n").replace(b"\r", b"\n")


def tree(d):
    t = {}
    for base, ds, fs in os.walk(d):
        for x in ds:
            t[os.path.relpath(os.path.join(base, x), d)] = None
        for x in fs:
            p = os.path.join(base, x)
            if not os.path.islink(p):
                os.chmod(p, 0o644)
                t[os.path.relpath(p, d)] = open(p, "rb").read()
    return t


def compare(want, got):
    return ["%s: %s" % (k, "missing" if k not in got else "not wanted"
                        if k not in want else "other bytes")
            for k in sorted(set(want) | set(got))
            if k not in want or k not in got or want[k] != got[k]]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build", "macextract"))
    ap.add_argument("--corpus", default=CORPUS)
    ap.add_argument("--no-corpus", action="store_true")
    ap.add_argument("--selfcheck", action="store_true")
    a = ap.parse_args()
    bad, n = [], 0
    with tempfile.TemporaryDirectory() as tmp:
        g = Grader(os.path.abspath(a.macextract), tmp)

        def put(data, name="t.shar"):
            p = os.path.join(tmp, name)
            with open(p, "wb") as f:
                f.write(data)
            return p

        have_uu = os.path.isdir(GNU) or shutil.which("uudecode")
        for label, data, want in cases():
            n += 1
            if want is None or have_uu or b"uudecode" not in data:
                t, said = g.shell(data)
                if want is None:
                    want = t
                for x in compare(want, t):
                    bad.append("%s: the shell, %s (%r)" % (label, x, said[-200:]))
            for end, conv in ((b"\n", "LF"), (b"\r", "CR"), (b"\r\n", "CR LF")):
                r, got = g.ours(put(data.replace(b"\n", end)))
                if end != b"\n":
                    got = {k: v if v is None or v == BIN else unix(v)
                           for k, v in got.items()}
                if a.selfcheck and "f" in got:
                    got["f"] += b"?"
                if r.returncode:
                    bad.append("%s, %s: exit %d, %s" % (label, conv, r.returncode,
                                                         r.stderr.decode()[-200:]))
                bad += ["%s, %s: %s" % (label, conv, x) for x in compare(want, got)]

        # The fixture's date, lock and sizes.
        p = put(sample()[0])
        r = subprocess.run([g.cli, "l", "--meta", p], capture_output=True, text=True)
        stamp = int((datetime.datetime(1994, 12, 7, 14, 56, 18) -
                     datetime.datetime(1904, 1, 1)).total_seconds())
        if "L - dated" not in r.stdout or "%08x dated" % stamp not in r.stdout:
            bad.append("the fixture's date or lock: " + r.stdout)
        r = subprocess.run([g.cli, "l", p], capture_output=True, text=True)
        if not re.search(r"^f +%d .*picture$" % len(BIN), r.stdout, re.M):
            bad.append("the listing does not measure: " + r.stdout)

        # Damage: that file refused, its neighbour read.
        H = b"#!/bin/sh\n# This is a shell archive.\ncat >g <<'E'\nfine\nE\n"
        for label, data in (
                ("a wrong size", H + b"cat >f <<'E'\nab\nE\nif test 4 -ne `wc -c <f`\n"),
                ("no end word", H + b"cat >f <<'E'\nab\n"),
                ("a live $", H + b"cat >f <<E\n$HOME\nE\n"),
                ("a script not read", H + b"sed 's/a/b/' >f <<'E'\nab\nE\n"),
                ("continued elsewhere", H + b"cat >f <<'E'\nab\nE\n"
                 b"echo 'File f is continued in part 2'\n"),
                ("the rest of a file", H + b"cat >>f <<'E'\nab\nE\n"),
                ("uuencode cut", H + b"uudecode <<'E'\n" +
                 uu(b"f", BIN)[:300] + b"\nE\n")):
            n += 1
            r, got = g.ours(put(data))
            if r.returncode != 1 or b"1 of 2" not in r.stderr or \
                    got.get("g") != b"fine\n":
                bad.append("%s: exit %d, %s, %s" % (label, r.returncode,
                                                    sorted(got), r.stderr[-200:]))

        # Out of the folder, and nothing run.
        n += 1
        r, got = g.ours(put(H + b"cd /etc\ncat >../../../x <<'E'\na\nE\ntouch ran\n"
                            b"cat >/abs/y <<'E'\nb\nE\n"))
        if set(got) != {"g", "x", "abs", "abs/y"}:
            bad.append("names that climb: %s %s" % (sorted(got), r.stderr))

        # Scripts and mail that are no archive.
        for label, data in (
                ("configure", b"#! /bin/sh\n# Guess values.\ncat > conftest.c <<EOF\n"
                 b"int main(){}\nEOF\n"),
                ("config.guess", b"#!/bin/sh\nsed 's/^\t//' << EOF >$dummy.c\n\tint x;\nEOF\n"),
                ("talk", b"# A shar file is made with\n#   cat > f <<'E'\nand so on.\n"),
                ("/usr/share", b"# in /usr/share\ncat > f <<'E'\na\nE\n")):
            n += 1
            r = subprocess.run([g.cli, "sniff", put(data)], capture_output=True,
                               text=True)
            if "shell archive" in r.stdout:
                bad.append("%s is taken for an archive" % label)

        gnu = 0
        if os.path.isdir(GNU):
            src = os.path.join(tmp, "src")
            os.makedirs(os.path.join(src, "d"))
            files = {"a.txt": TEXT, "d/bin.dat": BIN * 9, "d/long": TEXT * 300,
                     "empty": b"", "with space": TEXT}
            for k, v in files.items():
                open(os.path.join(src, k), "wb").write(v)
            pw = put(b"u:x:0:0:u:/:/bin/sh\n", "passwd")

            def write(opts, names, out):
                os.makedirs(out, exist_ok=True)
                r = subprocess.run(sandbox.command(
                    ["/bin/sh", "-c", "PATH=/t:/usr/bin:/bin; shar %s %s" % (
                        opts, names)], ro=[(GNU, "/t"), (src, "/in"),
                                           (pw, "/etc/passwd")],
                    rw=(out, "/o"), cwd="/in"), capture_output=True)
                if r.returncode:
                    bad.append("GNU shar %s: %s" % (opts, r.stderr[-200:]))

            whole = dict(files, d=None)
            for opts in ("", "-x", "-B", "-V", "-D", "-Q", "-c", "-M", "-F", "-T"):
                n += 1
                gnu += 1
                out = os.path.join(tmp, "gnu" + opts)
                write("%s -o /o/s" % opts, "a.txt 'with space' d empty", out)
                part = sorted(glob.glob(out + "/s*"))
                if not part:
                    bad.append("GNU shar %s wrote nothing" % opts)
                    continue
                data = open(part[0], "rb").read()
                t, said = g.shell(data, ends=False)
                r, got = g.ours(part[0])
                # -T sends any bytes as text, and dash drops a NUL there.
                if opts == "-T" and got.get("d/bin.dat"):
                    got["d/bin.dat"] = got["d/bin.dat"].replace(b"\0", b"")
                if t == whole and r.returncode:
                    bad.append("GNU shar %s: %s" % (opts, r.stderr[-200:]))
                bad += ["GNU shar %s: %s" % (opts, x) for x in compare(t, got)]
            n += 1
            out = os.path.join(tmp, "parts")
            write("-T -L 8 -o /o/p", "d/long a.txt", out)
            parts = sorted(glob.glob(out + "/p*"))
            r, got = g.ours(put(b"".join(open(x, "rb").read() for x in parts)))
            if len(parts) < 3 or r.returncode or got.get("d/long") != TEXT * 300 \
                    or got.get("a.txt") != TEXT:
                bad.append("%d GNU parts joined: exit %d, %s, %s" % (
                    len(parts), r.returncode, sorted(got), r.stderr[-200:]))
            for x in parts[:2]:
                if b"truncated" not in g.ours(x)[0].stderr:
                    bad.append("%s alone: its cut file is not told of" % x)

        # The archives other people wrote.
        seen = entries = damaged = 0
        known = set()
        paths = [] if a.no_corpus or a.selfcheck else \
            sorted(glob.glob(os.path.join(a.corpus, "*")))

        def one(path):
            data = open(path, "rb").read()
            r, got = g.ours(path)
            if b"\r" in data:
                got = {k: v if v is None else unix(v) for k, v in got.items()}
            t, said = g.shell(data, [k for k, v in got.items() if v is None])
            return path, r, got, t, said

        with concurrent.futures.ThreadPoolExecutor(os.cpu_count() or 2) as ex:
            for path, r, got, t, said in ex.map(one, paths):
                seen += 1
                entries += len(t)
                key = os.path.basename(path)[:10]
                diff = compare(t, got)
                if key in KNOWN:
                    if diff:
                        known.add(key)
                    else:
                        bad.append("%s no longer differs (%s)" % (key, KNOWN[key]))
                else:
                    bad += ["%s: %s" % (key, x) for x in diff[:4]]
                    if r.returncode:
                        damaged += 1
                    elif re.search(rb"wrong size|error transmitting|original size",
                                   said) and not re.search(rb"argument expected", said):
                        bad.append("%s: the shell says a size is wrong, this "
                                   "does not" % key)
    if a.selfcheck:
        print("run_shar: the wrong byte was %s" % ("heard" if bad else "NOT HEARD"))
        return 0 if bad else 1
    for b in bad[:40]:
        print("run_shar: " + b)
    print("run_shar: %d cases%s; %s; %d problem(s)" % (
        n, ", %d by GNU shar 4.15.2" % gnu if gnu else ", no GNU shar here",
        "%d archives off CD-ROMs, %d files and folders as the shell makes them, "
        "%d archives with a damaged file, %d differing as known"
        % (seen, entries, damaged, len(known)) if seen else "no corpus here",
        len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
