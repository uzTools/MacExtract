#!/usr/bin/env python3
"""run_yenc.py — yEnc (src/fmt_yenc.c), graded by the format's author.

No fixture here is yEnc: nothing in the corpus is. Every input is written
below from the draft 1.3 (reference/notes/yenc_draft_1.3.txt), and each
must extract to the bytes it was written from. Each is also handed to
Jürgen Helbing's own example yDecoder — the author of the format's decoder,
public domain, carried in yEnc TZ's source (reference/yenctz/, src/
ydecode.c) and run with tests/harness/yenc_helbing_glue.c inside
tools/sandbox.py's box — which must say the same wherever it can read the
case: it reads parts only in order, and lines only up to an LF.

    run_yenc.py [--macextract BIN]

  single part, CR LF / LF / CR      the bytes                Helbing agrees*
  mail headers in front             the bytes                Helbing agrees
  no crc32= (the draft's sample)    the bytes                Helbing agrees
  a quoted name with a space        the name, unquoted       (yEnc TZ's rule)
  four parts in order               the bytes                Helbing agrees
  four parts out of order           the bytes                Helbing cannot
  a part missing                    refused                  Helbing refuses
  a part twice                      the bytes                Helbing cannot
  two files in one                  both                     Helbing agrees
  a byte changed / the crc32=       refused                  Helbing refuses
  a part's pcrc32= changed          refused                  Helbing refuses
  a CRC of nine digits              refused (read_yenc's strtoul saturates)
  size= one more than the data      refused                  Helbing refuses
  cut half way                      refused, never exit 0
  an escape at a line's end         refused
  the draft's prose about =ybegin   not this format
                                      * CR alone: Helbing reads by fgets, not run

Then, when the cache has them, what yEnc TZ 1.13 itself wrote decoding
these files on an emulated Mac (driven by hand with drive.py, System
7.0.1; tools/vmac/README.md, *yEnc TZ 1.13*) must equal the bytes.

What it cannot see: no yEnc file from the wild; every input here is this
file's writer, so a misreading of the draft shared by writer and reader is
caught only by Helbing's decoder and yEnc TZ, and neither checks names.

In ci.sh (tests/harness/, run by its one loop).
"""
import os
import random
import shutil
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import sandbox                                               # noqa: E402

REF = os.path.join(ROOT, "reference", "yenctz")
BUILD = os.path.join(ROOT, "build", "yenc-helbing")
TZ_SPECIMENS = os.path.expanduser(os.path.join(
    os.environ.get("UNC_VMAC_HOME", "~/.cache/macextract/vmac"),
    "specimens", "yenctz-out"))

# --- the writer: draft 1.3, "Encoding Technique" -----------------------
CRIT = {0x00, 0x0A, 0x0D, 0x3D}


def body(data, line=128, eol=b"\r\n"):
    out, cur = [], bytearray()
    for b in data:
        o = (b + 42) & 255
        if o in CRIT:
            cur += bytes([0x3D, (o + 64) & 255])
        else:
            cur.append(o)
        if len(cur) >= line:          # an escape stays with its character
            out.append(bytes(cur))
            cur = bytearray()
    if cur:
        out.append(bytes(cur))
    return b"".join(l + eol for l in out)


def single(data, name=b"file.bin", eol=b"\r\n", crc=True, size=None):
    s = len(data) if size is None else size
    t = b"=ybegin line=128 size=%d name=%s" % (s, name) + eol + body(data, eol=eol)
    t += b"=yend size=%d" % s
    return t + (b" crc32=%08x" % zlib.crc32(data) if crc else b"") + eol


def parts(data, n, name=b"file.bin", eol=b"\r\n"):
    blocks, step = [], -(-len(data) // n)
    for p in range(n):
        a, b = p * step, min(len(data), (p + 1) * step)
        chunk = data[a:b]
        t = b"=ybegin part=%d total=%d line=128 size=%d name=%s" % (
            p + 1, n, len(data), name) + eol
        t += b"=ypart begin=%d end=%d" % (a + 1, b) + eol + body(chunk, eol=eol)
        t += b"=yend size=%d part=%d pcrc32=%08x" % (len(chunk), p + 1,
                                                       zlib.crc32(chunk))
        if p == n - 1:
            t += b" crc32=%08x" % zlib.crc32(data)
        blocks.append(t + eol)
    return blocks


def subjects():
    rnd = random.Random(1984)
    data = bytes(range(256)) * 20 + bytes(rnd.getrandbits(8) for _ in range(7000))
    return data


def cases():
    d = subjects()
    mp = parts(d, 4)
    good = single(d)
    crc = b"%08x" % zlib.crc32(d)
    a, b = d[:1000], d[1000:3000]
    pc = mp[1].split(b"pcrc32=")[1][:8]
    # (label, input, {name: bytes} or None for refused, Helbing: "same",
    #  "refuses" or None when it cannot read the case)
    return [
        ("single, CR LF", good, {"file.bin": d}, "same"),
        ("single, LF", single(d, eol=b"\n"), {"file.bin": d}, "same"),
        ("single, CR", single(d, eol=b"\r"), {"file.bin": d}, None),
        ("mail headers in front", b"From: a@b\r\nSubject: \"file.bin\" yEnc "
         b"(1/1)\r\n\r\n" + good, {"file.bin": d}, "same"),
        ("no crc32=", single(d, crc=False), {"file.bin": d}, "same"),
        ("a quoted name", single(d, name=b'"my file.bin"'),
         {"my file.bin": d}, None),
        ("four parts in order", b"".join(mp), {"file.bin": d}, "same"),
        ("four parts out of order", b"".join(mp[i] for i in (2, 0, 3, 1)),
         {"file.bin": d}, None),
        ("a part missing", b"".join(mp[i] for i in (0, 1, 3)), None,
         "refuses"),
        ("a part twice", b"".join(mp[i] for i in (0, 1, 1, 2, 3)),
         {"file.bin": d}, None),
        ("two files in one", single(a, b"a.bin") + single(b, b"b.bin"),
         {"a.bin": a, "b.bin": b}, "same"),
        ("a byte changed", good[:300] + bytes([good[300] ^ 1]) + good[301:],
         None, "refuses"),
        ("crc32= changed", good.replace(crc, b"%08x" % (int(crc, 16) ^ 1)),
         None, "refuses"),
        ("a pcrc32= changed", mp[0] + mp[1].replace(
            pc, b"%08x" % (int(pc, 16) ^ 1)) + mp[2] + mp[3], None, "refuses"),
        ("a CRC of nine digits", good.replace(b"crc32=", b"crc32=f"), None,
         None),
        ("size= one more", single(d, size=len(d) + 1), None, "refuses"),
        ("cut half way", good[:len(good) // 2], None, None),
        ("an escape at a line's end", good.replace(b"\r\n", b"=\r\n")
         .replace(b"name=file.bin=", b"name=file.bin", 1), None, None),
    ]


PROSE = [
    ("the draft's own prose", None),
    ("=ybegin with no keywords", b"Talk about it:\r\n=ybegin of a file\r\n"
     b"=yend\r\n"),
    ("keywords on a line that is not first", b"Hi\r\n x =ybegin line=1 "
     b"size=2 name=x\r\n"),
]


# --- the readers --------------------------------------------------------
def ours(cli, blob):
    w = tempfile.mkdtemp(dir=os.path.join(ROOT, ".tmp"))
    try:
        src = os.path.join(w, "in.yenc")
        open(src, "wb").write(blob)
        out = os.path.join(w, "o")
        os.mkdir(out)
        r = subprocess.run([cli, "x", "-nr", "--forks", "hidden", "-o", out,
                            src], capture_output=True)
        got = {f: open(os.path.join(out, f), "rb").read()
               for f in os.listdir(out) if not f.startswith("._")}
        return r.returncode, got
    finally:
        shutil.rmtree(w, ignore_errors=True)


def sniff(cli, blob):
    w = tempfile.mkdtemp(dir=os.path.join(ROOT, ".tmp"))
    try:
        p = os.path.join(w, "t")
        open(p, "wb").write(blob)
        return subprocess.run([cli, "sniff", p], capture_output=True,
                              text=True).stdout.strip()
    finally:
        shutil.rmtree(w, ignore_errors=True)


def build_helbing():
    """His ydecode.c, its CRs made LFs, with our glue; None when absent."""
    srcdir = None
    for d, _, fs in os.walk(REF):
        if "ydecode.c" in fs and os.path.basename(d) == "src":
            srcdir = d
    if not srcdir:
        return None
    os.makedirs(BUILD, exist_ok=True)
    text = open(os.path.join(srcdir, "ydecode.c"), "rb").read()
    open(os.path.join(BUILD, "ydecode.c"), "wb").write(
        text.replace(b"\r\n", b"\n").replace(b"\r", b"\n"))
    shutil.copy(os.path.join(HERE, "yenc_helbing_glue.c"), BUILD)
    binp = os.path.join(BUILD, "ydecode")
    r = subprocess.run(["gcc", "-w", "-O1", "-o", binp,
                        os.path.join(BUILD, "yenc_helbing_glue.c")],
                       capture_output=True, text=True)
    if r.returncode:
        raise SystemExit("run_yenc: Helbing's yDecoder did not build:\n"
                         + r.stderr)
    return binp


def helbing(binp, blob):
    """(exit, {name: bytes}) as his decoder reads `blob`, in the box."""
    w = tempfile.mkdtemp(dir=os.path.join(ROOT, ".tmp"))
    try:
        ind, outd = os.path.join(w, "in"), os.path.join(w, "out")
        os.makedirs(ind)
        os.makedirs(outd)
        open(os.path.join(ind, "in.yenc"), "wb").write(blob)
        r = sandbox.run(["/ref/ydecode", "/in/in.yenc", "/out"],
                        ro=[(os.path.dirname(binp), "/ref"), (ind, "/in")],
                        rw=(outd, "/out"), cwd="/out", timeout=60,
                        capture_output=True)
        got = {f: open(os.path.join(outd, f), "rb").read()
               for f in os.listdir(outd)}
        return r.returncode, got
    finally:
        shutil.rmtree(w, ignore_errors=True)


def main():
    cli = os.path.join(ROOT, "build", "macextract")
    if "--macextract" in sys.argv:
        cli = sys.argv[sys.argv.index("--macextract") + 1]
    os.makedirs(os.path.join(ROOT, ".tmp"), exist_ok=True)
    problems, ran, hb_ran = [], 0, 0
    binp = build_helbing()
    if binp is None:
        print("run_yenc: SKIP Helbing's yDecoder (reference/yenctz absent: "
              "tools/fetch_references.sh)")
    elif sandbox.selftest() != 0:
        raise SystemExit("run_yenc: the sandbox's self-test failed")
    for label, blob, want, hb in cases():
        rc, got = ours(cli, blob)
        ran += 1
        if want is None:
            if rc == 0:
                problems.append("%s: read, exit 0" % label)
        elif rc != 0 or got != want:
            problems.append("%s: exit %d, %s" % (
                label, rc, {k: len(v) for k, v in got.items()}))
        if binp and hb:
            hrc, hgot = helbing(binp, blob)
            hb_ran += 1
            if hb == "same" and (hrc != 0 or hgot != want):
                problems.append("%s: Helbing's decoder says %d, %s" % (
                    label, hrc, {k: len(v) for k, v in hgot.items()}))
            if hb == "refuses" and hrc == 0:
                problems.append("%s: Helbing's decoder reads it" % label)
    draft = os.path.join(ROOT, "reference", "notes", "yenc_draft_1.3.txt")
    for label, blob in PROSE:
        if blob is None:
            if not os.path.exists(draft):
                continue
            # The draft's own sample header IS a header, keywords and all;
            # its prose before that line must not be one.
            blob = open(draft, "rb").read().split(b"=ybegin line=128")[0]
        s = sniff(cli, blob)
        ran += 1
        if s not in ("unknown", ""):
            problems.append("%s: sniffed %r" % (label, s))
    # What yEnc TZ 1.13 wrote on the Mac, when it has been run.
    if os.path.isdir(TZ_SPECIMENS):
        # Eight inputs (CR LF, LF, CR, no crc32=, four parts in order and
        # out of it, two files, mail headers in front), decoded one at a
        # time on System 7.0.1. With no crc32= it wrote nothing and renamed
        # the empty file ".broken" ("No ` crc32=' tag found"): the one
        # departure fmt_yenc.c states, which reads that file.
        d = subjects()
        want = {"one-crlf.bin": d, "two-lf.bin": d, "three-cr.bin": d,
                "five-parts.bin": d, "six-shuffled.bin": d,
                "eight-hdr.bin": d, "seven-a.bin": d[:1000],
                "seven-b.bin": d[1000:3000], "four-nocrc.bin.broken": b""}
        have = sorted(n for n in os.listdir(TZ_SPECIMENS)
                      if not n.startswith("."))
        if have != sorted(want):
            problems.append("yEnc TZ wrote %s" % have)
        for name, w in want.items():
            ran += 1
            got = open(os.path.join(TZ_SPECIMENS, name), "rb").read() \
                if os.path.exists(os.path.join(TZ_SPECIMENS, name)) else None
            if got != w:
                problems.append("yEnc TZ's %s: not the bytes encoded" % name)
    else:
        print("run_yenc: SKIP yEnc TZ's own output (tools/vmac/README.md, *yEnc TZ 1.13*)")
    for p in problems:
        print("YENC FAIL " + p)
    print("run_yenc: %d cases, %d also read by Helbing's decoder, %d problems"
          % (ran, hb_ran, len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
