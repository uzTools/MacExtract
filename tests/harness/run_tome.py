#!/usr/bin/env python3
"""run_tome.py — Apple Installer Tomes (src/fmt_tome.c), graded by deark and
by the files Apple's Installer installed.

    run_tome.py [--macextract BIN] [--deark BIN] [--extra DIR]
    run_tome.py --manifest FIXTURE...     # write fixtures/manifests/*.json

The Tomes are the corpus's `tome-*` fixtures, and with --extra every file in
DIR as well (the 39 off the System 7.5.5 and Mac OS 8.6 media, DECISIONS.md
2026-11-10, *the archive the Installer reads*). The record table is read
here, independently of the engine, for every name, length, type, creator and
flag word compared.

  1. deark: every fork deark's own Tome module decodes must equal the
     engine's byte for byte. deark has no text codec and fails those forks;
     they are counted, and graded by section 2 where Apple's copy exists.
     deark also widens InstaCompOne's long distance one output byte early
     (position 1644; DECISIONS.md, same entry): two forks of
     `tome-wild-install7` reach it, and deark refuses both, so they are
     counted (2026-12-13, *the bound deark guessed*). A fork deark's own
     checksum refuses is counted too; a disagreement is a failure.
  2. Installed copies: the System 7.5.5 disk the `tome-wild-install*`
     fixtures came from holds what Apple's Installer installed out of them.
     A file found there by name, type and creator must have the engine's
     data fork byte for byte and its resource fork resource for resource
     (the map's header carries the Resource Manager's own run-time fields);
     where the installed copy's 'vers' 1 differs it is another release and
     is counted, not graded. Skipped, LOUDLY, where the disk image is not
     cached.
  4. 'part' resources (the `tomeparts-*` fixtures, MacBinary, so both
     forks): every `iFND` of the Tome's resource fork comes out as a
     suitcase that is the one in the 7.5.5 disk's Fonts folder, resource for
     resource, but for its FOND's association ids and their order — which
     the Installer renumbers and sorts — and nothing named after the
     package comes out. Two controls must fail: a changed byte of a font,
     and an association id that names nothing.
  5. An `ircp` file's parts (QuickDraw GX's four font packages, the
     `ircp-wild-*` fonts): one suitcase under the package's name, held by
     section 4's rule to what GX 1.1.3's Easy Install put in the Fonts
     folder (GXDIR), Tekton Plus RegularSC excepted (GXLEFT). Skipped,
     LOUDLY, without that install.
  6. The other two `ircp` files, AppleTalk's network items and `Actualización
     Tomo 1`: each output resource Apple shipped stored plain (IRCP_REFS:
     162 of 175 and 53 of 66; what NSI 1.5.1's Installer installed, the
     System 7.5.5 disk's, El Mac 7's) must equal that copy byte for byte,
     and the CLI must write the same names under NAME.rsrc and ._NAME.
     Skipped, LOUDLY, without the three sources.
  3. Damage: every 61st byte of a fork stream changed, and the file cut at
     every 997th byte. A change that decodes to the right length is
     caught by Apple's checksum unless no output depends on it; what must
     hold is no crash, no hang, and every cut entry refused. The number refused of the changed ones is reported,
     and must be over 90 % (Apple's checksum; 1,308 of 3,704 before it).

And CONTROLS: both comparisons of a fork changed in one byte must fail, and
a record's stored checksum changed by one bit must be refused, and
a record claiming one byte more than its stream's tokens use must be refused
— the exact end is the one test of a stream the format leaves, and this
proves it is made. Every one of the 1,201 forks of the 39 Tomes ends with
its output complete and no bit of input left.

**What it cannot see.** The checksum's own correctness beyond the 300
forks it was matched on (its start value and final NOT were fitted to them,
not read from code). An ircp's inner Tomes, if the wrapper hides them (see
FORMATS.md). The two longest text-codec length codes, which no stream here
uses. Dates, which run_diff.py does not compare either. In section 6,
13 of the network items' resources (AppleTalk 58.2.2's own, where NSI
1.5.1 installs 58.1.5) and 13 of `Actualización Tomo 1`'s 66; in sections
4 to 6, the resources' attributes,
which a record does not carry; and whether the fonts render, which the
emulator settled once.

In ci.sh (tests/harness/, run by its one loop since 2026-11-13). What ci.sh said of it there:

Apple Installer Tomes. Apple's per-fork checksum is checked by the engine;
two other readings grade the output too: deark's Tome module for the stored and
InstaCompOne forks, and the files Apple's Installer put on the System
7.5.5 disk the fixtures came from for the text codec's (skipped, loudly,
without that disk). Then changed and cut Tomes, and the control that
proves the exact end of a stream is checked.
"""
import argparse
import glob
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools"))
import cliexit  # noqa: E402
import tempfile
import unicodedata

ROOT = os.path.dirname(os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools"))
FIXDIR = os.path.join(ROOT, "fixtures")
VMAC = os.environ.get("UNC_VMAC_HOME",
                      os.path.expanduser("~/.cache/macextract/vmac"))
DISK755 = os.path.join(VMAC, "macosinstall755.dsk")
OS9IMG = os.path.expanduser(os.environ.get(
    "UNC_OS9_IMG", "~/.cache/macextract/qemu-ppc/MacOS9.img"))
# QuickDraw GX 1.1.3 installed by Apple's Installer (Easy Install) on
# System 7.5.5: its Fonts folder's four GX suitcases, as MacBinary
# (tools/vmac/README.md, *QuickDraw GX installed*).
GXDIR = os.path.expanduser(os.environ.get(
    "UNC_GX_INSTALLED", "~/.cache/macextract/specimens/gx113-installed"))
GXFONTS = ("applechancery", "hoeflertext", "skia", "tektonplus")
# Easy Install leaves Tekton Plus RegularSC out of every file it writes: its
# FOND and two NFNTs, the outline it shares with Regular installed
# (measured 2026-12-12; DECISIONS.md 2026-11-11, *what the Installer wrote*).
GXLEFT = {"tektonplus": {(b"FOND", 15091), (b"NFNT", 25483),
                         (b"NFNT", 25484)}}
FAILS = []
LISTRE = re.compile(rb"^f +(\d+) +(\d+) ([0-9a-f]{8})/([0-9a-f]{8}) "
                    rb"([0-9a-f]{4}) (.*)$")


def fail(msg):
    FAILS.append(msg)
    print("  FAIL", msg)


def run(cmd, **kw):
    kw.setdefault("timeout", 600)
    return subprocess.run(cmd, capture_output=True, **kw)


def sha(b):
    return hashlib.sha256(b).hexdigest()


def records(data):
    """The record table, read here independently of the engine."""
    n = struct.unpack(">H", data[0x1a:0x1c])[0]
    out = []
    for i in range(n):
        r = data[0x24 + i * 0x80:0x24 + (i + 1) * 0x80]
        dl, do, dc = struct.unpack(">III", r[0x3c:0x48])
        rl, ro, rc = struct.unpack(">III", r[0x4c:0x58])
        out.append(dict(at=0x24 + i * 0x80,
                        name=r[7:7 + min(r[6], 31)],
                        type=r[0x26:0x2a], creator=r[0x2a:0x2e],
                        flags=struct.unpack(">H", r[0x36:0x38])[0],
                        data=(dl if dc else 0, do, dc),
                        rsrc=(rl if rc else 0, ro, rc)))
    return out


def ours(mx, path, out):
    """The engine's forks by record index: [(data, rsrc)], or None."""
    # A crash is no refusal (tools/cliexit.py): the suite ends there.
    lst = cliexit.guard(run([mx, "l", "--finder", "--raw-names", path]),
                        "run_tome")
    if lst.returncode != 0:
        return None
    rows = [m for m in map(LISTRE.match, lst.stdout.split(b"\n")) if m]
    x = cliexit.guard(run([mx, "x", "--raw-names", "-o", out, path]),
                      "run_tome")
    if x.returncode != 0:
        # Each entry refused is named; the rest are still graded.
        for line in x.stderr.decode("mac_roman").splitlines():
            fail("%s: %s" % (os.path.basename(path), line.strip()))
    got = []
    for m in rows:
        p = os.path.join(out.encode(), m.group(6).replace(b"/", b":"))
        got.append((readf(p), readf(p + b".rsrc"), m))
    return got


def readf(p):
    try:
        with open(p, "rb") as f:
            return f.read()
    except OSError:
        return None


def adf_rsrc(blob):
    """Entry 2 of an AppleDouble file."""
    n = struct.unpack(">H", blob[24:26])[0] if len(blob) >= 26 else 0
    for i in range(n):
        eid, off, ln = struct.unpack(">III", blob[26 + 12 * i:38 + 12 * i])
        if eid == 2:
            return blob[off:off + ln]
    return b""


def same_name(raw, nm):
    """deark's file name for a record's name: MacRoman to UTF-8, the
    characters a file name cannot hold replaced by '_'
    (reference/deark/src/deark-util.c). Its Tome module keeps a trailing
    space (" PowerBook Display ", measured)."""
    want = raw.decode("mac_roman")
    return len(want) == len(nm) and \
        all(a == b or b == "_" for a, b in zip(want, nm))


def deark_forks(deark, path, out, recs):
    """{record index: {'data'|'rsrc': bytes}} for every fork deark wrote.
    deark numbers the FILES it writes — a data fork and an AppleDouble file
    each — so they are matched to records by name, in order; and a fork it
    reported failing is not taken, whatever it wrote."""
    r = run([deark, "-m", "tome", "-od", out, "-o", "x", path])
    errs = (r.stdout + r.stderr).decode("utf-8", "replace")
    failed, badsum, last = {}, set(), None
    for line in errs.splitlines():
        m = re.search(r"Decompression failed for file (.*)\[(data|rsrc) fork\]"
                      r": (.*)$", line)
        if m:
            failed[(m.group(1), m.group(2))] = m.group(3).strip()
        m = re.search(r"Writing .*/(x\.\d{3,}\..*)$", line)
        if m:
            last = m.group(1)
        # deark's own checksum refusing what it wrote, after the file the
        # fork went to: a text-codec block it read as InstaCompOne
        # (DECISIONS.md 2026-12-13, *the bound deark guessed*).
        m = re.search(r"Checksum failed \[(data|rsrc)\]", line)
        if m and last:
            badsum.add((last, m.group(1)))
    files = []
    for f in os.listdir(out):
        m = re.match(r"^x\.(\d{3,})\.(.*)$", f)
        if m:
            files.append((int(m.group(1)), m.group(2), f))
    files.sort()
    got, i = {}, 0
    for _, nm, f in files:
        adf = nm.endswith(".adf")
        if adf:
            nm = nm[:-4]
        while i < len(recs) and not same_name(recs[i]["name"], nm):
            i += 1
        if i == len(recs):
            fail("%s: deark wrote %r, which no record names"
                 % (os.path.basename(path), f))
            break
        fork = "rsrc" if adf else "data"
        if (f, fork) in badsum:
            got.setdefault(i, {})[fork + "_why"] = "deark's checksum failed"
        elif (recs[i]["name"].decode("mac_roman"), fork) not in failed:
            blob = open(os.path.join(out, f), "rb").read()
            got.setdefault(i, {})[fork] = adf_rsrc(blob) if adf else blob
        if adf:
            i += 1
    for i, r in enumerate(recs):
        for fork in ("data", "rsrc"):
            why = failed.get((r["name"].decode("mac_roman"), fork))
            if why:
                got.setdefault(i, {})[fork + "_why"] = why
    return got


# --- resource forks, resource by resource --------------------------------

def resources(r):
    """{(type, id): (attributes, name, bytes)}, or None if not a fork."""
    if r is None or len(r) < 16:
        return {} if r == b"" else None
    try:
        do, mo, _, ml = struct.unpack(">IIII", r[:16])
        m = r[mo:mo + ml]
        tl, nl = struct.unpack(">HH", m[24:28])
        t = m[tl:]
        out = {}
        for i in range(struct.unpack(">H", t[:2])[0] + 1):
            ty, c, off = struct.unpack(">4sHH", t[2 + 8 * i:10 + 8 * i])
            for j in range(c + 1):
                rid, no, a = struct.unpack(">hhI",
                                           t[off + 12 * j:off + 12 * j + 8])
                o = do + (a & 0xffffff)
                nm = b"" if no == -1 else \
                    m[nl + no + 1:nl + no + 1 + m[nl + no]]
                ln = struct.unpack(">I", r[o:o + 4])[0]
                out[(ty, rid)] = (a >> 24, nm, r[o + 4:o + 4 + ln])
        return out
    except (struct.error, IndexError):
        return None


# --- the installed System 7.5.5 ------------------------------------------

class Volume:
    """hfsutils over one image, with a scratch HOME for its .hcwd. `strict`:
    this disk holds what Apple's Installer installed out of these very
    Tomes, so any difference between a file of one release is a failure."""

    name = "System 7.5.5"
    strict = True

    def __init__(self, img, home):
        self.env = dict(os.environ, HOME=home)
        r = run(["hmount", img], env=self.env)
        self.ok = r.returncode == 0
        self.index = {}
        if not self.ok:
            return
        ls = run(["hls", "-R", "-l"], env=self.env).stdout
        d = b""
        for line in ls.split(b"\n"):
            if line.startswith(b":") and line.endswith(b":"):
                d = line
                continue
            m = re.match(rb"^f\s+(.{4})/(.{4})\s+\d+\s+\d+\s+\w{3}\s+\d+\s+"
                         rb"\S+ (.*)$", line)
            if m:
                self.index.setdefault((m[3], m[1], m[2]), []).append(d + m[3])

    def lookup(self, rec):
        return self.index.get((rec["name"], rec["type"], rec["creator"]), [])

    def label(self, hp):
        return hp.decode("mac_roman")

    def forks(self, hpath, tmp):
        dst = os.path.join(tmp, "inst.bin")
        if os.path.exists(dst):
            os.unlink(dst)
        run([b"hcopy", b"-m", hpath, dst.encode()], env=self.env)
        mb = readf(dst)
        if not mb or len(mb) < 128:
            return None, None
        dl, rl = struct.unpack(">II", mb[83:91])
        return mb[128:128 + dl], mb[128 + ((dl + 127) // 128) * 128:][:rl]

    def close(self):
        if self.ok:
            run(["humount"], env=self.env)


class OS9Volume:
    """The Mac OS 9 image's HFS Plus volume, both forks through
    tools/hfsplus.py, whose own control agrees with 7-Zip on every file of
    it. A LATER release than the Tomes here: equal bytes grade a fork, and a
    difference fails only between two copies of one 'vers' 1. Resources
    are compared without 'vers' 2, the release's own stamp."""

    name = "Mac OS 9"
    strict = False

    def __init__(self, img):
        sys.path.insert(0, os.path.join(ROOT, "tools"))
        import hfsplus
        self.v = hfsplus.Volume(img)
        self.ok = True
        self.index = {}
        for p, (ty, cr, _, _) in self.v.files.items():
            leaf = p.rsplit(":", 1)[-1]
            self.index.setdefault((leaf, ty, cr), []).append(p)

    def lookup(self, rec):
        name = unicodedata.normalize("NFC", rec["name"].decode("mac_roman"))
        return self.index.get((name, rec["type"], rec["creator"]), [])

    def label(self, p):
        return p

    def forks(self, p, tmp):
        try:
            return self.v.forks(p)[2:]
        except ValueError:
            return None, None

    def close(self):
        pass


def vers1(res):
    v = (res or {}).get((b"vers", 1))
    return v[2] if v else None


def installed_verdict(vol, rec, mine, tmp):
    """{'data'|'rsrc': 'equal' | 'release' | 'absent' | a failure string}
    for the forks the record has: a data fork byte for byte, a resource
    fork resource for resource (the map's header holds the Resource
    Manager's run-time fields). 'release' is a difference between two
    releases of the file: their 'vers' 1 differ, or on a non-strict volume
    neither says."""
    forks = [f for f in ("data", "rsrc") if rec[f][2]]
    out = {f: "absent" for f in forks}
    A = resources(mine[1] or b"")
    for hp in vol.lookup(rec):
        d, r = vol.forks(hp, tmp)
        if d is None:
            continue
        B = resources(r)
        same = vers1(A) == vers1(B) and (vol.strict or vers1(A) is not None)
        if not vol.strict and A is not None and B is not None:
            # 'vers' 2 is the package's version, the release the file
            # shipped in: Mac OS 9 restamps it on files it carries
            # unchanged (measured: the only resource of 68 files that
            # differs), so a later release is compared without it.
            A = {k: x for k, x in A.items() if k != (b"vers", 2)}
            B = {k: x for k, x in B.items() if k != (b"vers", 2)}
        for f in forks:
            if out[f] == "equal":
                continue
            if f == "data":
                ok = d == (mine[0] or b"")
                why = "data fork differs from %s" % vol.label(hp)
            else:
                ok = A is not None and B is not None and A == B
                diff = sorted(k for k in set(A or {}) | set(B or {})
                              if (A or {}).get(k) != (B or {}).get(k))
                why = "resources differ from %s: %r" % (vol.label(hp),
                                                        diff[:6])
            out[f] = "equal" if ok else (why if same else "release")
    return out


# --- sections --------------------------------------------------------------

def grade(mx, deark, tomes, work, vols):
    tot = dict(deark=0, nodeark=0, ungraded=0)
    for v in vols:
        tot[v.name] = tot[v.name + " release"] = 0
    for t in tomes:
        base = os.path.basename(t)
        recs = records(open(t, "rb").read())
        a, b = os.path.join(work, "ours"), os.path.join(work, "deark")
        for d in (a, b):
            shutil.rmtree(d, ignore_errors=True)
            os.makedirs(d)
        got = ours(mx, t, a)
        if got is None or len(got) != len(recs):
            fail("%s: the engine listed or extracted %s of %d records"
                 % (base, None if got is None else len(got), len(recs)))
            continue
        dk = deark_forks(deark, t, b, recs)
        for i, (rec, (od, orr, m)) in enumerate(zip(recs, got)):
            tag = "%s #%d %r" % (base, i, rec["name"].decode("mac_roman"))
            if m.group(3) != rec["type"].hex().encode() or \
               m.group(4) != rec["creator"].hex().encode() or \
               int(m.group(5), 16) != rec["flags"]:
                fail("%s: type/creator/flags %r" % (tag, m.groups()[2:5]))
            mine = (od or b"", orr or b"")
            if len(mine[0]) != rec["data"][0] or len(mine[1]) != rec["rsrc"][0]:
                fail("%s: lengths %d/%d, the record says %d/%d"
                     % (tag, len(mine[0]), len(mine[1]), rec["data"][0],
                        rec["rsrc"][0]))
            open_forks = set()
            for fork, k in (("data", 0), ("rsrc", 1)):
                if rec[fork][2] == 0:
                    continue
                theirs = dk.get(i, {}).get(fork)
                if theirs is None:
                    tot["nodeark"] += 1
                    open_forks.add(fork)
                elif theirs != mine[k]:
                    fail("%s %s: differs from deark" % (tag, fork))
                else:
                    tot["deark"] += 1
            for v in vols:
                for f, verdict in installed_verdict(v, rec, mine,
                                                    work).items():
                    if verdict == "equal":
                        if f in open_forks:
                            tot[v.name] += 1
                        open_forks.discard(f)
                    elif verdict == "release":
                        tot[v.name + " release"] += 1
                    elif verdict != "absent":
                        fail("%s: %s" % (tag, verdict))
            tot["ungraded"] += len(open_forks)
    print("  deark: %(deark)d forks equal; %(nodeark)d it cannot decode"
          % tot)
    for v in vols:
        print("  installed, %s: %d forks deark could not grade equal; %d "
              "forks another release" % (v.name, tot[v.name],
                                         tot[v.name + " release"]))
    print("  %(ungraded)d forks graded by no reader, by the exact end alone"
          % tot)
    return tot


def damage(mx, t, work):
    data = bytearray(open(t, "rb").read())
    recs = records(bytes(data))
    good = run([mx, "t", t]).returncode
    if good != 0:
        fail("%s: the undamaged Tome does not test clean" % os.path.basename(t))
    spans = [(r[f][1], r[f][2]) for r in recs for f in ("data", "rsrc")
             if r[f][2]]
    p = os.path.join(work, "damaged")
    changed = refused = 0
    for off, ln in spans:
        for k in range(0, ln, 61):
            d = bytearray(data)
            d[off + k] ^= 0x5A
            open(p, "wb").write(d)
            try:
                r = run([mx, "t", p], timeout=60)
            except subprocess.TimeoutExpired:
                fail("%s: a changed byte at %d hangs" % (t, off + k))
                continue
            changed += 1
            refused += r.returncode != 0
            if r.returncode < 0 or b"Sanitizer" in r.stderr:
                fail("%s: a changed byte at %d crashes: %r"
                     % (t, off + k, r.stderr[-200:]))
    cuts = 0
    for cut in list(range(1, len(data), 997)) + [len(data) - 1]:
        open(p, "wb").write(data[:cut])
        r = run([mx, "t", p], timeout=60)
        if r.returncode < 0 or b"Sanitizer" in r.stderr:
            fail("%s cut at %d: crashes" % (os.path.basename(t), cut))
        elif r.returncode == 0 and any(
                f[1] + f[2] > cut for rr in recs
                for f in (rr["data"], rr["rsrc"]) if f[2]):
            fail("%s cut at %d: exit 0 with a fork past the cut"
                 % (os.path.basename(t), cut))
        cuts += 1
    print("  %s: %d changed bytes, %d refused (the rest "
          "not noticed); %d cuts"
          % (os.path.basename(t), changed, refused, cuts))
    if refused * 10 < changed * 9:
        fail("%s: only %d of %d changed bytes refused; Apple's checksum "
             "should refuse over 90%%" % (os.path.basename(t), refused, changed))


def deark_bin():
    return DEARK[0]


DEARK = [None]


def controls(mx, t, work):
    before = len(FAILS)
    data = bytearray(open(t, "rb").read())
    recs = records(bytes(data))
    # A record claiming one byte more than its stream has: the output is
    # complete with a byte of input left, which the exact end refuses. (A
    # record claiming one byte LESS is accepted, and must be: the format's
    # end rule drops a token that runs past the stream as padding and fills
    # the fork with zeros — no stream of the 1,201 here needs it, and the
    # specification's author saw forks that do.)
    pick = None
    for r in recs:
        for fork in ("data", "rsrc"):
            if r[fork][2] and r[fork][1] + r[fork][2] < len(data):
                pick = (r, fork)
    if pick is None:
        fail("CONTROL: no fork with a byte after its stream")
        return
    rec, fork = pick
    d = bytearray(data)
    at = rec["at"] + (0x44 if fork == "data" else 0x54)
    d[at:at + 4] = struct.pack(">I", rec[fork][2] + 1)
    p = os.path.join(work, "long")
    open(p, "wb").write(d)
    why = cliexit.refusal(run([mx, "t", p]))
    if why:
        fail("CONTROL: a stream one byte longer than its tokens: %s" % why)
    # Apple's checksum: one bit of a record's stored value, the stream
    # untouched, must be refused. With the comparison off it decodes clean.
    d = bytearray(data)
    d[rec["at"] + (0x48 if fork == "data" else 0x58) + 3] ^= 1
    open(p, "wb").write(d)
    why = cliexit.refusal(run([mx, "t", p]), "checksum")
    if why:
        fail("CONTROL: a changed stored checksum: %s" % why)
    # The two comparisons see one changed byte: deark's fork against the
    # engine's, and the resource-by-resource one, inside a resource.
    a, b = os.path.join(work, "c-ours"), os.path.join(work, "c-deark")
    for x in (a, b):
        shutil.rmtree(x, ignore_errors=True)
        os.makedirs(x)
    got = ours(mx, t, a)
    dk = deark_forks(deark_bin(), t, b, recs)
    i = next((i for i in dk if dk[i].get("rsrc")), None)
    if got is None or i is None:
        fail("CONTROL: no fork both decoders wrote")
        return
    mine = bytearray(got[i][1])
    res = resources(bytes(mine))
    (ty, rid), (_, _, body) = next((k, v) for k, v in res.items() if v[2])
    at = bytes(mine).find(body)
    mine[at] ^= 1
    if dk[i]["rsrc"] == bytes(mine):
        fail("CONTROL: deark's fork and one changed byte compare equal")
    if resources(bytes(mine)) == res:
        fail("CONTROL: a changed byte in %r %d is invisible resource for "
             "resource" % (ty, rid))
    if len(FAILS) == before:
        print("  controls: a stream with a byte left refused; both "
              "comparisons see one byte")


# ---- 4. 'part' resources ----------------------------------------------

FFIL, DMOV = b"FFIL", b"DMOV"


def fond_shape(f):
    """A FOND as the Installer may rewrite it: its 52-byte header, the
    association table as a sorted list of (size, style) with the ids left
    out, and what follows the table (Inside Macintosh: Text, *The Font
    Association Table*). The Installer renumbers the ids and sorts the
    entries (measured, DECISIONS.md 2026-11-11, *the parts the Installer
    expands*); nothing else may differ."""
    n = struct.unpack(">H", f[52:54])[0] + 1
    ents = sorted(struct.unpack(">hh", f[54 + 6 * i:58 + 6 * i])
                  for i in range(n))
    return f[:52], ents, f[54 + 6 * n:]


def fond_ids(f):
    n = struct.unpack(">H", f[52:54])[0] + 1
    return [struct.unpack(">hhh", f[54 + 6 * i:60 + 6 * i]) for i in range(n)]


def suitcase_verdict(ours, theirs, left=()):
    """None if `ours` is the installed suitcase but for the FONDs'
    association ids and their order, or the first difference. Every font
    resource must be one of the installed ones byte for byte, and every
    installed one ours. `left`: resources of ours, by (type, id), that the
    Installer is known to leave out of every file it installs."""
    A, B = resources(ours), resources(theirs)
    if A is None or B is None:
        return "not a resource fork"
    A = {k: v for k, v in A.items() if k not in left}
    fa = [v[2] for k, v in A.items() if k[0] == b"FOND"]
    fb = [v[2] for k, v in B.items() if k[0] == b"FOND"]
    if not fa or len(fa) != len(fb):
        return "%d and %d FONDs" % (len(fa), len(fb))
    if sorted(map(fond_shape, fa)) != sorted(map(fond_shape, fb)):
        return "a FOND differs beyond its association ids"
    named = [(b"sfnt" if e[0] == 0 else b"NFNT", e[2])
             for f in fa for e in fond_ids(f)]
    for k in A:
        if k[0] in (b"sfnt", b"NFNT") and named.count(k) != 1:
            return "%r %d is named by %d association entries" % (
                k[0], k[1], named.count(k))
    for k in named:
        if k not in A:
            return "an association entry names no %r %d" % k
    fonts = lambda R: sorted(v[2] for k, v in R.items()
                             if k[0] in (b"sfnt", b"NFNT"))
    if fonts(A) != fonts(B):
        return "the font resources differ"
    extra = sorted(k for k in A if k[0] not in (b"FOND", b"sfnt", b"NFNT"))
    if extra:
        return "resources beside the family's: %r" % extra
    return None


def suitcase_controls(ours, theirs):
    """Controls: one byte of a font, and one association id."""
    A = resources(ours)
    k = next(k for k in A if k[0] == b"sfnt")
    body = A[k][2]
    bad = bytearray(ours)
    bad[bytes(bad).find(body) + len(body) // 2] ^= 1
    if suitcase_verdict(bytes(bad), theirs) is None:
        fail("CONTROL: a changed byte in %r is invisible" % (k,))
    f = next(v[2] for kk, v in A.items() if kk[0] == b"FOND")
    bad = bytearray(ours)
    at = bytes(bad).find(f) + 58
    bad[at] ^= 0x40
    if suitcase_verdict(bytes(bad), theirs) is None:
        fail("CONTROL: an association id naming nothing passes")


def parts(mx, fixtures, work, vol):
    """A Tome's resource fork holding 'part's: each iFND comes out as a
    suitcase of its own, which must be what Apple's Installer installed
    in the Fonts folder of the System 7.5.5 disk, resource for resource,
    but for the FOND's association ids and their order; the package's
    resources go nowhere; and two controls must fail."""
    for fx in fixtures:
        base = os.path.basename(fx)
        out = os.path.join(work, "parts")
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        r = run([mx, "x", "-o", out, fx])
        if r.returncode != 0:
            fail("%s: exit %d: %s" % (base, r.returncode, r.stderr[-200:]))
            continue
        mb = readf(fx)
        name = mb[2:2 + mb[1]]
        dl, rl = struct.unpack(">II", mb[83:91])
        recs = records(mb[128:128 + dl])
        tome = {x["name"].decode("mac_roman").replace("/", ":") for x in recs}
        made = sorted(f[:-5] for f in os.listdir(out)
                      if f.endswith(".rsrc") and f[:-5] not in tome)
        if name.decode("mac_roman") in made or \
                os.path.exists(os.path.join(out, name.decode("mac_roman"))):
            fail("%s: the package itself came out, or was left" % base)
        rsrc = mb[128 + ((dl + 127) // 128) * 128:][:rl]
        ifnd = sorted(v[1].decode("mac_roman") for k, v in
                      (resources(rsrc) or {}).items() if k[0] == b"iFND")
        if made != ifnd:
            fail("%s: %r came out, the iFNDs are %r" % (base, made, ifnd))
        graded = 0
        for fam in made:
            ours = readf(os.path.join(out, fam + ".rsrc"))
            hits = vol.index.get((fam.encode("mac_roman"), FFIL, DMOV),
                                 []) if vol else []
            if not hits:
                print("  %s: no installed %s here, not graded" % (base, fam))
                continue
            _, theirs = vol.forks(hits[0], work)
            why = suitcase_verdict(ours, theirs)
            if why:
                fail("%s: %s: %s" % (base, fam, why))
                continue
            graded += 1
            if graded == 1:
                suitcase_controls(ours, theirs)
        print("  %s: %d families out, %d equal what Apple's Installer "
              "installed but for the FOND's ids" % (base, len(made), graded))
        if vol and graded != len(made):
            fail("%s: %d of %d families graded" % (base, graded, len(made)))


def ircp_fonts(mx, work):
    """QuickDraw GX 1.1.3's font packages, `ircp` files whose resource fork
    holds the parts: each comes out as one suitcase under the package's
    name, empty data fork, which must be the one Apple's Installer put in
    the Fonts folder (GXDIR), but for the FOND's association ids and their
    order, with the package's own STR and vers left out."""
    if not os.path.isdir(GXDIR):
        print("  SKIPPED: no QuickDraw GX install at %s "
              "(tools/vmac/README.md says how it is made)" % GXDIR)
        return
    graded = 0
    for key in GXFONTS:
        fx = os.path.join(FIXDIR, "ircp-wild-%s.bin" % key)
        mb = readf(fx)
        if not mb:
            fail("no %s" % fx)
            continue
        name = mb[2:2 + mb[1]].decode("mac_roman")
        inst = readf(os.path.join(GXDIR, name + ".bin"))
        if not inst:
            fail("%s: no installed %s in %s" % (key, name, GXDIR))
            continue
        dl, rl = struct.unpack(">II", inst[83:91])
        theirs = inst[128 + ((dl + 127) // 128) * 128:][:rl]
        out = os.path.join(work, "ircp")
        shutil.rmtree(out, ignore_errors=True)
        os.makedirs(out)
        r = run([mx, "x", "-o", out, fx])
        if r.returncode != 0:
            fail("%s: exit %d: %s" % (key, r.returncode, r.stderr[-200:]))
            continue
        got = sorted(os.listdir(out))
        if got != [name, name + ".rsrc"] or \
                os.path.getsize(os.path.join(out, name)):
            fail("%s: %r came out, not one suitcase %r" % (key, got, name))
            continue
        ours = readf(os.path.join(out, name + ".rsrc"))
        why = suitcase_verdict(ours, theirs, GXLEFT.get(key, ()))
        if why:
            fail("%s: %s" % (key, why))
            continue
        graded += 1
        if graded == 1:
            suitcase_controls(ours, theirs)
    print("  %d of %d GX families equal what Apple's Installer installed "
          "but for the FOND's ids" % (graded, len(GXFONTS)))


# --- section 6: the two ircp packages no install here holds whole ----------

# El Mac 7's CD (`~/.cache/macextract/elmac7/`), the source of every
# `ircp-wild-*` fixture: its other files carry many of these resources
# stored plain, as the System 7.5.5 disk's do. Partition 1 is its HFS volume.
ELMAC7 = os.path.expanduser(os.environ.get(
    "UNC_ELMAC7", "~/.cache/macextract/elmac7/El Mac 7.iso"))

# What Network Software Installer 1.5.1's own Installer wrote on System
# 7.0.1, A/ROSE and TokenTalk included, as MacBinary
# (`~/.cache/macextract/specimens/nsi151-installed/README.txt` says how).
NSIDIR = os.path.expanduser(os.environ.get(
    "UNC_NSI_INSTALLED", "~/.cache/macextract/specimens/nsi151-installed"))

# Each resource of the two packages' output that Apple shipped stored
# plain, by (output file, type, id), under the file that holds that copy:
# what NSI 1.5.1's Installer installed first, then the System 7.5.5 disk's
# System Folder, then El Mac 7's other files (2026-12-14; DECISIONS.md, *the
# network items Apple shipped twice*). The fixture's own file on the CD is
# not a source; the other package, `Actualización Tomo 1`, is, its
# resources being stored plain.
IRCP_REFS = {
    'networkitems': {
        ('nsi151', 'A:ROSE.bin'): [
            ('A:ROSE', 'DRVR', 52),
            ('A:ROSE', 'INIT', 1),
            ('A:ROSE', 'aipc', 2),
            ('A:ROSE', 'aipc', 1),
            ('A:ROSE', 'dwnl', 1),
            ('A:ROSE', 'tslo', 1),
            ('A:ROSE', 'cnfg', 0),
            ('A:ROSE', 'rt0a', 10),
            ('A:ROSE', 'rt0a', 11),
            ('A:ROSE', 'rt0a', 13),
            ('A:ROSE', 'rt0a', 25),
            ('A:ROSE', 'rt0a', 24),
            ('A:ROSE', 'rt0a', 30),
            ('A:ROSE', 'rt0a', 38),
            ('A:ROSE', 'rt0a', 52),
            ('A:ROSE', 'rt0a', 105),
            ('A:ROSE', 'rt0a', 28),
            ('A:ROSE', 'rt0a', 261),
            ('A:ROSE', 'rt0a', 441),
            ('A:ROSE', 'rt1a', 10),
            ('A:ROSE', 'rt1a', 11),
            ('A:ROSE', 'rt1a', 13),
            ('A:ROSE', 'rt1a', 25),
            ('A:ROSE', 'rt1a', 24),
            ('A:ROSE', 'rt1a', 30),
            ('A:ROSE', 'rt1a', 38),
            ('A:ROSE', 'rt1a', 52),
            ('A:ROSE', 'rt1a', 105),
            ('A:ROSE', 'rt1a', 28),
            ('A:ROSE', 'rt1a', 261),
            ('A:ROSE', 'rt1a', 441),
            ('A:ROSE', 'rt2a', 10),
            ('A:ROSE', 'rt2a', 11),
            ('A:ROSE', 'rt2a', 13),
            ('A:ROSE', 'rt2a', 25),
            ('A:ROSE', 'rt2a', 24),
            ('A:ROSE', 'rt2a', 30),
            ('A:ROSE', 'rt2a', 38),
            ('A:ROSE', 'rt2a', 52),
            ('A:ROSE', 'rt2a', 105),
            ('A:ROSE', 'rt2a', 28),
            ('A:ROSE', 'rt2a', 261),
            ('A:ROSE', 'rt2a', 441),
            ('A:ROSE', 'stra', 10),
            ('A:ROSE', 'stra', 11),
            ('A:ROSE', 'stra', 13),
            ('A:ROSE', 'stra', 25),
            ('A:ROSE', 'stra', 24),
            ('A:ROSE', 'stra', 30),
            ('A:ROSE', 'stra', 38),
            ('A:ROSE', 'stra', 52),
            ('A:ROSE', 'stra', 105),
            ('A:ROSE', 'stra', 28),
            ('A:ROSE', 'stra', 261),
            ('A:ROSE', 'stra', 441),
            ('A:ROSE', 'hlta', 10),
            ('A:ROSE', 'hlta', 11),
            ('A:ROSE', 'hlta', 13),
            ('A:ROSE', 'hlta', 25),
            ('A:ROSE', 'hlta', 24),
            ('A:ROSE', 'hlta', 30),
            ('A:ROSE', 'hlta', 38),
            ('A:ROSE', 'hlta', 52),
            ('A:ROSE', 'hlta', 105),
            ('A:ROSE', 'hlta', 28),
            ('A:ROSE', 'hlta', 261),
            ('A:ROSE', 'hlta', 441),
            ('A:ROSE', 'adma', 10),
            ('A:ROSE', 'adma', 11),
            ('A:ROSE', 'adma', 13),
            ('A:ROSE', 'adma', 25),
            ('A:ROSE', 'adma', 24),
            ('A:ROSE', 'adma', 30),
            ('A:ROSE', 'adma', 38),
            ('A:ROSE', 'adma', 52),
            ('A:ROSE', 'adma', 105),
            ('A:ROSE', 'adma', 28),
            ('A:ROSE', 'adma', 261),
            ('A:ROSE', 'adma', 441),
            ('A:ROSE', 'DMRP', 0),
            ('A:ROSE', 'DMRP', 1),
            ('A:ROSE', 'DMRP', 2),
            ('A:ROSE', 'DMRP', 3),
            ('A:ROSE', 'BNDL', 128),
            ('A:ROSE', 'FREF', 128),
            ('A:ROSE', 'ICN#', 128),
            ('A:ROSE', 'icl8', 128),
            ('A:ROSE', 'icl4', 128),
            ('A:ROSE', 'ics#', 128),
            ('A:ROSE', 'ics8', 128),
            ('A:ROSE', 'ics4', 128),
            ('A:ROSE', 'fnml', 128),
            ('A:ROSE', 'AIPC', 0),
            ('A:ROSE', 'aipn', 4866),
            ('A:ROSE', 'aipn', 4860),
            ('A:ROSE', 'aipn', 4870),
            ('A:ROSE', 'STR#', 128),
            ('A:ROSE', 'sysz', 0),
            ('A:ROSE', 'vers', 1),
            ('A:ROSE', 'vers', 2),
            ('TokenTalk Parts', 'vers', 2),
        ],
        ('755', ':System Folder:System'): [
            ('Compressed Network Items', 'ltlk', 4),
            ('Compressed Network Items', 'ltlk', 5),
            ('Compressed Network Items', 'lefT', 0),
            ('Compressed Network Items', 'iopc', 127),
            ('Compressed Network Items', 'iopc', 128),
            ('Compressed Network Items', 'STR#', -16408),
            ('Compressed Network Items', 'DRVR', 127),
            ('Compressed Network Items', 'AINI', 30),
            ('Compressed Network Items', 'AINI', 30000),
            ('Compressed Network Items', 'AINI', 32000),
            ('Compressed Network Items', 'ROvr', 0),
        ],
        ('nsi151', 'TokenTalk Prep.bin'): [
            ('Compressed Network Items', 'ttut', 11),
            ('Compressed Network Items', 'ttut', 52),
            ('Compressed Network Items', 'llc ', 11),
            ('Compressed Network Items', 'llc ', 52),
            ('TokenTalk Parts', 'vers', 1),
            ('TokenTalk Parts', 'ttpp', 0),
            ('TokenTalk Parts', 'BNDL', -4032),
            ('TokenTalk Parts', 'FREF', -4031),
            ('TokenTalk Parts', 'FREF', -4030),
            ('TokenTalk Parts', 'ICN#', -4031),
            ('TokenTalk Parts', 'ICN#', -4030),
            ('TokenTalk Parts', 'icl8', -4031),
            ('TokenTalk Parts', 'icl8', -4030),
            ('TokenTalk Parts', 'icl4', -4031),
            ('TokenTalk Parts', 'icl4', -4030),
            ('TokenTalk Parts', 'ics8', -4031),
            ('TokenTalk Parts', 'ics8', -4030),
            ('TokenTalk Parts', 'ics4', -4031),
            ('TokenTalk Parts', 'ics4', -4030),
            ('TokenTalk Parts', 'ics#', -4031),
            ('TokenTalk Parts', 'ics#', -4030),
            ('TokenTalk Parts', 'STR ', -4030),
            ('TokenTalk Parts', 'llcp', -1),
            ('TokenTalk Parts', 'llc1', 0),
            ('TokenTalk Parts', 'llc1', 1),
            ('TokenTalk Parts', 'llc1', 2),
            ('TokenTalk Parts', 'llc1', 3),
            ('TokenTalk Parts', 'llc2', 0),
            ('TokenTalk Parts', 'llc2', 1),
            ('TokenTalk Parts', 'llc2', 2),
            ('TokenTalk Parts', 'llc2', 3),
            ('TokenTalk Parts', 'llc2', 4),
            ('TokenTalk Parts', 'llc2', 5),
            ('TokenTalk Parts', 'llc2', 6),
            ('TokenTalk Parts', 'llc2', 7),
            ('TokenTalk Parts', 'tnd1', 0),
            ('TokenTalk Parts', 'tnd1', 1),
            ('TokenTalk Parts', 'tnd1', 2),
            ('TokenTalk Parts', 'ttut', 0),
        ],
        ('nsi151', 'System.bin'): [
            ('Compressed Network Items', 'STR#', -16504),
            ('Compressed Network Items', 'STR#', -16503),
            ('Compressed Network Items', 'DRVR', 125),
        ],
        ('elmac7', ':Actualiz. 2.0 para Sistema 7.5:Actualiz. 2.0 para Sistema 7.5:Inst 7.5 Update 2.0 E :Actualización 2.0 - 1:Actualización Tomo 1'): [
            ('Compressed Network Items', 'DRVR', 9),
        ],
        ('elmac7', ':Actualiz. 2.0 para Sistema 7.5:Actualiz. 2.0 para Sistema 7.5:Inst 7.5 Update 2.0 E :Actualización 2.0 - 13:Network Software Installer:AppleTalk Files:Compressed Network Items'): [
            ('Compressed Network Items', 'vers', 1),
        ],
        ('755', ':files:Updates:System 7.5.5 Update - 1:Tome1'): [
            ('Compressed Network Items', 'ics8', -16455),
            ('Compressed Network Items', 'ics4', -16455),
            ('Compressed Network Items', 'ics#', -16455),
            ('Compressed Network Items', 'ICN#', -16455),
            ('Compressed Network Items', 'icl8', -16455),
            ('Compressed Network Items', 'icl4', -16455),
        ],
    },
    'update1': {
        ('755', ':System Folder:System'): [
            ('Actualización Tomo 1', 'DRVR', 126),
            ('Actualización Tomo 1', 'DRVR', 10),
            ('Actualización Tomo 1', 'DRVR', -20066),
            ('Actualización Tomo 1', 'drvr', 9),
            ('Actualización Tomo 1', 'lmgr', 0),
            ('Actualización Tomo 1', 'lmgr', 1),
            ('Actualización Tomo 1', 'AINI', 30),
            ('Actualización Tomo 1', 'AINI', 32000),
            ('Actualización Tomo 1', 'AINI', 30000),
            ('Actualización Tomo 1', 'otdr', 9),
            ('Actualización Tomo 1', 'otlm', 9),
            ('Actualización Tomo 1', 'lefT', 0),
            ('Actualización Tomo 1', 'atlk', 1),
            ('Actualización Tomo 1', 'atlk', 3),
            ('Actualización Tomo 1', 'iopc', 128),
            ('Actualización Tomo 1', 'iopc', 127),
            ('Actualización Tomo 1', 'ltlk', 0),
            ('Actualización Tomo 1', 'ltlk', 1),
            ('Actualización Tomo 1', 'ltlk', 2),
            ('Actualización Tomo 1', 'ltlk', 3),
            ('Actualización Tomo 1', 'ltlk', 6),
            ('Actualización Tomo 1', 'ltlk', 7),
            ('Actualización Tomo 1', 'ltlk', 8),
            ('Actualización Tomo 1', 'ltlk', 9),
            ('Actualización Tomo 1', 'itlk', 11),
            ('Actualización Tomo 1', 'itlk', 28),
            ('Actualización Tomo 1', 'KCHR', 8),
            ('Actualización Tomo 1', 'KCHR', 11),
            ('Actualización Tomo 1', 'KCHR', 28),
            ('Actualización Tomo 1', 'KCHR', 80),
            ('Actualización Tomo 1', 'KCHR', 87),
            ('Actualización Tomo 1', 'kcs#', 8),
            ('Actualización Tomo 1', 'kcs#', 11),
            ('Actualización Tomo 1', 'kcs#', 28),
            ('Actualización Tomo 1', 'kcs#', 80),
            ('Actualización Tomo 1', 'kcs#', 87),
            ('Actualización Tomo 1', 'kcs4', 8),
            ('Actualización Tomo 1', 'kcs4', 11),
            ('Actualización Tomo 1', 'kcs4', 28),
            ('Actualización Tomo 1', 'kcs4', 80),
            ('Actualización Tomo 1', 'kcs4', 87),
            ('Actualización Tomo 1', 'DLOG', -20065),
            ('Actualización Tomo 1', 'wart', 1),
            ('Actualización Tomo 1', 'wart', 2),
        ],
        ('nsi151', 'System.bin'): [
            ('Actualización Tomo 1', 'STR#', -16503),
        ],
        ('elmac7', ':Actualiz. 2.0 para Sistema 7.5:Actualiz. 2.0 para Sistema 7.5:Inst 7.5 Update 2.0 E :Actualización 2.0 - 2:Actualización Tomo 2'): [
            ('Actualización Tomo 1', 'vers', 1),
        ],
        ('elmac7', ':Actualiz. 2.0 para Sistema 7.5:Actualiz. 2.0 para Sistema 7.5:Inst 7.5 Update 2.0 E :Actualización 2.0 - 3:General'): [
            ('Actualización Tomo 1', 'vers', 2),
        ],
        ('755', ':files:Updates:System 7.5.5 Update - 1:Tome1'): [
            ('Actualización Tomo 1', 'ics8', -16455),
            ('Actualización Tomo 1', 'ics4', -16455),
            ('Actualización Tomo 1', 'ics#', -16455),
            ('Actualización Tomo 1', 'ICN#', -16455),
            ('Actualización Tomo 1', 'icl8', -16455),
            ('Actualización Tomo 1', 'icl4', -16455),
        ],
    },
}

class DirVolume:
    """A directory of MacBinary files, NAME.bin each."""

    def __init__(self, d, name):
        self.d, self.name = d, name
        self.ok = os.path.isdir(d)

    def forks(self, hpath, tmp):
        mb = readf(os.path.join(self.d, hpath.decode("mac_roman")))
        if not mb or len(mb) < 128:
            return None, None
        dl, rl = struct.unpack(">II", mb[83:91])
        return mb[128:128 + dl], mb[128 + ((dl + 127) // 128) * 128:][:rl]

    def close(self):
        pass


class PartitionVolume(Volume):
    """One partition of a partitioned image, through hfsutils."""

    def __init__(self, img, home, part, name):
        self.name = name
        self.env = dict(os.environ, HOME=home)
        self.ok = run(["hmount", img, part], env=self.env).returncode == 0
        self.index = {}


def ircp_refs(mx, work, vols):
    """The network items' and `Actualización Tomo 1`'s output, resource
    for resource, against Apple's plain copies (IRCP_REFS); and the names
    the same under both of the CLI's sidecar layouts."""
    v755 = next((v for v in vols if v.name == "System 7.5.5"), None)
    if not v755 or not os.path.exists(ELMAC7) or not os.path.isdir(NSIDIR):
        print("  SKIPPED: needs %s, %s and %s (tools/vmac/README.md says "
              "where they come from)" % (DISK755, ELMAC7, NSIDIR))
        return
    home = os.path.join(work, "home-elmac7")
    os.makedirs(home, exist_ok=True)
    vel = PartitionVolume(ELMAC7, home, "1", "El Mac 7")
    if not vel.ok:
        fail("cannot mount %s" % ELMAC7)
        return
    byvol = {"755": v755, "elmac7": vel,
             "nsi151": DirVolume(NSIDIR, "NSI 1.5.1 installed")}
    try:
        for key, groups in IRCP_REFS.items():
            fx = os.path.join(FIXDIR, "ircp-wild-%s.bin" % key)
            names = []
            for layout in ([], ["--forks", "hidden"]):
                out = os.path.join(work, "ircp6")
                shutil.rmtree(out, ignore_errors=True)
                os.makedirs(out)
                r = run([mx, "x"] + layout + ["-o", out, fx])
                if r.returncode != 0:
                    fail("%s: exit %d: %s" % (key, r.returncode,
                                              r.stderr[-200:]))
                names.append(sorted(f for f in os.listdir(out)
                                    if not f.endswith(".rsrc")
                                    and not f.startswith("._")))
                if not layout:
                    mine = {f[:-5]: resources(readf(os.path.join(out, f)))
                            for f in os.listdir(out) if f.endswith(".rsrc")}
            if names[0] != names[1]:
                fail("%s: %r under NAME.rsrc, %r under ._NAME" %
                     (key, names[0], names[1]))
            graded = 0
            for (vol, path), rows in groups.items():
                _d, ref = byvol[vol].forks(path.encode("mac_roman"),
                                           os.path.join(work))
                theirs = resources(ref)
                if not theirs:
                    fail("%s: no resource fork in %s's %s" % (key, vol, path))
                    continue
                for row in rows:
                    out, ty, rid = row[:3]
                    rty, rrid = row[3:] if len(row) > 3 else (ty, rid)
                    a = (mine.get(out) or {}).get((ty.encode("mac_roman"),
                                                   rid))
                    b = theirs.get((rty.encode("mac_roman"), rrid))
                    if not a or not b or a[2] != b[2]:
                        fail("%s: %s %s %d is not %s's %s %d in %s" %
                             (key, out, ty, rid, vol, rty, rrid, path))
                        continue
                    graded += 1
                    if graded == 1:
                        bad = bytearray(a[2])
                        bad[len(bad) // 2] ^= 1
                        if bytes(bad) == b[2]:
                            fail("%s: the control (one byte changed) "
                                 "compared equal" % key)
            print("  %s: %d resources equal Apple's plain copies; names "
                  "the same in both layouts" % (key, graded))
    finally:
        vel.close()


def write_manifest(mx, deark, t, work, vols):
    """fixtures/manifests/<fixture>.json from deark and Apple's installed
    copies; a fork neither grades is unadjudicated, with the reason."""
    base = os.path.basename(t)
    recs = records(open(t, "rb").read())
    b = os.path.join(work, "deark")
    shutil.rmtree(b, ignore_errors=True)
    os.makedirs(b)
    dk = deark_forks(deark, t, b, recs)
    a = os.path.join(work, "ours")
    shutil.rmtree(a, ignore_errors=True)
    os.makedirs(a)
    got = ours(mx, t, a)
    entries = []
    for i, rec in enumerate(recs):
        e = dict(name=rec["name"].decode("mac_roman").replace("/", ":"),
                 type=rec["type"].decode("mac_roman"),
                 creator=rec["creator"].decode("mac_roman"),
                 finder_flags=rec["flags"])
        mine = (got[i][0] or b"", got[i][1] or b"") if got else None
        verdicts = [(v, installed_verdict(v, rec, mine, work))
                    for v in vols] if mine else []
        un = {}
        for fork, k in (("data", 0), ("rsrc", 1)):
            e[fork + "_size"] = rec[fork][0]
            if rec[fork][2] == 0:
                e[fork + "_sha256"] = sha(b"")
                continue
            theirs = dk.get(i, {}).get(fork)
            by = [v for v, vd in verdicts if vd.get(fork) == "equal"]
            if theirs is not None:
                e[fork + "_sha256"] = sha(theirs)
                e[fork + "_oracle"] = "deark"
                continue
            why = dk.get(i, {}).get(fork + "_why", "it wrote nothing")
            if by and fork == "data":
                # The installed copy's own bytes, equal to the engine's.
                e[fork + "_sha256"] = sha(mine[0])
                e[fork + "_oracle"] = "Apple's Installer (%s)" % by[0].name
            elif by:
                un[fork] = ("equal resource for resource to what Apple's "
                            "Installer installed on %s (tests/harness/run_tome.py); "
                            "deark: %s" % (by[0].name, why))
            else:
                un[fork] = ("no oracle: deark: %s; no installed copy of "
                            "this release is here; the stream ends exactly at "
                            "its stated length" % why)
        if un:
            e["unadjudicated"] = un
        entries.append(e)
    data = open(t, "rb").read()
    man = dict(entries=entries, fixture=base, format="Installer Tome",
               oracle=("deark's Tome module (stored and InstaCompOne forks), "
                       "and what Apple's Installer installed, on the System "
                       "7.5.5 disk and the Mac OS 9 image, for the rest "
                       "(tests/harness/run_tome.py)"),
               sha256=sha(data), size=len(data))
    out = os.path.join(FIXDIR, "manifests", base + ".json")
    with open(out, "w") as f:
        json.dump(man, f, indent=1, sort_keys=True, ensure_ascii=False)
        f.write("\n")
    print("  wrote", os.path.relpath(out, ROOT))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract",
                    default=os.path.join(ROOT, "build", "rel", "macextract"))
    ap.add_argument("--deark",
                    default=os.path.join(ROOT, "reference", "deark", "deark"))
    ap.add_argument("--extra")
    ap.add_argument("--manifest", nargs="+")
    a = ap.parse_args()
    DEARK[0] = a.deark
    if not os.access(a.deark, os.X_OK):
        fail("deark is not built: %s" % a.deark)
        return 1
    tmpbase = os.path.join(ROOT, ".tmp")
    os.makedirs(tmpbase, exist_ok=True)
    work = tempfile.mkdtemp(prefix="tome-", dir=tmpbase)
    home = os.path.join(work, "home")
    os.makedirs(home)
    vols = []
    if os.path.exists(DISK755):
        v = Volume(DISK755, home)
        if v.ok:
            vols.append(v)
    if os.path.exists(OS9IMG):
        vols.append(OS9Volume(OS9IMG))
    try:
        if a.manifest:
            for t in a.manifest:
                write_manifest(a.macextract, a.deark, t, work, vols)
            return 0
        tomes = sorted(glob.glob(os.path.join(FIXDIR, "tome-*")))
        if not tomes:
            fail("no tome-* fixture in fixtures/")
        if a.extra:
            tomes += sorted(glob.glob(os.path.join(a.extra, "*")))
        print("1-2. deark and the installed copies, %d Tomes" % len(tomes))
        for name, path in (("System 7.5.5", DISK755), ("Mac OS 9", OS9IMG)):
            if not any(v.name == name for v in vols):
                print("  SKIPPED in section 2: no %s image at %s "
                      "(tools/vmac/README.md says where it comes from)"
                      % (name, path))
        grade(a.macextract, a.deark, tomes, work, vols)
        fx = [t for t in tomes if t.startswith(FIXDIR)]
        if fx:
            print("3. damage")
            small = min(fx, key=os.path.getsize)
            damage(a.macextract, small, work)
            controls(a.macextract, small, work)
        pf = sorted(glob.glob(os.path.join(FIXDIR, "tomeparts-*")))
        print("4. 'part' resources, %d Tome%s with both forks"
              % (len(pf), "" if len(pf) == 1 else "s"))
        if not pf:
            fail("no tomeparts-* fixture in fixtures/")
        v755 = next((v for v in vols if v.name == "System 7.5.5"), None)
        if not v755:
            print("  SKIPPED in section 4: no System 7.5.5 image at %s"
                  % DISK755)
        parts(a.macextract, pf, work, v755)
        print("5. 'part' resources of an ircp file: QuickDraw GX's fonts")
        ircp_fonts(a.macextract, work)
        print("6. 'part' resources of an ircp file: AppleTalk's network "
              "items, and Actualización Tomo 1")
        ircp_refs(a.macextract, work, vols)
    finally:
        for v in vols:
            v.close()
        shutil.rmtree(work, ignore_errors=True)
    if FAILS:
        print("run_tome: %d FAILED" % len(FAILS))
        return 1
    print("run_tome: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
