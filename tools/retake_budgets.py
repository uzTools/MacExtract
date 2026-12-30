#!/usr/bin/env python3
"""retake_budgets.py — re-take every size this tree asserts about its builds.

A change that moves the application's resident code, its A5 world or an
overlay image moves a dozen figures at once: the ratchets tools/build_mac.sh
holds the build to, what tools/run_tiers.py computes every budget
from, what tools/check_app_size.py watches, and every grant in FORMATS.md's
*What each format is granted*. They used to be moved by hand, in four files,
a paragraph of history each; adding or removing a format meant all of them.

This builds the application (or reads the build already there), measures it,
and rewrites:

  * tools/budgets.txt, the MEASURED figures only — the machine's
    (TIERS_MACHINE_*, OVL_RESIDUE) are the emulator's to re-take;
  * FORMATS.md: every `<!-- grant: ... -->` figure and the bundle's
    images-and-index sentence.

It prints what moved, for the commit message, which must say what the bytes
bought: running this IS the acknowledgement the ratchets exist to force.
Then run tools/run_tiers.py --check, which says whether a tier's tally moved.

    tools/retake_budgets.py             # build, then re-take
    tools/retake_budgets.py --no-build  # re-take from build/mac as it is
    tools/retake_budgets.py --dry-run   # say what would move, write nothing

WHAT IT CANNOT SEE: a tier's budget on the machine. TIERS is derived from
TIERS_MACHINE less the application's CODE and A5, as it has been since 2026-10-09 between
re-takes; when a change moves resident bytes OUTSIDE the CODE + A5 unit
(resource map entries, the jump table), only the emulator measures it
(tools/vmac/README.md, the budget probe).
"""

import argparse
import glob
import importlib
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import budgets  # noqa: E402

BUILD = "build/mac"
TOOLCHAIN = os.environ.get("RETRO68", "/opt/Retro68-build/toolchain")


def die(msg):
    raise SystemExit("retake_budgets: " + msg)


def build():
    e = dict(os.environ, UNC_MAC_BUILD_DIR=BUILD,
             # no ceiling: this is the step that re-takes them
             UNC_MAC_MAX_CODE="999999999", UNC_MAC_MAX_A5="999999999")
    r = subprocess.run(["sh", "tools/build_mac.sh"], cwd=ROOT, env=e,
                       capture_output=True, text=True)
    if r.returncode:
        sys.stderr.write(r.stdout[-3000:] + r.stderr[-3000:])
        die("the build failed")


def code_a5(builddir):
    """CODE and A5 the way tools/build_mac.sh reads them: `size`'s text less
    the stripped MacsBug names, and data + bss."""
    size = os.path.join(TOOLCHAIN, "bin", "m68k-apple-macos-size")
    gdb = os.path.join(ROOT, builddir, "MacExtract.code.bin.gdb")
    if not os.access(size, os.X_OK):
        die("no %s (Retro68)" % size)
    if not os.path.exists(gdb):
        die("no %s — build it, or drop --no-build" % gdb)
    row = subprocess.run([size, gdb], capture_output=True,
                         text=True).stdout.splitlines()[1].split()
    names = 0
    for line in subprocess.run([size, "-A", gdb], capture_output=True,
                               text=True).stdout.splitlines():
        c = line.split()
        if c and c[0] == ".strippedmacsbugnames":
            names = int(c[1])
    return int(row[0]) - names, int(row[1]) + int(row[2])


def measure():
    code, a5 = code_a5(BUILD)
    ship = os.path.join(ROOT, BUILD)
    images = {}
    for p in sorted(glob.glob(os.path.join(ship, "ovl_*.bin"))):
        n = os.path.basename(p)[len("ovl_"):-len(".bin")]
        if n.startswith("bundle") or n.split(".")[0] == "first":
            continue        # neither is an image (tools/overlay/mkbundle.py)
        images[n.upper()] = os.path.getsize(p)
    new = {
        "UNC_MAC_CODE": code,
        "UNC_MAC_A5": a5,
        "BUNDLE": os.path.getsize(os.path.join(ship, "ovl_bundle.bin")),
        "APP_CODE_FILE": os.path.getsize(os.path.join(ship,
                                                      "MacExtract.code.bin")),
        "APP_BUNDLE_FILE": os.path.getsize(os.path.join(ship,
                                                        "ovl_bundle.bin")),
    }
    for n, v in images.items():
        new["IMAGE_" + n] = v
    return new


def rewrite_budgets(new, dry):
    """budgets.txt with the measured figures replaced in place; an image the
    build no longer has is removed, a new one added after the last."""
    text = open(budgets.PATH, encoding="utf-8").read().split("\n")
    out, seen, last_image = [], set(), None
    for line in text:
        m = budgets.ROW.match(line)
        if m:
            k = m.group(1)
            if k.startswith("IMAGE_") and k not in new:
                continue                          # an image that left
            if k in new:
                line = re.sub(r"=-?\d+", "=%d" % new[k], line, count=1)
                seen.add(k)
            if k.startswith("IMAGE_"):
                last_image = len(out)
        out.append(line)
    added = [k for k in new if k not in seen]
    for k in added:
        if not k.startswith("IMAGE_") or last_image is None:
            die("%s is measured and tools/budgets.txt has no line for it" % k)
        last_image += 1
        out.insert(last_image, "%s=%d" % (k, new[k]))
    if not dry:
        open(budgets.PATH, "w", encoding="utf-8").write("\n".join(out))


WORDS = ("zero one two three four five six seven eight nine ten eleven "
         "twelve thirteen fourteen fifteen sixteen seventeen eighteen "
         "nineteen twenty").split()


def rewrite_formats(dry):
    """FORMATS.md's figures from the budgets just written."""
    import run_tiers
    importlib.reload(budgets)
    run_tiers = importlib.reload(run_tiers)
    path = os.path.join(ROOT, "FORMATS.md")
    text = open(path, encoding="utf-8").read()
    moved = []

    def grant_sub(m):
        tier, names, bold, num = m.groups()
        ids = [] if names.split() == ["bundle"] else \
            ["OVL_ID_" + n.upper() for n in names.split()]
        gone = [i for i in ids if i not in run_tiers.IMAGES]
        if gone or tier not in run_tiers.TIERS:
            die("FORMATS.md grants a figure at %s for {%s}, which this build "
                "cannot price: correct that sentence (nothing was written)"
                % (tier, names))
        new = run_tiers.TIERS[tier][0] - run_tiers.held(ids)
        old = int(num.replace(",", ""))
        if new != old:
            moved.append("grant at %s {%s}: %d -> %d" % (tier, names, old,
                                                         new))
        return "<!-- grant: %s %s -->%s%s B" % (tier, names, bold,
                                                "{:,}".format(new))

    text = re.sub(r"<!-- grant: ([A-Za-z0-9-]+) ([a-z0-9 ]+) -->(\**)(-?[\d,]+) B",
                  grant_sub, text)
    fig = "{:,}".format
    imgs = run_tiers.IMAGES
    total = sum(imgs.values())
    text, n = re.subn(
        r"The bundle is \*\*[\d,]+ B\*\* — the \w+ images sum to [\d,]+ B, "
        r"so\npacking saves \*\*[\d,]+ B\*\*",
        "The bundle is **%s B** — the %s images sum to %s B, so\npacking "
        "saves **%s B**" % (fig(run_tiers.BUNDLE),
                           WORDS[len(imgs)] if len(imgs) < len(WORDS)
                           else str(len(imgs)), fig(total),
                           fig(total - run_tiers.BUNDLE)), text, count=1)
    if not n:
        die("FORMATS.md has no bundle/images/packing sentence")
    if not dry:
        open(path, "w", encoding="utf-8").write(text)
    return moved


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--no-build", action="store_true")
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--from", dest="dir", metavar="DIR",
                    help="read the build in DIR instead of build/mac "
                         "(implies --no-build)")
    a = ap.parse_args()
    global BUILD
    if a.dir:
        a.no_build = True
        BUILD = a.dir
    if not a.no_build:
        print("retake_budgets: building %s" % BUILD)
        build()
    old = budgets.load()
    old_text = open(budgets.PATH, encoding="utf-8").read()
    new = measure()
    rewrite_budgets(new, a.dry_run)
    lines = []
    for k in sorted(set(old) | set(new)):
        if k in new and old.get(k) != new[k]:
            lines.append("%s: %s -> %d (%+d)" % (
                k, old.get(k, "none"), new[k], new[k] - old.get(k, 0)))
        elif k.startswith("IMAGE_") and k not in new:
            lines.append("%s: %d -> gone" % (k, old[k]))
    if a.dry_run:
        for line in lines:
            print("  " + line)
        print("retake_budgets: --dry-run, nothing written")
        return 0
    try:
        moved = rewrite_formats(False)
    except SystemExit:
        # FORMATS.md is written last and only whole; put budgets.txt back so
        # that a failed retake leaves both files as they were.
        open(budgets.PATH, "w", encoding="utf-8").write(old_text)
        raise
    if not lines and not moved:
        print("retake_budgets: every figure agrees with the builds")
        return 0
    if lines:
        print("retake_budgets: tools/budgets.txt")
    for line in lines:
        print("  " + line)
    if moved:
        print("retake_budgets: FORMATS.md, *What each format is granted*")
        for line in moved:
            print("  " + line)
    print("retake_budgets: now tools/run_tiers.py --check, and say in the "
          "commit what the bytes bought")
    return 0


if __name__ == "__main__":
    sys.exit(main())
