#!/usr/bin/env python3
"""Check that every call a 64K ROM lacks is guarded or said to be safe.

A Macintosh 512K's 64K ROM lacks the routines the 128K ROM added; called
there, each bombs (FORMATS.md, *A true Macintosh 512K*). Nothing on Linux
and no 128K-ROM emulator tier can see that; only `sys30.py --rom64` does,
and two such calls went in unseen on 2026-12-19 (DECISIONS.md 2026-12-24,
*the calls a 64K ROM lacks, grepped*).

What it reads: every .c and .h under mac/ and tools/overlay/, except
mac/mac_mocks.h (the host's stand-ins). A call is a listed name followed
by "(" outside a comment. It passes if its own line, the line above, or
anything earlier in the same function or in the comment that leads it names
the guard: `0x028E` (ROM85, the low-memory word that is > 0 on a
128K ROM or later, Inside Macintosh IV-xii), its seam `OVL_LOWMEM_ROM85`, or a comment saying `64K ROM:`
and why the call is safe there. Not the name ROM85 itself: LMGetROM85
also reads the colour bit (BarInColour), and passed Draw1Control.

The names, two sources:
  * MEASURED to bomb on the 64K ROM with the Hard Disk 20 file loaded,
    tools/vmac/traptest (FORMATS.md, *A true Macintosh 512K*): MaxApplZone,
    PurgeSpace, MoveHHi, HGetState, Count1Resources, Get1Resource;
  * Inside Macintosh IV, the routines its chapter summaries list as the
    128K ROM's (not measured here): the rest of NEW_IN_128K below. Left out:
    MaxBlock and NGetTrapAddress, measured returning there (traptest); and
    SetFractEnable and Environs, which IV marks [Not in ROM] (glue).

WHAT IT CANNOT SEE: the File Manager's hierarchical calls (PBGetCatInfo,
PBOpenWD, PBH*...), which a 64K ROM gets from the Hard Disk 20 file and
without it lacks — extraction there needs that file (FORMATS.md, same
section), so they are not listed; any routine a 64K ROM lacks that is not
in Inside Macintosh IV's summaries; whether a guard is correct or covers
the call (a marker passes whatever the code does, and one anywhere earlier
in a function passes every later call in it); a call made through a
macro or a function pointer; and code the toolchain links in (Retro68's
runtime), which is not in this source.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIRS = ("mac", "tools/overlay")
SKIP = {"mac/mac_mocks.h"}

MEASURED = ("MaxApplZone", "PurgeSpace", "MoveHHi", "HGetState",
            "Count1Resources", "Get1Resource")
NEW_IN_128K = MEASURED + (
    # IV, The Memory Manager
    "StackSpace", "NewEmptyHandle", "HSetRBit", "HClrRBit", "HSetState",
    # IV, The Resource Manager
    "Count1Types", "Get1IndType", "Get1IndResource", "Get1NamedResource",
    "Unique1ID", "MaxSizeRsrc", "RsrcMapEntry", "OpenRFPerm",
    # IV, QuickDraw and The Font Manager
    "SeedFill", "CalcMask", "CopyMask", "MeasureText", "FontMetrics",
    "SetFScaleDisable",
    # IV, The Window, Control and Menu Managers, TextEdit, Dialogs
    "TrackBox", "ZoomWindow", "UpdtControl", "Draw1Control",
    "InsMenuItem", "DelMenuItem", "TESelView", "TEPinScroll", "TEAutoView",
    "HideDItem", "ShowDItem", "FindDItem", "UpdtDialog",
    # IV, The Toolbox Utilities
    "FixATan2", "FixDiv", "FracCos", "FracSin", "FracDiv", "FracMul",
    "FracSqrt", "Long2Fix", "Fix2Long", "Fix2Frac", "Frac2Fix", "Fix2X",
    "X2Fix", "Frac2X", "X2Frac",
    # IV, The OS Event Manager and The Operating System Utilities
    "PPostEvent", "NSetTrapAddress", "RelString",
)
CALL = re.compile(r"\b(" + "|".join(NEW_IN_128K) + r")\s*\(")
MARK = re.compile(r"0x028E|OVL_LOWMEM_ROM85|64K ROM:")


def split_comments(text):
    """Per line, (code, comment): C comments removed from code, kept apart."""
    out, in_c = [], False
    for line in text.split("\n"):
        code, com, i = [], [], 0
        while i < len(line):
            if in_c:
                j = line.find("*/", i)
                if j < 0:
                    com.append(line[i:]); i = len(line)
                else:
                    com.append(line[i:j]); i = j + 2; in_c = False
            elif line.startswith("/*", i):
                in_c = True; i += 2
            elif line.startswith("//", i):
                com.append(line[i + 2:]); i = len(line)
            elif line[i] == '"':
                j = i + 1
                while j < len(line) and line[j] != '"':
                    j += 2 if line[j] == "\\" else 1
                code.append('""'); i = j + 1
            else:
                code.append(line[i]); i += 1
        out.append(("".join(code), " ".join(com)))
    return out


def scan(name, text):
    """A function ends at a "}" in column 0, this source's style; counting
    braces drifts across #if/#else arms that each open one."""
    lines = split_comments(text)
    bad, scope = [], False
    for n, (code, com) in enumerate(lines):
        if code.lstrip().startswith("#"):
            continue             # a #define of the seam guards nothing
        here = code + " " + com
        prev = " ".join(lines[n - 1]) if n else ""
        for m in CALL.finditer(code):
            if not (MARK.search(here) or MARK.search(prev) or scope):
                bad.append("%s:%d: %s() with no 64K ROM guard"
                           % (name, n + 1, m.group(1)))
        if MARK.search(here):
            scope = True
        if code.startswith("}"):
            scope = False
    return bad


def sources():
    for d in DIRS:
        for dp, _, fs in os.walk(os.path.join(ROOT, d)):
            for f in sorted(fs):
                if f.endswith((".c", ".h")):
                    p = os.path.join(dp, f)
                    rel = os.path.relpath(p, ROOT)
                    if rel not in SKIP:
                        with open(p, encoding="latin-1") as fh:
                            yield rel, fh.read()


def selftest():
    cases = [
        ("MoveHHi(h);\n", 1),
        ("if (*(const short *)0x028EL > 0) MoveHHi(h);\n", 0),
        ("if (*(const short *)0x028EL > 0)\n    MoveHHi(h);\n", 0),
        ("/* 64K ROM: behind the Desktop Manager */\nGet1Resource('a', 1);\n", 0),
        ("Get1Resource('a', 1);   /* 64K ROM: test build only */\n", 0),
        ("/* MoveHHi(h) in a comment */\n", 0),
        ("/* a block\n * MoveHHi(h) inside it\n */\n", 0),
        ('s = "MoveHHi(";\n', 0),
        ("x = 1;\nHGetState(h);\n", 1),
        ("/* an unrelated ROM comment */\nDraw1Control(c);\n", 1),
        ("#define OVL_LOWMEM_ROM85 0x028EL\nstatic void f(void)\n{\n    MoveHHi(h);\n}\n", 1),
        ("/* 64K ROM: never reached there */\nstatic void f(void)\n{\n    x();\n    OpenRFPerm(a);\n}\n", 0),
        ("static void f(void)\n{\n    if (*(short *)0x028EL <= 0) return;\n    x();\n    MoveHHi(h);\n}\n", 0),
        ("static void f(void)\n{\n    if (*(short *)0x028EL <= 0) return;\n}\n\nstatic void g(void)\n{\n    x();\n    MoveHHi(h);\n}\n", 1),
        ("/* 64K ROM: f only */\nstatic void f(void)\n{\n}\n\nstatic void g(void)\n{\n    x();\n    MoveHHi(h);\n}\n", 1),
    ]
    ok = True
    for text, want in cases:
        got = len(scan("selftest", text))
        if got != want:
            print("check_rom64 selftest: %r gave %d, want %d" % (text, got, want))
            ok = False
    # With every marker in a file removed, every call in it must fail:
    # the check sees each call this tree makes.
    files = 0
    for rel, text in sources():
        calls = sum(len(CALL.findall(c)) for c, _ in split_comments(text))
        if not calls:
            continue
        files += 1
        got = len(scan(rel, MARK.sub("XXXX", text)))
        if got != calls:
            print("check_rom64 selftest: %s, markers removed: %d of %d calls fail"
                  % (rel, got, calls))
            ok = False
    if files == 0:
        print("check_rom64 selftest: no call found in the tree")
        ok = False
    return ok


def main():
    if "--selftest" in sys.argv and not selftest():
        return 1
    bad, calls = [], 0
    for rel, text in sources():
        calls += sum(len(CALL.findall(c)) for c, _ in split_comments(text))
        bad += scan(rel, text)
    for b in bad:
        print(b)
    print("check_rom64: %d call(s) of %d 128K-ROM routines, %d unguarded"
          % (calls, len(NEW_IN_128K), len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
