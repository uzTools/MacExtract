#!/usr/bin/env python3
"""run_least.py — the least memory each archive extracts in, held to a table.

    tools/run_least.py              # every row of tests/least_memory.tsv
    tools/run_least.py --retake     # bisect every row again, rewrite the table
    tools/run_least.py --retake synth-foo.sit    # one row, or a new one

run_tiers.py says what a Macintosh refuses, and an archive with 100 KB to
spare there can lose 99 of them unseen. This holds each archive to its own
figure: it must extract with SLACK bytes more than the table says and must not
with SLACK + 1 less, so a decoder that asks for more fails here at once, and
one that asks for less says so and has its row re-taken
(tools/run_least.py --retake, and what moved goes in the commit).

The figure is the CLI's `--budget`: the engine's live allocations, no
Macintosh, no application, no image. The rows are the Mac sample and the
hungriest archive of each format in the corpus, less two that take 20 to 45 s
at their least and run the same Arsenic fallback as two that are here
(DECISIONS.md 2026-12-29, *each archive held to its own least memory*).

What it CANNOT see: growth of up to SLACK bytes, which does not accumulate
because the row does not move; memory asked for above the least, where an
engine that falls back to a smaller table still falls back; a decoder no row
reaches; and a 68000's struct sizes, tens of bytes from these.

SPDX-License-Identifier: 0BSD
"""
import argparse
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import cliexit  # noqa: E402

REPO = os.path.dirname(HERE)
TABLE = os.path.join(REPO, "tests", "least_memory.tsv")
SHORT = r"at least \d+ bytes more memory|out of memory"
SLACK = 256
TOP = 1 << 24


def load():
    rows = {}
    for line in open(TABLE, encoding="utf-8"):
        line = line.rstrip("\n")
        if line and not line.startswith("#"):
            size, name = line.split("\t")
            rows[name] = int(size)
    return rows


def fits(binary, name, budget):
    """True if it extracts in `budget`, False if refused for memory; any
    other end is a failure of the suite."""
    r = subprocess.run([binary, "t", "--budget", str(budget),
                        os.path.join(REPO, "fixtures", name)],
                       capture_output=True)
    why = cliexit.crash(r)
    if why is None and r.returncode == 0:
        return True
    why = why or cliexit.refusal(r, SHORT)
    if why:
        raise SystemExit("run_least: %s at %d B: %s" % (name, budget, why))
    return False


def grade(binary, name, least):
    """None, or what is wrong with the row."""
    if not fits(binary, name, least + SLACK):
        return "needs MORE than %d B (the table's %d and %d)" % (
            least + SLACK, least, SLACK)
    if least > SLACK + 1 and fits(binary, name, least - SLACK - 1):
        return "needs less than the table's %d B" % least
    return None


def bisect(binary, name):
    lo, hi = 1, TOP
    if not fits(binary, name, hi):
        raise SystemExit("run_least: %s does not extract in %d B" % (name, hi))
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if fits(binary, name, mid):
            hi = mid
        else:
            lo = mid
    return hi


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--macextract",
                    default=os.path.join(REPO, "build", "rel", "macextract"))
    ap.add_argument("--retake", nargs="*", metavar="FIXTURE")
    a = ap.parse_args()
    if not os.path.exists(a.macextract):
        raise SystemExit("run_least: no %s — build it first" % a.macextract)
    rows = load()
    pool = ThreadPoolExecutor(os.cpu_count() or 1)

    if a.retake is not None:
        names = a.retake or sorted(rows)
        got = dict(zip(names, pool.map(lambda n: bisect(a.macextract, n),
                                       names)))
        head = [x for x in open(TABLE, encoding="utf-8") if x.startswith("#")]
        for n in names:
            if got[n] != rows.get(n):
                print("  %s: %s -> %d" % (n, rows.get(n, "none"), got[n]))
        rows.update(got)
        with open(TABLE, "w", encoding="utf-8") as f:
            f.writelines(head)
            f.writelines("%d\t%s\n" % (rows[n], n) for n in sorted(rows))
        print("run_least: %d row(s) re-taken" % len(names))
        return 0

    here = [n for n in sorted(rows)
            if os.path.exists(os.path.join(REPO, "fixtures", n))]
    if not here:
        print("run_least: no fixtures — skipped")
        return 0
    if len(here) != len(rows):
        raise SystemExit("run_least: missing fixture(s): %s"
                         % ", ".join(sorted(set(rows) - set(here))))
    # Can it fail? One row bent each way must be reported.
    probe = min(here, key=lambda n: (abs(rows[n] - 40000), n))
    if "MORE" not in (grade(a.macextract, probe,
                            rows[probe] - 3 * SLACK) or "") or \
       "less" not in (grade(a.macextract, probe,
                            rows[probe] + 3 * SLACK) or ""):
        raise SystemExit("run_least: a bent row passed (%s): this checks "
                         "nothing" % probe)
    bad = 0
    for n, why in zip(here, pool.map(
            lambda n: grade(a.macextract, n, rows[n]), here)):
        if why:
            bad += 1
            print("run_least: %s %s" % (n, why))
    print("run_least: %d of %d archives extract in the memory the table says, "
          "within %d B" % (len(here) - bad, len(here), SLACK))
    if bad:
        print("run_least: if it is deliberate, tools/run_least.py --retake, "
              "and say in the commit what moved")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
