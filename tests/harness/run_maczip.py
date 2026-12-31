#!/usr/bin/env python3
"""run_maczip.py — a MacZip archive, every property of every file and folder.

    run_maczip.py [--macextract BIN] [--selfcheck]

tools/synth_maczip.py writes the archive from Info-ZIP's own source; what
comes out is held to its SUBJECT: the names, both forks, the FInfo or DInfo
(type, creator, flags, icon position, a folder's window and view), the FXInfo
or DXInfo (its scroll), the lock, the Get Info comment and the two dates. In
clear, encrypted, with the records in reverse, and with one file's resource
fork damaged, which must fail that file and no other. Info-ZIP's `unzip`
tests the same archives, so the container is not only ours to read; and
`dd37.zip`, which MacZip wrote, is read where the cache has it.

--selfcheck compares with one property changed, each in turn, and must hear it.

What it CANNOT see: what MacZip itself writes, beyond that one archive and
what its source says; the volume a Macintosh writes these to
(tools/vmac/metarun.py); an archive whose directory does not fit in memory,
where each resource fork still comes out as a file of its own; and a
resource fork under WinZip's AES, which MacZip never wrote.
"""
import argparse
import copy
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import cliexit                                               # noqa: E402
import run_meta                                              # noqa: E402
import synth_maczip as SM                                    # noqa: E402

REAL = os.path.expanduser(
    "~/.cache/macextract/vmac/diskdoubler/dd37.zip")


def forks(cli, path, tmp, *more):
    out = tempfile.mkdtemp(dir=tmp)
    r = cliexit.guard(subprocess.run(
        [cli, "x", "-nr", "--raw-names", "--forks", "visible", *more, "-o",
         out, path], capture_output=True), "run_maczip")
    got = {}
    for d, _, names in os.walk(os.fsencode(out)):
        for f in names:
            rel = os.path.relpath(os.path.join(d, f), os.fsencode(out))
            body = open(os.path.join(d, f), "rb").read()
            if rel.endswith(b".comment.txt"):
                continue
            if rel.endswith(b".rsrc"):
                got.setdefault(rel[:-5], [b"", b""])[1] = body
            else:
                got.setdefault(rel, [b"", b""])[0] = body
    shutil.rmtree(out)
    return r, got


def compare(items, got, meta):
    bad = []
    want = {i.name: [i.data, i.rsrc] for i in items if not i.folder}
    if got != want:
        bad.append("forks: %s" % sorted(
            k for k in set(got) | set(want) if got.get(k) != want.get(k)))
    # The CLI lists a name without its control characters (Icon\r).
    names = {i.name.rstrip(b"/\r").decode("ascii"): i for i in items}
    if set(meta) != set(names):
        bad.append("listed: %s" % sorted(set(meta) ^ set(names)))
        return bad
    dates = ("%08xZ" % (SM.MADE - SM.ZONE), "%08xZ" % (SM.CHANGED - SM.ZONE))
    for name, i in names.items():
        m = meta[name]
        for what, a, b in (
                ("FInfo", m["finfo"], i.info.hex()),
                ("FXInfo", m["fxinfo"], i.xinfo.hex()),
                ("lock", m["lock"] == "L", i.locked),
                ("comment", m["comment"], i.comment.hex() or "-"),
                ("dates", (m["ctime"], m["mtime"]), dates)):
            if a != b:
                bad.append("%s: %s is %s, not %s" % (name, what, a, b))
    return bad


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default=os.path.join(ROOT, "build", "macextract"))
    ap.add_argument("--selfcheck", action="store_true")
    a = ap.parse_args()
    cli = os.path.abspath(a.macextract)
    bad, n = [], 0
    with tempfile.TemporaryDirectory() as tmp:
        def put(name, blob):
            p = os.path.join(tmp, name)
            open(p, "wb").write(blob)
            return p

        plain = put("plain.zip", SM.build())
        if a.selfcheck:
            _, got = forks(cli, plain, tmp)
            meta = run_meta.meta_rows(cli, plain)
            heard = []
            for at, attr, value in ((0, "info", bytes(16)), (0, "xinfo", b"\1" * 16),
                                    (0, "comment", b"other"), (1, "rsrc", b"z"),
                                    (2, "locked", False), (3, "data", b"z"),
                                    (4, "comment", b"")):
                items = copy.deepcopy(SM.SUBJECT)
                setattr(items[at], attr, value)
                heard.append(bool(compare(items, got, meta)))
            print("run_maczip: %d of %d changed properties heard"
                  % (sum(heard), len(heard)))
            return 0 if all(heard) else 1

        # The folder stays first, or its own record would come after files
        # that made it already.
        turned = SM.SUBJECT[:1] + SM.SUBJECT[:0:-1]
        for label, path, items, more in (
                ("plain", plain, SM.SUBJECT, []),
                ("reversed", put("turned.zip", SM.build(turned)), turned, []),
                ("encrypted", put("crypt.zip", SM.build(password=b"pw")),
                 SM.SUBJECT, ["-p", "pw"])):
            if shutil.which("unzip"):
                r = subprocess.run(["unzip", "-tqq", "-P", "pw", path],
                                   capture_output=True)
                if r.returncode:
                    bad.append("%s: unzip refuses it: %s" % (label, r.stdout))
            r, got = forks(cli, path, tmp, *more)
            if r.returncode:
                bad.append("%s: exit %d, %s" % (label, r.returncode, r.stderr))
            bad += ["%s: %s" % (label, b) for b in
                    compare(items, got, run_meta.meta_rows(cli, path))]
            n += len(items)

        # A byte of Desk/Tool's resource fork, which is stored (noise).
        blob = bytearray(open(plain, "rb").read())
        blob[blob.index(SM.SUBJECT[2].rsrc) + 1500] ^= 1
        r, got = forks(cli, put("bent.zip", bytes(blob)), tmp)
        n += 1
        if not r.returncode or b"Desk/Tool" not in r.stderr:
            bad.append("a damaged resource fork is not told of")
        for i in SM.SUBJECT:
            if not i.folder and i.name != b"Desk/Tool" and \
                    got.get(i.name) != [i.data, i.rsrc]:
                bad.append("a damaged fork cost %r too" % i.name)

        if os.path.exists(REAL) and shutil.which("unzip"):
            r, got = forks(cli, REAL, tmp)
            want = [subprocess.run(["unzip", "-p", REAL, p], check=True,
                                   capture_output=True).stdout
                    for p in ("DiskDoubler*", "XtraStuf*")]
            n += 1
            if list(got.values()) != [want]:
                bad.append("dd37.zip: %s" % {k: [len(x) for x in v]
                                             for k, v in got.items()})
        else:
            print("run_maczip: no dd37.zip here, MacZip's own archive skipped")
    for b in bad:
        print("run_maczip: " + b)
    print("run_maczip: %d checks, %d problem(s)" % (n, len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
