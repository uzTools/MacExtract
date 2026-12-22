#!/usr/bin/env python3
"""golden_uses.py — the plan's golden table, held to the table's own relation.

tests/ovlbox/plan_golden.txt is dumped from the plan it grades
(ovlbox_golden dump), so it can say only what the plan says. What it must
also say, whatever the plan is, is the one rule of src/unc_images.h's
UNC_IMAGE_USES: an archive keeps the shared images (the VECTOR rows: the
CRCs and the codecs) its kept images call, each once, and no other. This
reads that relation through tools/unc_images.py, which does not share a line
with the C that made the table, and checks every line that lists images:

  * a plan line (`NAME ... => n | hh hh ii ii ...`): the shared images
    listed are exactly those the non-shared ones listed use, once each;
  * a `layer2` line (the layer release over a plan's own keeps): the images
    left, counts and all, hold the same.

    golden_uses.py FILE [--selftest]

--selftest takes a shared image out of one line in each family, adds an
unused one to another, and duplicates a third, and requires every one to be
refused: a check that passes everything has not checked.

WHAT IT CANNOT SEE: which non-shared images a plan keeps (that is the table's
own content, which a reviewer reads); only that the shared ones follow.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import unc_images  # noqa: E402

BASE = 128                                    # OVL_ID_CRYPT
IDS = unc_images.images()
SHARED = unc_images.shared()
FIRST = IDS[SHARED[0]]
LAST = IDS[SHARED[-1]]
USES = unc_images.uses()
NAME = {i: n for n, i in IDS.items()}
PLAN = re.compile(r"^(?P<what>.*) => (?P<n>\d+)(?: \| (?P<hex>[0-9a-f ]+))?$")
LAYER2 = re.compile(r"^layer2 (?P<what>.*) =>(?P<left>(?: \d+:\d+)*)$")


def shared(i):
    """Whether id `i` is a shared image: the VECTOR ids are consecutive
    (tools/overlay/images.py) and no other image's is among them, but an
    image may follow them (LZ4, ABK and TOME, 2026-12-22)."""
    return FIRST <= i <= LAST


def wanted(ids):
    """The shared images the images in `ids` (numbers) use."""
    out = set()
    for i in ids:
        if not shared(i):
            out |= {IDS[s] for s in USES.get(NAME[i], [])}
    return out


def problems(lines):
    out, seen = [], 0
    for no, line in enumerate(lines, 1):
        m = LAYER2.match(line)
        if m:
            left = [tuple(map(int, x.split(":"))) for x in m.group("left").split()]
            ids = [i for i, _c in left]
            have = {i for i in ids if shared(i)}
            if have != wanted(ids):
                out.append("line %d: %s keeps %s, its images use %s"
                           % (no, m.group("what"),
                              sorted(NAME[i] for i in have),
                              sorted(NAME[i] for i in wanted(ids))))
            seen += 1
            continue
        m = PLAN.match(line)
        if not m or not m.group("hex"):
            continue
        b = [int(x, 16) for x in m.group("hex").split()]
        if len(b) != int(m.group("n")) + 2:
            out.append("line %d: %d bytes for a count of %s"
                       % (no, len(b), m.group("n")))
            continue
        ids = [BASE + x for x in b[2:]]
        have = [i for i in ids if shared(i)]
        if sorted(have) != have or len(set(have)) != len(have):
            out.append("line %d: %s lists a shared image twice or out of "
                       "order" % (no, m.group("what")))
        if set(have) != wanted(ids):
            out.append("line %d: %s keeps %s, its images use %s"
                       % (no, m.group("what"),
                          sorted(NAME[i] for i in have),
                          sorted(NAME[i] for i in wanted(ids))))
        seen += 1
    if seen < 1000:
        out.append("%d lines read — this check has stopped checking" % seen)
    return out


def selftest(lines):
    def first(pred):
        return next(i for i, l in enumerate(lines) if pred(l))
    cuts = []
    # a shared image out of a plan line
    i = first(lambda l: PLAN.match(l) and (PLAN.match(l).group("hex") or "")
              .split()[-1:] == ["%02x" % (FIRST - BASE)])
    m = PLAN.match(lines[i])
    hx = m.group("hex").split()
    cuts.append((i, "%s => %d | %s" % (m.group("what"), int(m.group("n")) - 1,
                                        " ".join(hx[:-1]))))
    # an unused one added
    i = first(lambda l: PLAN.match(l) and PLAN.match(l).group("hex") and
              l.startswith("TAR plain"))
    m = PLAN.match(lines[i])
    cuts.append((i, "%s => %d | %s %02x" % (m.group("what"),
                                            int(m.group("n")) + 1,
                                            m.group("hex"), FIRST - BASE)))
    # one listed twice
    i = first(lambda l: PLAN.match(l) and (PLAN.match(l).group("hex") or "")
              .split()[-1:] == ["%02x" % (FIRST - BASE)])
    m = PLAN.match(lines[i])
    cuts.append((i, "%s => %d | %s %02x" % (m.group("what"),
                                            int(m.group("n")) + 1,
                                            m.group("hex"), FIRST - BASE)))
    # a layer2 line with a shared image gone, and one with another added
    i = first(lambda l: LAYER2.match(l) and " %d:" % FIRST in l)
    cuts.append((i, re.sub(r" %d:\d+" % FIRST, "", lines[i])))
    i = first(lambda l: LAYER2.match(l) and " %d:" % FIRST not in l)
    cuts.append((i, lines[i] + " %d:1" % FIRST))
    for i, new in cuts:
        bent = list(lines)
        bent[i] = new
        if not problems(bent):
            print("golden_uses: SELFTEST FAILED — line %d, %r, was not caught"
                  % (i + 1, new[:80]))
            return 1
    print("golden_uses: selftest — %d bent lines, each caught" % len(cuts))
    return 0


def main():
    if len(sys.argv) < 2:
        print(__doc__.strip().split("\n")[0], file=sys.stderr)
        return 2
    lines = pathlib.Path(sys.argv[1]).read_text().splitlines()
    bad = problems(lines)
    for b in bad[:20]:
        print("golden_uses: " + b)
    if bad:
        return 1
    if "--selftest" in sys.argv[2:] and selftest(lines):
        return 1
    print("golden_uses: every plan and layer line keeps the shared images "
          "its images use, and no others (%d lines)" % len(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
