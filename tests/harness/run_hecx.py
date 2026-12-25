#!/usr/bin/env python3
"""run_hecx.py — BinHex before 4.0 (`.hex`, `.hcx`) and SUMacC's `.dl`,
adjudicated by hexbin.

`unar` cannot read either encoding, so the reader graded against is
macutils' `hexbin` (hecx.c). src/fmt_hecx.c is written from BinHex 2.0's
own code (docs/formats/binhex2.md) since 2026-12-13, so hexbin is a second
reading, not its source; and the four `derived-bh2-*`
fixtures were WRITTEN by BinHex 2.0 itself on an emulated Mac from a
two-fork subject whose bytes are known (tools/vmac/binhex2.py), so their
forks are also checked against that subject — the writer, not a reader,
is the ground truth for them.

    run_hecx.py [--macextract BIN]     grade, and the variants below
    run_hecx.py --manifests            (re)write the eight manifests

Graded per fixture: both forks, type and creator, against hexbin. Two of
the three 1985 files have no banner and hexbin will not read them as they
are (fmt_hecx.c says why); hexbin is handed a copy with one added.

Then variants of a fixture, each with what must happen. Where hexbin can
be asked, it is asked, and must agree; where this reader departs from it
on purpose, the departure is asserted rather than hidden:

  lf / crlf endings          same forks                 hexbin agrees
  trailing spaces stripped   same forks (.hcx puts back the "lost spaces";
                             hexbin cannot when a line is cut to one
                             character, which fmt_hecx.c says why)
  mail headers in front      same forks                 hexbin agrees
  forks in the other order   same forks (.hex only: the .hcx CRC rotates,
                             so it fixes the order)  hexbin agrees
  banner removed             same forks                 hexbin CANNOT read it
  a body byte changed        refused (sum or CRC)       hexbin refuses
  the sum line changed       refused                    hexbin refuses
  no sum line                refused                    hexbin refuses
  cut inside a fork          refused, never exit 0
  lower-case hex digits      refused                    hexbin refuses
  a .hcx character over 0x5F refused, as BinHex 2.0     hexbin masks it, reads
  the same fork twice        refused                    hexbin appends them,
                                                        and its CRC refuses
  a '#..$hhhh' line + prose  not recognised as this format

`.dl` (src/fmt_hecx.c, dl_walk) is graded by hexbin AND by SUMacC's
own tools, built from reference/sumacc: tohex, the writer, and fromhex,
its UNIX reader. The wild file must be tohex's output for its fork:

  tohex's output, 6 sizes    same fork                  hexbin, fromhex agree
  lf / crlf / cr endings     same fork                  hexbin, fromhex agree
  mail headers in front      same fork                  hexbin agrees
  rewrapped at 64            same fork                  hexbin, fromhex agree
  a line break in the sum    same fork, as hexbin       fromhex refuses
  the sum's high 16 bits     refused, as fromhex        hexbin reads it
  a body character changed   refused                    both refuse
  the sum changed            refused                    both refuse
  no '|', or cut in the sum  refused                    both refuse
  cut inside the fork        refused, never exit 0
  a first byte that is not 0 not this format            both read it
  base64 of a run of zeros   base64, not `.dl`

William Davis's BinHex 1.0.0 `.hex` (davis_variants), which hexbin cannot
read: what its listing's writer makes must extract to the bytes given.

  7 sizes, 2 type/creators   the data fork, the type and creator
  lf / crlf endings          the same
  an empty or '.' line       passed over, as Davis's reader does
  a line of an odd count     refused: there is no sum
  a character not a digit    refused
  lower-case digits          refused, as BinHex 2.0
  #define X, then hex, etc.  not this format

William Davis's BinHex 3.0.0 `.hex` (davis3_variants), which hexbin cannot
read either (its header has no '$'): BinHex 2.0's document with flags 0 and
ONE fork, as BinHex 2.0's own reader takes it (docs/formats/binhex2.md).

  data fork, 6 sizes         the fork, type and creator  (a multiple of 32
                             ends with an empty line)
  a resource fork alone      that fork
  mail headers in front, lf / crlf endings, an empty line after the '#'
                             the same
  a body byte changed        refused by the sum
  the sum changed            refused
  no sum line                refused, as every 2.0-shaped file here (BinHex
                             2.0's own reader only alerts "No checksum")
  #define X, then *** prose, #TEXTMACA then hex (1.0.0), then a fork
                             marker                    1.0.0 stays 1.0.0

What it cannot see: only BinHex 2.0 has been run as a writer; for `.dl`,
SUMacC's tohex is compiled on this machine, not run as it ran on a VAX,
and the one wild file is all the output of theirs there is. William
Davis's BinHex 1.0.0 (1984) is graded against its listing's writer,
transcribed below (davis_variants), which equals what the program wrote
under Microsoft BASIC 1.0 for two sizes (davis_specimens, from
tools/vmac/davis_basic.py, skipped when the cache has none); BinHex 1.0 and the
BASIC versions after Davis's wrote `.hex` too, and none of their output
has been found to grade against. Davis's 3.0.0 (December 1984) is graded
against its listing's writer (davis3, transcribed below) and has not been
run: its menu is a mouse hit test Mini vMac's clicks did not trigger.

In ci.sh (tests/harness/, run by its one loop since 2026-11-13).
"""
import json
import hashlib
import os
import re
import shutil
import subprocess
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools"))
import cliexit  # noqa: E402
import tempfile

ROOT = os.path.join(os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "tools"), "..")
FIXDIR = os.path.join(ROOT, "fixtures")
SUBJECT = os.path.expanduser(os.path.join(
    os.environ.get("UNC_VMAC_HOME", "~/.cache/macextract/vmac"),
    "specimens", "binhex2"))

FIXTURES = ["hcx-wild-simpleto.hcx", "hcx-wild-xlisp.hcx",
            "hcx-wild-xlisptin.hcx", "derived-bh2-XF.hcx",
            "derived-bh2-XF.hex", "derived-bh2-XFlf.hex",
            "derived-bh2-YN.hex", "dl-wild-xlispold.dl"]
BANNER = b"(This file must be converted with BinHex.Hex)\r"


def read(p):
    return open(p, "rb").read() if os.path.exists(p) else None


def hexbin(blob, add_banner=False):
    """(exit, data, rsrc, type, creator) as hexbin reads `blob`."""
    if add_banner and not blob.startswith(b"(This file") \
            and not blob.startswith(b"@"):
        blob = BANNER + blob
    w = tempfile.mkdtemp()
    try:
        open(os.path.join(w, "in"), "wb").write(blob)
        r = subprocess.run(["hexbin", "-3", "in"], cwd=w, capture_output=True)
        info = read(os.path.join(w, "in.info")) or bytes(128)
        return (r.returncode, read(os.path.join(w, "in.data")),
                read(os.path.join(w, "in.rsrc")) or b"",
                info[65:69], info[69:73])
    finally:
        shutil.rmtree(w, ignore_errors=True)


def ours(cli, blob, name="t.hex"):
    """(exit, data, rsrc, type, creator) as our CLI reads `blob`."""
    w = tempfile.mkdtemp()
    try:
        src = os.path.join(w, name)
        open(src, "wb").write(blob)
        out = os.path.join(w, "o")
        os.mkdir(out)
        # A crash is no refusal (tools/cliexit.py), and the callers read a
        # nonzero exit as one: the suite ends here instead.
        r = cliexit.guard(subprocess.run(
            [cli, "x", "-nr", "--forks", "hidden", "-o", out, src],
            capture_output=True), "run_hecx")
        files = sorted(f for f in os.listdir(out) if not f.startswith("._"))
        data = read(os.path.join(out, files[0])) if files else None
        rsrc = (read(os.path.join(out, "._" + files[0])) or b"") if files \
            else b""
        tc = (b"", b"")
        l = cliexit.guard(subprocess.run([cli, "l", "--finder", src],
                                         capture_output=True), "run_hecx")
        m = re.search(rb"\s([0-9a-f]{8})/([0-9a-f]{8})\s", l.stdout)
        if m:
            tc = (bytes.fromhex(m.group(1).decode()),
                  bytes.fromhex(m.group(2).decode()))
        return (r.returncode, data, rsrc, tc[0], tc[1])
    finally:
        shutil.rmtree(w, ignore_errors=True)


def sniff(cli, blob):
    w = tempfile.mkdtemp()
    try:
        p = os.path.join(w, "t")
        open(p, "wb").write(blob)
        return subprocess.run([cli, "sniff", p],
                              capture_output=True).stdout.decode().strip()
    finally:
        shutil.rmtree(w, ignore_errors=True)


def norm(code):
    """hexbin leaves a missing creator as four NULs, and so does this."""
    return code.replace(b"\0", b" ")


def grade_fixture(cli, name, problems):
    blob = read(os.path.join(FIXDIR, name))
    hb = hexbin(blob, add_banner=True)
    us = ours(cli, blob, name)
    if hb[0] != 0:
        problems.append("%s: hexbin cannot read it (exit %d)" % (name, hb[0]))
        return
    if us[0] != 0:
        problems.append("%s: exit %d" % (name, us[0]))
        return
    if us[1] != hb[1] or us[2] != hb[2]:
        problems.append("%s: forks differ from hexbin's" % name)
    if norm(us[3]) != norm(hb[3]) or norm(us[4]) != norm(hb[4]):
        problems.append("%s: type/creator %r/%r, hexbin %r/%r"
                        % (name, us[3], us[4], hb[3], hb[4]))
    # The BinHex 2.0 specimens: the subject that went in.
    if name.startswith("derived-bh2-") and name != "derived-bh2-YN.hex":
        want_d = read(os.path.join(SUBJECT, "in-data"))
        want_r = read(os.path.join(SUBJECT, "in-rsrc"))
        if want_d is None:
            problems.append("%s: no subject in %s (binhex2.py --make)"
                            % (name, SUBJECT))
        elif us[1] != want_d or us[2] != want_r or us[3] != b"Junk" \
                or us[4] != b"Test":
            problems.append("%s: not the subject BinHex 2.0 was given"
                            % name)


def lines(blob):
    return re.split(rb"(\r\n|\r|\n)", blob)


def relines(blob, eol):
    return eol.join(re.split(rb"\r\n|\r|\n", blob))


def swap_forks(blob):
    """Move the RESOURCE section after the DATA one."""
    parts = re.split(rb"(?=\*\*\*(?:RESOURCE|DATA))", blob)
    head, secs = parts[0], parts[1:]
    tail_at = secs[-1].find(b"***CRC") if b"***CRC" in secs[-1] \
        else secs[-1].find(b"***CHECKSUM")
    tail = secs[-1][tail_at:]
    secs[-1] = secs[-1][:tail_at]
    return head + b"".join(reversed(secs)) + tail


def first_body_line(blob):
    """Offset of the first character of the first fork's first line."""
    i = blob.find(b"FORK")
    return blob.index(b"\r", i) + 1


def variants(cli, base, problems):
    """`base` is a fixture's bytes; returns how many cases ran."""
    ran = 0
    base = relines(base, b"\r")       # the 1985 files are LF; BinHex wrote CR
    want = ours(cli, base)
    if want[0] != 0:
        problems.append("variants: the base does not extract")
        return 0
    compressed = b"***COMPRESSED" in base

    def same(label, blob, hb_too=True):
        got = ours(cli, blob)
        if got[0] != 0 or got[1:3] != want[1:3]:
            problems.append("%s: exit %d, forks %s" % (
                label, got[0], "same" if got[1:3] == want[1:3] else "differ"))
        if hb_too:
            hb = hexbin(blob)
            if hb[0] != 0 or hb[1:3] != want[1:3]:
                problems.append("%s: hexbin does not agree" % label)

    def refused(label, blob, hb_refuses=True):
        got = ours(cli, blob)
        if got[0] == 0:
            problems.append("%s: exit 0 — should be refused" % label)
        if hb_refuses is not None:
            hb = hexbin(blob)
            if (hb[0] != 0) != hb_refuses:
                problems.append("%s: hexbin %s it" % (
                    label, "reads" if hb[0] == 0 else "refuses"))

    same("LF endings", relines(base, b"\n")); ran += 1
    same("CRLF endings", relines(base, b"\r\n")); ran += 1
    if compressed:
        cut = b"\r".join(l.rstrip(b" ") for l in base.split(b"\r"))
        same("trailing spaces stripped", cut, hb_too=False)
        ran += 1
    same("mail in front", b"From: someone\rSubject: a file\r\r" + base)
    ran += 1
    if not compressed:
        same("forks in the other order", swap_forks(base)); ran += 1
    nob = base[base.index(b"\r") + 1:]
    same("banner removed", nob, hb_too=False); ran += 1
    if hexbin(nob)[0] == 0:
        problems.append("banner removed: hexbin reads it — the departure "
                        "documented in fmt_hecx.c is not one")

    i = first_body_line(base) + 8
    flip = bytearray(base)
    if compressed:
        flip[i] = ord("!") if flip[i] != ord("!") else ord("#")
    else:
        flip[i] = ord("0") if flip[i] != ord("0") else ord("1")
    refused("a body byte changed", bytes(flip)); ran += 1
    m = re.search(rb"\*\*\*(CRC|CHECKSUM):([0-9A-Fa-f]+)", base)
    v = int(m.group(2), 16) ^ 1
    bad = base[:m.start(2)] + (b"%X" % v).rjust(len(m.group(2)), b"0") \
        + base[m.end(2):]
    refused("the sum changed", bad); ran += 1
    refused("no sum line", base[:m.start()]); ran += 1
    for frac in (0.3, 0.6, 0.9):
        cut = base[:int(m.start() * frac)]
        refused("cut at %d%%" % int(frac * 100), cut, hb_refuses=None)
        ran += 1
    if not compressed:
        j = first_body_line(base)
        e = base.index(b"\r", j)
        low = base[:j] + base[j:e].lower() + base[e:]
        if low != base:
            refused("lower-case hex digits", low); ran += 1
    else:
        # A character 0x40 above one of the line's, with the same low six
        # bits: BinHex 2.0 ends the line at any above 0x5F (docs/formats/
        # binhex2.md), hexbin masks it to the same value and reads the file.
        j = first_body_line(base)
        e = base.index(b"\r", j)
        k = next(x for x in range(j + 2, e) if base[x] < 0x40)
        hi = base[:k] + bytes([base[k] + 0x40]) + base[k + 1:]
        refused("a character above 0x5F", hi, hb_refuses=False); ran += 1
    k = base.index(b"***END")
    k = base.index(b"\r", k) + 1
    first = base[base.index(b"***", base.index(b"#")):k]
    if not compressed or b"***COMPRESSED" not in first:
        dup = base[:k] + first + base[k:]
    else:
        sec = first[first.index(b"***", 4):]
        dup = base[:k] + sec + base[k:]
    refused("the same fork twice", dup); ran += 1

    prose = (b"#JunkTest$0000 was a heading once\r#Junk$1234\r"
             b"Not a marker: the next line is prose.\r" * 3)
    if sniff(cli, prose) not in ("unknown", ""):
        problems.append("a '#..$hhhh' line and prose: sniffed %r"
                        % sniff(cli, prose))
    ran += 1
    return ran


SUMACC = os.path.join(ROOT, "reference", "sumacc", "cmd")


def sumacc_tools(w):
    """SUMacC's writer and its own reader, built from reference/: the
    (tohex, fromhex) paths, or None if either will not build."""
    out = []
    for name in ("tohex", "fromhex"):
        src = os.path.join(SUMACC, name + ".c")
        exe = os.path.join(w, name)
        if not os.path.exists(src) or subprocess.run(
                ["cc", "-std=gnu89", "-w", "-o", exe, src],
                capture_output=True).returncode != 0:
            return None
        out.append(exe)
    return tuple(out)


def tohex(tools, fork):
    return subprocess.run([tools[0]], input=fork,
                          capture_output=True).stdout


def fromhex(tools, blob):
    """(sum good, fork) as SUMacC's own UNIX reader reads `blob`."""
    r = subprocess.run([tools[1]], input=blob, capture_output=True)
    return b"checksum good!" in r.stderr, r.stdout


def dl_encode(fork, width=66, eol=b"\n", sum_add=0):
    """A `.dl` with dl.c's rules, for what tohex cannot be asked to write:
    another width or line ending, a wrong sum. At width 66 and "\n" it is
    tohex's own output, which dl_variants asserts."""
    body = bytes(0x40 | (b >> s & 0xF) for b in fork for s in (4, 0))
    total = (len(fork) + sum(fork) + sum_add) & 0xFFFFFFFF
    tail = b"|" + bytes(0x40 | (total >> s & 0xF)
                        for s in range(28, -4, -4))
    text = body + tail
    return eol.join(text[i:i + width]
                    for i in range(0, len(text), width)) + eol


def dl_variants(cli, problems):
    """`.dl` cases, graded by hexbin and by SUMacC's own writer and reader."""
    w = tempfile.mkdtemp()
    try:
        tools = sumacc_tools(w)
        if tools is None:
            problems.append("dl: SUMacC's tohex/fromhex do not build from "
                            "reference/sumacc (tools/fetch_references.sh)")
            return 0
        return dl_cases(cli, tools, problems)
    finally:
        shutil.rmtree(w, ignore_errors=True)


def dl_cases(cli, tools, problems):
    ran = 0

    def check(label, blob, fork, hb_reads=True, fh_good=True):
        got = ours(cli, blob, "t.dl")
        if fork is None:
            if got[0] == 0:
                problems.append("dl %s: exit 0 — should be refused" % label)
        elif got[0] != 0 or got[2] != fork or got[1] not in (b"", None):
            problems.append("dl %s: exit %d, fork %s" % (
                label, got[0], "same" if got[2] == fork else "differs"))
        if hb_reads is not None:
            hb = hexbin(blob)
            if (hb[0] == 0) != hb_reads:
                problems.append("dl %s: hexbin %s it" % (
                    label, "reads" if hb[0] == 0 else "refuses"))
            elif hb_reads and fork is not None and hb[2] != fork:
                problems.append("dl %s: hexbin's fork differs" % label)
        if fh_good is not None:
            good, fh = fromhex(tools, blob)
            if good != fh_good:
                problems.append("dl %s: fromhex says the sum is %s" % (
                    label, "good" if good else "bad"))
            elif good and fork is not None and fh != fork:
                problems.append("dl %s: fromhex's fork differs" % label)

    import random
    rnd = random.Random(1985)
    # Written by tohex, SUMacC's writer. From 33 B: tohex breaks its line
    # after every 33rd byte, so a smaller fork is one line holding '|' and
    # the sum, odd in length and no `.dl` to hexbin or here; no resource
    # fork is that small, its header alone being 256 B.
    for size in (32, 33, 4095, 4096, 4097, 70000):
        fork = bytes([0]) + bytes(rnd.randrange(256) for _ in range(size))
        blob = tohex(tools, fork)
        if blob != dl_encode(fork):
            problems.append("dl %d B: dl_encode is not tohex" % len(fork))
        check("tohex, %d B" % len(fork), blob, fork); ran += 1
    zeros = bytes(3000)
    check("tohex, zeros", tohex(tools, zeros), zeros); ran += 1

    wild = read(os.path.join(FIXDIR, "dl-wild-xlispold.dl"))
    if wild is not None:
        fork = hexbin(wild)[2]
        # The wild file is tohex's output and three blank lines.
        out = tohex(tools, fork)
        if not wild.startswith(out) or wild[len(out):].strip(b"\n"):
            problems.append("dl xlispold.dl: not what tohex writes for its "
                            "fork")
        ran += 1
        base = wild
    else:
        fork = bytes([0, 0, 1, 0]) + bytes(rnd.randrange(256)
                                           for _ in range(5000))
        base = tohex(tools, fork)
    for eol in (b"\n", b"\r\n", b"\r"):
        check("endings %r" % eol, relines(base, eol), fork); ran += 1
    # fromhex wants the headers gone (etc/download.doc); hexbin and this
    # skip them.
    check("mail in front",
          b"From: someone\nSubject: a file\n\n" + base, fork,
          fh_good=None); ran += 1
    check("rewrapped at 64", dl_encode(fork, 64), fork); ran += 1
    # Odd lines: fromhex and this read them, hexbin (even lines only) not.
    check("rewrapped at 33", dl_encode(fork, 33), fork, hb_reads=False)
    ran += 1
    # The one departure from fromhex: narrower than the resource fork's
    # 16-byte header, the first line is not taken for a `.dl` here.
    check("rewrapped at 31", dl_encode(fork, 31), None, hb_reads=False)
    ran += 1
    enc = dl_encode(fork)
    bar = enc.index(b"|")
    # fromhex takes the break for a digit, and so does this, as both of
    # SUMacC's readers do; hexbin reads by lines and never sees it.
    check("a line break in the sum", enc[:bar + 4] + b"\n" + enc[bar + 4:],
          None, fh_good=False); ran += 1
    # The sum is 32 bits, as fromhex reads it (DECISIONS.md 2026-10-25, *the
    # writer that was in 4.3BSD*); hexbin compares 16 and reads this.
    check("the sum's high 16 bits changed", dl_encode(fork, sum_add=1 << 16),
          None, True, False); ran += 1

    i = base.index(b"@", 200)
    flip = bytearray(base)
    flip[i] = ord("A")
    check("a body character changed", bytes(flip), None, False, False)
    ran += 1
    check("the sum changed", dl_encode(fork, sum_add=1), None, False, False)
    ran += 1
    cut = base[:base.index(b"|")]
    check("no '|'", cut, None, False, False); ran += 1
    check("cut in the sum", base[:base.index(b"|") + 5], None, False, False)
    ran += 1
    for frac in (0.3, 0.6, 0.9):
        check("cut at %d%%" % int(frac * 100), cut[:int(len(cut) * frac)],
              None, None, None)
        ran += 1

    # The departure: a first byte that is not 0 cannot be a resource fork's
    # data offset, and the line it opens is not taken for a `.dl` here.
    # hexbin and fromhex both read it.
    odd = bytes([0x10]) + fork[1:]
    blob = tohex(tools, odd)
    if sniff(cli, blob) != "unknown":
        problems.append("dl a first byte of 0x10: sniffed %r" % sniff(cli, blob))
    if hexbin(blob)[0] != 0 or not fromhex(tools, blob)[0]:
        problems.append("dl a first byte of 0x10: hexbin or fromhex refuses "
                        "it — the departure in fmt_hecx.c is not one")
    ran += 1
    # Why: base64 of zeros is a line of 'A', which hexbin's test alone takes.
    import base64
    b64 = base64.encodebytes(bytes(4000))
    if sniff(cli, b64) != "base64":
        problems.append("dl base64 of zeros: sniffed %r" % sniff(cli, b64))
    ran += 1
    return ran


def davis(data, tc=b"TEXTMACA", eol=b"\r"):
    """William Davis's BinHex 1.0.0 (MS-BASIC, 16 April 1984), lines
    3140-3260 of its listing: '#', the type and the creator; then 31 bytes
    a line as HEX$ pads them, two upper-case digits; every line ended by
    PRINT. A partial last line is ended by line 3260's PRINT; after a full
    one that PRINT makes an empty line."""
    out = b"#" + tc + eol
    for i in range(0, len(data), 31):
        out += b"".join(b"%02X" % x for x in data[i:i + 31]) + eol
    if len(data) % 31 == 0:
        out += eol
    return out


# What tools/vmac/davis_basic.py has Davis's program, run under Microsoft
# BASIC 1.0, encode: a short last line, and a multiple of 31 (an empty one).
DAVIS_SUBJECTS = {"SUBJ1": bytes(range(256)) + b"Davis, April 1984.\r" * 3,
                  "SUBJ2": bytes(range(248))}
DAVIS_SPECIMENS = os.path.expanduser(os.path.join(
    os.environ.get("UNC_VMAC_HOME", "~/.cache/macextract/vmac"),
    "specimens", "davis-binhex"))


def davis_specimens(cli, problems):
    """What Davis's own program wrote (tools/vmac/davis_basic.py): it must
    be what davis() writes, and extract to the subject, Junk/Test."""
    ran = 0
    for name, data in DAVIS_SUBJECTS.items():
        blob = read(os.path.join(DAVIS_SPECIMENS, name + ".HEX"))
        if blob is None:
            print("run_hecx: SKIP Davis's own %s.HEX (davis_basic.py)" % name)
            continue
        if blob != davis(data, b"JunkTest"):
            problems.append("davis, BASIC's own %s.HEX: not what davis() "
                            "writes" % name)
        us = ours(cli, blob)
        if us[0] != 0 or us[1] != data or us[3] + us[4] != b"JunkTest":
            problems.append("davis, BASIC's own %s.HEX: exit %d, %s bytes"
                            % (name, us[0], len(us[1] or b"")))
        ran += 1
    return ran


def davis_variants(cli, problems):
    """Davis's `.hex`, which hexbin cannot read ("unexpected EOF"): graded
    against the bytes given to the writer above, as BinHex 2.0's reader
    takes such a file (docs/formats/binhex2.md) and Davis's own does."""
    ran = 0
    body = bytes(range(256)) + b"Davis, April 1984.\r" * 3

    def same(label, blob, data, tc=b"TEXTMACA"):
        us = ours(cli, blob)
        if us[0] != 0 or us[1] != data or us[2] != b"" or \
                us[3] + us[4] != tc:
            problems.append("davis, %s: exit %d, %s bytes, %r/%r"
                            % (label, us[0], len(us[1] or b""), us[3], us[4]))

    def refused(label, blob):
        us = ours(cli, blob)
        if us[0] == 0:
            problems.append("davis, %s: read, exit 0" % label)

    for size in (1, 10, 30, 31, 62, 313, 5120):
        data = (body * 20)[:size]
        same("%d bytes" % size, davis(data), data); ran += 1
    same("another type/creator", davis(body, b"APPLMACA"), body,
         b"APPLMACA"); ran += 1
    for name, eol in (("lf", b"\n"), ("crlf", b"\r\n")):
        same(name + " endings", davis(body, eol=eol), body); ran += 1
        same(name + ", a short file", davis(body[:9], eol=eol), body[:9])
        ran += 1
    ls = davis(body).split(b"\r")
    # Davis's reader passes over an empty line and one starting '.'.
    same("an empty line inside", b"\r".join(ls[:3] + [b""] + ls[3:]), body)
    same("a '.' line inside", b"\r".join(ls[:3] + [b".x"] + ls[3:]), body)
    ran += 2
    refused("a line of an odd count",
            b"\r".join(ls[:3] + [ls[3][:-1]] + ls[4:])); ran += 1
    refused("a character not a hex digit",
            b"\r".join(ls[:3] + [ls[3][:9] + b"G" + ls[3][10:]] + ls[4:]))
    refused("lower-case digits", davis(body).lower().replace(
        b"#textmaca", b"#TEXTMACA")); ran += 2
    # Not this format: what a C file or prose can look like.
    for label, blob in (
            ("'#define X', an empty line, hex",
             b"#define X\n\nDEADBEEF\n"),
            ("'#define X', a short hex line, more",
             b"#define X\nABCD\nint x;\n"),
            ("a '#' line, then prose", b"#TEXTMACA\rNot hex at all.\r"),
            ("a 64-digit line", b"#TEXTMACA\r" + b"00" * 32 + b"\r"),
            ("an odd first line", b"#TEXTMACA\r" + b"0" * 61 + b"\r")):
        if sniff(cli, blob) not in ("unknown", ""):
            problems.append("davis, %s: sniffed %r" % (label, sniff(cli, blob)))
        ran += 1
    return ran


def davis3(data, fork="data", tc=b"TEXTMACA", eol=b"\r"):
    """William Davis's BinHex 3.0.0 (MS-BASIC, December 1984), as its
    listing writes it (reference/notes/binhex_davis_3.0.0_1984.txt; BASIC
    lines 3275-3400, 18000-18140, 22010): '#', the type and the creator and
    NOTHING else; ONE fork, "***DATA FORK" (3280) or "***RESOURCE FORK"
    (22010), 32 bytes a line as HEX$ pads them; "***END OF DATA"; the
    8-bit byte sum as "***CHECKSUM:hh". The data fork's line 3370 prints
    an empty line when COUNT<32, which is always so (COUNT is 0 after a
    full line): a multiple of 32 ends with an empty line. The resource
    dump (18140) ends a line only if S>0, so it has none, and (18020) drops
    the last byte when the length mod 256 is 1."""
    if fork == "rsrc" and len(data) % 256 == 1:
        data = data[:-1]
    out = b"#" + tc + eol + (b"***DATA FORK" if fork == "data"
                             else b"***RESOURCE FORK") + eol
    for i in range(0, len(data), 32):
        out += b"".join(b"%02X" % x for x in data[i:i + 32]) + eol
    if fork == "data":
        if len(data) % 32 == 0:
            out += eol
    out += b"***END OF DATA" + eol
    out += b"***CHECKSUM:%02X" % (sum(data) & 255) + eol
    return out


def davis3_variants(cli, problems):
    """Davis's 3.0.0 `.hex`, graded against the bytes given to davis3 and,
    for the type, creator and flags, against BinHex 2.0's reader, which
    takes the eight characters after '#' and flags only after a '$'."""
    ran = 0
    body = bytes(range(256)) + b"Davis, December 1984.\r" * 3

    def got(label, blob, data, fork="data", tc=b"TEXTMACA"):
        us = ours(cli, blob)
        want = (data, b"") if fork == "data" else (b"", data)
        if us[0] != 0 or (us[1] or b"") != want[0] or us[2] != want[1] or \
                us[3] + us[4] != tc:
            problems.append("davis3, %s: exit %d, %s+%s bytes, %r/%r"
                            % (label, us[0], len(us[1] or b""), len(us[2]),
                               us[3], us[4]))

    def refused(label, blob):
        us = ours(cli, blob)
        if us[0] == 0:
            problems.append("davis3, %s: read, exit 0" % label)

    for size in (1, 31, 32, 33, 64, 313, 5120):
        data = (body * 20)[:size]
        got("data fork, %d bytes" % size, davis3(data), data); ran += 1
    for size in (1, 32, 64, 313, 1024):
        data = (body * 20)[:size]
        blob = davis3(data, "rsrc")
        # a length of 1 mod 256 loses its last byte in the writer (18020)
        got("resource fork, %d bytes" % size, blob,
            data[:-1] if size % 256 == 1 else data, "rsrc"); ran += 1
    data = (body * 2)[:257]
    got("a resource fork of 257 bytes: the writer's lost byte",
        davis3(data, "rsrc"), data[:256], "rsrc"); ran += 1
    got("another type/creator", davis3(body, tc=b"APPLMACA"), body,
        tc=b"APPLMACA"); ran += 1
    mail = b"From: someone\nSubject: BinHex\n\n"
    got("mail headers in front", mail + davis3(body), body)
    got("mail headers in front, a resource fork",
        mail + davis3(body, "rsrc"), body, "rsrc"); ran += 2
    for name, eol in (("lf", b"\n"), ("crlf", b"\r\n")):
        got(name + " endings", davis3(body, eol=eol), body)
        got(name + " endings, a multiple of 32",
            davis3(body[:64], eol=eol), body[:64])
        got(name + " endings, a resource fork",
            davis3(body, "rsrc", eol=eol), body, "rsrc"); ran += 3
    ls = davis3(body).split(b"\r")
    got("an empty line after the '#' line",
        b"\r".join(ls[:1] + [b""] + ls[1:]), body); ran += 1
    # Checks. Each is a file BinHex 2.0 would read, and its user compare
    # the sums; here the sum is the entry's.
    bad = bytearray(davis3(body))
    bad[bad.index(b"\r", 20) + 5] ^= 1      # a digit of the first body line
    refused("a body digit changed", bytes(bad)); ran += 1
    bad = davis3(body)
    refused("the sum changed", bad[:-3] + b"%02X" % ((sum(body) + 1) & 255)
            + b"\r"); ran += 1
    refused("no sum line", b"\r".join(ls[:-2]) + b"\r"); ran += 1
    refused("no end marker or sum", b"\r".join(ls[:-3]) + b"\r"); ran += 1
    refused("cut inside the body", davis3(body)[:200]); ran += 1
    # Sniffing: what it is and what it is not.
    for label, blob, want in (
            ("a data fork", davis3(body), "BinHex hex/hcx"),
            ("a resource fork", davis3(body, "rsrc"), "BinHex hex/hcx"),
            ("Davis 1.0.0 is still 1.0.0", davis(body), "BinHex hex/hcx"),
            ("'#define X', a '***' line that is no fork",
             b"#define X\n*** note\nint x;\n", None),
            ("'#define X', a '***' line, hex",
             b"#define X\n***\nDEADBEEF\n", None),
            ("a '#TEXTMACA' line, then '***COMPRESSED'",
             b"#TEXTMACA\r***COMPRESSED\r", None)):
        sn = sniff(cli, blob)
        if want is None:
            if sn not in ("unknown", ""):
                problems.append("davis3, %s: sniffed %r" % (label, sn))
        elif want not in sn:
            problems.append("davis3, %s: sniffed %r" % (label, sn))
        ran += 1
    return ran


def manifests(cli):
    for name in FIXTURES:
        p = os.path.join(FIXDIR, name)
        blob = read(p)
        if blob is None:
            print("run_hecx: %s absent, no manifest" % name)
            continue
        hb = hexbin(blob, add_banner=True)
        if hb[0] != 0:
            raise SystemExit("run_hecx: hexbin cannot read %s" % name)
        stem = name.rsplit(".", 1)[0]
        e = {"name": stem,
             "data_size": len(hb[1]),
             "data_sha256": hashlib.sha256(hb[1]).hexdigest(),
             "rsrc_size": len(hb[2]),
             "rsrc_sha256": hashlib.sha256(hb[2]).hexdigest()}
        if hb[3].strip(b"\0"):
            e["type"] = hb[3].decode("mac-roman")
        if hb[4].strip(b"\0"):
            e["creator"] = hb[4].decode("mac-roman")
        oracle = "macutils' hexbin on both forks (tests/harness/run_hecx.py)"
        if not blob.startswith(b"(This file"):
            oracle += ", handed a copy with the banner it requires"
        if name.startswith("derived-bh2-"):
            oracle += "; written by BinHex 2.0 itself (tools/vmac/binhex2.py)"
        if name.endswith(".dl"):
            oracle = "macutils' hexbin (tests/harness/run_hecx.py), its sum verifying"
        man = {"entries": [e], "fixture": name,
               "format": "SUMacC dl" if name.endswith(".dl")
               else "BinHex hex/hcx",
               "oracle": oracle,
               "sha256": hashlib.sha256(blob).hexdigest(),
               "size": len(blob)}
        out = os.path.join(FIXDIR, "manifests", name + ".json")
        with open(out, "w") as f:
            json.dump(man, f, indent=1, sort_keys=True)
            f.write("\n")
        print("run_hecx: wrote %s" % os.path.relpath(out, ROOT))


def main():
    cli = os.path.join(ROOT, "build", "macextract")
    args = sys.argv[1:]
    if "--macextract" in args:
        cli = args[args.index("--macextract") + 1]
    if not shutil.which("hexbin"):
        print("run_hecx: no hexbin (apt install macutils)")
        return 1
    if "--manifests" in args:
        manifests(cli)
        return 0
    problems, graded, ran = [], 0, 0
    for name in FIXTURES:
        if os.path.exists(os.path.join(FIXDIR, name)):
            grade_fixture(cli, name, problems)
            graded += 1
        else:
            print("run_hecx: SKIP %s (absent)" % name)
    for name in ("derived-bh2-XF.hex", "derived-bh2-XF.hcx",
                 "hcx-wild-simpleto.hcx"):
        blob = read(os.path.join(FIXDIR, name))
        if blob is None:
            continue
        if not blob.startswith(b"(This file"):
            blob = BANNER + blob
        before = len(problems)
        n = variants(cli, blob, problems)
        ran += n
        for p in problems[before:]:
            problems[problems.index(p)] = "%s, %s" % (name, p)
    ran += dl_variants(cli, problems)
    ran += davis_variants(cli, problems)
    ran += davis_specimens(cli, problems)
    ran += davis3_variants(cli, problems)
    for p in problems:
        print("HECX FAIL " + p)
    print("run_hecx: %d fixtures graded against hexbin, %d variants, %d "
          "problems" % (graded, ran, len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
