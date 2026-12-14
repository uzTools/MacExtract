#!/usr/bin/env python3
"""run_hexbin.py — macutils' `hexbin` over the BinHex fixtures, fork for fork.

The fork inventory (TESTING.md, *What `unar` alone vouches for, per
format*) names macutils' `hexbin` as BinHex 4.0's second implementation
on this machine. This runs it (`build/macunpack/hexbin/hexbin`, from
`tools/build_macunpack.sh`) inside `tools/sandbox.py` with `-3`, which
decodes one layer into `NAME.data`, `NAME.rsrc` and `NAME.info`, over
every fixture whose manifest says BinHex, and compares the forks with the
manifest as multisets by sha256 (an empty fork is the sha256 of nothing,
and `-3` writes it as an empty file).

    tools/run_hexbin.py [FIXTURE ...]      # default: every BinHex fixture
    tools/run_hexbin.py --json out.json

What it CANNOT see: type, creator and Finder flags (`.info` is not
read); the name; a fork the manifest holds no hash for; a fixture holding
more than one BinHex stream, where `hexbin` and the engine may stop at
different ones (reported as a difference, not decided).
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
MU = os.path.join(ROOT, "build", "macunpack")
HEXBIN = os.path.join(MU, "hexbin", "hexbin")


def h(b):
    return hashlib.sha256(b).hexdigest()


def hexbin(fixture, out):
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "sandbox.py"),
                        "--ro", f"{MU}:/mu", "--ro", f"{fixture}:/in.hqx",
                        "--rw", f"{out}:/out", "--cwd", "/out", "--",
                        "/mu/hexbin/hexbin", "-3", "/in.hqx"],
                       capture_output=True, text=True)
    return r.returncode, (r.stderr + r.stdout).strip()


def grade(man, out):
    want_d, want_r = collections.Counter(), collections.Counter()
    for e in man.get("entries", []):
        if e.get("is_dir"):
            continue
        if e.get("data_sha256"):
            want_d[e["data_sha256"]] += 1
        if e.get("rsrc_sha256"):
            want_r[e["rsrc_sha256"]] += 1
    got_d, got_r = collections.Counter(), collections.Counter()
    for f in os.listdir(out):
        b = open(os.path.join(out, f), "rb").read()
        if f.endswith(".data"):
            got_d[h(b)] += 1
        elif f.endswith(".rsrc"):
            got_r[h(b)] += 1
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
        if m.get("format") == "BinHex" and \
                os.path.exists(os.path.join(FIXDIR, m.get("fixture", ""))):
            out.append(m)
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("fixtures", nargs="*")
    p.add_argument("--json")
    args = p.parse_args()
    if not os.access(HEXBIN, os.X_OK):
        print(f"run_hexbin: no {HEXBIN} (tools/build_macunpack.sh); nothing graded")
        return 0
    mans = manifests()
    if args.fixtures:
        want = {os.path.basename(f) for f in args.fixtures}
        mans = [m for m in mans if m["fixture"] in want]
    work = os.path.join(ROOT, ".tmp", "hexbin")
    res = []
    for m in mans:
        out = os.path.join(work, m["fixture"])
        rc, err = hexbin(os.path.join(FIXDIR, m["fixture"]), out)
        g = grade(m, out)
        g.update(fixture=m["fixture"], rc=rc, err=err[-200:])
        ok = g["data_agree"] and g["rsrc_agree"]
        if not ok or args.fixtures:
            print(f"{m['fixture']:44} rc {rc:3} {'AGREE' if ok else 'differ'}  "
                  f"data {g['data'] - g['data_missing']}/{g['data']}  "
                  f"rsrc {g['rsrc'] - g['rsrc_missing']}/{g['rsrc']}"
                  f"{'  ' + err.splitlines()[-1][:80] if err and not ok else ''}")
        res.append(g)
        shutil.rmtree(out, ignore_errors=True)
    agree = sum(1 for g in res if g["data_agree"] and g["rsrc_agree"])
    print(f"run_hexbin: {agree}/{len(res)} fixtures agree on both forks")
    if args.json:
        json.dump(res, open(args.json, "w"), indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
