#!/usr/bin/env python3
"""capture_seeds.py — walk seeds from every archive the test harnesses make.

    tools/fuzz/capture_seeds.py --cli build/rel/macextract \\
        --merge build/fuzz/fz_walk_test [--out .tmp/fuzz/seeds/walk_made]

The harnesses build archives no fixture is (each cipher with its password,
SpaceSaver, the Optimizers, damaged members) and delete them. This runs them
with a stand-in for macextract that keeps a copy of each input of at most
64 KB, with the password it was given, and of the set of files it is one part
of (.tmp/fuzz/seeds/walk_set, for fz_walk_set), then runs the real one; the
copies
become fz_walk.c inputs, and libFuzzer's -merge=1 keeps those that reach
something the smaller ones did not. About six minutes.

WHAT IT CANNOT SEE: a harness that looks for other programs beside the CLI it
is given, or outruns --timeout, contributes what it opened before that, so a
harness's own verdict here means nothing; a set over 200,000 bytes or sixteen
files, or whose parts' names differ in more than their numbers; and an 'MKey' block or SpaceSaver's preset is never recorded, so those
param bits are set by adding a copy with each to the seeds that could use it.
"""
import argparse
import glob
import hashlib
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
TMP = os.path.join(REPO, ".tmp", "fuzz")
# run_tome.py and run_ziplarge.py: minutes each, on files over 64 KB
SLOW = ("run_tome.py", "run_ziplarge.py")
SUITES = ["tools/run_%s.py" % n for n in (
    "crypt", "segments", "names", "multihqx", "depth", "shortread", "peek")]
# param (fz_walk.c): bit 1 password, bit 2 MKey, bit 3 the preset
SHIM = r"""#!%(py)s -I
import hashlib, os, re, sys
def family(f):
    # the files beside `f` whose names differ from its own in digits alone,
    # or a zip's parts, in part order; and `f`'s place in them
    d, n = os.path.split(os.path.abspath(f))
    key = lambda x: re.sub(r"\d+", "#", re.sub(r"\.(zip|z\d+)$", ".z#", x.lower()))
    num = lambda x: (x.lower().endswith(".zip"),
                     [int(v) for v in re.findall(r"\d+", x)], x)
    fam = sorted((x for x in os.listdir(d) if key(x) == key(n)
                  and os.path.isfile(os.path.join(d, x))), key=num)
    return [os.path.join(d, x) for x in fam], fam.index(n)
def keep(where, b):
    open(os.path.join(where, hashlib.sha1(b).hexdigest()), "wb").write(b)
a, pw, skip, files = sys.argv[1:], None, False, []
for i, x in enumerate(a):
    if skip:
        skip = False
    elif x == "-p" and i + 1 < len(a):
        pw, skip = os.fsencode(a[i + 1]), True
    elif x in ("-o", "--forks", "--budget", "--only"):
        skip = True
    elif i and not x.startswith("-") and os.path.isfile(x):
        files.append(x)
for f in files:
    try:
        fam, at = family(f)
        if 1 < len(fam) <= 16 and \
                sum(os.path.getsize(x) for x in fam) <= 200000:
            ds = [open(x, "rb").read() for x in fam]
            use = pw is not None and len(pw) <= 64
            body = (bytes([len(pw)]) + pw if use else b"") + \
                bytes([len(ds) - 1, at]) + \
                b"".join(len(d).to_bytes(3, "big") for d in ds) + b"".join(ds)
            for bits in (0, 16, 32, 4 if re.search(r"\.\d+$", f) else 1,
                         8 if re.search(r"\.\d+$", f) else 17):
                keep(%(sets)r, bytes([0, 0, 0, 0, bits | (2 if use else 0), 0])
                     + body)
    except (OSError, TypeError, ValueError):
        pass
    try:
        if not 0 < os.path.getsize(f) <= 65536:
            continue
        d = open(f, "rb").read()
        use = pw is not None and len(pw) <= 64
        b = bytes([0, 0, 0, 0, 2 if use else 0, 0])
        b += (bytes([len(pw)]) + pw if use else b"") + d
        keep(%(cap)r, b)
    except OSError:
        pass
os.execv(%(cli)r, [%(cli)r] + a)
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--cli", required=True)
    ap.add_argument("--merge", metavar="FZ_WALK_TEST", required=True)
    ap.add_argument("--out", default=os.path.join(TMP, "seeds", "walk_made"))
    ap.add_argument("--timeout", type=int, default=90)
    a = ap.parse_args()

    cap = os.path.join(TMP, "cap")
    sets = os.path.join(TMP, "cap-sets")
    setout = os.path.join(os.path.dirname(a.out.rstrip("/")), "walk_set")
    shimdir = os.path.join(TMP, "shim")
    for d in (cap, sets, shimdir, a.out, setout):
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
    shim = os.path.join(shimdir, "macextract")
    cli = os.path.abspath(a.cli)
    with open(shim, "w") as f:
        f.write(SHIM % {"py": sys.executable, "cap": cap, "sets": sets,
                        "cli": cli})
    os.chmod(shim, 0o755)
    for probe in ("tick_probe", "walk_probe"):
        q = os.path.join(os.path.dirname(cli), probe)
        if os.path.exists(q):
            os.symlink(q, os.path.join(shimdir, probe))

    hs = SUITES + sorted(
        os.path.relpath(h, REPO) for h in
        glob.glob(os.path.join(REPO, "tests", "harness", "run_*.py"))
        if os.path.basename(h) not in SLOW)
    for h in hs:
        before = len(os.listdir(cap))
        try:
            subprocess.run([sys.executable, h, "--macextract", shim], cwd=REPO,
                           stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL, timeout=a.timeout)
        except subprocess.TimeoutExpired:
            pass
        print("capture_seeds: %5d from %s" % (len(os.listdir(cap)) - before,
                                              h), flush=True)
    if len(os.listdir(cap)) < 500:
        raise SystemExit("capture_seeds: %d inputs caught: the harnesses no "
                         "longer take --macextract as this expects"
                         % len(os.listdir(cap)))

    for n in os.listdir(cap):
        b = open(os.path.join(cap, n), "rb").read()
        body = b[7 + b[6]:] if b[4] & 2 else b[6:]
        more = None
        if body[:8] == b"SIT!DFD3" or body[10:14] == b"rLau" and \
                body[:4] != b"SIT!":
            more = bytes(b[:4]) + bytes([b[4] | 8]) + b[5:]
        elif body[:4] == b"SIT!" and b[4] & 2:
            k = 7 + b[6]
            more = b[:4] + bytes([b[4] | 4]) + b[5:k] + bytes(8) + b[k:]
        if more:
            open(os.path.join(cap, hashlib.sha1(more).hexdigest()),
                 "wb").write(more)
    merge(a.merge, cap, a.out)
    merge(os.path.join(os.path.dirname(a.merge), "fz_walk_set"), sets, setout)


def merge(fuzzer, cap, out):
    total = len(os.listdir(cap))
    r = subprocess.run([fuzzer, "-merge=1", "-timeout=120",
                        "-rss_limit_mb=2560", "-max_len=262144", out, cap],
                       stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                       text=True, errors="replace")
    if r.returncode != 0:
        raise SystemExit("capture_seeds: the merge failed:\n"
                         + r.stderr[-2000:])
    print("capture_seeds: %d inputs merged to %d in %s"
          % (total, len(os.listdir(out)), out))


if __name__ == "__main__":
    main()
