#!/usr/bin/env python3
"""parer.py — make pared files and a library with The Parer 1.5, and have it
read back the files tools/synth_parer.py wrote.

    parer.py --setup      build the floppy (System 1.1, the application, subjects)
    parer.py --make       boot, pare three files, unpack three, pack a library
    parer.py --back       grade what the floppy holds, both ways

It runs on a Macintosh 512K with its 64K ROM, off an MFS floppy whose shell
is The Parer itself. **Not on System 6 with an HFS disk**: there it leaves an
empty, untyped file and says nothing (measured 2026-12-29, twice). Its File
Manager calls set bit 9 of the trap word, which a 64K ROM ignores and an HFS
one takes for a directory's id: a hypothesis that fits, not traced.

The application is `The_Parer_1.5.sit` from Macintosh Garden (MD5 below, not
committed). The floppy and the screenshots land in
$UNC_VMAC_HOME/specimens/parer/. Answering YES to "LIBRARY an entire Volume"
ends in the bomb, ID 28, on this machine.

What it cannot see: what the version before 1.5 wrote. Old4 and Raw8 are this
repository's reading of 1.5's reader, and it brings back their data fork alone.

SPDX-License-Identifier: 0BSD
"""
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "tools"))
import arcmac as A                                  # noqa: E402
import interactive as I                             # noqa: E402
import synth_parer as P                             # noqa: E402

HOME = os.environ.get("UNC_VMAC_HOME",
                      os.path.expanduser("~/.cache/macextract/vmac"))
SPECIMENS = os.path.join(HOME, "specimens", "parer")
FLOPPY = os.path.join(SPECIMENS, "floppy.img")
ARCHIVE = os.path.expanduser(
    "~/.cache/macextract/specimens/the-parer/The_Parer_1.5.sit")
ARCHIVE_MD5 = "707844544f37c3e40bbab82e29ca8d2c"
MKMFS = os.path.join(HERE, "mkmfs.py")
PARE, UNPACK, LIBRARY = 33, 69, 105                 # the Utilities items' y


def ours():
    """What the REAL program is asked to read: name -> (data, rsrc)."""
    fi = b"TEXTttxt" + b"\0" * 8
    _, _, d, r = P.subjects()["Both"]
    return {"New15": (P.pare(b"New15.out", fi, d, r), b""),
            "Old4": P.pare_old(b"Old4.out", fi, d, r, nbits=4),
            "Raw8": P.pare_old(b"Raw8.out", fi, d, r, stored=True)}


def mkmfs(*args):
    subprocess.run([sys.executable, MKMFS, *args], check=True,
                   stdout=subprocess.DEVNULL)


def setup():
    os.makedirs(SPECIMENS, exist_ok=True)
    got = hashlib.md5(open(ARCHIVE, "rb").read()).hexdigest()
    if got != ARCHIVE_MD5:
        raise SystemExit("parer: %s has MD5 %s" % (ARCHIVE, got))
    work = tempfile.mkdtemp(prefix="parer-")
    try:
        subprocess.run([A.cli(), "x", "-o", work, ARCHIVE], check=True,
                       capture_output=True)
        app = next(f for f in os.listdir(work) if f.endswith(".rsrc"))
        rsrc = open(os.path.join(work, app), "rb").read()
        system = os.path.join(work, "System.bin")
        mkmfs("--extract", "System", os.path.join(HOME, "Sys11.img"), system)
        bins = [system]

        def add(name, t, c, d, r):
            bins.append(os.path.join(work, name + ".mb"))
            open(bins[-1], "wb").write(A.macbinary(name, t, c, d, r))
        add("Aparer", "APPL", "MTI1", b"", rsrc)
        for name, (t, c, d, r) in P.subjects().items():
            add(name, t, c, d, r)
        for name, (d, r) in ours().items():
            add(name, "MTIS", "MTI1", d, r)
        mkmfs(FLOPPY, "--name", "Pare", "--boot",
              os.path.join(HOME, "Sys11.img"), "--shell", "Aparer", *bins)
        print("parer: floppy ready (%s)" % FLOPPY)
    finally:
        shutil.rmtree(work, ignore_errors=True)


class Session:
    def __init__(self):
        self.work = tempfile.mkdtemp(prefix="parer-")
        self.mac = I.Mac(FLOPPY, "mv-512K", self.work, rom="Mac512K.ROM")
        self.shots = os.path.join(SPECIMENS, "shots")
        os.makedirs(self.shots, exist_ok=True)
        self.n = 0
        self.files = sorted(["Aparer", "System", *P.subjects(), *ours()],
                            key=str.lower)

    def shot(self, tag, wait):
        time.sleep(wait)
        self.n += 1
        self.mac.dpy.screenshot(os.path.join(
            self.shots, "%02d-%s.png" % (self.n, tag)))

    def menu(self, y):
        ox, oy = self.mac.origin()
        x = self.mac._xdo
        x("mousemove", str(ox + 140), str(oy + 8))
        time.sleep(0.4)
        x("mousedown", "1")
        time.sleep(1.2)
        x("mousemove", str(ox + 155), str(oy + y))
        time.sleep(0.8)
        x("mouseup", "1")
        time.sleep(5.0)

    def choose(self, name, among):
        """Standard File shows seven rows; from the end of a longer list the
        last seven, once its down arrow has been clicked past the bottom."""
        rows = [f for f in self.files if among(f)]
        at = rows.index(name)
        if at > 6:
            for _ in range(len(rows)):
                self.mac.click(232, 237)
                time.sleep(0.4)
            at -= len(rows) - 7
        self.mac.click(140, 139 + 16 * at, double=True)
        time.sleep(6.0)

    def wrote(self, name):
        self.files = sorted(set(self.files) | {name}, key=str.lower)

    def close(self):
        self.mac.close()
        shutil.copy(os.path.join(self.work, "boot.hfv"), FLOPPY)
        shutil.rmtree(self.work, ignore_errors=True)


def make():
    setup()
    s = Session()
    try:
        s.shot("splash", 40.0)
        s.mac.click(256, 200)
        time.sleep(4.0)
        for name in P.subjects():
            s.menu(PARE)
            s.choose(name, lambda f: True)
            s.shot("save-" + name, 0)
            s.mac.key("Return")
            s.wrote(name + ".MTI")
            s.shot("pared-" + name, 60.0)
        for name in ours():
            s.menu(UNPACK)
            s.choose(name, lambda f: f.endswith(".MTI") or f in ours())
            s.shot("save-" + name, 0)
            s.mac.key("Return")
            s.wrote(name + ".out")
            s.shot("unpacked-" + name, 60.0)
        s.menu(LIBRARY)
        s.mac.click(222, 122)                       # an entire volume: NO
        time.sleep(4.0)
        s.mac._xdo("type", "--delay", "150", "Lib")
        s.mac.key("Return")
        s.wrote("Lib")
        time.sleep(8.0)
        # One it pares on the way in, one pared already, one it pares.
        for name in ("Both", "Codes.MTI", "Rsrc"):
            s.choose(name, lambda f: True)
            s.shot("library-" + name, 40.0)
        s.mac.click(292, 218)                       # Cancel ends the library
        s.shot("library-done", 10.0)
    finally:
        s.close()
    return back()


def lift(name):
    """(type and creator, data, rsrc) of a file on the floppy."""
    p = tempfile.mktemp(prefix="parer-", suffix=".bin")
    try:
        mkmfs("--extract", name, FLOPPY, p)
        b = open(p, "rb").read()
    finally:
        if os.path.exists(p):
            os.unlink(p)
    d, r = int.from_bytes(b[83:87], "big"), int.from_bytes(b[87:91], "big")
    at = 128 + (d + 127) // 128 * 128
    return b[65:73], b[128:128 + d], b[at:at + r]


def back():
    bad = 0

    def say(what, ok):
        nonlocal bad
        bad += not ok
        print("  %-44s %s" % (what, "exactly" if ok else "WRONG"))

    def safely(f):
        try:
            return f()
        except (Exception, SystemExit) as e:        # a file that is not there
            print("    %r" % (e,))
            return False
    subj = P.subjects()
    _, _, d, r = subj["Both"]
    say("The Parer reads our 1.5 file, both forks",
        safely(lambda: lift("New15.out")[1:] == (d, r)))
    for name in ("Old4", "Raw8"):
        say("The Parer reads our older %s, the data fork" % name,
            safely(lambda n=name: lift(n + ".out")[1:] == (d, b"")))
    for name, (_, _, sd, sr) in subj.items():
        def one(n=name, want=(sd, sr)):
            tc, blob, rs = lift(n + ".MTI")
            return (tc, rs) == (b"MTISMTI1", b"") and P.unpare(blob)[2:] == want
        say("we read its " + name, safely(one))

    def lib():
        tc, blob, _ = lift("Lib")
        return tc == b"MTILMTI1" and [P.unpare(e)[2:] for e in P.unlibrary(blob)] \
            == [v[2:] for v in subj.values()]
    say("we read its library", safely(lib))
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--setup", action="store_true")
    ap.add_argument("--make", action="store_true")
    ap.add_argument("--back", action="store_true")
    a = ap.parse_args()
    if a.make:
        return 1 if make() else 0
    if a.back:
        return 1 if back() else 0
    if a.setup:
        setup()
    else:
        print(__doc__.strip())
    return 0


if __name__ == "__main__":
    sys.exit(main())
