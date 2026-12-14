#!/usr/bin/env python3
"""run_readers.py — the last few fixtures' second readers, each named.

`unar` was the only oracle of record for most of the corpus until
2026-12-14 (TESTING.md, *What `unar` alone vouches for, per format*). The
formats with many fixtures have their own graders (`run_infozip.py`,
`run_hexbin.py`, `run_deark_macbinary.py`, the emulator harnesses); this
one holds the stragglers, each with the reader that grades it, run only
inside `tools/sandbox.py`:

  - `gzip -dc`, and `uncompress -c`, which here is gzip reading `.Z`, on
    the
    `.gz` and `.Z` fixtures (one data fork each);
  - deark (`tools/build_deark.sh`), an implementation of its own, where
    the format's other readers here fail: the BinHex file `hexbin` crashes
    on, OS/2 LHA's level-3 header (lhasa, which reads it, is where the
    engine's level-3 walk came from, so it is not independent), and the
    data forks of the six MacBinary I files written without padding
    (their resource forks are graded from the container).

Each fixture's forks are compared with its manifest as multisets by
sha256; empty forks on neither side (deark writes no file for one). A
file named `*.rsrc` is a resource fork. `--fork data` restricts the
comparison to data forks, for the MacBinary six.

    tools/run_readers.py [--json out.json]

What it CANNOT see: empty forks; names; type, creator and dates.
"""
import argparse
import collections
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

GZIP = ("gzip -dc 1.13", ["/bin/sh", "-c", "/usr/bin/gzip -dc /in > /out/x"])
UNZ = ("gzip 1.13 reading .Z (uncompress -c)",
       ["/bin/sh", "-c", "/usr/bin/uncompress -c < /in > /out/x"])


def dk(module):
    return ("deark -m " + module,
            ["/dk/deark", "-m", module, "-opt", "macrsrc=raw", "-od", "/out", "/in"])


# fixture -> (reader, argv, forks compared)
READERS = {
    "PCCTS.tar.gz": GZIP + ("both",),
    "synth-exo-gz.gz": GZIP + ("both",),
    "synth-exo-gz-named.gz": GZIP + ("both",),
    "a2ps.V4.3.tar.Z": UNZ + ("both",),
    "popper-1.7.tar.Z": UNZ + ("both",),
    "synth-exo-Z.Z": UNZ + ("both",),
    "synth-exo-tar-Z.tar.Z": UNZ + ("both",),
    "gantt-chart-fmpro-20.hqx": dk("binhex") + ("both",),
    "lhasa-os2_208-h3_lh5.lzh": dk("lha") + ("both",),
    **{f: dk("macbinary") + ("data",) for f in (
        "appledraw51.cpt", "ddarchive.sit", "pcal296.cpt", "sigmaedit.sit",
        "sitdoc.sit", "systemidle.sit")},
}


def h(b):
    return hashlib.sha256(b).hexdigest()


def run(fixture, argv, out):
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "sandbox.py"),
                        "--ro", f"{DEARK}:/dk", "--ro", f"{fixture}:/in",
                        "--rw", f"{out}:/out", "--cwd", "/out", "--"] + argv,
                       capture_output=True, text=True)
    return r.returncode, (r.stdout + r.stderr).strip()


def grade(man, out, forks):
    kinds = ("data", "rsrc") if forks == "both" else ("data",)
    want = {k: collections.Counter() for k in kinds}
    for e in man.get("entries", []):
        if e.get("is_dir"):
            continue
        for k in kinds:
            v = e.get(k + "_sha256")
            if v and v != EMPTY:
                want[k][v] += 1
    got = {k: collections.Counter() for k in kinds}
    for f in os.listdir(out):
        b = open(os.path.join(out, f), "rb").read()
        k = "rsrc" if f.endswith(".rsrc") else "data"
        if b and k in got:
            got[k][h(b)] += 1
    return {k + "_agree": got[k] == want[k] for k in kinds} | {
        k: sum(want[k].values()) for k in kinds}


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--json")
    args = p.parse_args()
    res = []
    for fx, (reader, argv, forks) in READERS.items():
        man = json.load(open(os.path.join(FIXDIR, "manifests", fx + ".json")))
        out = os.path.join(ROOT, ".tmp", "readers", fx)
        rc, err = run(os.path.join(FIXDIR, fx), argv, out)
        g = grade(man, out, forks)
        ok = all(v for k, v in g.items() if k.endswith("_agree"))
        g.update(fixture=fx, reader=reader, forks=forks, rc=rc, agree=ok)
        print(f"{fx:32} {reader:28} {forks:5} rc {rc} {'AGREE' if ok else 'differ'}"
              f"{'  ' + err.splitlines()[-1][:80] if err and not ok else ''}")
        res.append(g)
        shutil.rmtree(out, ignore_errors=True)
    print("run_readers: %d/%d agree" % (sum(g["agree"] for g in res), len(res)))
    if args.json:
        json.dump(res, open(args.json, "w"), indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
