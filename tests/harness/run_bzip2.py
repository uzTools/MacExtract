#!/usr/bin/env python3
"""run_bzip2.py — bzip2 files (src/fmt_bzip2.c, src/fmt_nufx_bz2.c), graded
by bzip2.

    run_bzip2.py [--macextract BIN] [--corpus DIR | --no-corpus] [--selfcheck]

The writer and the judge are Python's bz2, which is libbz2 itself.

  - Files that end each way a block can: empty, one byte, runs of every length
    round the first pass's 4 and 255, noise, text, more than one block, at
    levels 1 and 9; several streams in one file, an empty one among them;
    bytes after the last, which bzip2 passes over.
  - A tar inside, opened in the same go.
  - Blocks marked "randomised", which bzip2 0.9.0 and before wrote and nothing
    since does: bzip2 1.0.8's own encoder (reference/bzip2), its compress.c
    changed here to turn the bits over and say so; libbz2 has to read them too.
  - Less and less memory: the same bytes all the way down, by the table and by
    the sampled index, and then a refusal that says memory. And no slower for
    having more: a buffer that just fits must not starve the index beside it.
  - Damage: a bit turned over, the end cut off. libbz2's verdict is ours.
  - Files found on CD-ROMs, where they are on this machine
    (~/.cache/macextract/discmaster/bzip2; TESTING.md, *bzip2*), and the three
    samples bzip2's own source carries.

--selfcheck hands the comparison a wrong byte and must hear it.

What it CANNOT see: how long a Macintosh takes, and what it has free.
"""
import argparse
import bz2
import glob
import io
import os
import random
import resource
import subprocess
import sys
import tarfile
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import cliexit                                               # noqa: E402
import sandbox                                               # noqa: E402

REF = os.path.join(ROOT, "reference", "bzip2")
CORPUS = os.path.expanduser("~/.cache/macextract/discmaster/bzip2/files")
STATE = 42000           # the reader's own, beside the block (TESTING.md)

MAIN = r"""
#include <stdio.h>
#include <stdlib.h>
#include "bzlib.h"
int main(void)
{
    static char in[4000000], out[4100000];
    unsigned n = (unsigned)fread(in, 1, sizeof in, stdin), m = sizeof out;
    if (BZ2_bzBuffToBuffCompress(out, &m, in, n, 9, 0, 0) != BZ_OK) return 1;
    return fwrite(out, 1, m, stdout) != m;
}
void bz_internal_error(int e) { exit(100 + e); }
"""
MIX = r"""
static void mix(EState *s)
{
    Int32 i, togo = 0, pos = 0;
    for (i = 0; i < 256; i++) s->inUse[i] = False;
    for (i = 0; i < s->nblock; i++) {
        if (togo == 0) { togo = BZ2_rNums[pos]; if (++pos == 512) pos = 0; }
        if (--togo == 1) s->block[i] ^= 1;
        s->inUse[s->block[i]] = True;
    }
}
"""


def randomiser(tmp):
    """An encoder whose every block is randomised, or None without the
    reference."""
    if not os.path.isdir(REF):
        return None
    d = os.path.join(tmp, "enc")
    os.makedirs(d)
    with open(os.path.join(REF, "compress.c"), encoding="latin-1") as f:
        s = f.read()
    for a, b in (("void BZ2_compressBlock (", MIX + "\nvoid BZ2_compressBlock ("),
                 ("      BZ2_blockSort ( s );", "      mix ( s ); BZ2_blockSort ( s );"),
                 ("\n      bsW(s,1,0);\n\n", "\n      bsW(s,1,1);\n\n")):
        if s.count(a) != 1:
            raise SystemExit("run_bzip2: reference/bzip2 is not 1.0.8: %r" % a)
        s = s.replace(a, b)
    open(os.path.join(d, "compress.c"), "w", encoding="latin-1").write(s)
    open(os.path.join(d, "main.c"), "w").write(MAIN)
    exe = os.path.join(d, "enc")
    r = subprocess.run(["gcc", "-w", "-O1", "-DBZ_NO_STDIO", "-I" + REF, "-o", exe,
                        os.path.join(d, "main.c"), os.path.join(d, "compress.c")] +
                       [os.path.join(REF, x + ".c") for x in (
                           "blocksort", "bzlib", "crctable", "decompress",
                           "huffman", "randtable")], capture_output=True)
    if r.returncode:
        raise SystemExit("run_bzip2: %s" % r.stderr.decode("utf-8", "replace")[-400:])
    return lambda data: sandbox.run(["/t/enc"], ro=[(exe, "/t/enc")], input=data,
                                    capture_output=True, check=True).stdout


def verdict(data):
    """What bzip2 makes of a file: its bytes, or None. Bytes after a whole
    stream that start no other are passed over."""
    out, first = b"", True
    while data or first:
        if not first and not (data[:3] == b"BZh" and data[3:4] in
                              (b"1", b"2", b"3", b"4", b"5", b"6", b"7", b"8", b"9")):
            return out
        d = bz2.BZ2Decompressor()
        try:
            out += d.decompress(data)
        except (OSError, ValueError):
            return None
        if not d.eof:
            return None
        data, first = d.unused_data, False
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build", "macextract"))
    ap.add_argument("--corpus", default=CORPUS)
    ap.add_argument("--no-corpus", action="store_true")
    ap.add_argument("--selfcheck", action="store_true")
    a = ap.parse_args()
    exe = os.path.abspath(a.macextract)
    rnd = random.Random(1996)
    bad, n = [], 0
    with open(os.path.join(ROOT, "src", "fmt_rar.c"), "rb") as f:
        text = f.read()

    scratch = os.path.join(ROOT, ".tmp")
    with tempfile.TemporaryDirectory(
            dir=scratch if os.path.isdir(scratch) else None) as tmp:
        def ours(data, *opts, name="f.bz2"):
            nonlocal n
            n += 1
            d = os.path.join(tmp, "r%d" % n)
            os.makedirs(d)
            with open(os.path.join(d, name), "wb") as f:
                f.write(data)
            r = cliexit.guard(subprocess.run(
                [exe, "x", "-nr", *opts, "-f", "bzip2", "-o", os.path.join(d, "o"),
                 os.path.join(d, name)], capture_output=True), "run_bzip2")
            p = os.path.join(d, "o", "f")
            return r, open(p, "rb").read() if os.path.exists(p) else None

        def same(what, data, want, *opts):
            r, got = ours(data, *opts)
            if a.selfcheck and want is not None:
                want += b"!"
            if (r.returncode == 0) != (want is not None):
                bad.append("%s: exit %d %s" % (what, r.returncode, r.stderr[-120:]))
            elif want is not None and got != want:
                bad.append("%s: the bytes differ" % what)
            return r

        subjects = {"empty": b"", "one": b"x", "text": text,
                    "blocks": (text * 9)[:950000] + rnd.randbytes(1000),
                    "noise": rnd.randbytes(150000), "zero": bytes(1200000),
                    "runs": b"".join(bytes([65 + k % 7]) * k for k in
                                     list(range(1, 12)) + list(range(250, 270)) +
                                     [510, 511, 518, 1000]),
                    "all": bytes(range(256)) * 4}
        for name, data in subjects.items():
            for level in (1, 9):
                same("%s at %d" % (name, level), bz2.compress(data, level), data)
        one, two, none = bz2.compress(b"one"), bz2.compress(text), bz2.compress(b"")
        same("streams", one + none + two, b"one" + text)
        same("bytes after", two + b"\0\0and more", text)
        same("BZ after", two + b"BZ", text)
        same("a cut stream after", two + one[:20], None)
        same("no stream", b"BZh0" + two[4:], None)

        # A disk image whose first chunk is one: 512 bytes of 'koly' at its end.
        for what, end, known in (("a disk image", b"koly" + bytes(508), False),
                                 ("not quite one", b"koly" + bytes(507), True)):
            p = os.path.join(tmp, "d.dmg")
            open(p, "wb").write(two + b"<plist/>" + end)
            n += 1
            r = subprocess.run([exe, "l", p], capture_output=True)
            if (r.returncode == 0) != known:
                bad.append("%s: exit %d %s" % (what, r.returncode, r.stdout[-80:]))

        # A tar in one, in the same go, by the suffix and the sniff alone.
        buf = io.BytesIO()
        with tarfile.open(fileobj=buf, mode="w") as t:
            for x in ("a", "d/b"):
                i = tarfile.TarInfo(x)
                i.size = len(text)
                t.addfile(i, io.BytesIO(text))
        p = os.path.join(tmp, "k.tar.bz2")
        open(p, "wb").write(bz2.compress(buf.getvalue()))
        n += 1
        r = subprocess.run([exe, "x", "-o", os.path.join(tmp, "k"), p],
                           capture_output=True)
        for x in ("a", "d/b"):
            q = os.path.join(tmp, "k", x)
            if r.returncode or not os.path.exists(q) or open(q, "rb").read() != text:
                bad.append("the tar's %s: exit %d %s" % (x, r.returncode, r.stderr[-120:]))

        old = randomiser(tmp)
        if old:
            for name, data in subjects.items():
                z = old(data)
                if verdict(z) != data or (data and not z[14] & 0x80):
                    bad.append("randomised %s: libbz2 does not read it" % name)
                same("randomised " + name, z, data)

        # Less memory. The floor is the block, and little beside it.
        for name in ("text", "noise", "blocks"):
            data = subjects[name]
            z = bz2.compress(data)
            size = min(len(data) * 5 // 4 + 16, 900000)
            for b in (size * 4 + STATE, size * 3, size * 2, size * 3 // 2,
                      size * 4 // 3 + STATE + 9000):
                if b < size * 4 // 3 + STATE + 9000:
                    continue
                same("%s in %d B" % (name, b), z, data, "--budget", str(b))
            r = same("%s in too little" % name, z, None, "--budget",
                     str(len(data) * 9 // 10 if size < 900000 else 890000))
            if b"memory" not in r.stderr:
                bad.append("%s in too little: %s" % (name, r.stderr[-120:]))

        # The buffer expected (src/fmt_bzip2.c: six times the file, and a
        # quarter) just fits, and a tenth less does not. Until 2027-01-02 the
        # first had what was left for its index, and took three times as long.
        src = b"".join(open(p, "rb").read() for p in
                       sorted(glob.glob(os.path.join(ROOT, "src", "*.c"))))[:400000]
        z = bz2.compress(src)
        fits = len(z) * 6 * 5 // 4 + 16 + STATE + 16000
        took = []
        for b in (fits, fits * 9 // 10):
            runs = []
            for k in range(3):
                t0 = resource.getrusage(resource.RUSAGE_CHILDREN).ru_utime
                same("source in %d B" % b, z, src, "--budget", str(b))
                runs.append(resource.getrusage(resource.RUSAGE_CHILDREN).ru_utime - t0)
            took.append(min(runs))
        if took[0] > 1.5 * took[1] + 0.02:
            bad.append("more memory is slower: %.2f s in %d B, %.2f s in a tenth less"
                       % (took[0], fits, took[1]))

        z = bytearray(bz2.compress(text[:30000]))
        for k in range(400):
            d = bytearray(z)
            if k % 8 == 0:
                d = d[:rnd.randrange(10, len(d))]
            else:
                i = rnd.randrange(4, len(d)) if k % 8 > 3 else rnd.randrange(4, 140)
                d[i] ^= 1 << rnd.randrange(8)
            same("damage %d" % k, bytes(d), verdict(bytes(d)))

        seen = damaged = 0
        found = sorted(glob.glob(os.path.join(REF, "sample?.bz2")))
        if not a.no_corpus:
            found += sorted(glob.glob(os.path.join(a.corpus, "*")))
        for p in [] if a.selfcheck else found:
            data = open(p, "rb").read()
            want = verdict(data)
            damaged += want is None
            seen += 1
            same(os.path.basename(p)[:12], data, want)
    if a.selfcheck:
        print("run_bzip2: the wrong byte was %s" % ("heard" if bad else "NOT HEARD"))
        return 0 if bad else 1
    for b in bad[:40]:
        print("run_bzip2: " + b)
    print("run_bzip2: %d cases; %s; %d files found, %d of them damaged as bzip2 says; "
          "%d problem(s)" % (n, "randomised blocks by bzip2's own encoder" if old else
                             "no reference/bzip2, so no randomised blocks",
                             seen, damaged, len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
