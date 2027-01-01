#!/usr/bin/env python3
"""run_shrinkit.py — ShrinkIt / NuFX (src/fmt_nufx.c, fmt_nufx_bz2.c), graded
by NufxLib's own reader, byte for byte.

The oracle is nulib2 3.1.0 (Andy McFadden, BSD; reference/nulib2), built
from source inside tools/sandbox.py's box by tests/harness/shrinkit_build.sh
and run only there, with its sample `Launder`, which rewrites an archive in
any of NufxLib's seven compression formats. So the one input family is
real: every real .shk/.bxy/.sdk the cache and the corpus hold, and one
archives made here with nulib2 itself, compressed and stored; and each is re-written, by NufxLib,
as SQ, LZW/1, LZW/2, LZC 12-bit, LZC 16-bit, deflate and bzip2.

    run_shrinkit.py [--macextract BIN] [--mutate N] [--selfcheck]

For each archive, nulib2 -xe (what it writes: NAME#TTAAAA for the data
fork, NAME#TTAAAAr for the resource fork) and `macextract x --forks visible`
must give the same set of names, the same data fork and the same resource
fork for each, and the HFS type this reader maps the ProDOS type to is
compared with a Python restatement of CiderPress II's table.

Then, to see that it can fail: --selfcheck changes one byte of what the
oracle wrote and must hear it; and --mutate N changes one byte of an archive
at N places, which both readers must then agree on wherever both succeed.

What it cannot see:
  - names beyond what the oracle's -e spelling carries: its names pass
    through its own normaliser (a '%' escape for characters a Unix name may
    not hold), so a name with such a character is not compared by name here;
  - dates and the ProDOS access byte: nulib2 -x does not print them in a
    form this reads (its listing is to the minute, and -e does not
    preserve them without a file system that can);
  - folders as entries: the oracle makes directories from the path, and so
    do we, but an empty one is no entry on either side;
  - a record NufxLib never wrote: GSHK 1.x's and P8 ShrinkIt's own
    quirks reach it only through the real archives below, which are few
    (see TESTING.md, *ShrinkIt / NuFX*);
  - a Binary II wrapper with more than one file in it, and the junk skip
    (NufxLib reads past up to 1,024 bytes of leading bytes; this reader
    does not): neither is compared;
  - a deflate stream's Adler-32 (not read);
  - bzip2's "randomised" blocks and its memory, which
    tests/harness/run_bzip2.py has.

In ci.sh (tests/harness/, run by its one loop).
"""
import os
import random
import re
import shutil
import struct
import subprocess
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools"))
import cliexit  # noqa: E402
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import sandbox                                               # noqa: E402

REF = os.path.join(ROOT, "reference", "nulib2")
CACHE = os.path.expanduser("~/.cache/macextract/specimens/shrinkit")
WORK = os.path.join(ROOT, ".tmp", "shrinkit")
METHODS = ["sq", "lzw1", "lzw2", "lzc12", "lzc16", "deflate",
           "bzip2"]


def build_oracle():
    """nulib2 and launder in WORK/box, from reference/nulib2, in the box."""
    box = os.path.join(WORK, "box")
    if os.path.exists(os.path.join(box, "nulib2")) and \
            os.path.exists(os.path.join(box, "launder")):
        return box
    if not os.path.isdir(os.path.join(REF, "nufxlib")):
        return None
    shutil.rmtree(box, ignore_errors=True)
    os.makedirs(box)
    r = sandbox.run(["sh", "/in/shrinkit_build.sh"],
                    ro=[(REF, "/src"), (HERE, "/in")], rw=(box, "/out"),
                    cwd="/out", timeout=600, capture_output=True, text=True)
    if r.returncode or not os.path.exists(os.path.join(box, "launder")):
        print(r.stdout[-600:], r.stderr[-600:])
        raise SystemExit("run_shrinkit: nulib2 did not build in the box")
    return box


def box_run(box, argv, indir, outdir, timeout=120):
    # No stdin: nulib2 asks what to do about a name it has written twice,
    # and a mutated archive can say one twice.
    return sandbox.run(argv, ro=[(box, "/b"), (indir, "/in")],
                       rw=(outdir, "/out"), cwd="/out", timeout=timeout,
                       capture_output=True, stdin=subprocess.DEVNULL)


BATCH = """\
cd /out
mkdir -p sq lzw1 lzw2 lzc12 lzc16 deflate bzip2 orig
cp /in/a orig/a.shk
for m in sq lzw1 lzw2 lzc12 lzc16 deflate bzip2; do /b/launder -m $m /in/a $m/a.shk; done
for m in orig sq lzw1 lzw2 lzc12 lzc16 deflate bzip2; do
  mkdir -p $m/x; (cd $m/x && /b/nulib2 -xes ../a.shk >/dev/null 2>&1; echo $? > ../rc)
done
"""


def read_tree(outd):
    got = {}
    for d, _, fs in os.walk(outd):
        for f in fs:
            full = os.path.join(d, f)
            rel = os.path.relpath(full, outd)
            base, sep, tail = rel.rpartition("#")
            if not sep or len(tail) < 6:
                return None
            rs = tail.endswith("r")
            tt, aux = int(tail[0:2], 16), int(tail[2:6], 16)
            ent = got.setdefault(base, [None, None, (tt, aux)])
            ent[1 if rs else 0] = open(full, "rb").read()
    return got


def oracle_batch(box, path):
    """{variant: (archive path, nulib2's exit, its tree)} for the archive
    itself and NufxLib's rewrite of it in each compression, all made and
    read inside the box."""
    ind = tempfile.mkdtemp(dir=WORK)
    outd = tempfile.mkdtemp(dir=WORK)
    shutil.copy(path, os.path.join(ind, "a"))
    open(os.path.join(ind, "batch.sh"), "w").write(BATCH)
    box_run(box, ["sh", "/in/batch.sh"], ind, outd, timeout=600)
    res = {}
    for m in ["orig", "sq", "lzw1", "lzw2", "lzc12", "lzc16",
              "deflate", "bzip2"]:
        a = os.path.join(outd, m, "a.shk")
        if not os.path.exists(a):
            res[m] = (None, 1, None)
            continue
        keep = os.path.join(WORK, "keep-%s-%s.shk" % (os.getpid(), m))
        shutil.copy(a, keep)
        rc = int(open(os.path.join(outd, m, "rc")).read() or 1)
        res[m] = (keep, rc, read_tree(os.path.join(outd, m, "x")))
    shutil.rmtree(ind, ignore_errors=True)
    shutil.rmtree(outd, ignore_errors=True)
    return res


def oracle_extract(box, path):
    ind = tempfile.mkdtemp(dir=WORK)
    outd = tempfile.mkdtemp(dir=WORK)
    try:
        shutil.copy(path, os.path.join(ind, "a"))
        r = box_run(box, ["/b/nulib2", "-xes", "/in/a"], ind, outd, timeout=30)
        return r.returncode, read_tree(outd)
    finally:
        shutil.rmtree(ind, ignore_errors=True)
        shutil.rmtree(outd, ignore_errors=True)


def ours_extract(cli, path):
    outd = tempfile.mkdtemp(dir=WORK)
    try:
        # A crash is no refusal (tools/cliexit.py), and every caller reads
        # a nonzero exit as one: the suite ends here instead.
        r = cliexit.guard(subprocess.run(
            [cli, "x", "-nr", "--forks", "visible", "-o", outd, path],
            capture_output=True), "run_shrinkit")
        lst = cliexit.guard(subprocess.run(
            [cli, "l", "-nr", path], capture_output=True, text=True,
            errors="replace"), "run_shrinkit").stdout
        got = {}
        for d, _, fs in os.walk(outd):
            for f in fs:
                full = os.path.join(d, f)
                rel = os.path.relpath(full, outd)
                rs = rel.endswith(".rsrc")
                base = rel[:-5] if rs else rel
                ent = got.setdefault(base, [None, None])
                ent[1 if rs else 0] = open(full, "rb").read()
        return r.returncode, got, lst
    finally:
        shutil.rmtree(outd, ignore_errors=True)


def norm(name):
    """What nulib2's normaliser makes of a name: '%xx' for a byte a Unix name
    may not hold. A name with one is left out of the comparison."""
    return name


def compare(label, orc, ogot, rc, got, problems):
    if ogot is None:
        problems.append("%s: the oracle's names could not be read" % label)
        return 0
    n = 0
    if (orc == 0) != (rc == 0):
        problems.append("%s: oracle exit %d, ours %d" % (label, orc, rc))
    for name, (od, orr, _) in ogot.items():
        if "%" in name:
            continue
        g = got.get(name)
        if g is None:
            if (od or orr):
                problems.append("%s: %s missing" % (label, name))
            continue
        n += 1
        # An empty fork is a fork not written, on either side.
        if (od or b"") != (g[0] or b""):
            problems.append("%s: %s data differs (%d vs %d)" % (
                label, name, len(od or b""), len(g[0] or b"")))
        if (orr or b"") != (g[1] or b""):
            problems.append("%s: %s rsrc differs (%d vs %d)" % (
                label, name, len(orr or b""), len(g[1] or b"")))
    for name in got:
        if name not in ogot and "%" not in name and any(got[name]):
            problems.append("%s: %s extra" % (label, name))
    return n


# CiderPress II's FileAttribs.ProDOSToHFS, restated. (reference/ciderpress2)
def hfs_of(pt, aux):
    tbl = {(0x00, 0): "BINA", (0x04, 0): "TEXT", (0xd7, 0): "MIDI",
           (0xd8, 0): "AIFF", (0xd8, 1): "AIFC"}
    if pt == 0xff:
        return ("PSYS", "pdos")
    if pt == 0xb3 and (aux & 0xff00) != 0xdb00:
        return ("PS16", "pdos")
    if (pt, aux) in tbl:
        return (tbl[(pt, aux)], "pdos")
    if (pt, aux) == (0xe0, 5):
        return ("dImg", "dCpy")
    return (b"p".decode() + chr(pt) + chr(aux >> 8) + chr(aux & 255), "pdos")


def make_base(box, outpath, flags="-aer"):
    """An archive of nulib2's own making: folders, forks, types, runs."""
    rnd = random.Random(2026)
    tree = tempfile.mkdtemp(dir=WORK)
    arch = tempfile.mkdtemp(dir=WORK)
    try:
        def put(rel, data):
            full = os.path.join(tree, rel)
            os.makedirs(os.path.dirname(full), exist_ok=True)
            open(full, "wb").write(data)
        text = b"Hello, Apple II. " * 400
        noise = bytes(rnd.getrandbits(8) for _ in range(9000))
        runs = (b"\x00" * 3000 + b"\xdb" * 70 + b"A" * 5 + b"\xdb\xdb" +
                bytes(range(256)) * 3 + b"B" * 4 + b"\x90\x90\x00\x90" +
                b"Z" * 1000)
        mixed = (noise[:2000] + text[:3000] + runs + noise[2000:6000]) * 2
        put("Docs/read.me#040000", text)
        put("Docs/Deep/er/noise#060000", noise)
        put("prog#b3db02", mixed)
        put("prog#b3db02r", runs + noise[:5000])
        put("snd#d80000", noise[:500])
        put("sys#ff0000", runs)
        put("empty#060000", b"")
        put("exact#060000", bytes((i * 7) & 255 for i in range(4096 * 3)))
        put("short#060000", b"x" * 4097)
        put("onlyrsrc#b3db02r", noise[:700])
        put("txt#040000", b"line\r" * 300)
        put("bin#000000", mixed[:5000])
        put("aux#066000", text[:300])
        # From inside the tree, with paths relative to it; -e reads the
        # type from NAME#TTAAAA and a trailing r makes the resource fork.
        r = sandbox.run(["sh", "-c", "cd /in && /b/nulib2 %s /out/b.shk ." % flags],
                        ro=[(box, "/b"), (tree, "/in")], rw=(arch, "/out"),
                        cwd="/out", timeout=120, capture_output=True)
        if not os.path.exists(os.path.join(arch, "b.shk")):
            print(r.stdout[-500:], r.stderr[-500:])
            raise SystemExit("run_shrinkit: nulib2 -a made no archive")
        shutil.copy(os.path.join(arch, "b.shk"), outpath)
    finally:
        shutil.rmtree(tree, ignore_errors=True)
        shutil.rmtree(arch, ignore_errors=True)


def launder(box, src, method, dst):
    ind = tempfile.mkdtemp(dir=WORK)
    outd = tempfile.mkdtemp(dir=WORK)
    try:
        shutil.copy(src, os.path.join(ind, "a"))
        argv = ["/b/launder"]
        if method == "stored":
            argv += ["-c"]
        else:
            argv += ["-m", method]
        r = box_run(box, argv + ["/in/a", "/out/b"], ind, outd)
        if not os.path.exists(os.path.join(outd, "b")):
            return False
        shutil.copy(os.path.join(outd, "b"), dst)
        return True
    finally:
        shutil.rmtree(ind, ignore_errors=True)
        shutil.rmtree(outd, ignore_errors=True)


def corpus():
    """Real archives: the corpus's and the cache's."""
    out, seen = [], set()
    for d in (os.path.join(ROOT, "fixtures"), os.path.join(CACHE, "dl")):
        if not os.path.isdir(d):
            continue
        for f in sorted(os.listdir(d)):
            if f.startswith("made-"):
                continue          # the base's own rewrites, made above
            if f.lower().endswith((".shk", ".bxy", ".sdk", ".bse")) and f not in seen:
                seen.add(f)
                out.append(os.path.join(d, f))
    return out


def pool_of(bases):
    return list(bases[:4])


def write_manifests(box, outdir, files):
    """fixtures/manifests/NAME.json for each file, from nulib2's reading of
    it (the oracle field says so). Run by hand when a fixture is added."""
    import hashlib
    import json
    for f in files:
        orc, got = oracle_extract(box, f)
        if orc or not got:
            raise SystemExit("%s: nulib2 does not read it" % f)
        ents = []
        for name in sorted(got):
            d, r, _ = got[name]
            d, r = d or b"", r or b""
            ents.append({"name": name, "data_size": len(d),
                         "data_sha256": hashlib.sha256(d).hexdigest(),
                         "rsrc_size": len(r),
                         "rsrc_sha256": hashlib.sha256(r).hexdigest()})
        raw = open(f, "rb").read()
        man = {"fixture": os.path.basename(f), "format": "ShrinkIt",
               "oracle": "NufxLib 3.1.0's nulib2 -xe, in tools/sandbox.py's "
                         "box (tests/harness/run_shrinkit.py; TESTING.md, "
                         "*ShrinkIt / NuFX*)",
               "sha256": hashlib.sha256(raw).hexdigest(), "size": len(raw),
               "entries": ents}
        with open(os.path.join(outdir, os.path.basename(f) + ".json"), "w") as h:
            json.dump(man, h, indent=1, sort_keys=True)
            h.write("\n")


def make_fixtures(box, outdir):
    """The archives nulib2 made here, kept in the cache: one written by
    nulib2 -a (LZW/2), one with -0 (stored), and NufxLib's rewrite of the
    first in each of the other formats. They carry the time they were made,
    so the bytes cannot be made again (fixtures/SOURCES.md)."""
    os.makedirs(outdir, exist_ok=True)
    base = os.path.join(outdir, "made-nulib2.shk")
    make_base(box, base)
    make_base(box, os.path.join(outdir, "made-nulib2-stored.shk"), "-a0er")
    for m, (path, orc, ogot) in oracle_batch(box, base).items():
        if path and m not in ("orig", "lzw2"):
            shutil.move(path, os.path.join(outdir, "made-nulib2-%s.shk" % m))
        elif path:
            os.remove(path)


def crc16(b, seed=0):
    for x in b:
        seed ^= x << 8
        for _ in range(8):
            seed = (seed << 1 ^ (0x1021 if seed & 0x8000 else 0)) & 0xFFFF
    return seed


def one_record(data, fs=1, access=0xE3, option=b"", notes=(), ptype=4, aux=0):
    """An archive of one stored file, NuFX-notes.md's layout, `notes` its
    comment threads: (kind, text, the field's size)."""
    threads = [(0, 0, kind, 0, len(t), size, t + bytes(size - len(t)))
               for kind, t, size in notes]
    threads += [(3, 0, 0, 0, 4, 32, b"FILE" + bytes(28)),
                (2, 0, 0, crc16(data, 0xFFFF), len(data), len(data), data)]
    when = bytes([0, 30, 12, 99, 4, 5, 0, 2])
    attr = b"" if option is None else struct.pack("<H", len(option)) + option + \
        bytes(len(option) & 1)
    body = struct.pack("<HIHBBIIIH", 3, len(threads), fs, 0x3A if fs == 6 else 0x2F,
                       0, access, ptype, aux, 1) + when * 3 + attr + struct.pack("<H", 0)
    body = struct.pack("<H", len(body) + 8) + body
    for c, f, k, crc, eof, comp, _ in threads:
        body += struct.pack("<HHHHII", c, f, k, crc, eof, comp)
    rec = b"N\xf5F\xd8" + struct.pack("<H", crc16(body)) + body
    rec += b"".join(t[6] for t in threads)
    head = struct.pack("<I", 1) + when * 2 + struct.pack("<H", 2) + bytes(8) + \
        struct.pack("<I", 48 + len(rec)) + bytes(6)
    return b"N\xf5F\xe9l\xe5" + struct.pack("<H", crc16(head)) + head + rec


def metadata(box, cli, tmp, problems):
    """The lock, the Finder's information and the comment, which nulib2 does not
    extract: built here, each archive one nulib2 reads, and a comment nulib2
    itself wrote."""
    fi = b"TEXTttxt" + struct.pack(">HhhH", 0x2100, 40, 90, 0) + bytes(range(1, 17))
    dash = ["-"] * 5
    cases = [
        ("unlocked", dict(), ["-", "-", "-", "n", "-"]),
        ("locked", dict(access=0x21), ["-", "-", "-", "L", "-"]),
        ("no access word", dict(access=0), dash),
        ("HFS, 36 bytes", dict(fs=6, option=fi + b"\2\0\0\0"),
         [fi[:16].hex(), fi[16:].hex(), "-", "n", "-"]),
        ("ProDOS, 32", dict(option=fi), [fi[:16].hex(), fi[16:].hex(), "-", "n", "-"]),
        ("HFS, 16", dict(fs=6, option=fi[:16]), [fi[:16].hex(), "-", "-", "n", "-"]),
        ("HFS by NufxLib's number", dict(fs=5, option=fi),
         [fi[:16].hex(), fi[16:].hex(), "-", "n", "-"]),
        ("empty list", dict(fs=6, option=bytes(36)), ["-", "-", "-", "n", "-"]),
        ("another system's list", dict(fs=10, option=fi), ["-", "-", "-", "n", "-"]),
        ("a comment", dict(notes=[(1, b"Hello there", 200)]),
         ["-", "-", "-", "n", b"Hello there".hex()]),
        ("its older kind", dict(notes=[(0, b"Old", 3)]), ["-", "-", "-", "n", b"Old".hex()]),
        ("both kinds", dict(notes=[(0, b"Old", 3), (1, b"New", 9)]),
         ["-", "-", "-", "n", b"New".hex()]),
        ("a long comment", dict(notes=[(1, b"x" * 700, 900)]),
         ["-", "-", "-", "n", b"x".hex() * 255]),
        ("an empty one", dict(notes=[(1, b"", 200)]), ["-", "-", "-", "n", "-"]),
    ]
    data = b"Apple II to Macintosh\r" * 5

    def row(p):
        r = subprocess.run([cli, "l", "-nr", "--meta", p], capture_output=True, text=True,
                           errors="replace")
        return [x.split(" ")[1:6] for x in r.stdout.splitlines() if x.startswith("m ")]

    for what, kw, want in cases:
        p = os.path.join(tmp, "meta.shk")
        with open(p, "wb") as f:
            f.write(one_record(data, **kw))
        orc, ogot = oracle_extract(box, p)
        if orc or [v[0] for v in ogot.values()] != [data]:
            problems.append("metadata, %s: nulib2 does not read it" % what)
        got = row(p)
        if got != [want]:
            problems.append("metadata, %s: %s, not %s" % (what, got, want))
    # And nulib2's own comment.
    src, out = os.path.join(tmp, "cin"), os.path.join(tmp, "cout")
    os.makedirs(src, exist_ok=True)
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(src, "f"), "wb") as f:
        f.write(data)
    sandbox.run(["sh", "-c", "cp /in/f . && /b/nulib2 -ac c.shk f"],
                ro=[(box, "/b"), (src, "/in")], rw=(out, "/out"), cwd="/out",
                timeout=60, capture_output=True, input=b"Written by nulib2\n")
    p = os.path.join(out, "c.shk")
    got = row(p) if os.path.exists(p) else "no archive"
    if got == "no archive" or [x[4] for x in got] != [b"Written by nulib2".hex()]:
        problems.append("nulib2's comment: %s" % got)
    return len(cases) + 1


def main():
    if "--make-fixtures" in sys.argv:
        os.makedirs(WORK, exist_ok=True)
        make_fixtures(build_oracle(), sys.argv[sys.argv.index("--make-fixtures") + 1])
        return 0
    if "--write-manifests" in sys.argv:
        i = sys.argv.index("--write-manifests")
        os.makedirs(WORK, exist_ok=True)
        write_manifests(build_oracle(), sys.argv[i + 1], sys.argv[i + 2:])
        return 0
    cli = os.path.join(ROOT, "build", "macextract")
    nmut = 40
    selfcheck = "--selfcheck" in sys.argv
    if "--macextract" in sys.argv:
        cli = sys.argv[sys.argv.index("--macextract") + 1]
    if "--mutate" in sys.argv:
        nmut = int(sys.argv[sys.argv.index("--mutate") + 1])
    os.makedirs(WORK, exist_ok=True)
    if not os.path.isdir(os.path.join(REF, "nufxlib")):
        print("run_shrinkit: SKIP (reference/nulib2 absent: "
              "tools/fetch_references.sh)")
        return 0
    if sandbox.selftest() != 0:
        raise SystemExit("run_shrinkit: the sandbox's self-test failed")
    box = build_oracle()
    problems, ran, forks, per = [], 0, 0, {}
    tmp = tempfile.mkdtemp(dir=WORK)
    try:
        base = os.path.join(tmp, "synth-nulib2.shk")
        make_base(box, base)
        stored = os.path.join(tmp, "synth-nulib2-stored.shk")
        make_base(box, stored, "-a0er")      # -0: nothing compressed
        bases = [base, stored] + corpus()
        for b in bases:
            name = os.path.basename(b)
            for m, (path, orc, ogot) in oracle_batch(box, b).items():
                label = name if m == "orig" else "%s as %s" % (name, m)
                if path is None:
                    problems.append("%s: launder made nothing" % label)
                    continue
                rc, got, lst = ours_extract(cli, path)
                ran += 1
                forks += compare(label, orc, ogot, rc, got, problems)
                # The HFS type: the creator always, the type where it is
                # four plain characters, from the ProDOS one the oracle's
                # name carries. A disk image has none.
                rows = {}
                for line in lst.splitlines():
                    mm = re.match(r"^f\s+\d+\s+\d+ (.{4})/(.{4}) (.*)$", line)
                    if mm:
                        rows[mm.group(3)] = (mm.group(1), mm.group(2))
                for nm, (od, orr, (pt, aux)) in (ogot or {}).items():
                    if "%" in nm or nm not in rows or rows[nm][1] == "    ":
                        continue
                    want_t, want_c = hfs_of(pt, aux)
                    t, cr = rows[nm]
                    if cr != want_c or (not want_t.startswith("p") and
                                        t != want_t):
                        problems.append("%s: %s is %s/%s, not %s/%s" % (
                            label, nm, t, cr, want_t, want_c))
                os.remove(path)
        # The wrappers: a Binary II block of one file, a GS/OS self-extractor's
        # fixed 0x2EE5 bytes in front, and both. The blocks' own fields
        # beyond the ones NufxLib and this reader look at (names, sizes,
        # dates) are zeros, which is why this is no test of Binary II itself.
        inner = open(bases[1], "rb").read()
        bny = b"\x0a\x47\x4c" + bytes(124) + b"\x00"
        sea = b"\xa2\x2e\x00" + bytes(0x2ee5 - 3)
        for label, blob in (("Binary II", bny + inner),
                            ("self-extractor", sea + inner),
                            ("Binary II self-extractor", bny + sea + inner),
                            ("Binary II of two files", bny[:127] + b"\x01" + inner)):
            wp = os.path.join(tmp, "wrapped.shk")
            open(wp, "wb").write(blob)
            orc, ogot = oracle_extract(box, wp)
            rc, got, _ = ours_extract(cli, wp)
            ran += 1
            if label.endswith("two files"):
                if rc == 0:
                    problems.append("%s: read" % label)
                continue
            forks += compare(label, orc, ogot, rc, got, problems)
        if selfcheck:
            orc, ogot = oracle_extract(box, bases[0])
            rc, got, _ = ours_extract(cli, bases[0])
            k = sorted(ogot)[0]
            ogot[k][0] = bytes([(ogot[k][0] or b"\0")[0] ^ 1]) + \
                (ogot[k][0] or b"\0")[1:]
            probs = []
            compare("selfcheck", orc, ogot, rc, got, probs)
            if not probs:
                problems.append("selfcheck: a changed byte was not heard")
            else:
                print("run_shrinkit: selfcheck heard it: %s" % probs[0])
        print("run_shrinkit: %d cases of metadata" % metadata(box, cli, tmp, problems))
        # One byte changed, where either reader may refuse: where both take
        # it, the same bytes.
        rnd = random.Random(7)
        mut_src = {}
        for src in pool_of(bases):
            for m, (path, orc, ogot) in oracle_batch(box, src).items():
                if path and m != 'orig':
                    keep = os.path.join(tmp, 'm-%s-%s' % (m, os.path.basename(src)))
                    shutil.move(path, keep)
                    mut_src[(src, m)] = keep
        accepted = both = 0
        pool = pool_of(bases)
        for i in range(nmut):
            src = pool[i % len(pool)]
            m = METHODS[(i // len(pool)) % len(METHODS)]
            variant = mut_src.get((src, m))
            if variant is None:
                continue
            data = bytearray(open(variant, "rb").read())
            at = rnd.randrange(len(data))
            data[at] ^= 1 << rnd.randrange(8)
            mp = os.path.join(tmp, "mut.shk")
            open(mp, "wb").write(bytes(data))
            orc, ogot = oracle_extract(box, mp)
            rc, got, _ = ours_extract(cli, mp)
            label = "mutated %s of %s at %d" % (m, os.path.basename(src), at)
            if orc == 0 and rc == 0:
                accepted += 1
                compare(label, orc, ogot, rc, got, problems)
            elif orc != 0 and rc != 0:
                both += 1
            elif orc != 0:
                problems.append("%s: oracle exit %d, we read it" % (label, orc))
                shutil.copy(mp, os.path.join(WORK, "mutant-%d.shk" % i))
            else:
                shutil.copy(mp, os.path.join(WORK, "mutant-%d.shk" % i))
                problems.append("%s: we exit %d, the oracle reads it" % (label, rc))
        print("run_shrinkit: %d archives, %d forks compared, %d mutated "
              "(%d read by both, %d refused by both)" % (
                  ran, forks, nmut, accepted, both))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    for p in problems:
        print("FAIL:", p)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
