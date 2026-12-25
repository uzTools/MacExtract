#!/usr/bin/env python3
"""check_dist.py — what dist/ ships, read back and compared with itself.

    python3 tools/check_dist.py

dist/ is the one download this project offers, and tools/make_dist.sh
verifies it once, at the end of building it. After that nothing compared
the parts of it with each other, so a commit that touched one (a rebuilt
MacExtract.bin without the floppies, a regenerated .img without its .dsk,
an edited docs/floppy-read-me.txt) passed ci.sh with a dist/ that
disagreed with itself. ci.sh's own dist check compares MacExtract.bin with
the BUILD, and tools/check_helpers.py the helpers and MacExtract.sit with
the 800K floppy. This is what is left:

  1. the application on each of the three floppies (800K and 1440K HFS,
     read with hfsutils; 400K MFS, read with tools/vmac/mkmfs.py) is the
     one in MacExtract.bin: both forks byte for byte, type and creator,
     and the bundle bit;
  2. each floppy's "Read Me" is docs/floppy-read-me.txt as
     tools/mac_text.py makes it for that disk (forks and type, as
     make_dist.sh compares them), and passes mac_text.py's own --verify;
  3. each MacExtract-*.dsk is its .img as a Disk Copy 4.2 image
     (tools/mkdc42.py --check: header, checksum, and the raw disk).

Needs hfsutils (hmount, hcopy, humount) for the two HFS floppies; without
it those are reported and skipped, never passed, and the exit status is 1.
About 3 seconds on this machine.

What it cannot see: the helpers on the floppies and in the zip, and
MacExtract.sit (tools/check_helpers.py has them), the Finder's view of a
floppy (its desktop database, icon and window: check_helpers.py's
check_layout, and a Mac), and that MacExtract.bin is the CURRENT build
(ci.sh compares it with build/mac).
"""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
DIST = os.path.join(ROOT, "dist")


def be32(b, at):
    return int.from_bytes(b[at:at + 4], "big")


def forks(mb):
    """(data, resource, type+creator, flags) of a MacBinary."""
    dl, rl = be32(mb, 83), be32(mb, 87)
    data = mb[128:128 + dl]
    r0 = 128 + (dl + 127) // 128 * 128
    return data, mb[r0:r0 + rl], mb[65:73], (mb[73] << 8) | mb[101]


def run(cmd, env, **kw):
    return subprocess.run(cmd, capture_output=True, env=env, **kw)


def main():
    bad = []
    skipped = []
    tmp = tempfile.mkdtemp(dir=os.path.join(ROOT, ".tmp")
                           if os.path.isdir(os.path.join(ROOT, ".tmp")) else None)
    try:
        env = dict(os.environ, HOME=tmp)
        have_hfs = bool(shutil.which("hmount") and shutil.which("hcopy")
                        and shutil.which("humount"))
        want_app = open(os.path.join(DIST, "MacExtract.bin"), "rb").read()
        app = forks(want_app)
        reads = {}
        for k, how in (("800K", "hfs"), ("1440K", "hfs"), ("400K", "mfs")):
            img = os.path.join(DIST, "MacExtract-%s.img" % k)
            dsk = os.path.join(DIST, "MacExtract-%s.dsk" % k)
            got = {}
            if how == "hfs" and not have_hfs:
                skipped.append("%s: no hfsutils" % os.path.basename(img))
            elif how == "hfs":
                if run(["hmount", img], env).returncode:
                    bad.append("%s: hmount failed" % os.path.basename(img))
                else:
                    for name, key in (("MacExtract:MacExtract", "app"),
                                      ("MacExtract:Read Me", "readme")):
                        out = os.path.join(tmp, "%s-%s.bin" % (k, key))
                        r = run(["hcopy", "-m", name, out], env)
                        if r.returncode:
                            bad.append("%s: cannot read %r: %s" % (
                                os.path.basename(img), name,
                                r.stderr.decode("utf-8", "replace").strip()))
                        else:
                            got[key] = open(out, "rb").read()
                    run(["humount"], env)
            else:
                for name, key in (("MacExtract", "app"), ("Read Me", "readme")):
                    out = os.path.join(tmp, "%s-%s.bin" % (k, key))
                    r = run([sys.executable, os.path.join(HERE, "vmac",
                                                          "mkmfs.py"),
                             img, "--extract", name, out], env)
                    if r.returncode:
                        bad.append("%s: cannot read %r: %s" % (
                            os.path.basename(img), name,
                            r.stderr.decode("utf-8", "replace").strip()))
                    else:
                        got[key] = open(out, "rb").read()
            reads[k] = got

            # 1. the application
            if "app" in got:
                d, r, tc, fl = forks(got["app"])
                what = os.path.basename(img)
                if d != app[0]:
                    bad.append("%s: the data fork of MacExtract is not "
                               "MacExtract.bin's (%d B, not %d)"
                               % (what, len(d), len(app[0])))
                if r != app[1]:
                    bad.append("%s: the resource fork of MacExtract is not "
                               "MacExtract.bin's (%d B, not %d)"
                               % (what, len(r), len(app[1])))
                if tc != app[2]:
                    bad.append("%s: MacExtract is typed %r, MacExtract.bin "
                               "%r" % (what, tc, app[2]))
                if not fl & 0x2000:
                    bad.append("%s: MacExtract has no bundle bit" % what)

            # 2. the Read Me
            if "readme" in got:
                disk = "HFS" if how == "hfs" else "MFS"
                want = os.path.join(tmp, "want-%s.bin" % k)
                r = run([sys.executable, os.path.join(HERE, "mac_text.py"),
                         os.path.join(ROOT, "docs", "floppy-read-me.txt"),
                         "--markdown", "--disk", disk, "--name", "Read Me",
                         "-o", want], env)
                if r.returncode:
                    bad.append("mac_text.py could not render the Read Me: %s"
                               % r.stderr.decode("utf-8", "replace").strip())
                else:
                    w = open(want, "rb").read()
                    g = got["readme"]
                    # As make_dist.sh compares them: type, both lengths,
                    # the bytes after the header (dates differ).
                    if not (g[65:73] == b"ttrottxt" and g[83:91] == w[83:91]
                            and g[128:] == w[128:]):
                        bad.append("%s: its Read Me is not "
                                   "docs/floppy-read-me.txt as mac_text.py "
                                   "makes it for an %s disk"
                                   % (os.path.basename(img), disk))
                    p = run([sys.executable, os.path.join(HERE,
                                                          "mac_text.py"),
                             "--verify", os.path.join(tmp, "%s-readme.bin" % k)],
                            env)
                    if p.returncode:
                        bad.append("%s: its Read Me fails mac_text.py "
                                   "--verify: %s" % (
                                       os.path.basename(img),
                                       (p.stdout + p.stderr).decode(
                                           "utf-8", "replace").strip()))

            # 3. the Disk Copy image
            r = run([sys.executable, os.path.join(HERE, "mkdc42.py"),
                     "--check", dsk, img], env)
            if r.returncode:
                bad.append("%s is not %s as a Disk Copy 4.2 image: %s" % (
                    os.path.basename(dsk), os.path.basename(img),
                    (r.stdout + r.stderr).decode("utf-8", "replace").strip()))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    for s in skipped:
        print("check_dist: SKIPPED %s" % s)
    for b in bad:
        print("check_dist: FAIL %s" % b)
    if not bad and not skipped:
        print("check_dist: the application, the Read Me and the Disk Copy "
              "image of all three floppies agree with MacExtract.bin and "
              "docs/floppy-read-me.txt")
    return 1 if bad or skipped else 0


if __name__ == "__main__":
    sys.exit(main())
