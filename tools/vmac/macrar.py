#!/usr/bin/env python3
"""macrar.py — make RAR archives on a Macintosh, with MacRAR itself.

    macrar.py --setup      build the volume: MacRAR 2.5.1 and four subjects
    macrar.py --serve      boot Mac OS 9 and stay up for scripts that attach
    macrar.py --list       what the volume holds, after a run

MacRAR 2.5.1 is `MacRAR_2.5.1.sit` from Macintosh Garden
(apps/macrar-251-fat), fetched by hand into
`$UNC_VMAC_HOME/specimens/macrar/` and checked by SHA-256.

It runs on Mac OS 9 under QEMU, driven through os9mouse: on a Mac Plus with
System 7.0.1 it stops on an unimplemented trap at launch.

The subjects are chosen for what no RAR found so far holds: a file with
two forks (its two ways of storing them), sampled sound (the multimedia
blocks), a text longer than the smallest dictionary, and a small one
for a solid archive to follow with.
"""
import argparse
import hashlib
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "tools"))
import arcmac as A                                  # noqa: E402

HOME = os.environ.get("UNC_VMAC_HOME",
                      os.path.expanduser("~/.cache/macextract/vmac"))
SPECIMENS = os.path.join(HOME, "specimens", "macrar")
SIT = os.path.join(SPECIMENS, "MacRAR_2.5.1.sit")
SIT_SHA = "65872f82dd4db8b733810a11e75445cdc79d9566f52fb33f1b85f18d33b4d6e7"
VOLUME = os.path.join(SPECIMENS, "volume.img")


def sound():
    """Two channels of 16-bit samples: what the multimedia method is for."""
    out = bytearray()
    for i in range(12000):
        a = int(9000 * math.sin(i / 17.0) + 5000 * math.sin(i / 5.3))
        b = int(8000 * math.sin(i / 23.0) + 3000 * math.sin(i / 3.1))
        out += struct.pack("<hh", a, b)
    return bytes(out)


def subjects():
    """(name, type, creator, data fork, resource fork)"""
    text = b"".join(b"Line %05d of a text longer than 64 KB: %08x.\r"
                    % (i, (i * 2654435761) & 0xffffffff) for i in range(2600))
    return [
        ("TwoForks", "TEXT", "ttxt", b"The data fork of a MacRAR subject.\r"
         * 60, A.make_rsrc(b"\x16MacRAR fork-split test")),
        ("Sound", "BINA", "????", sound(), b""),
        ("Long", "TEXT", "ttxt", text, b""),
        ("Short", "TEXT", "ttxt", text[:3000], b""),
    ]


def setup():
    blob = open(SIT, "rb").read()
    if hashlib.sha256(blob).hexdigest() != SIT_SHA:
        raise SystemExit("macrar: %s is not the file expected" % SIT)
    work = tempfile.mkdtemp(prefix="macrar-")
    out = os.path.join(work, "out")
    os.makedirs(out)
    r = subprocess.run([A.cli(), "x", "-nr", "--forks", "hidden", "-o", out,
                        SIT], capture_output=True)
    if r.returncode != 0:
        raise SystemExit("macrar: %s" % r.stderr.decode()[:200])
    bins = []
    for d, _, names in os.walk(out):
        if "MacRAR 2.5.1 Fat" in names:
            app = os.path.join(d, "MacRAR 2.5.1 Fat")
            rs = os.path.join(d, "._MacRAR 2.5.1 Fat")
            p = os.path.join(work, "app.bin")
            open(p, "wb").write(A.macbinary("MacRAR", "APPL", "uRAR",
                                            open(app, "rb").read(),
                                            open(rs, "rb").read()))
            bins.append(p)
    if len(bins) != 1:
        raise SystemExit("macrar: no application in the archive")
    os.makedirs(os.path.join(SPECIMENS, "in"), exist_ok=True)
    for n, t, c, d, r_ in subjects():
        p = os.path.join(work, n + ".bin")
        open(p, "wb").write(A.macbinary(n, t, c, d, r_))
        open(os.path.join(SPECIMENS, "in", n + ".data"), "wb").write(d)
        open(os.path.join(SPECIMENS, "in", n + ".rsrc"), "wb").write(r_)
        bins.append(p)
    A.make_volume(VOLUME, "RAR", bins, size_kb=20000)
    shutil.rmtree(work, ignore_errors=True)
    print("macrar: volume ready, %s" % VOLUME)


def os9_paths():
    """os9mouse with an overlay, transfer disk, monitor and shots of its own."""
    import os9mouse
    d = os.path.join(SPECIMENS, "os9")
    os.makedirs(d, exist_ok=True)
    os9mouse.CACHE = d
    os9mouse.OVERLAY = os.path.join(d, "boot.qcow2")
    os9mouse.XFER = os.path.join(d, "xfer.img")
    os9mouse.MON = os.path.join(d, "mon.sock")
    os9mouse.SHOTS = os.path.join(d, "shots")
    return os9mouse


def disk():
    """The volume behind the boot disk's own map, or Mac OS 9 ignores it."""
    import mkapmdisk
    m = os9_paths()
    start = mkapmdisk.find_hfs_start(m.MASTER)
    blocks = os.path.getsize(VOLUME) // mkapmdisk.BLK
    with open(m.XFER, "wb") as f:
        f.write(mkapmdisk.clone_head(m.MASTER, start + blocks, "RAR", start,
                                     blocks))
        f.write(open(VOLUME, "rb").read())


def undisk():
    """The volume as the guest left it, once it was put away there."""
    import mkapmdisk
    m = os9_paths()
    start = mkapmdisk.find_hfs_start(m.MASTER)
    with open(m.XFER, "rb") as f:
        f.seek(start * mkapmdisk.BLK)
        open(VOLUME, "wb").write(f.read())


def serve():
    """Boot and stay, for scripts that attach (os9mouse.Mac(attach=True))."""
    m = os9_paths().Mac(cd=False, fresh=True, limit=6600)
    try:
        m.settle()
        m.png("desk")
        print("macrar: up", flush=True)
        while m.proc.poll() is None and not os.path.exists(
                os.path.join(SPECIMENS, "os9", "stop")):
            time.sleep(3)
    finally:
        m.kill()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--setup", action="store_true")
    ap.add_argument("--serve", action="store_true")
    ap.add_argument("--list", action="store_true")
    args = ap.parse_args()
    if args.setup:
        setup()
    if args.serve:
        disk()
        serve()
    if args.list:
        undisk()
        got = A.read_volume(VOLUME, os.path.join(SPECIMENS, "readback"))
        for n, (t, c, d, r) in sorted(got.items()):
            print("  %-20s %s/%s  data %7d  rsrc %7d"
                  % (n, t, c, len(d), len(r)))
    if not (args.setup or args.serve or args.list):
        print(__doc__.strip())
    return 0


if __name__ == "__main__":
    sys.exit(main())
