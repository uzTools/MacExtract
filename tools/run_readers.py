#!/usr/bin/env python3
"""run_readers.py — the last few fixtures' second readers, each named.

`unar` was the only oracle of record for most of the corpus until
2026-12-14 (TESTING.md, *What `unar` alone vouches for, per format*). The
formats with many fixtures have their own graders (`run_infozip.py`,
`run_hexbin.py`, `run_deark_macbinary.py`, the emulator harnesses); this
one holds the stragglers, each with the reader that grades it, named in
READERS:

  - `gzip -dc`, and `uncompress -c`, which here is gzip reading `.Z`, on
    the `.gz` and `.Z` fixtures (one data fork each);
  - ARC 5.21 (`tools/get_arc.sh`) on the ARC file it reads, and PAK 2.51
    (`tools/pak.py --setup`), under DOSBox, on the two PAK files: the
    writers' own programs;
  - GNU tar on the tar holding Mac OS X `._` members, each `._` file's
    AppleDouble entry 2 read as the resource fork of the file it names
    (the layout `run_infozip.py` reads);
  - deark (`tools/build_deark.sh`), an implementation of its own: on the
    two AppleSingle files, the BinHex file `hexbin` crashes on, OS/2 LHA's
    level-3 header (lhasa, which reads it, is where the engine's level-3
    walk came from, so it is not independent), and the data forks of the
    six MacBinary I files written without padding (their resource forks
    are graded from the container).

Everything but DOSBox runs inside `tools/sandbox.py`. Each fixture's forks
are compared with its manifest as multisets by sha256, empty forks on
neither side (deark writes no file for one); a file named `*.rsrc` is a
resource fork; the MacBinary six compare data forks only.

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
ARC = os.path.expanduser(os.environ.get("UNC_ARC_HOME", "~/.cache/macextract/arc"))
EMPTY = hashlib.sha256(b"").hexdigest()
sys.path.insert(0, os.path.join(ROOT, "tools"))

GZIP = ("gzip -dc 1.13", ["/bin/sh", "-c", "/usr/bin/gzip -dc /in > /out/x"])
UNZ = ("gzip 1.13 reading .Z (uncompress -c)",
       ["/bin/sh", "-c", "/usr/bin/uncompress -c < /in > /out/x"])
ARC521 = ("ARC 5.21q", ["/arc/usr/bin/arc", "x", "/in"])
TAR = ("GNU tar 1.35", ["/usr/bin/tar", "-xf", "/in", "-C", "/out"])
PAK = ("PAK 2.51 under DOSBox", None)


def dk(module):
    return ("deark -m " + module,
            ["/dk/deark", "-m", module, "-opt", "macrsrc=raw", "-od", "/out", "/in"])


# fixture -> (reader, argv or None for DOSBox, forks compared)
READERS = {
    "PCCTS.tar.gz": GZIP + ("both",),
    "synth-exo-gz.gz": GZIP + ("both",),
    "synth-exo-gz-named.gz": GZIP + ("both",),
    "a2ps.V4.3.tar.Z": UNZ + ("both",),
    "popper-1.7.tar.Z": UNZ + ("both",),
    "synth-exo-Z.Z": UNZ + ("both",),
    "synth-exo-tar-Z.tar.Z": UNZ + ("both",),
    "synth-arc-mixed.arc": ARC521 + ("both",),
    "arc2pak1.pak": PAK + ("both",),
    "derived-INTRECHO.pak": PAK + ("both",),
    "synth-macosx.tar": TAR + ("both",),
    "synth-as-dosro.as": dk("applesingle") + ("both",),
    "synth-as-meta.as": dk("applesingle") + ("both",),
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
    if argv is None:                        # PAK, under DOSBox
        import pak
        import pkzip_writers
        top = out + ".dos"
        shutil.rmtree(top, ignore_errors=True)
        work = os.path.join(top, "c")
        os.makedirs(os.path.join(work, "OUT"))
        shutil.copy(os.path.join(pak.DOS, "PAK.EXE"), work)
        shutil.copy(fixture, os.path.join(work, "IN.PAK"))
        pkzip_writers.dosbox(work, ["CD OUT", "..\\PAK E ..\\IN.PAK > ..\\PAK.LOG",
                                    "CD .."])
        for f in os.listdir(os.path.join(work, "OUT")):
            shutil.move(os.path.join(work, "OUT", f), out)
        log = open(os.path.join(work, "PAK.LOG"), "rb").read().decode("latin-1")
        shutil.rmtree(top, ignore_errors=True)
        return 0, log.strip()
    binds = ["--ro", f"{DEARK}:/dk"]
    if os.path.isdir(ARC):
        binds += ["--ro", f"{ARC}:/arc"]
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "sandbox.py")]
                       + binds + ["--ro", f"{fixture}:/in",
                                  "--rw", f"{out}:/out", "--cwd", "/out", "--"] + argv,
                       capture_output=True, text=True)
    return r.returncode, (r.stdout + r.stderr).strip()


def grade(man, out, forks):
    from run_infozip import appledouble_rsrc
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
    for d, _, fs in os.walk(out):
        for f in fs:
            b = open(os.path.join(d, f), "rb").read()
            if f.startswith("._"):          # a Mac OS X member: AppleDouble
                k, b = "rsrc", appledouble_rsrc(b) or b""
            else:
                k = "rsrc" if f.endswith(".rsrc") else "data"
            if b and k in got:
                got[k][h(b)] += 1
    return {k + "_agree": got[k] == want[k] for k in kinds} | {
        k: sum(want[k].values()) for k in kinds}


def main():
    p = argparse.ArgumentParser(description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("fixtures", nargs="*")
    p.add_argument("--json")
    args = p.parse_args()
    res = []
    for fx, (reader, argv, forks) in READERS.items():
        if args.fixtures and fx not in {os.path.basename(f) for f in args.fixtures}:
            continue
        man = json.load(open(os.path.join(FIXDIR, "manifests", fx + ".json")))
        out = os.path.join(ROOT, ".tmp", "readers", fx)
        rc, err = run(os.path.join(FIXDIR, fx), argv, out)
        g = grade(man, out, forks)
        ok = all(v for k, v in g.items() if k.endswith("_agree"))
        g.update(fixture=fx, reader=reader, forks=forks, rc=rc, agree=ok)
        print(f"{fx:32} {reader:36} {forks:5} rc {rc} {'AGREE' if ok else 'differ'}"
              f"{'  ' + err.splitlines()[-1][:80] if err and not ok else ''}")
        res.append(g)
        shutil.rmtree(out, ignore_errors=True)
    print("run_readers: %d/%d agree" % (sum(g["agree"] for g in res), len(res)))
    if args.json:
        json.dump(res, open(args.json, "w"), indent=1)
    return 0


if __name__ == "__main__":
    sys.exit(main())
