#!/usr/bin/env python3
"""run_diamond.py — Diamond (src/fmt_diamond.c), against files Diamond packed.

    run_diamond.py [--macextract BIN] [--manifests]

`unar`, deark and macutils have never heard of the format, and it holds no
checksum. What grades the engine:

  made-diamond-*.dia   packed by Diamond 5.6 and 5.0 themselves on System
                       6.0.8 (Mini vMac) from files made here, whose bytes
                       are the oracle: specimens/diamond/truth in the cache,
                       and by hash in the manifests, which run_diff.py holds
                       the engine to.
                       `-exact` and `-nested` hold forks of 1 and 2 times
                       32,767 bytes, which Diamond 5.6 cannot unpack again.
  the second reader    tools/synth_diamond.py, written from the program's
                       code before the engine: every fork and every field
                       the directory has, on the same files.
  synthetic archives   the same module's writer, for shapes those files do
                       not have: every match length class at once, a block
                       whose map takes the second length word, folders left
                       several at a time, long counts, the password on
                       every tail length.

Then what must be refused:

  a cut at every length         never exit 0, never a crash, unless what was
                                cut away is nothing
  a wrong password, and none    every entry with a block, by name
  a set's first disk alone      "segments", and what lies whole on it is
                                written; its later disk, not an archive
  a byte changed                no crash; and the count that went unnoticed
                                is printed, because the format cannot know

Then sets: the two disks Diamond wrote, against what was packed; and
archives cut up here as it cuts (synth_diamond.cut), into two disks to
over a hundred, with every disk opened once and in order.

**What it cannot see.** How far the progress bar is across a set's disks. A set of more than two disks that Diamond wrote. A
wrong disk that decodes: two bytes are all it shows. An archive cut exactly between two blocks that also
holds a fork of several: it reads as Diamond's own miscount, and a fork can
come out wrong with nothing said (the format cannot tell the two). Whether Diamond reads what the writer here makes.
What the Macintosh shell writes: tests/mac_sink_test.c and the emulator.
"""
import argparse
import hashlib
import json
import os
import random
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import cliexit  # noqa: E402
import synth_diamond as S  # noqa: E402

FIX = os.path.join(ROOT, "fixtures")
MAN = os.path.join(FIX, "manifests")
PASSWORD = b"abcd"
FAILS = []


def fail(msg):
    FAILS.append(msg)
    print("  FAIL", msg)


def run(cli, *args):
    return subprocess.run([cli, *args], capture_output=True, timeout=300)


def tree(root):
    """{path: (data, rsrc)} of what `x` wrote, and the folders."""
    files, dirs = {}, set()
    for d, ds, fs in os.walk(root):
        for x in ds:
            dirs.add(os.path.relpath(os.path.join(d, x), root))
        for x in fs:
            if x.startswith("._"):
                continue
            p = os.path.join(d, x)
            side = os.path.join(d, "._" + x)
            rs = b""
            if os.path.exists(side):
                rs = open(side, "rb").read()      # the fork, bare
            files[os.path.relpath(p, root)] = (open(p, "rb").read(), rs)
    return files, dirs


def want_paths(items, hint):
    """The second reader's items as the CLI names them."""
    files, dirs = {}, set()
    for e in items:
        p = "/".join([hint] + [x.decode("mac_roman").replace("/", ":")
                               for x in e["path"]])
        if e["dir"]:
            dirs.add(p)
        else:
            files[p] = (e["data"], e["rsrc"])
    return files, dirs


def meta(items, hint):
    """`l --meta`'s rows, from the second reader's fields."""
    rows = {}
    for e in items:
        p = "/".join([hint] + [x.decode("mac_roman").replace("/", ":")
                               for x in e["path"]])
        i = e["info"]
        if e["dir"]:
            f = i[8:16] + i[:2] + i[4:8] + i[2:4] if i else None
            x = i[16:20] + bytes(12) if i else None
            rows[p] = (f, x, 0, 0)
        else:
            f = e["tc"] + i + bytes(2) if i else None
            c, m = struct.unpack(">II", e["dates"]) if e["dates"] else (0, 0)
            rows[p] = (f, None, c, m)
    return rows


def listed_meta(cli, path, password):
    rows = {}
    # With the password: where Diamond's miscount is in an encrypted archive,
    # which fork it was is known only from the blocks' insides.
    out = run(cli, "l", "--meta", *(["-p", password.decode()] if password
                                    else []), path).stdout.decode("utf-8", "replace")
    for line in out.splitlines():
        if line.startswith("m "):
            _, f, x, _, _, _, name = line.split(None, 6)
            rows.setdefault(name, [None] * 4)[0:2] = [
                None if v == "-" else bytes.fromhex(v) for v in (f, x)]
        elif line.startswith("t "):
            _, c, m, name = line.split(None, 3)
            rows.setdefault(name, [None] * 4)[2:4] = [
                0 if v == "-" else int(v, 16) for v in (c, m)]
    return {k: tuple(v) for k, v in rows.items()}


def extract(cli, path, tmp, password=None):
    out = os.path.join(tmp, "out")
    shutil.rmtree(out, True)
    a = ["x", "--forks", "hidden", "-o", out]
    if password is not None:
        a += ["-p", password.decode("latin-1")]
    r = run(cli, *a, path)
    return r, tree(out) if os.path.isdir(out) else ({}, set())


def check(cli, path, tmp, password=None, items=None):
    """The engine against the second reader. -> forks compared"""
    name = os.path.basename(path)
    hint = os.path.splitext(name)[0]
    if items is None:
        items = S.read(open(path, "rb").read(), password)
    want, wdirs = want_paths(items, hint)
    r, (got, gdirs) = extract(cli, path, tmp, password)
    if r.returncode != 0:
        fail(f"{name}: exit {r.returncode}: {r.stderr[-200:]!r}")
        return 0
    if got != want or gdirs != wdirs:
        for k in sorted(set(want) | set(got)):
            if want.get(k) != got.get(k):
                fail(f"{name}: {k!r} differs")
        if gdirs != wdirs:
            fail(f"{name}: folders {sorted(gdirs ^ wdirs)}")
        return 0
    if listed_meta(cli, path, password) != meta(items, hint):
        fail(f"{name}: a Finder field or a date differs")
    r = run(cli, "t", *(["-p", password.decode()] if password else []), path)
    if r.returncode != 0:
        fail(f"{name}: t exits {r.returncode}")
    return 2 * len(want)


def randomish(rng, ntok, lens, tailn):
    out, toks = bytearray(b"Q"), []
    first = True
    for _ in range(ntok):
        lit = bytes(rng.randrange(256) for _ in range(
            rng.choice((0, 0, 1, 4)) if ntok < 9000 else 0))
        if first:
            lit, first = b"Q" + lit, False
        else:
            out += lit
        if toks == []:
            out = bytearray(lit)
        m = min(rng.choice(lens), len(out))
        d = rng.randint(0, len(out) - m)
        if len(out) + m + tailn > S.BLOCK:
            break
        a = len(out) - d - m
        out += out[a:a + m]
        toks.append((lit, m, d))
    tail = bytes(rng.randrange(256) for _ in range(tailn))
    return toks, tail, bytes(out) + tail


def synthetic(cli, tmp):
    """Blocks made here, one a file: -> how many blocks"""
    rng = random.Random(20261227)
    made, bodies, second = [], b"", 0
    shapes = [(1, (1,), 1), (3, (1, 2, 3, 4, 5, 300), 1), (40, (1, 2), 2),
              (500, (1, 2, 3, 4, 5, 6), 3), (3000, (3, 4, 9), 0),
              # Past 65,535 bytes of map and tokens: the second length word.
              (10200, (1, 2), 5)]
    for i in range(24):
        n, lens, tailn = shapes[i % len(shapes)]
        toks, tail, plain = randomish(rng, n, lens, tailn + i % 4)
        z = S.pack_block(toks, tail)
        if len(z) > S.BLOCK:
            continue
        second += z[-2:] == b"\xff\xff"
        made.append((b"f%02d" % i, plain, z))
    if not second:
        fail("no synthetic block takes the second length word")
    by = {plain: z for _, plain, z in made}
    for key in (None, PASSWORD):
        b = S.archive([((), n, p, b"") for n, p, _ in made], key=key,
                      pack=lambda c: by.get(bytes(c)) and
                      (by[bytes(c)] if len(by[bytes(c)]) < len(c) else None))
        p = os.path.join(tmp, "syn.dia")
        open(p, "wb").write(b)
        check(cli, p, tmp, key)
    # The blocks the writer would have stored, being no shorter, packed all
    # the same: the reader does not care.
    head = S.archive([((), n, b"x", b"") for n, _, _ in made])
    n = -struct.unpack(">h", head[1:3])[0]
    b = head[:3 + n] + b"".join(S.frame(z, True) for _, _, z in made)
    p = os.path.join(tmp, "synp.dia")
    open(p, "wb").write(b)
    check(cli, p, tmp)
    # Folders, left one and several at a time; counts of one, two and 130
    # blocks (the count's word form); every tail length under the key.
    deep = tuple(b"d%d" % i for i in range(12))
    files = [((), b"top", b"1", b""), (deep, b"in", b"22", b"3"),
             (deep[:1], b"up", b"", b"4444"), ((b"e",), b"x", b"", b""),
             (deep[:2], b"again", bytes(S.BLOCK + 1), b""),
             ((), b"last", bytes(range(256)) * 16700, b"")]
    # Forks of exactly 1, 2 and 3 blocks, which Diamond counts one too many:
    # before a short fork, before another of several, both forks, last.
    full = bytes(range(251)) * 400
    files += [((), b"x1", full[:S.BLOCK], b"r"), ((), b"x2", b"", b"q" * 9),
              ((), b"x3", full[:2 * S.BLOCK], full[:S.BLOCK]),
              ((), b"x4", full[:S.BLOCK + 5], b""),
              ((), b"x5", full[:3 * S.BLOCK], b"")]
    files += [((), b"t%d" % i, bytes(rng.randrange(256) for _ in range(i)),
               b"") for i in range(1, 10)]
    for key in (None, PASSWORD):
        p = os.path.join(tmp, "tree.dia")
        open(p, "wb").write(S.archive(files, key=key))
        check(cli, p, tmp, key)
    open(p, "wb").write(S.archive(
        files, meta=lambda n: bytes(rng.randrange(1, 256) for _ in range(n))))
    check(cli, p, tmp)                      # every Finder field, none zero
    files.append(((), b"xx", b"", full[:S.BLOCK]))     # ...and at the very end
    open(p, "wb").write(S.archive(files))
    check(cli, p, tmp)
    return len(made)


def refusals(cli, fx, tmp):
    name = "made-diamond-compact.dia"
    b = open(os.path.join(fx, name), "rb").read()
    p = os.path.join(tmp, name)
    rng = random.Random(7)
    cuts = list(range(0, 400)) + [rng.randrange(len(b)) for _ in range(60)]
    for n in cuts + [len(b) - 1, len(b) - 2]:
        open(p, "wb").write(b[:n])
        r = run(cli, "x", "-f", "Diamond", "--overwrite", "-o",
                os.path.join(tmp, "cut"), p)
        why = cliexit.refusal(r)
        if why:
            fail(f"cut at {n}: {why}")
            break
    quiet = changed = 0
    for _ in range(300):
        q = bytearray(b)
        i = rng.randrange(1, len(q))
        q[i] ^= 1 << rng.randrange(8)
        open(p, "wb").write(q)
        r = run(cli, "t", "-f", "Diamond", p)
        why = cliexit.crash(r)
        if why:
            fail(f"bit changed at {i}: {why}")
            break
        changed += 1
        quiet += r.returncode == 0
    print(f"  {changed} files with one bit changed: {changed - quiet} refused, "
          f"{quiet} not noticed (the format has no checksum)")
    if quiet == 0 or quiet == changed:
        fail("the changed files say nothing: control")

    enc = os.path.join(fx, "made-diamond-password.dia")
    for pw in (None, b"abce", b"abc", b"abcde", b"ABCD"):
        r, (got, _) = extract(cli, enc, tmp, pw)
        why = cliexit.refusal(r, "password")
        if why:
            fail(f"password {pw!r}: {why}")
        if any(d or rs for d, rs in got.values()):
            fail(f"password {pw!r}: something was written")
    # How often a wrong one is taken: the format cannot say, its structure
    # nearly always does.
    took = 0
    for _ in range(300):
        pw = "".join(rng.choice("abcdefghijklmnopqrstuvwxyz0123456789")
                     for _ in range(4))
        if pw.encode() != PASSWORD:
            took += run(cli, "t", "-p", pw, enc).returncode == 0
    print(f"  300 wrong passwords: {took} taken")
    if took:
        fail("a wrong password was taken")

    two = os.path.join(fx, "made-diamond-disk2.dia")
    if run(cli, "sniff", two).stdout.strip() != b"unknown":
        fail("a set's second disk is claimed")


def put(d, disks, names=None):
    """A set's disks as files of a folder of their own -> their paths"""
    shutil.rmtree(d, True)
    os.makedirs(d)
    out = []
    for i, b in enumerate(disks):
        p = os.path.join(d, names[i] if names else "S.%d" % (i + 1))
        open(p, "wb").write(b)
        out.append(p)
    return out


def sets(cli, fx, tmp):
    """Sets -> (forks compared, sets, disks of the longest)"""
    d = os.path.join(tmp, "set")
    blobs = [open(os.path.join(fx, "made-diamond-disk%d.dia" % i), "rb").read()
             for i in (1, 2)]
    forks = count = most = 0

    def whole(disks, items, pw=None):
        nonlocal forks, count, most
        paths = put(d, disks)
        want, wdirs = want_paths(items, "S")
        r, (got, gdirs) = extract(cli, paths[0], tmp, pw)
        if r.returncode or got != want or gdirs != wdirs:
            fail(f"a set of {len(disks)}: exit {r.returncode}, "
                 f"{r.stderr[-200:]!r}")
            return paths
        pws = ["-p", pw.decode()] if pw else []
        r = run(cli, "t", "--stats", *pws, paths[0])
        if (b"segments: %d part opens, 0 of them backward" % len(disks)
                not in r.stderr):
            fail(f"a set of {len(disks)}: {r.stderr[:80]!r}")
        forks += 2 * len(want)
        count += 1
        most = max(most, len(disks))
        return paths

    whole(blobs, S.read(blobs[0] + blobs[1][2:]))
    for name in ("compact", "stored", "nested", "password", "lone"):
        b = open(os.path.join(fx, f"made-diamond-{name}.dia"), "rb").read()
        pw = PASSWORD if name == "password" else None
        items = S.read(b, pw)
        if name == "nested":            # it holds the miscount: below
            continue
        for room in (len(b) - 1, len(b) // 2 + 1, 40000, 33000):
            disks = S.cut(b, room)
            if len(disks) > 1:
                whole(disks, items, pw)
    # Many small files, so that disks are cut between forks, between a length
    # word and its block, and an entry spans three; the last disk a few bytes.
    rng = random.Random(3)
    files = [((), b"f%03d" % i, bytes(rng.randrange(256) for _ in range(
              rng.choice((0, 1, 7, 90, 900)))), b"r" * rng.choice((0, 3, 200)))
             for i in range(400)]
    files.insert(200, ((b"sub",), b"big", bytes(range(251)) * 700, b"R" * 40000))
    files.append(((), b"end", b"z", b""))
    for key in (None, PASSWORD):
        b = S.archive(files, key=key)
        items = S.read(b, key)
        for room in (32769 + 2, 33333, 40001, 70000, 120000, len(b) - 3):
            whole(S.cut(b, room), items, key)
    small = files[:200] + files[201:]
    b = S.archive(small)
    items = S.read(b)
    start = 3 + abs(struct.unpack(">h", b[1:3])[0])
    disks = S.cut(b, start + 900, 950)
    whole(disks, items)
    if most < 100:
        fail(f"the longest set has {most} disks: control")

    # A disk missing: what lies before it is written, the verdict names it.
    paths = put(d, blobs[:1])
    r, (got, _) = extract(cli, paths[0], tmp)
    why = cliexit.refusal(r, "segment")
    if why:
        fail(f"a set's first disk: {why}")
    os.remove(whole(disks, items)[59])
    r, (got, _) = extract(cli, os.path.join(d, "S.1"), tmp)
    want, _ = want_paths(items, "S")
    whole_ones = [k for k in got if got[k] == want.get(k)]
    why = cliexit.refusal(r, "segment")
    if why or len(whole_ones) < 30 or len(got) - len(whole_ones) > 1:
        fail(f"disk 60 missing: {why}, {len(whole_ones)} of {len(got)} whole")
    # Listing asks for no other disk, and names everything, with the sizes it
    # can know, all of them stored blocks: true, or "?". Wherever it is cut:
    # between an entry's forks too.
    known = 0
    for room in range(start + 900, start + 5000, 151):
        r = run(cli, "l", put(d, S.cut(b, room)[:1])[0])
        if r.returncode or r.stdout.count(b"S/f") != 400:
            fail(f"a set's listing: exit {r.returncode}")
        for row in r.stdout.decode().splitlines():
            if row.startswith("f "):
                _, ds, rs, _, name = row.split(None, 4)
                for v, f in zip((ds, rs), want[name]):
                    known += v not in "?-" and len(f) > 0
                    if v not in "?-" and int(v) != len(f):
                        fail(f"a set's listing: {name} {v}, not {len(f)}")
    if not 100 <= known < 1000:
        fail(f"the listings know {known} sizes: control")
    # Two files that could be disk 2: neither is taken, until one is named.
    paths = put(d, blobs + [b"\xd0\0" + bytes(200)])
    r = run(cli, "t", paths[0])
    why = cliexit.refusal(r, "--part")
    if why:
        fail(f"two second disks: {why}")
    r = run(cli, "t", "--part", paths[1], paths[0])
    if r.returncode:
        fail(f"the second disk named: exit {r.returncode}")
    r = run(cli, "t", "--part", paths[2], paths[0])
    if r.returncode == 0:
        fail("a wrong second disk named: exit 0")
    # Diamond's miscount in a set: refused, where one of several blocks
    # follows; the files before it stand.
    full = bytes(range(251)) * 400
    b = S.archive([((), b"ok", b"fine", b""), ((), b"x", full[:S.BLOCK], b""),
                   ((), b"y", full[:S.BLOCK + 9], b"")])
    r, (got, _) = extract(cli, put(d, S.cut(b, 2000 + S.BLOCK))[0], tmp)
    if (r.returncode == 0 or got.get("S/ok", (b"",))[0] != b"fine" or
            b"S/x" not in r.stderr or b"S/y" in r.stderr):
        fail(f"the miscount in a set: exit {r.returncode}")
    return forks, count, most


def truth(name):
    """The bytes a fixture was packed from, by the last name in its path."""
    d = os.path.expanduser("~/.cache/macextract/specimens/diamond/truth")
    out = []
    for ext in ("data", "rsrc"):
        p = os.path.join(d, f"{name}.{ext}")
        out.append(open(p, "rb").read() if os.path.exists(p) else None)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build",
                                                         "macextract"))
    ap.add_argument("--manifests", action="store_true",
                    help="(re)write the manifests from the second reader")
    a = ap.parse_args()
    fx = sorted(f for f in os.listdir(FIX) if f.startswith("made-diamond-"))
    if not fx:
        print("run_diamond: SKIP, no made-diamond-* fixture here")
        return 77
    forks = graded = 0
    with tempfile.TemporaryDirectory(prefix="diamond-") as tmp:
        for f in fx:
            if "-disk" in f:
                continue
            pw = PASSWORD if "password" in f else None
            path = os.path.join(FIX, f)
            blob = open(path, "rb").read()
            items = S.read(blob, pw)
            lone = "Text" if "lone" in f else None
            for e in items:
                if e["dir"]:
                    continue
                d, r = truth(lone or e["path"][-1].decode("mac_roman"))
                if d is not None:
                    graded += 2
                    if (e["data"], e["rsrc"]) != (d, r or b""):
                        fail(f"{f}: {e['path']!r} is not what was packed")
            forks += check(a.macextract, path, tmp, pw, items)
            if a.manifests and not pw:     # run_diff.py gives no password
                manifest(f, blob, items)
        # A control: the comparison must be able to fail.
        n = len(FAILS)
        bad = [dict(e) for e in items]
        bad[-1]["data"] = b"!" + bad[-1]["data"]
        check(a.macextract, path, tmp, pw, bad)
        if len(FAILS) == n:
            fail("a changed expectation passed: control")
        else:
            del FAILS[n:]
            print("  (that failure is the control)")
        # A set's disks are one archive cut up: the second with its flag byte
        # and its number (0) taken off goes on where the first stops.
        one, two = (open(os.path.join(FIX, "made-diamond-disk%d.dia" % i),
                         "rb").read() for i in (1, 2))
        if two[:2] != bytes([one[0] & ~0x20, 0]):
            fail(f"disk 2 opens {two[:2].hex()}")
        for e in S.read(one + two[2:]):
            if not e["dir"]:
                graded += 1
                if e["data"] != truth(e["path"][-1].decode())[0]:
                    fail(f"the set: {e['path']!r} is not what was packed")
        blocks = synthetic(a.macextract, tmp)
        sf, sn, most = sets(a.macextract, FIX, tmp)
        print(f"  {sf} forks out of {sn} sets, the longest of {most} disks, "
              "each disk opened once")
        refusals(a.macextract, FIX, tmp)
    if FAILS:
        print(f"run_diamond: {len(FAILS)} FAILED")
        return 1
    n = sum("-disk" not in f for f in fx)
    print(f"run_diamond: {forks} forks of {n} files Diamond packed the "
          f"same as the second reader's, {graded} of them or of its set checked "
          f"against what was packed; {blocks} synthetic blocks")
    return 0


def manifest(f, blob, items):
    hint = os.path.splitext(f)[0]
    entries = []
    for e in items:
        name = "/".join([hint] + [x.decode("mac_roman").replace("/", ":")
                                  for x in e["path"]])
        if e["dir"]:
            entries.append({"is_dir": True, "name": name})
            continue
        m = {"creator": e["tc"][4:].decode("mac_roman"), "name": name,
             "type": e["tc"][:4].decode("mac_roman")}
        if e["info"]:
            m["finder_flags"] = struct.unpack(">H", e["info"][:2])[0]
        for k in ("data", "rsrc"):
            m[k + "_sha256"] = hashlib.sha256(e[k]).hexdigest()
            m[k + "_size"] = len(e[k])
        entries.append(m)
    out = {"entries": entries, "fixture": f, "format": "Diamond",
           "oracle": "the files Diamond packed (tests/harness/run_diamond.py)",
           "sha256": hashlib.sha256(blob).hexdigest(), "size": len(blob)}
    with open(os.path.join(MAN, f + ".json"), "w") as h:
        json.dump(out, h, indent=1, sort_keys=True, ensure_ascii=False)
        h.write("\n")


if __name__ == "__main__":
    sys.exit(main())
