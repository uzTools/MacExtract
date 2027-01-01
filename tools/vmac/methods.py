#!/usr/bin/env python3
"""methods.py -- run tools/vmac/methods.txt through the interactive application.

One row, one `interactive.py` phase on a Mini vMac, graded by that phase's own
read-back (for `dest`: every fork of every file on the chosen volume against
the Linux CLI's).  Rows whose mode starts `nodrive:` or is `nofixture` are
listed in the results, never run.  A failing row is re-run once, alone.

    tools/vmac/methods.py [--emu mv-4M] [--only ID,ID] [--from ID] [--to ID]

Results go to .tmp/methods-results.tsv (append) and logs to .tmp/methods-logs/.
What it CANNOT see is TESTING.md's: the read-back is interactive.py's.
"""
import argparse, os, subprocess, sys, time

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PHASE = {
    "dest": ["--dest"],
    "password-sit": ["--password", "--password-kind", "sit"],
    "password-zip": ["--password", "--password-kind", "zip"],
    "password-cpt": ["--password", "--password-kind", "cpt"],
    "privatefile": ["--privatefile"],
    "named-zip": ["--named", "zip"],
    "named-split": ["--named", "split"],
    "segments": ["--segments"],
    "abk": ["--abk"],
}
EMU = {"abk": "mv-1M-1d"}


def rows():
    for line in open(os.path.join(REPO, "tools/vmac/methods.txt")):
        if line.startswith("#") or not line.strip():
            continue
        f = line.rstrip("\n").split("\t")
        yield f[0], f[1], f[2], f[3]


def phase(mode):
    """A mode's arguments. `dest-as:NAME` is `dest` with the archive staged as
    NAME: staged as archive.sit, a tar in an envelope leaves a file `archive`
    where its folder `archive` goes, which its own name does not.
    `dest-big:NAME` is that onto a 10 MB disk, for what 800 KB cannot hold."""
    if mode.startswith("dest-as:"):
        return PHASE["dest"] + ["--stage-name", mode[8:]]
    if mode.startswith("dest-big:"):
        import run as vmacrun
        disk = os.path.join(REPO, ".tmp", "methods-big.dsk")
        vmacrun.make_floppy(disk, "Dest", size_kb=10240)
        return PHASE["dest"] + ["--stage-name", mode[9:], "--dest-from", disk]
    return PHASE[mode]


def run(rid, mode, fx, emu, tag):
    p = fx if os.path.isabs(fx) else os.path.join(REPO, "fixtures", fx)
    if fx == "-":
        p = os.path.join(REPO, "fixtures", "derived-Downer.sit")
    logd = os.path.join(REPO, ".tmp", "methods-logs")
    os.makedirs(logd, exist_ok=True)
    log = os.path.join(logd, f"{rid}{tag}.log")
    cmd = [sys.executable, "-u", os.path.join(REPO, "tools/vmac/interactive.py"),
           p, "--emu", EMU.get(mode, emu), "--app",
           os.path.join(REPO, "dist/MacExtract.bin"),
           "-o", os.path.join(REPO, ".tmp", "methods-shots", rid)] + phase(mode)
    env = dict(os.environ)  # HOME stays real: the emulator cache is under it; interactive.py gives hfsutils its own HOME
    t = time.time()
    with open(log, "w") as lf:
        rc = subprocess.run(cmd, stdout=lf, stderr=subprocess.STDOUT, env=env,
                            cwd=REPO, timeout=6000).returncode
    return rc, int(time.time() - t), log


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--emu", default="mv-4M")
    ap.add_argument("--only")
    ap.add_argument("--from", dest="frm")
    ap.add_argument("--to")
    a = ap.parse_args()
    os.makedirs(os.path.join(REPO, ".tmp", "hfshome"), exist_ok=True)
    out = open(os.path.join(REPO, ".tmp", "methods-results.tsv"), "a")
    only = set(a.only.split(",")) if a.only else None
    on = a.frm is None
    for rid, mode, fx, covers in rows():
        if rid == a.frm:
            on = True
        if on and (only is None or rid in only):
            if mode == "nofixture" or mode.startswith("nodrive:"):
                res = "no fixture" if mode == "nofixture" else "not driven"
                out.write(f"{rid}\t{res}\t{mode}\t{fx}\n"); out.flush()
            else:
                rc, s, log = run(rid, mode, fx, a.emu, "")
                res = "pass" if rc == 0 else "FAIL"
                if rc:
                    rc2, s2, log = run(rid, mode, fx, a.emu, "-rerun")
                    res = "pass-on-rerun" if rc2 == 0 else "FAIL"
                print(rid, res, s, flush=True)
                out.write(f"{rid}\t{res}\t{mode}\t{fx}\t{s}s\t{log}\n"); out.flush()
        if rid == a.to:
            break


main()
