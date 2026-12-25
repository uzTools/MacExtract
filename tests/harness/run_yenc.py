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

A post saved a part to a file (src/fmt_yencseg_probe.c) is written to a
directory of its own, one file a part under names that say nothing, and
opened from one file:

  four files, opened from part 1    the bytes                Helbing agrees*
  opened from part 3, from part 4   the bytes
  names that say nothing, shuffled  the bytes
  mail headers in front of each     the bytes                Helbing agrees*
  LF, and CR, line ends             the bytes
  a copy of one part beside         the bytes
  a part file missing               refused, from any part   Helbing refuses*
  the missing part's number in      refused (not borrowed)
    another post beside it
  another post, another size, the   not joined: the bytes
    same file cut another way, beside
  a byte of one part changed        refused
  a file with no final line end     refused (the join's limit, DECISIONS)
  two parts in one file, a third    refused from either, never wrong
    in another
  one part, total=1                 the bytes
                                      * on the parts concatenated in order

Then, when the cache has them, what yEnc TZ 1.13 itself wrote decoding
these files on an emulated Mac (driven by hand with drive.py, System
7.0.1; tools/vmac/README.md, *yEnc TZ 1.13*) must equal the bytes.

What it cannot see: no yEnc file from the wild; every input here is this
file's writer, so a misreading of the draft shared by writer and reader is
caught only by Helbing's decoder and yEnc TZ, and neither checks names.
The sets are joined by this program's own directory scan, and Helbing's
decoder is handed the parts concatenated by this file, so what neither can
say is whether a real newsreader's saved articles look like these; and
yEnc TZ joining parts across files (decoded_file_lookup) is not run here.

In ci.sh (tests/harness/, run by its one loop).
"""
import os
import random
import re
import shutil
import subprocess
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools"))
import cliexit  # noqa: E402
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
# A three-part post, a part a file, opened together from the System 7 Finder
# (one Open Documents event: yEnc TZ joins only what one event hands it).
TZ_SET = os.path.join(os.path.dirname(TZ_SPECIMENS), "yenctz-out-set")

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


def set_cases():
    """(label, {file name: bytes}, the file opened, {name: bytes} or None
    for refused, the parts in order for Helbing's decoder or None, what a
    refusal for a part not found says or None)."""
    d = subjects()
    mp = parts(d, 4)
    nm = ["a.ntx", "zz", "part-three", "004.dat"]
    files = dict(zip(nm, mp))
    inorder = b"".join(mp)
    other = parts(bytes(reversed(d)), 4, b"other.bin")
    sized = parts(d + b"x", 4, b"file.bin")
    cut3 = parts(d, 3)
    hdr = [b"From: a@b\r\nSubject: \"file.bin\" yEnc (%d/4)\r\n\r\n" % (i + 1)
           + mp[i] for i in range(4)]
    out = []
    def add(row, why=None):
        out.append(row + (why,))

    add(("set, opened from part 1", files, "a.ntx", {"file.bin": d}, inorder))
    add(("set, opened from part 3", files, "part-three", {"file.bin": d},
         inorder))
    add(("set, opened from the last part", files, "004.dat",
         {"file.bin": d}, inorder))
    add(("set, files in a shuffled order", dict(zip(nm, [mp[i] for i in
         (2, 0, 3, 1)])), "a.ntx", {"file.bin": d}, None))
    add(("set, mail headers in front", dict(zip(nm, hdr)), "zz",
         {"file.bin": d}, b"".join(hdr)))
    for label, eol in (("LF", b"\n"), ("CR", b"\r")):
        m = parts(d, 4, eol=eol)
        add(("set, %s line ends" % label, dict(zip(nm, m)), "zz",
             {"file.bin": d}, b"".join(m) if eol == b"\n" else None))
    add(("set, a copy of a part beside", dict(files, copy=mp[1]), "a.ntx",
         {"file.bin": d}, None))
    # A part's number is the joiner's order and its begin= is its place:
    # numbered against the bytes, the files join out of order and the
    # reader still puts each where its begin= says.
    swapped = [re.sub(rb"part=\d+", b"part=%d" % n, b) for n, b in
               zip((2, 1, 4, 3), mp)]
    add(("set, part numbers against the byte order", dict(zip(nm, swapped)),
         "a.ntx", {"file.bin": d}, None))
    miss = {k: v for k, v in files.items() if k != "part-three"}
    add(("set, part 3 missing, from part 1", miss, "a.ntx", None,
         mp[0] + mp[1] + mp[3]), "part 3 of 4 is missing")
    add(("set, part 3 missing, from part 4", miss, "004.dat", None, None), "part 3 of 4 is missing")
    add(("set, the last part missing", {k: v for k, v in files.items()
         if k != "004.dat"}, "a.ntx", None, None), "part 4 of 4 is missing")
    # Another post beside it, whose part 3 has the number ours lacks.
    add(("set, part 3 only in another post", dict(miss, o3=other[2],
         o1=other[0], o2=other[1], o4=other[3]), "a.ntx", None, None), "part 3 of 4 is missing")
    add(("another post beside a whole set", dict(files, o1=other[0],
         o2=other[1], o3=other[2], o4=other[3]), "a.ntx",
         {"file.bin": d}, None))
    add(("another size beside a whole set", dict(files, s1=sized[0],
         s3=sized[2]), "zz", {"file.bin": d}, None))
    add(("part 3 only of another size", dict(miss, s3=sized[2]), "a.ntx",
         None, None), "part 3 of 4 is missing")
    add(("the same file cut in three beside a whole set", dict(files,
         c1=cut3[0], c2=cut3[1], c3=cut3[2]), "a.ntx", {"file.bin": d},
         None))
    add(("part 3 only of a cut in three", dict(miss, c3=cut3[2]), "a.ntx",
         None, None), "part 3 of 4 is missing")
    bad = bytearray(mp[1])
    bad[300] ^= 1
    add(("set, a byte of part 2 changed", dict(files, zz=bytes(bad)),
         "a.ntx", None, None))
    add(("set, part 2 has no final line end", dict(files, zz=mp[1].rstrip(
         b"\r\n")), "a.ntx", None, None))
    add(("set, the last part has no final line end", dict(files, **{
         "004.dat": mp[3].rstrip(b"\r\n")}), "a.ntx", {"file.bin": d}, None))
    two = {"ab": mp[0] + mp[1], "c": mp[2], "d": mp[3]}
    add(("set, two parts in one file, from it", two, "ab", None, None))
    add(("set, two parts in one file, from a part", two, "c", None, None), "is missing")
    one = parts(d, 1)
    add(("a post of one part, total=1", {"x": one[0]}, "x",
         {"file.bin": d}, one[0]))
    return out


def ours_set(cli, files, opener):
    w = tempfile.mkdtemp(dir=os.path.join(ROOT, ".tmp"))
    try:
        ind, out = os.path.join(w, "in"), os.path.join(w, "o")
        os.mkdir(ind)
        os.mkdir(out)
        for k, v in files.items():
            open(os.path.join(ind, k), "wb").write(v)
        r = cliexit.guard(subprocess.run(
            [cli, "x", "-nr", "--forks", "hidden", "-o", out,
             os.path.join(ind, opener)], capture_output=True), "run_yenc")
        got = {f: open(os.path.join(out, f), "rb").read()
               for f in os.listdir(out) if not f.startswith("._")}
        return r.returncode, got, r.stderr.decode("latin-1")
    finally:
        shutil.rmtree(w, ignore_errors=True)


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
        # A crash is no refusal (tools/cliexit.py): the callers read a
        # nonzero exit as one, so the suite ends here instead.
        r = cliexit.guard(subprocess.run(
            [cli, "x", "-nr", "--forks", "hidden", "-o", out, src],
            capture_output=True), "run_yenc")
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
    for label, files, opener, want, hbblob, why in set_cases():
        rc, got, err = ours_set(cli, files, opener)
        ran += 1
        if want is None:
            if rc == 0:
                problems.append("%s: read, exit 0" % label)
            elif why and why not in err:
                problems.append("%s: refused, but not for %r: %s" % (
                    label, why, err.strip()[:120]))
        elif rc != 0 or got != want:
            problems.append("%s: exit %d, %s" % (
                label, rc, {k: len(v) for k, v in got.items()}))
        # Helbing's decoder reads what the joined parts would be: the
        # files in order, which is all a set is to a reader that has no
        # directory to look in.
        if binp and hbblob is not None:
            hrc, hgot = helbing(binp, hbblob)
            hb_ran += 1
            if want is not None and (hrc != 0 or hgot != want):
                problems.append("%s: Helbing's decoder says %d, %s" % (
                    label, hrc, {k: len(v) for k, v in hgot.items()}))
            if want is None and hrc == 0:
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
    if os.path.isdir(TZ_SET):
        # What yEnc TZ joined from parts(d, 3) in three files, and what this
        # engine joins from the same three: both must be the subjects.
        d = subjects()
        tz = os.path.join(TZ_SET, "nine-set.bin")
        ran += 1
        if not os.path.exists(tz) or open(tz, "rb").read() != d:
            problems.append("yEnc TZ's set nine-set.bin: not the bytes encoded")
        files = {"nine-set.%d" % (i + 1): b for i, b in
                 enumerate(parts(d, 3, name=b"nine-set.bin"))}
        rc, got, _err = ours_set(cli, files, "nine-set.2")
        ran += 1
        if rc != 0 or got != {"nine-set.bin": d}:
            problems.append("our join of yEnc TZ's set: rc %d, %s"
                            % (rc, sorted(got)))
    else:
        print("run_yenc: SKIP yEnc TZ's set (tools/vmac/README.md, *yEnc TZ 1.13*)")
    for p in problems:
        print("YENC FAIL " + p)
    print("run_yenc: %d cases, %d also read by Helbing's decoder, %d problems"
          % (ran, hb_ran, len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
