#!/usr/bin/env python3
"""sit14inst.py — what StuffIt Deluxe 7.0.3's own Installer installed, against
`fixtures/sit14-wild-sitdlx703.sit`'s manifest.

    sit14inst.py TRANSFER.hfs BOOT.hfs

The two arguments are HFS partitions read off the emulated Mac OS 9.2's
volumes after the Installer ran (`os9.hfs_partition`): the volume it was
told to install into, and the boot volume, which gets the System Folder's
share. Every manifest entry that has forks is looked up by leaf name among
all files on both volumes and graded by sha256 of BOTH forks, byte for byte.

An entry is `equal` when some installed file of that name has both forks
equal; the installer's directives (`STde`, `STin`, ...) are empty entries
it acts on and never writes. What it cannot see: names above the leaf (a
file of that name in the wrong folder passes), Finder info, and anything
the Installer made that the archive does not hold (aliases, `What Was
Installed`, the five `com.stuffit.*.plist` it fills in). The run is driven
by hand (README.md, *The method 14 installer*); there is no control here
beyond the byte comparison itself.
"""
import collections
import hashlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
from superdisk import read_forks                             # noqa: E402

MANIFEST = os.path.join(REPO, "fixtures", "manifests",
                        "sit14-wild-sitdlx703.sit.json")


def main():
    H = lambda b: hashlib.sha256(b or b"").hexdigest()
    by = collections.defaultdict(list)
    for img in sys.argv[1:3]:
        for p, (t, c, d, r) in read_forks(img).items():
            by[p[-1]].append((H(d), H(r)))
    res = collections.Counter()
    for e in json.load(open(MANIFEST))["entries"]:
        if "data_sha256" not in e:
            continue
        ref = (e["data_sha256"], e["rsrc_sha256"])
        got = by.get(e["name"].split("/")[-1], [])
        if not e["data_size"] and not e["rsrc_size"]:
            res["empty entry (directive or empty file)"] += 1
        elif ref in got:
            res["equal, both forks"] += 1
            res["  non-empty data forks equal"] += bool(e["data_size"])
            res["  non-empty resource forks equal"] += bool(e["rsrc_size"])
        elif not got:
            res["archive only"] += 1
            print("archive only:", e["name"], e["data_size"], e["rsrc_size"])
        else:
            res["installed, a fork differs"] += 1
            print("differs:", e["name"], e["data_size"], e["rsrc_size"])
    for k, v in sorted(res.items()):
        print("%5d  %s" % (v, k))


if __name__ == "__main__":
    main()
