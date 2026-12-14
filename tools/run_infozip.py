#!/usr/bin/env python3
"""run_infozip.py — Info-ZIP's UnZip over the zip fixtures, fork for fork.

The fork inventory (TESTING.md, *What `unar` alone vouches for, per
format*) names Info-ZIP as Zip's natural second reader. This runs the
system's UnZip (`/usr/bin/unzip`, 6.00) inside `tools/sandbox.py` over
each Zip and Self-extracting Zip fixture that has a manifest, and compares
what it wrote with the manifest, both forks, as multisets by sha256:

  - a plain file is a data fork, its resource fork empty;
  - Mac OS X's `__MACOSX/<dir>/._<name>` is an AppleDouble file: its
    entry 2 is the resource fork of `<dir>/<name>` (Apple's AppleSingle/
    AppleDouble specification, v2: magic 0x00051607, then entries of
    id, offset, length, big-endian);
  - a file that is a MacBinary stream the manifest does not hold whole
    is split by its header's fork lengths (data at 128, resource after the
    data padded to 128), as the engine and `unar` unwrap it.

Nothing else is interpreted. The containers are split by their published
layouts, so this code is the arithmetic, not a second decoder.

    tools/run_infozip.py [FIXTURE ...]     # default: every zip fixture
    tools/run_infozip.py --json out.json

What it CANNOT see: a fork the manifest holds no hash for; type, creator,
dates and Finder flags; a Reduce entry (Debian's UnZip is built without
it); which name a fork has (multisets, so two files swapping contents
would pass).
"""
import argparse
import collections
import glob
import hashlib
import json
import os
import shutil
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FIXDIR = os.path.join(ROOT, "fixtures")
UNZIP = "/usr/bin/unzip"
EMPTY = hashlib.sha256(b"").hexdigest()


def h(b):
    return hashlib.sha256(b).hexdigest()


def appledouble_rsrc(b):
    """Entry 2 of an AppleDouble file, or None if it is not one."""
    if len(b) < 26 or b[:4] != b"\x00\x05\x16\x07":
        return None
    n = int.from_bytes(b[24:26], "big")
    for i in range(n):
        o = 26 + 12 * i
        if o + 12 > len(b):
            return None
        eid, off, ln = (int.from_bytes(b[o:o + 4], "big"),
                        int.from_bytes(b[o + 4:o + 8], "big"),
                        int.from_bytes(b[o + 8:o + 12], "big"))
        if eid == 2:
            return b[off:off + ln]
    return b""


def macbinary_split(b):
    """(data, rsrc) of a MacBinary stream, or None."""
    if len(b) < 128 or b[0] != 0 or b[74] != 0 or not 1 <= b[1] <= 63:
        return None
    dl = int.from_bytes(b[83:87], "big")
    rl = int.from_bytes(b[87:91], "big")
    rs = 128 + ((dl + 127) & ~127)
    if rs + rl > len(b):
        return None
    return b[128:128 + dl], b[rs:rs + rl]


def unzip(fixture, out):
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "sandbox.py"),
                        "--ro", f"{fixture}:/in.zip", "--rw", f"{out}:/out",
                        "--cwd", "/out", "--", UNZIP, "-qq", "-o", "/in.zip"],
                       capture_output=True, text=True)
    return r.returncode, (r.stderr or r.stdout).strip()


def grade(man, out):
    want_d = collections.Counter()
    want_r = collections.Counter()
    for e in man.get("entries", []):
        if e.get("is_dir"):
            continue
        if e.get("data_sha256"):
            want_d[e["data_sha256"]] += 1
        if e.get("rsrc_sha256") and e["rsrc_sha256"] != EMPTY:
            want_r[e["rsrc_sha256"]] += 1
    files, doubles = {}, {}
    for d, _, fs in os.walk(out):
        rel = os.path.relpath(d, out)
        for f in fs:
            b = open(os.path.join(d, f), "rb").read()
            parts = [] if rel == "." else rel.split(os.sep)
            if parts[:1] == ["__MACOSX"] and f.startswith("._"):
                doubles[tuple(parts[1:] + [f[2:]])] = b
            else:
                files[tuple(parts + [f])] = b
    got_d, got_r = collections.Counter(), collections.Counter()
    split = 0
    for path, b in files.items():
        mb = None if h(b) in want_d else macbinary_split(b)
        if mb and h(mb[0]) in want_d:
            got_d[h(mb[0])] += 1
            if mb[1]:
                got_r[h(mb[1])] += 1
            split += 1
            continue
        got_d[h(b)] += 1
        r = appledouble_rsrc(doubles.get(path, b""))
        if r:
            got_r[h(r)] += 1
    return {"data_agree": got_d == want_d, "rsrc_agree": got_r == want_r,
            "data": sum(want_d.values()), "rsrc": sum(want_r.values()),
            "data_missing": sum((want_d - got_d).values()),
            "data_extra": sum((got_d - want_d).values()),
            "rsrc_missing": sum((want_r - got_r).values()),
            "rsrc_extra": sum((got_r - want_r).values()),
            "macbinary_split": split, "appledouble": len(doubles)}


def zip_manifests():
    out = []
    for p in sorted(glob.glob(os.path.join(FIXDIR, "manifests", "*.json"))):
        m = json.load(open(p))
        if m.get("format") in ("Zip", "Self-extracting Zip") and \
                os.path.exists(os.path.join(FIXDIR, m.get("fixture", ""))):
            out.append(m)
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("fixtures", nargs="*")
    p.add_argument("--json")
    args = p.parse_args()
    if not os.access(UNZIP, os.X_OK):
        print(f"run_infozip: no {UNZIP}; nothing graded")
        return 0
    mans = zip_manifests()
    if args.fixtures:
        want = {os.path.basename(f) for f in args.fixtures}
        mans = [m for m in mans if m["fixture"] in want]
    work = os.path.join(ROOT, ".tmp", "infozip")
    res = []
    for m in mans:
        out = os.path.join(work, m["fixture"])
        rc, err = unzip(os.path.join(FIXDIR, m["fixture"]), out)
        g = grade(m, out)
        g.update(fixture=m["fixture"], rc=rc, err=err[-200:])
        ok = g["data_agree"] and g["rsrc_agree"]
        print(f"{m['fixture']:40} rc {rc:3} {'AGREE' if ok else 'differ'}  "
              f"data {g['data'] - g['data_missing']}/{g['data']}  "
              f"rsrc {g['rsrc'] - g['rsrc_missing']}/{g['rsrc']}"
              f"{'  (MacBinary split: %d)' % g['macbinary_split'] if g['macbinary_split'] else ''}"
              f"{'  ' + err.splitlines()[-1][:90] if err and not ok else ''}")
        res.append(g)
        shutil.rmtree(out, ignore_errors=True)
    agree = sum(1 for g in res if g["data_agree"] and g["rsrc_agree"])
    print(f"run_infozip: {agree}/{len(res)} archives agree on both forks")
    if args.json:
        json.dump(res, open(args.json, "w"), indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
