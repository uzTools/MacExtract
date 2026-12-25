#!/usr/bin/env python3
"""run_sit5short.py — a StuffIt 5 Arsenic fork whose declared length is
shorter than its stream.

Arsenic (method 15) carries its own CRC-32 after the END-OF-BLOCKS marker,
and `src/sit_arsenic.c` stops decoding at the fork's declared length. A
declared length that ends before the stream's last block opens never reaches
the marker, so no CRC was read, and until 2026-12-25 the fork came out short
with exit 0: the entry header's own CRC is not checked (XADStuffIt5Parser
reads and discards it, DECISIONS.md M7), and "the fork CRC guards the data"
did not hold for this shape. XADMaster's `isChecksumCorrect` is
`[self atEndOfFile] && compcrc == ~crc` with `compcrc` 0 until the marker is
read, so a fork cut short is a checksum failure there too.

  Source: reference/XADMaster/XADStuffItArsenicHandle.m, isChecksumCorrect.

Each fixture here has one Arsenic data fork over 600 KB (1.85 MB and 1.12 MB,
found with the 0xa5a5a5a5 entry magic). EasyFind's has several blocks, and
the 1,000 and half cases FAILED on it before the rule (measured: exit 0, both
verbs); XMenu's was refused by the CRC compare already at every length (so
its marker is read at the first block: inferred), and is here as the second fixture the rule must not
break. Its declared data
length (the u32 at +34 of the entry header) is rewritten, in a copy, to:

  * nothing                  the control: both `t` and `x` must say ok;
  * 1,000                    inside the first block;
  * the length / 2           inside a middle block;
  * the length less 100      inside the last block, whose end marker HAS
                             been read: the CRC compare caught this one
                             before the rule, and still must.

and `t` and `x` must each REFUSE it as a checksum failure (exit 1, naming
the checksum, no sanitizer report: tools/cliexit.py), with no byte of the
entry written by `x` marked as a good file.

WHAT IT CANNOT SEE: a stream cut short inside a fork that is not the last
of an archive's (the walk is the same), a stream that truncates AND carries
a matching CRC (2^-32), and Arsenic in a container other than StuffIt 5
(StuffIt 6 and 7 share the decoder; their fixtures are in the diff suite).
"""
import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__)))), "tools")
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import cliexit  # noqa: E402

MAGIC = b"\xa5\xa5\xa5\xa5"
FIXTURES = ("derived-EasyFind.dmg.sit", "derived-XMenu.dmg.sit")
MIN_LEN = 600000


def data_fork_header(b):
    """Offset of the entry header whose data fork is method 15 and over
    MIN_LEN bytes (flags: not a folder, not encrypted), or None."""
    pos = b.find(MAGIC)
    while pos >= 0 and pos + 48 <= len(b):
        flags = b[pos + 9]
        dlen = struct.unpack_from(">I", b, pos + 34)[0]
        if (not flags & 0x40 and not flags & 0x20 and dlen != 0xFFFFFFFF
                and b[pos + 46] == 15 and dlen > MIN_LEN):
            return pos
        pos = b.find(MAGIC, pos + 4)
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract",
                    default=os.path.join(REPO, "build", "rel", "macextract"))
    args = ap.parse_args()

    problems = []
    cases = 0
    work = tempfile.mkdtemp(prefix="sit5short-",
                            dir=os.path.join(REPO, ".tmp"))
    try:
        for fx in FIXTURES:
            path = os.path.join(REPO, "fixtures", fx)
            if not os.path.exists(path):
                problems.append("%s: the fixture is not here" % fx)
                continue
            raw = open(path, "rb").read()
            pos = data_fork_header(raw)
            if pos is None:
                problems.append("%s: no multi-block Arsenic data fork" % fx)
                continue
            full = struct.unpack_from(">I", raw, pos + 34)[0]
            for label, n in (("control", full), ("1,000", 1000),
                             ("half", full // 2), ("less 100", full - 100)):
                b = bytearray(raw)
                struct.pack_into(">I", b, pos + 34, n)
                arc = os.path.join(work, "case.sit")
                with open(arc, "wb") as fh:
                    fh.write(b)
                out = os.path.join(work, "out")
                shutil.rmtree(out, ignore_errors=True)
                os.mkdir(out)
                for verb, argv in (("t", ["t", arc]),
                                   ("x", ["x", "-o", out, arc])):
                    r = subprocess.run([args.macextract] + argv,
                                       capture_output=True)
                    cases += 1
                    if n == full:
                        why = cliexit.crash(r)
                        if not why and r.returncode != 0:
                            why = "exit %d, the control must be ok" % r.returncode
                    else:
                        why = cliexit.refusal(r, "checksum")
                    if why:
                        problems.append("%s: declared %s (%d), %s: %s" % (
                            fx, label, n, verb, why))
    finally:
        shutil.rmtree(work, ignore_errors=True)

    for p in problems:
        print("run_sit5short: FAIL " + p)
    print("run_sit5short: %d case(s) checked, %d problem(s)" % (
        cases, len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
