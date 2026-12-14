#!/usr/bin/env python3
"""run_deark_macbinary.py — deark's MacBinary reader over the MacBinary
fixtures, fork for fork.

MacBinary is framing, and splitting it by its own header is not a second
reader: the engine reads the same header and would be wrong the same way
(`make_manifests.py`, at MACBINARY_ID). deark (Jason Summers; the
project's third oracle, `tools/build_deark.sh`) is an implementation of
its own. This runs `deark -m macbinary -opt macrsrc=raw`, one layer,
inside `tools/sandbox.py` over every fixture whose manifest says
MacBinary, and compares what it wrote with the manifest as multisets by
sha256: a file named `*.rsrc` is a resource fork, any other a data fork.
deark writes no file for an empty fork, so an empty fork is compared on
neither side.

    tools/run_deark_macbinary.py [FIXTURE ...]
    tools/run_deark_macbinary.py --json out.json

What it CANNOT see: an empty fork (deark writes none); type, creator,
dates and Finder flags; the name; a fork the manifest holds no hash for.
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
DEARK = os.path.join(ROOT, "build", "deark")
EMPTY = hashlib.sha256(b"").hexdigest()


def h(b):
    return hashlib.sha256(b).hexdigest()


def deark(fixture, out):
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "sandbox.py"),
                        "--ro", f"{DEARK}:/dk", "--ro", f"{fixture}:/in",
                        "--rw", f"{out}:/out", "--cwd", "/out", "--",
                        "/dk/deark", "-m", "macbinary", "-opt", "macrsrc=raw",
                        "-od", "/out", "/in"],
                       capture_output=True, text=True)
    return r.returncode, (r.stdout + r.stderr).strip()


def grade(man, out):
    want_d, want_r = collections.Counter(), collections.Counter()
    for e in man.get("entries", []):
        if e.get("is_dir"):
            continue
        for k, c in (("data", want_d), ("rsrc", want_r)):
            v = e.get(k + "_sha256")
            if v and v != EMPTY:
                c[v] += 1
    got_d, got_r = collections.Counter(), collections.Counter()
    for f in os.listdir(out):
        b = open(os.path.join(out, f), "rb").read()
        if not b:
            continue
        (got_r if f.endswith(".rsrc") else got_d)[h(b)] += 1
    return {"data_agree": got_d == want_d, "rsrc_agree": got_r == want_r,
            "data": sum(want_d.values()), "rsrc": sum(want_r.values()),
            "data_missing": sum((want_d - got_d).values()),
            "data_extra": sum((got_d - want_d).values()),
            "rsrc_missing": sum((want_r - got_r).values()),
            "rsrc_extra": sum((got_r - want_r).values())}


def manifests():
    out = []
    for p in sorted(glob.glob(os.path.join(FIXDIR, "manifests", "*.json"))):
        m = json.load(open(p))
        if m.get("format") == "MacBinary" and \
                os.path.exists(os.path.join(FIXDIR, m.get("fixture", ""))):
            out.append(m)
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("fixtures", nargs="*")
    p.add_argument("--json")
    args = p.parse_args()
    if not os.access(os.path.join(DEARK, "deark"), os.X_OK):
        print("run_deark_macbinary: no build/deark/deark (tools/build_deark.sh); "
              "nothing graded")
        return 0
    mans = manifests()
    if args.fixtures:
        want = {os.path.basename(f) for f in args.fixtures}
        mans = [m for m in mans if m["fixture"] in want]
    work = os.path.join(ROOT, ".tmp", "deark-mb")
    res = []
    for m in mans:
        out = os.path.join(work, m["fixture"])
        rc, err = deark(os.path.join(FIXDIR, m["fixture"]), out)
        g = grade(m, out)
        g.update(fixture=m["fixture"], rc=rc, err=err[-300:])
        ok = g["data_agree"] and g["rsrc_agree"]
        if not ok or args.fixtures:
            print(f"{m['fixture']:44} rc {rc} {'AGREE' if ok else 'differ'}  "
                  f"data {g['data'] - g['data_missing']}/{g['data']} (+{g['data_extra']})  "
                  f"rsrc {g['rsrc'] - g['rsrc_missing']}/{g['rsrc']} (+{g['rsrc_extra']})"
                  f"{'  ' + err.splitlines()[-1][:90] if err and not ok else ''}")
        res.append(g)
        shutil.rmtree(out, ignore_errors=True)
    agree = sum(1 for g in res if g["data_agree"] and g["rsrc_agree"])
    print(f"run_deark_macbinary: {agree}/{len(res)} fixtures agree on both forks")
    if args.json:
        json.dump(res, open(args.json, "w"), indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
