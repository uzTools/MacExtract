#!/usr/bin/env python3
"""davis_basic.py — run William Davis's BinHex 1.0.0 under Microsoft BASIC 1.0.

Davis's BinHex 1.0.0 (16 April 1984) is an MS-BASIC program
(reference/notes/binhex_davis_1984.txt). This boots Microsoft BASIC 1.0's
own floppy ("MS-BASIC Master", the interpreter of 24 January 1984) on
Mini vMac's 1 MB Plus, with an HFS disk holding the program's lines and
two subjects of known bytes, and has the program
  - encode SUBJ1 (313 bytes, a short last line) and SUBJ2 (248 bytes, 8 x
    31: an empty last line), type Junk and creator Test;
  - decode IN.HEX, made by tests/harness/run_hecx.py's davis(), to OUT.
What it wrote is kept in $UNC_VMAC_HOME/specimens/davis-binhex/, where
run_hecx.py grades it.

    davis_basic.py      run it, then compare and keep the output

The floppy: WinWorld, "Microsoft BASIC Interpreter 1.0 for Mac (1-24-1984)
(3.5-400k).7z", sha256 below, fetched by hand into
$UNC_VMAC_HOME/specimens/msbasic10/; its `MS BASIC v1.00.img` is 400K of
sectors followed by 9,600 bytes of tags, and boots as its first 409,600.

WHAT IT CANNOT SEE: the screens are only photographed (shots/); the
result is the files on the HFS disk, read back with hfsutils. Davis wrote
for a 128K or 512K Mac; this is a Plus, its 128K ROM and 1 MB.
"""
import os
import re
import shutil
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "tests", "harness"))
import run as R                                           # noqa: E402
from interactive import Mac                               # noqa: E402
from run_hecx import davis, DAVIS_SUBJECTS, DAVIS_SPECIMENS  # noqa: E402

FLOPPY_DIR = os.path.join(R.VMAC_HOME, "specimens", "msbasic10")
FLOPPY_7Z_SHA256 = ("0a3fe81e6ac4da5c9c814b4901ce3603"
                    "589935df0823dcbede6ccbe65bcef75e")
FLOPPY = os.path.join(FLOPPY_DIR, "msbasic10.img")
OUT = DAVIS_SPECIMENS
SUBJ1, SUBJ2 = DAVIS_SUBJECTS["SUBJ1"], DAVIS_SUBJECTS["SUBJ2"]
TC = b"JunkTest"


def hfs(home, *args):
    return subprocess.run(list(args), env=dict(os.environ, HOME=home),
                          capture_output=True, check=True).stdout


def data_disk(work):
    src = open(os.path.join(REPO, "reference", "notes",
                            "binhex_davis_1984.txt"), "rb").read()
    src = src.replace(b"\r\n", b"\n").replace(b"\r", b"\n")
    prog = [l.rstrip() for l in src.split(b"\n") if re.match(rb"\d+ ", l)]
    files = {"BINHEX": (b"\r".join(prog) + b"\r", "TEXT", "MSBA"),
             "SUBJ1": (SUBJ1, "Junk", "Test"),
             "SUBJ2": (SUBJ2, "Junk", "Test"),
             "IN.HEX": (davis(SUBJ1, TC), "TEXT", "MACA")}
    img = os.path.join(work, "d.img")
    with open(img, "wb") as f:
        f.truncate(800 * 1024)
    hfs(work, "hformat", "-l", "D", img)
    for name, (blob, t, c) in files.items():
        p = os.path.join(work, name)
        open(p, "wb").write(blob)
        hfs(work, "hcopy", "-r", p, ":" + name)
        hfs(work, "hattrib", "-t", t, "-c", c, ":" + name)
    hfs(work, "humount")
    return img


def main():
    if not os.path.exists(FLOPPY):
        raise SystemExit("davis_basic: no %s (see the docstring)" % FLOPPY)
    work = R.work_tmp("davis-basic-")
    shots = os.path.join(OUT, "shots")
    os.makedirs(shots, exist_ok=True)
    boot = os.path.join(work, "boot.dsk")
    with open(FLOPPY, "rb") as f, open(boot, "wb") as g:
        g.write(f.read(409600))
    img = data_disk(work)
    scratch = os.path.join(work, "scratch.png")
    mac = Mac(boot, "mv-1M", work, extra=(img,))

    def settle(name, quiet=6.0):
        mac.settle(scratch, interval=5.0, timeout=300.0, quiet=quiet)
        mac.shot(os.path.join(shots, name + ".png"))

    def line(text):
        mac._xdo("type", "--delay", "150", text)
        mac.key("Return")
        time.sleep(3.0)

    try:
        if mac.settle(scratch, interval=5.0, timeout=300.0) is None:
            raise SystemExit("davis_basic: never booted")
        mac.click(62, 168, double=True)        # MS-BASIC, the floppy's window
        settle("1-basic")
        line('LOAD "D:BINHEX"')
        settle("1-loaded")
        line("RUN")
        settle("2-menu")
        for subj in ("SUBJ1", "SUBJ2"):
            line("1")
            line("D:" + subj)
            line("D:%s.HEX" % subj)
            settle("3-" + subj)
            line("")                           # back to the menu
        line("2")
        line("D:IN.HEX")
        line("D:OUT")
        settle("4-decoded")
        line("")
        line("0")                              # CLS:END
        line("SYSTEM")                         # back to the Finder
        settle("5-finder")
        mac.click(472, 115)                    # D, below the floppy
        mac.command_key("e")                   # Eject: the volume flushed
        settle("6-ejected")
    finally:
        mac.close()
    for name in ("SUBJ1.HEX", "SUBJ2.HEX", "OUT"):
        hfs(work, "hmount", img)
        hfs(work, "hcopy", "-r", ":" + name, os.path.join(OUT, name))
        hfs(work, "humount")
    ok = True
    for name, want in (("SUBJ1.HEX", davis(SUBJ1, TC)),
                       ("SUBJ2.HEX", davis(SUBJ2, TC)), ("OUT", SUBJ1)):
        got = open(os.path.join(OUT, name), "rb").read()
        print("davis_basic: %-10s %4d B  %s" % (name, len(got),
              "as expected" if got == want else "DIFFERS"))
        ok &= got == want
    shutil.rmtree(work, ignore_errors=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
