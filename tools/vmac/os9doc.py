#!/usr/bin/env python3
"""os9doc.py — have a Mac OS 9 application open documents, and read back
what it made of them.

The Finder hands a document to the application whose creator it carries, so an
application that claims any type packs a file with no menu, dialog or pointer:
type the name, Command-Down.

    os9doc.py -o DIR --app NAME=FILE.bin ... --doc NAME:TYPE:CREA[:lock] ...
              [--run] [--wait SECONDS] [--after KEY,KEY...]
    os9doc.py -o DIR --run --from OLD/transfer.img --app NAME=FILE.bin
              --open NAME:CREA ...   the same over what an earlier run left,
                                   comments and all: each NAME given to the
                                   application whose creator is CREA
    os9doc.py -o DIR --read        the transfer volume's catalog, and every
                                   Get Info comment in its Desktop DF

The boot volume is sitzip.py's (Mac OS 9.2 with StuffIt 5.5's engine),
built at the first run and opened with snapshot=on. Each --doc is opened in turn, a screenshot before and after;
--after is typed once it has settled (a dialog's Return). What the run wrote is
in DIR/transfer.hfs.

What it CANNOT see: whether the application did what it was asked, beyond the
files on the volume and the screenshots; look at those.

SPDX-License-Identifier: 0BSD
"""
import argparse
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import hfscat                                                # noqa: E402
import os9                                                   # noqa: E402
import os9mouse                                              # noqa: E402
import run as R                                              # noqa: E402
import sitzip as Z                                           # noqa: E402
from arcmac import macbinary                                 # noqa: E402

VOLUME = "Vdocs"
TEXT = b"".join(b"Line %d of a file packed on Mac OS 9.\r" % i for i in range(200))


def build(a):
    os.makedirs(a.out, exist_ok=True)
    xfer = os.path.join(a.out, "transfer.img")
    if os.path.exists(xfer):
        raise SystemExit("os9doc: %s is there already; another -o" % xfer)
    if a.old:
        R.sh("cp", "--sparse=always", a.old, xfer)
        opens = [s.rsplit(":", 1) for s in a.open]
        v = Z.Vol(xfer, partition=1)
        try:
            for s in a.app:
                with open(s.split("=", 1)[1], "rb") as f:
                    v.put(f.read(), "")
            for n, crea in opens:
                subprocess.run(["hattrib", "-c", crea, "%s:%s" % (v.name, n)],
                               check=True, env=v.env)
        finally:
            v.close()
        return xfer, [n for n, _ in opens]
    args = []
    for s in a.app:
        name, path = s.split("=", 1)
        args += ["--macbinary", "%s:%s" % (os.path.abspath(path), name)]
    docs = [s.split(":") for s in a.doc]
    for i, d in enumerate(docs):
        p = os.path.join(a.out, "doc%d.bin" % i)
        with open(p, "wb") as f:
            f.write(macbinary(d[0], d[1], d[2], TEXT, b""))
        args += ["--macbinary", "%s:%s" % (p, d[0])]
    R.sh(sys.executable, os.path.join(HERE, "mkapmdisk.py"), os9.DISK, xfer,
         "32", VOLUME, *args)
    locked = [d[0] for d in docs if d[3:] == ["lock"]]
    if locked:
        v = Z.Vol(xfer, partition=1)
        try:
            for n in locked:
                subprocess.run(["hattrib", "+l", "%s:%s" % (v.name, n)],
                               check=True, env=v.env)
        finally:
            v.close()
    return xfer, [d[0] for d in docs]


def not_yet(q, out):
    """Click DropStuff 5.5's "Not Yet", wherever among its three buttons the
    notice has put it; False where no button reads like it."""
    with open(os9mouse.NOT_YET_TPL, "rb") as f:
        tpl = f.read()
    w, _h, p = q.frame("nag", out)
    score, at = min(
        (sum(abs(p[((y - 9 + j) * w + x - 48 + i) * 3] - tpl[j * 100 + i])
             for j in range(18) for i in range(100)) / 1800, (x, y))
        for x in (450, 570, 689) for y in range(521, 529))
    print("os9doc: Not Yet at %s, score %.1f" % (at, score), flush=True)
    if score > 30:
        return False
    ptr = os9mouse.Pointer(q.burst, lambda t: q.frame(t, out))
    ptr.goto(*at)
    ptr.press(hold=0.9)
    return True


def go(a, xfer, docs):
    boot = os.path.join(a.boot, "boot.img")
    if not os.path.exists(boot):
        Z.assemble("55", a.boot)
    q = os9.Qemu([boot, xfer], os.path.join(a.out, "mon.sock"), pointer=True,
                 limit=int(1200 + len(docs) * (a.wait + 120)), snapshot={boot})
    shots = [0]

    def shot(tag, wait=0.0):
        time.sleep(wait)
        p = os.path.join(a.out, "%02d-%s.png" % (shots[0], tag))
        shots[0] += 1
        q.shot(p)
        print("os9doc:", p, flush=True)
        return p

    scratch = os.path.join(a.out, ".s.png")
    try:
        if q.settle(scratch, timeout=900) is None:
            raise SystemExit("os9doc: no desktop")
        q.key("esc")
        before = shot("desktop", 2)
        q.key(*VOLUME[:3].lower(), "meta_l-down")
        q.wait_change(before, os9.WINDOW_RECT, scratch, timeout=90)
        for n in docs:
            shot("before-" + n, 4)
            q.key(*n[:3].lower(), "meta_l-down")
            q.settle(scratch, interval=8.0, timeout=a.wait)
            shot("opened-" + n)
            if n in a.locked:                 # "... is locked ... open it anyway?"
                q.key("ret")
                q.settle(scratch, interval=8.0, timeout=a.wait)
                shot("anyway-" + n)
            if a.after:
                q.key(*a.after.split(","))
                q.settle(scratch, interval=8.0, timeout=a.wait)
                shot("after-" + n)
            if a.not_yet and not_yet(q, a.out):
                q.settle(scratch, interval=8.0, timeout=a.wait)
                shot("packed-" + n)
        q.key("meta_l-q")
        shot("quit", 8)
        q.key("meta_l-w")
        time.sleep(2)
        q.key(*VOLUME[:3].lower())
        time.sleep(2)
        q.key("meta_l-y")
        shot("put-away", 10)
    finally:
        q.close()


def read(a):
    part = os.path.join(a.out, "transfer.hfs")
    os9.hfs_partition(os.path.join(a.out, "transfer.img"), part)
    with open(part, "rb") as f:
        vol = f.read()
    for r in hfscat.records(vol):
        name = ":".join(x.decode("mac-roman") for x in r["path"])
        if r["kind"] == hfscat.FILE:
            rec = r["rec"]
            print("%-32s %s/%s locked=%d comment-id=%d" % (
                name, rec[4:8].decode("mac-roman"), rec[8:12].decode("mac-roman"),
                rec[2] & 1, int.from_bytes(rec[66:68], "big")))
    v = Z.Vol(part)
    try:
        df = os.path.join(a.out, "desktop.df")
        r = subprocess.run(["hcopy", "-r", v.name + ":Desktop DF", df],
                           env=v.env, capture_output=True, text=True)
    finally:
        v.close()
    if r.returncode:
        print("os9doc: no Desktop DF:", r.stderr.strip())
        return
    with open(df, "rb") as f:
        data = f.read()
    for m in re.finditer(rb"[\x20-\x7e\r]{6,200}", data):
        print("Desktop DF @%d: %r" % (m.start(), m.group()))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-o", "--out", required=True)
    ap.add_argument("--app", action="append", default=[], metavar="NAME=MACBINARY")
    ap.add_argument("--doc", action="append", default=[], metavar="NAME:TYPE:CREA[:lock]")
    ap.add_argument("--from", dest="old", metavar="IMG")
    ap.add_argument("--open", action="append", default=[], metavar="NAME:CREA")
    ap.add_argument("--run", action="store_true")
    ap.add_argument("--read", action="store_true")
    ap.add_argument("--boot", default=os.path.join(R.REPO, ".tmp", "os9doc", "boot"),
                    help="where the boot volume is, or is built (1 GB, sparse)")
    ap.add_argument("--wait", type=float, default=120.0)
    ap.add_argument("--not-yet", action="store_true",
                    help="then dismiss DropStuff's registration notice")
    ap.add_argument("--after", help="comma-separated keys typed after each")
    a = ap.parse_args()
    a.out = os.path.abspath(a.out)
    a.locked = [s.split(":")[0] for s in a.doc if s.endswith(":lock")]
    if a.run:
        go(a, *build(a))
    if a.run or a.read:
        read(a)
    return 0


if __name__ == "__main__":
    sys.exit(main())
