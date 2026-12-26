#!/usr/bin/env python3
"""make_walk_seeds.py — seed the container-walk targets (fz_walk_*) from the corpus.

    tools/fuzz/make_walk_seeds.py [--out .tmp/fuzz/seeds/walk] [--per 2]
                                  [--max-size 65536] [--cli build/san/macextract]

An input to fz_walk_list / fz_walk_test is fz_common.h's six bytes and then
the WHOLE FILE (fz_walk.c), so the seeds are fixtures, not decoder streams:
for every format `macextract sniff` names, the --per smallest fixtures that
are at most --max-size bytes, each with long_name NULL and with the 64 KB
buffer. Envelopes (MacBinary, BinHex, AppleSingle...) hold the archives
most fixtures are, so the smallest envelopes are also unwrapped with
`macextract x` and the archives inside seeded under their own format.

With --merge build/fuzz/fz_walk_test it takes EVERY fixture up to --max-size
(and every archive inside an envelope) instead of --per a format, and has
libFuzzer's -merge=1 keep those that reach something the smaller ones did
not. Give it an --out of its own (.tmp/fuzz/seeds/walk_wide, which run.py
starts from as well when it exists) and --max-size 65536: large seeds make
every mutation of them slow.

WHAT IT CANNOT SEE: a format no fixture carries (no seed, the target starts
from the six header bytes and the sniffer's magic), and a format whose only
fixtures are larger than --max-size (libFuzzer is run with -max_len 262144).
It seeds by what `sniff` says, so a fixture sniffed wrongly is a seed of
the wrong format, which costs nothing.
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
ENVELOPES = ("MacBinary", "BinHex", "AppleSingle", "AppleDouble", "yEnc",
             "uuencode", "MIME", "btoa")


def sniff(cli, path):
    r = subprocess.run([cli, "sniff", path], capture_output=True, text=True,
                       timeout=60)
    return r.stdout.strip().split("\n")[0].strip() if r.returncode == 0 else ""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(REPO, ".tmp", "fuzz",
                                                  "seeds", "walk"))
    ap.add_argument("--fixtures", default=os.path.join(REPO, "fixtures"))
    ap.add_argument("--cli", default=os.path.join(REPO, "build", "san",
                                                  "macextract"))
    ap.add_argument("--per", type=int, default=2)
    ap.add_argument("--max-size", type=int, default=262144)
    ap.add_argument("--merge", metavar="FZ_WALK_TEST")
    a = ap.parse_args()
    per_env = 12
    if a.merge:
        a.per = per_env = 1 << 30

    os.makedirs(os.path.join(REPO, ".tmp"), exist_ok=True)
    files = []
    for n in sorted(os.listdir(a.fixtures)):
        p = os.path.join(a.fixtures, n)
        if os.path.isfile(p) and 0 < os.path.getsize(p) <= a.max_size:
            files.append((os.path.getsize(p), p))
    files.sort()

    by = {}        # format -> [(size, bytes)]
    def add(fmt, data):
        if fmt and len(data) <= a.max_size:
            by.setdefault(fmt, {})[hashlib.sha1(data).hexdigest()] = data

    env_seen = {}
    for size, p in files:
        fmt = sniff(a.cli, p)
        if not fmt:
            continue
        have = len(by.get(fmt, {}))
        if fmt.startswith(ENVELOPES) and env_seen.get(fmt, 0) < per_env:
            # unwrap: the archives inside are the better seeds
            env_seen[fmt] = env_seen.get(fmt, 0) + 1
            d = tempfile.mkdtemp(prefix="walkseed", dir=os.path.join(
                REPO, ".tmp"))
            try:
                subprocess.run([a.cli, "x", "-o", d, p],
                               stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, timeout=120)
                for dp, _, fs in os.walk(d):
                    for f in fs:
                        q = os.path.join(dp, f)
                        if 0 < os.path.getsize(q) <= a.max_size:
                            inner = sniff(a.cli, q)
                            if inner and not inner.startswith(ENVELOPES):
                                add(inner, open(q, "rb").read())
            finally:
                shutil.rmtree(d, ignore_errors=True)
        if have < a.per:
            add(fmt, open(p, "rb").read())

    shutil.rmtree(a.out, ignore_errors=True)
    os.makedirs(a.out)
    out = a.out
    if a.merge:
        out = a.out.rstrip("/") + ".all"
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
    total = 0
    for fmt, seeds in sorted(by.items()):
        keep = sorted(seeds.values(), key=len)[:a.per]
        for b in keep:
            for param in (0, 1):
                s = bytes([0, 0, 0, 0, param, 0]) + b
                h = hashlib.sha1(s).hexdigest()
                open(os.path.join(out, h), "wb").write(s)
                total += 1
        print("make_walk_seeds: %-22s %d kept" % (fmt, len(keep)))
    if a.merge:
        r = subprocess.run([a.merge, "-merge=1", "-timeout=120",
                            "-rss_limit_mb=2560", "-max_len=262144",
                            a.out, out],
                           stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                           text=True, errors="replace")
        if r.returncode != 0:
            raise SystemExit("make_walk_seeds: the merge failed:\n"
                             + r.stderr[-2000:])
        shutil.rmtree(out)
        print("make_walk_seeds: %d merged to %d" % (total,
                                                    len(os.listdir(a.out))))
        total = len(os.listdir(a.out))
    print("make_walk_seeds: %d seeds in %s" % (total, a.out))


if __name__ == "__main__":
    main()
