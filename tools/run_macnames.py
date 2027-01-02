#!/usr/bin/env python3
"""run_macnames.py — what the MACINTOSH shell does to a name it cannot
write as it stands.

    tools/run_macnames.py [--sink build/mac_sink_asan]

The engine cuts a name at `UNC_NAME_MAX` (255) and says so;
`tools/run_names.py` grades the CLI's answer to that. The Mac shell's
answer is different code and had none of its own: `ComponentToStr63`
caps every component at 31 characters — HFS's limit, so this happens to
every long Mac name and not just to remarkable ones — and the collision
that shortening creates is resolved by `BumpName`, off `dupFNErr` from
the File Manager rather than off the engine's flag. Neither had a test
until 2026-08-28, and OPEN_ITEMS.md said the shell did not number
collisions at all, which the first run of this file disproved
(BLOCKERS.md).

The subjects are DiskDoubler archives from `tools/synth_dd.py`, because
the shortening only bites at 31 bytes and the longest name in 932
fixtures is 120 — but no fixture nests deep enough for the ENGINE's cap
either, and both caps have to be reached in one archive shape to see
which one acted. One case uses a zip instead, and says why: a zip
declares no folders, so its folders exist only inside the paths of the
files in them.

The code under test is `mac/macextract_mac.c` itself, through the mock
Toolbox of `tests/mac_sink_test.c` (TESTING.md, *The Mac sink*).

Since 2026-08-29 it also grades the LINES of the end-of-run report —
what the Macintosh box says about each name it changed and each entry
that failed on its own. The mock prints them; what they say is the half
that can be wrong quietly.

**What this cannot see.** A name holding a '/' — legal on HFS, and
carried to the shell as ':' for it to swap back. The mock builds a Linux
path out of the leaf, so such a name cannot be created there at all: the
create fails, `BumpName` cannot fix it, and the run stops. That is the
mock's boundary and not the shell's, so no case here uses one. Nor can
this see the BOX: whether those lines are legible, scroll, and save as a
document is a question for an emulated Macintosh (tools/vmac/README.md).
"""
import argparse
import io
import os
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import unicodedata
import zipfile
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import synth_dd                                                # noqa: E402

CAP = 255                       # UNC_NAME_MAX
HFS = 31                        # one HFS name


def run(sink, archive, out):
    """(files under `out` as relative paths, exit code, report lines).

    The report lines are what the Macintosh box lists at the end of a
    run: the mock prints each one to stderr (tests/mac_sink_test.c), in
    the order the shell recorded them."""
    r = subprocess.run(sink + [archive, out], capture_output=True)
    got = {}
    for root, _, files in os.walk(out):
        for f in files:
            p = os.path.join(root, f)
            got[os.path.relpath(p, out)] = open(p, "rb").read()
    lines = [l[len("report: "):]
             for l in r.stderr.decode("mac_roman").splitlines()
             if l.startswith("report: ")]
    return got, r.returncode, lines


def check(problems, cond, msg):
    if not cond:
        problems.append(msg)
    return cond


def case(sink, tmp, name, tree, kind="ddar", corrupt=None):
    p, _ = synth_dd.write_one(tmp, name, tree, kind)
    if corrupt:
        b = bytearray(open(p, "rb").read())
        i = b.find(corrupt)
        assert i > 0, "the payload to corrupt is not in the archive"
        b[i] ^= 0x01                  # one bit: the checksum, nothing else
        open(p, "wb").write(bytes(b))
    out = os.path.join(tmp, name + ".out")
    os.mkdir(out)
    return run(sink, p, out)


def collision_case(sink, tmp, problems):
    """Two files whose names are the same for 31 characters and differ
    after. Both must come out — the second under a numbered name, the
    way an 8.3 filesystem numbered what it had to shorten."""
    base = "B" * HFS
    got, rc, rep = case(sink, tmp, "macname-collide",
                   [synth_dd.file(base + "one.txt", data=b"first\n"),
                    synth_dd.file(base + "two.txt", data=b"second\n")])
    check(problems, rc == 0, "collide: exit was %d" % rc)
    check(problems, len(got) == 2,
          "collide: wrote %r, wanted both files" % sorted(got))
    check(problems, sorted(got.values()) == [b"first\n", b"second\n"],
          "collide: the bytes are not the two entries: %r"
          % sorted(got.values()))
    check(problems, any("~1." in n for n in got),
          "collide: the second name was not numbered: %r" % sorted(got))
    check(problems, all(len(n) <= HFS for n in got),
          "collide: wrote a name longer than an HFS name: %r"
          % [len(n) for n in got])
    return 1


def folder_collision_case(sink, tmp, problems):
    """The same collision between two FOLDERS, which since 2026-09-03 is
    answered the same way: the second folder is NUMBERED rather than
    descended into. Until then `EnsureDir` took whatever directory was
    already there, so two folders shortening alike became one and their
    contents mixed — nothing was lost, but the path was not the
    archive's and neither folder was where the archive put it."""
    base = "C" * HFS
    got, rc, rep = case(sink, tmp, "macname-dircollide",
                   [synth_dd.folder(base + "folderA",
                                    [synth_dd.file("x.txt", data=b"in A\n")]),
                    synth_dd.folder(base + "folderB",
                                    [synth_dd.file("y.txt", data=b"in B\n")])])
    check(problems, rc == 0, "dircollide: exit was %d" % rc)
    check(problems, sorted(got) == [base + "/x.txt", base[:29] + "~1/y.txt"],
          "dircollide: wrote %r, wanted the second folder numbered"
          % sorted(got))
    check(problems, sorted(got.values()) == [b"in A\n", b"in B\n"],
          "dircollide: a file was lost: %r" % sorted(got.values()))
    check(problems, all(len(c) <= HFS for n in got for c in n.split("/")),
          "dircollide: a numbered folder is longer than an HFS name: %r"
          % sorted(got))
    return 1


def path_folder_case(sink, tmp, problems):
    """The same two folders in a format that declares NO folders of its
    own — a zip, where the folders exist only inside the paths of the
    files in them, which is the shape most archives a user downloads
    have. Measured 2026-09-03: this was the WORSE case, because the box
    reported the first folder's rename and said nothing at all about the
    second, whose file had gone into it.

    Written here rather than with `synth_dd` for exactly that reason:
    every other case in this file uses DiskDoubler, which declares its
    folders, and the declaration is what the old report needed."""
    a = "D" * 33 + "alpha"
    b = "D" * 33 + "beta"
    p = os.path.join(tmp, "macname-pathdirs.zip")
    with zipfile.ZipFile(p, "w") as z:
        z.writestr(a + "/x.txt", b"in A\n")
        z.writestr(b + "/y.txt", b"in B\n")
    out = os.path.join(tmp, "macname-pathdirs.out")
    os.mkdir(out)
    got, rc, rep = run(sink, p, out)
    check(problems, rc == 0, "pathdirs: exit was %d" % rc)
    check(problems, sorted(got) == ["D" * 31 + "/x.txt", "D" * 29 + "~1/y.txt"],
          "pathdirs: wrote %r, wanted the second folder numbered too — a "
          "folder no entry declares is still a folder" % sorted(got))
    check(problems, rep == [("Folder " + a + " renamed to " + "D" * 31),
                            ("Folder " + b + " renamed to " + "D" * 29 + "~1")],
          "pathdirs: both folders must be named in the report, in full: %r"
          % rep)
    return 1


def folder_again_case(sink, tmp, problems):
    """The same archive extracted TWICE into the same destination. A
    top-level folder that is already on the volume is numbered like a
    file, and the files inside the new one keep their names: the second
    run is a second copy, beside the first, not `~1` files sprayed
    through it. The maintainer's call on 2026-10-11, reversing the merge
    this case asserted before (DECISIONS.md 2026-10-11, *the folder that
    is already there*). The rename is reported, as every numbering is."""
    base = "H" * HFS
    tree = [synth_dd.folder(base + "folder",
                            [synth_dd.file("x.txt", data=b"in it\n")])]
    p, _ = synth_dd.write_one(tmp, "macname-diragain", tree)
    out = os.path.join(tmp, "macname-diragain.out")
    os.mkdir(out)
    run(sink, p, out)
    got, rc, rep = run(sink, p, out)
    check(problems, rc == 0, "diragain: exit was %d" % rc)
    check(problems, sorted(got) == [base + "/x.txt",
                                    "H" * (HFS - 2) + "~1/x.txt"],
          "diragain: wrote %r, wanted a second folder, numbered, holding "
          "the file under its own name" % sorted(got))
    check(problems, rep == ["Folder " + base + "folder renamed to "
                            + "H" * (HFS - 2) + "~1"],
          "diragain: the numbered folder must be reported, once: %r" % rep)
    return 1


def file_in_place_case(sink, tmp, problems):
    """A FILE already holding a top-level folder's name: the envelope
    layer this archive came out of (`Foo.hqx` holding `Foo` holding
    `Foo/`), or the archive itself extracted beside itself. The folder is
    numbered past it as past a folder already there, every file inside
    keeps its name, and the file is left alone. Until 2026-11-07 every
    entry failed `folder could not be created` and nothing came out, on
    System 6.0.8 as here (DECISIONS.md 2026-11-07, *the file in the
    folder's place*)."""
    tree = [synth_dd.folder("Foo", [synth_dd.file("x.txt", data=b"x\n"),
                                    synth_dd.file("y.txt", data=b"y\n")])]
    p, _ = synth_dd.write_one(tmp, "macname-fileinplace", tree)
    out = os.path.join(tmp, "macname-fileinplace.out")
    os.mkdir(out)
    with open(os.path.join(out, "Foo"), "wb") as f:
        f.write(b"the layer above\n")
    got, rc, rep = run(sink, p, out)
    check(problems, rc == 0, "fileinplace: exit was %d, report %r" % (rc, rep))
    check(problems, got == {"Foo": b"the layer above\n",
                            "Foo~1/x.txt": b"x\n", "Foo~1/y.txt": b"y\n"},
          "fileinplace: wrote %r, wanted the folder as Foo~1 beside the "
          "untouched file" % sorted(got))
    check(problems, rep == ["Folder Foo renamed to Foo~1"],
          "fileinplace: the numbered folder must be reported, once: %r" % rep)
    return 1



def file_and_folder_case(sink, tmp, problems):
    """An archive holding a file `X` and a folder `X/` side by side, which
    one HFS folder cannot hold. Whichever comes second is numbered `X~1`
    and the first keeps its name: a folder past a file as past a folder
    already there, a file past a folder as past any name taken. Until
    2026-11-07 a file first and its folder one level down failed every
    entry under `X/` (DECISIONS.md 2026-11-07, *the folder numbered past a
    file*). Such an archive is not a Mac one; written as zips, at the top
    and one folder down."""
    for order in ("file-first", "folder-first"):
        for where in ("", "In/"):
            ents = [(where + "X", b"the file\n"), (where + "X/y.txt", b"y\n")]
            if order == "folder-first":
                ents.reverse()
            tag = "%s%s" % (order, "-below" if where else "")
            p = os.path.join(tmp, "macname-xx-%s.zip" % tag)
            with zipfile.ZipFile(p, "w") as z:
                for n, b in ents:
                    z.writestr(n, b)
            out = os.path.join(tmp, "macname-xx-%s.out" % tag)
            os.mkdir(out)
            got, rc, rep = run(sink, p, out)
            if order == "file-first":
                want = {where + "X": b"the file\n", where + "X~1/y.txt": b"y\n"}
                line = "Folder X renamed to X~1"
            else:
                want = {where + "X~1": b"the file\n", where + "X/y.txt": b"y\n"}
                line = "X renamed to X~1"
            check(problems, rc == 0, "xx %s: exit was %d, report %r"
                  % (tag, rc, rep))
            check(problems, got == want, "xx %s: wrote %r, wanted %r"
                  % (tag, sorted(got), sorted(want)))
            check(problems, rep == [line],
                  "xx %s: wanted the one line %r: %r" % (tag, line, rep))
    return 1


def folder_crowd_case(sink, tmp, problems):
    """More FOLDERS alike than the numbering has digits for. `BumpName`
    writes two, so the hundred-and-first is where numbering stops — and
    what is left there is the old behaviour, a merge, which keeps every
    file. The alternative would be to fail the entry, and a folder that
    fails takes everything under it with it."""
    base = "G" * 20 + "Correspondence no"
    tree = [synth_dd.folder(base + "%03d" % i,
                            [synth_dd.file("letter%03d.txt" % i,
                                           data=b"no%03d\n" % i)])
            for i in range(101)]
    got, rc, rep = case(sink, tmp, "macname-dircrowd", tree)
    check(problems, rc == 0, "dircrowd: exit was %d" % rc)
    check(problems, len(got) == 101,
          "dircrowd: wrote %d files, wanted every one of the 101" % len(got))
    check(problems, len(set(os.path.dirname(n) for n in got)) == 100,
          "dircrowd: wanted 100 folders and the last one merged, got %d"
          % len(set(os.path.dirname(n) for n in got)))
    check(problems, base[:28] + "~99" in set(os.path.dirname(n) for n in got),
          "dircrowd: the folder numbering did not reach two digits: %r"
          % sorted(set(os.path.dirname(n) for n in got))[-3:])
    merged = [l for l in rep if " combined with " in l]
    check(problems, len(merged) == 1 and merged[0].startswith(
              "Folder " + base + "100 combined with "),
          "dircrowd: the folder past the numbering is not reported as "
          "merged: %r" % merged)
    return 1


def engine_cap_case(sink, tmp, problems):
    """The other cap, reached the only way a Macintosh format can reach
    it: four 63-byte folders sum to exactly 255, so the engine cuts the
    leaf's path onto the folder's own. The shell then shortens every
    component to 31 — which is why the whole path is short here — and
    the numbering is what keeps the file: without it the create would
    hit the folder."""
    node = synth_dd.file("leaf.txt", data=b"deep\n")
    for _ in range(4):
        node = synth_dd.folder("f" * 63, [node])
    got, rc, rep = case(sink, tmp, "macname-deep", [node])
    check(problems, rc == 0, "deep: exit was %d" % rc)
    check(problems, len(got) == 1 and list(got.values()) == [b"deep\n"],
          "deep: wrote %r, wanted the one file" % sorted(got))
    if got:
        leaf = sorted(got)[0]
        check(problems, "~1" in leaf,
              "deep: the cut path landed on its own folder and was not "
              "numbered: %r" % leaf)
        check(problems, all(len(c) <= HFS for c in leaf.split("/")),
              "deep: wrote a component longer than an HFS name: %r"
              % [len(c) for c in leaf.split("/")])
    return 1


def edge_cases(sink, tmp, problems):
    """Both sides of the 31-character cut, and the name that is nothing
    at all: a zero-length name becomes `_` rather than an unnamed file
    the File Manager would refuse."""
    got, rc, rep = case(sink, tmp, "macname-edge",
                   [synth_dd.file("D" * HFS, data=b"exactly 31\n"),
                    synth_dd.file("E" * (HFS + 9), data=b"forty\n"),
                    synth_dd.file("", data=b"noname\n")])
    check(problems, rc == 0, "edge: exit was %d" % rc)
    check(problems, "D" * HFS in got and got["D" * HFS] == b"exactly 31\n",
          "edge: a 31-character name was not written whole: %r" % sorted(got))
    check(problems, "E" * HFS in got and got["E" * HFS] == b"forty\n",
          "edge: a 40-character name was not cut to 31: %r" % sorted(got))
    check(problems, got.get("_") == b"noname\n",
          "edge: a nameless entry was not written as `_`: %r" % sorted(got))
    return 1


def extension_case(sink, tmp, problems):
    """A name too long for HFS keeps its EXTENSION and loses stem, and a
    name that has to be numbered takes the `~1` BEFORE the extension.
    Cutting the other way leaves `...ForTheBoard.rt`, and `dup.txt~1`
    leaves a name that no longer says what opens it — which matters
    because a file that arrived with a suffix generally came off a
    machine that has no forks and no type or creator, so the suffix is
    all there is (2026-08-29; it was the first thing cut for a few
    hours, which was backwards)."""
    fits = "MyQuarterlyReportForTheBoard.rtf"        # 32; 31 without 1 stem
    huge = "AnotherVeryLongDocumentNameIndeedYesReally.rtf"
    got, rc, rep = case(sink, tmp, "macname-ext",
                        [synth_dd.file(fits, data=b"rtf\n"),
                         synth_dd.file(huge, data=b"big\n"),
                         synth_dd.file("dup.txt", data=b"d1\n"),
                         synth_dd.file("dup.txt", data=b"d2\n")])
    check(problems, rc == 0, "ext: exit was %d" % rc)
    check(problems, fits[:27] + ".rtf" in got,
          "ext: the stem was not what got cut: %r" % sorted(got))
    check(problems, huge[:27] + ".rtf" in got,
          "ext: a much longer name lost its extension: %r" % sorted(got))
    check(problems, "dup~1.txt" in got,
          "ext: the number did not go before the extension: %r" % sorted(got))
    check(problems, sorted(got.values()) == [b"big\n", b"d1\n", b"d2\n",
                                             b"rtf\n"],
          "ext: a file was lost: %r" % sorted(got.values()))
    check(problems, "dup.txt renamed to dup~1.txt" in rep,
          "ext: the numbered file is not in the report: %r" % rep)
    check(problems, (fits + " renamed to " + fits[:27] + ".rtf") in rep,
          "ext: the shortened name is not in the report: %r" % rep)
    return 1


def report_case(sink, tmp, problems):
    """What the end-of-run box lists. Every name this shell changed is
    named twice — the archive's and the disk's — including the SECOND of
    two folders that shorten alike, which since 2026-09-03 is a folder
    of its own with a number rather than a merge into the first."""
    a = "D" * 33 + "alpha"
    b = "D" * 33 + "beta"
    got, rc, rep = case(sink, tmp, "macname-report",
                        [synth_dd.folder(a, [synth_dd.file("x.txt",
                                                           data=b"in A\n")]),
                         synth_dd.folder(b, [synth_dd.file("y.txt",
                                                           data=b"in B\n")])])
    check(problems, rc == 0, "report: exit was %d" % rc)
    renamed = [l for l in rep if " renamed to " in l]
    merged = [l for l in rep if " combined with " in l]
    check(problems, renamed == ["Folder " + a + " renamed to " + a[:31],
                                "Folder " + b + " renamed to " + b[:29] + "~1"],
          "report: both folders are not reported once each, in full: %r" % rep)
    check(problems, merged == [],
          "report: a folder was merged where it could have been numbered: %r"
          % rep)
    check(problems, all(len(l) > 60 for l in rep),
          "report: a name was cut short of what the archive calls it — the "
          "list exists to say which file became which: %r" % rep)
    # The files in it are NOT reported: their own names were writable.
    check(problems, len(rep) == 2,
          "report: something with an untouched name was reported: %r" % rep)
    check(problems, sorted(got.values()) == [b"in A\n", b"in B\n"],
          "report: a merged folder lost a file: %r" % sorted(got.values()))
    return 1


def failure_case(sink, tmp, problems):
    """A per-entry failure that does not stop the archive. Until
    2026-08-29 the whole of what the user was told was "some entries
    could not be extracted", which names neither the entry nor what to
    do about it."""
    got, rc, rep = case(sink, tmp, "macname-fail",
                        [synth_dd.file("good.txt", data=b"GOOD\n",
                                       stored=True),
                         synth_dd.file("broken.txt", data=b"BROKENBROKEN\n",
                                       stored=True)],
                        corrupt=b"BROKENBROKEN")
    check(problems, got.get("good.txt") == b"GOOD\n",
          "fail: the sound entry did not come out: %r" % sorted(got))
    check(problems, any(l == "broken.txt: checksum mismatch" for l in rep),
          "fail: the damaged entry is not named in the report: %r" % rep)
    check(problems, not any(l.startswith("good.txt") for l in rep),
          "fail: a sound entry was reported as a problem: %r" % rep)
    return 1


def crowd_case(sink, tmp, problems):
    """More names alike than the numbering had digits for. Until
    2026-08-29 the suffix ran "~1".."~9" and the TENTH such name
    returned -1 from begin_entry, which the engine reads as "abort the
    archive": everything after it was silently never written. Measured
    on a Mac Plus, with eighteen photographs (BLOCKERS.md).

    Now the suffix goes to "~99", and a name that still cannot be made
    unique fails ITS OWN entry — so the file after it comes out, which
    is the half that matters."""
    base = "F" * 20 + "Photograph Of The Summer no"
    tree = [synth_dd.file(base + "%02d" % i, data=b"pic%02d\n" % i)
            for i in range(102)]
    tree.append(synth_dd.file("zzz.txt", data=b"after them all\n"))
    got, rc, rep = case(sink, tmp, "macname-crowd", tree)
    check(problems, got.get("zzz.txt") == b"after them all\n",
          "crowd: the entry AFTER the crowd never came out — the archive "
          "was aborted rather than the entry: %d file(s)" % len(got))
    check(problems, len(got) == 101,
          "crowd: wrote %d files, wanted 100 numbered + 1" % len(got))
    check(problems, base[:28] + "~99" in got,
          "crowd: the numbering did not reach two digits: %r"
          % sorted(got)[-3:])
    failed = [l for l in rep if l.endswith(": no free name")]
    check(problems, len(failed) == 2,
          "crowd: wanted the 2 unplaceable entries reported, got %r" % failed)
    return 1


def folder_table_full_case(sink, tmp, problems):
    """More folders than the memo has rows — 250 against 200 — which is
    where numbering stops and folders merge again. The assertion is not
    that they are numbered; it is that no folder is SPLIT. A run that
    forgot a folder half way through would send the rest of its files
    somewhere else, and one archive folder across two disk folders is
    worse than the merge numbering replaces, which is why the table
    never evicts (DECISIONS.md 2026-09-03)."""
    base = "I" * 20 + "Chapter"
    tree = [synth_dd.folder(base + "%03d" % i,
                            [synth_dd.file("a%03d.txt" % i, data=b"a%03d\n" % i),
                             synth_dd.file("b%03d.txt" % i, data=b"b%03d\n" % i)])
            for i in range(250)]
    got, rc, rep = case(sink, tmp, "macname-dirfull", tree)
    check(problems, rc == 0, "dirfull: exit was %d" % rc)
    check(problems, len(got) == 500,
          "dirfull: wrote %d files, wanted all 500" % len(got))
    split = [i for i in range(250)
             if os.path.dirname(next((n for n in got
                                      if os.path.basename(n) == "a%03d.txt" % i),
                                     "?/?"))
             != os.path.dirname(next((n for n in got
                                      if os.path.basename(n) == "b%03d.txt" % i),
                                     "!/!"))]
    check(problems, split == [],
          "dirfull: %d folder(s) were split across two folders on disk, "
          "starting at %r" % (len(split), split[:3]))
    return 1


def utf8_case(sink, tmp, problems):
    """A UTF-8 name folded into the bytes an HFS name holds.

    StuffIt 5 states its names in UTF-8 and every other Mac format here
    states them in MacRoman (macextract.h, `name_utf8`), so the shell
    folds one into the other before anything else looks at the name —
    otherwise the Macintosh writes the mojibake the Linux CLI wrote
    until 2026-09-22. The cases are driven straight through
    `sink_begin` by `mac_sink_test.c --utf8`, listed there: nothing in
    this tree writes a StuffIt 5 archive, and what is under test is the
    SHELL. That the ENGINE sets the flag is graded by run_diff.py over
    the corpus's own StuffIt 5 fixtures.

    Names below are the bytes that reach the disk — MacRoman, so
    `\xc4` is the folder mark and `\x8e` is an e-acute."""
    out = os.path.join(tmp, "utf8")
    os.mkdir(out)
    r = subprocess.run(sink + ["--utf8", out], capture_output=True)
    # Walked as BYTES: these names are MacRoman and are not text to
    # this host, so decoding them here would only lose them.
    got = set()
    for root, ds, fs in os.walk(os.fsencode(out)):
        for f in list(fs) + list(ds):
            got.add(os.path.relpath(os.path.join(root, f), os.fsencode(out)))
    rep = [l[len("report: "):]
           for l in r.stderr.decode("mac_roman").splitlines()
           if l.startswith("report: ")]
    check(problems, r.returncode == 0, "utf8: exit was %d" % r.returncode)

    want = {
        # U+0192 -> MacRoman 0xC4, and the file under it.
        b"Cool Tools \xc4",
        b"Cool Tools \xc4/Cool Tools doc",
        # Three characters MacRoman has no byte for.
        b"___.rtf",
        b"__", b"__/plain",
        # 16 x U+00E9 is 32 bytes of UTF-8 and 16 of MacRoman: the
        # 31-character cut acts on the FOLDED name, so nothing is cut.
        b"\x8e" * 16,
        # Two different unwritable characters fold to one disk name.
        b"_.txt", b"_~1.txt",
        # The same bytes with the flag clear are not folded at all.
        b"\xc6\x92 classic",
    }
    check(problems, got == want,
          "utf8: on disk %r, wanted %r" % (sorted(got - want),
                                           sorted(want - got)))
    lost = [l for l in rep if l.endswith(": unknown characters replaced")]
    check(problems, len(lost) == 4,
          "utf8: %d report line(s) about unwritable characters, wanted 4: %r"
          % (len(lost), rep))
    check(problems, any(l.startswith("Folder __:") for l in lost),
          "utf8: the folder that lost characters is not named: %r" % (lost,))
    # A file inside a folder that lost characters is not itself
    # reported: the folder is said once, and an archive of Japanese
    # names would otherwise fill the box with one line per file.
    check(problems, not any(l.startswith("plain") for l in rep),
          "utf8: a file under a folded folder was reported too: %r" % (rep,))
    # A name the fold left ALONE says nothing at all.
    check(problems, not any("classic" in l for l in rep),
          "utf8: a name that lost nothing was reported: %r" % (rep,))
    return 1


def zip_of(names):
    """A stored zip: (name bytes, flags, host, extra field) each, one byte of
    data, and the names as given, which no library here will write."""
    body, cd = b"", b""
    for name, flags, host, extra in names:
        crc = zlib.crc32(b"z")
        rec = struct.pack("<HHHHIIIHH", flags, 0, 0, 0x5A21, crc, 1, 1,
                          len(name), len(extra))
        cd += (b"PK\1\2" + bytes([20, host]) + struct.pack("<H", 20) + rec +
               struct.pack("<HHHII", 0, 0, 0, 0, len(body)) + name + extra)
        body += b"PK\3\4" + struct.pack("<H", 20) + rec + name + extra + b"z"
    return body + cd + b"PK\5\6" + struct.pack(
        "<HHHHIIH", 0, 0, len(names), len(names), len(cd), len(body), 0)


def zip_names_case(sink, tmp, problems):
    """Names in UTF-8 in a zip: the ones that say so, by bit 11 or Info-ZIP's
    Unicode Path field, and a Unix's that do not. And the ones that are not.

    Cannot see: what Mac OS X's own archiver writes, which no specimen here
    came from; its two-part accents are made by unicodedata instead."""
    def up(name, real, crc=None):
        b = struct.pack("<BI", 1, zlib.crc32(name) if crc is None else crc) + real
        return struct.pack("<HH", 0x7075, len(b)) + b

    def disk(what, blob, **env):
        a = os.path.join(tmp, what + ".zip")
        if blob is not None:
            with open(a, "wb") as f:
                f.write(blob)
        out = os.path.join(tmp, what)
        os.mkdir(out)
        r = subprocess.run(sink + [a, out], capture_output=True,
                           env=dict(os.environ, **env))
        check(problems, r.returncode == 0, "%s: exit was %d" % (what, r.returncode))
        return {os.path.relpath(os.path.join(d, f), os.fsencode(out))
                for d, _, fs in os.walk(os.fsencode(out)) for f in fs}

    def same(what, got, want):
        check(problems, got == want, "%s: on disk %r, wanted %r" % (
            what, sorted(got - want), sorted(want - got)))

    e = "é".encode()
    dos = b"\x82"                                     # the same in CP 437
    same("zipnames", disk("zipnames", zip_of([
        (b"bit " + e, 0x800, 0, b""),
        (b"unix " + e, 0, 3, b""),
        (b"osx " + e, 0, 19, b""),
        (b"dos in utf8 " + e, 0, 0, b""),
        (b"mac " + b"\x8e", 0, 7, b""),
        (b"dos " + dos, 0, 0, b""),
        (b"ntfs " + dos, 0, 11, b""),
        (b"dos no letter \xb0", 0, 0, b""),
        (b"unix latin1 \xe9", 0, 3, b""),
        (b"bit but not \xe9", 0x800, 3, b""),
        (b"field " + dos, 0, 11, up(b"field " + dos, b"field " + e)),
        (b"field stale " + dos, 0, 11, up(b"", b"no " + e, 1)),
        (b"D" + dos + b"/in", 0, 11, up(b"D" + dos + b"/in", b"D" + e + b"/in")),
        (b"D" + e + b"/too", 0x800, 3, b"")])), {
        b"bit \x8e", b"unix \x8e", b"osx \x8e", b"dos in utf8 \x8e",
        b"mac \x8e", b"dos \x8e", b"ntfs \x8e", b"dos no letter _", b"unix latin1 \xe9", b"bit but not \xe9",
        b"field \x8e", b"field stale \x8e", b"D\x8e/in", b"D\x8e/too"})

    # On a Japanese System a DOS name is a Japanese PC's, and stays.
    sjis = "テスト.txt".encode("cp932")
    same("zipnames-japanese", disk("zipnames-japanese", zip_of(
        [(sjis, 0, 0, b"")]), UNC_SINK_SCRIPT="2"), {sjis})

    # Every accented letter MacRoman has, its accent apart.
    names, want = [], set()
    for c in range(0x80, 0x100):
        u = unicodedata.normalize("NFD", bytes([c]).decode("mac_roman"))
        if len(u) == 2 and u[0].isalpha():
            names.append((b"%02x " % c + u.encode(), 0, 3, b""))
            want.add(b"%02x " % c + bytes([c]))
    check(problems, len(want) == 52, "zipnames: %d letters, not 52" % len(want))
    # And what it has not: an accent on another letter, or on none.
    names += [("no ń".replace("ń", "n\u0301").encode(), 0, 3, b""),
              ("no \u0301".encode(), 0, 3, b"")]
    want |= {b"no n_", b"no _"}
    same("zipnames-apart", disk("zipnames-apart", zip_of(names)), want)

    # The programs that are here.
    src = os.path.join(tmp, "zipsrc")
    os.makedirs(os.path.join(src, "Übung"))
    for n in ("café", "Übung/ñ"):
        with open(os.path.join(src, n), "wb") as f:
            f.write(b"z")
    want = {b"caf\x8e", b"\x86bung/\x96"}
    with zipfile.ZipFile(os.path.join(tmp, "by-python.zip"), "w") as z:
        for n in ("café", "Übung/ñ"):
            z.write(os.path.join(src, n), n)
    same("by-python", disk("by-python", None), want)
    for what, cmd in (("by-zip", ["zip", "-qr"]), ("by-7z", ["7z", "a", "-bso0"])):
        if shutil.which(cmd[0]):
            subprocess.run(cmd + [os.path.join(tmp, what + ".zip"), "."], cwd=src,
                           check=True, capture_output=True)
            same(what, disk(what, None), want)

    # A tar with no pax header: GNU tar's own, a long name among them, and a
    # classic Macintosh's.
    import tarfile
    long = "é" * 30 + "/" + "x" * 90
    for what, fmt, enc, given, out in (
            ("tar-gnu", tarfile.GNU_FORMAT, "utf-8", ("café", long),
             {b"caf\x8e", b"\x8e" * 30 + b"/" + b"x" * 31}),
            ("tar-mac", tarfile.USTAR_FORMAT, "mac_roman", ("café",), {b"caf\x8e"})):
        p = os.path.join(tmp, what + ".zip")          # the suffix is not read
        with tarfile.open(p, "w", format=fmt, encoding=enc) as t:
            for n in given:
                i = tarfile.TarInfo(n)
                i.size = 1
                t.addfile(i, io.BytesIO(b"z"))
        same(what, disk(what, None), out)
    return 1


CASES = [
    ("collision", lambda *a: collision_case(*a)),
    ("folder-collision", lambda *a: folder_collision_case(*a)),
    ("path-folder", lambda *a: path_folder_case(*a)),
    ("folder-again", lambda *a: folder_again_case(*a)),
    ("file-in-place", lambda *a: file_in_place_case(*a)),
    ("file-and-folder", lambda *a: file_and_folder_case(*a)),
    ("folder-crowd", lambda *a: folder_crowd_case(*a)),
    ("folder-table-full", lambda *a: folder_table_full_case(*a)),
    ("engine-cap", lambda *a: engine_cap_case(*a)),
    ("edges", lambda *a: edge_cases(*a)),
    ("extension", lambda *a: extension_case(*a)),
    ("report", lambda *a: report_case(*a)),
    ("failure", lambda *a: failure_case(*a)),
    ("crowd", lambda *a: crowd_case(*a)),
    ("utf8", lambda *a: utf8_case(*a)),
    ("zip-names", lambda *a: zip_names_case(*a)),
]


def main():
    ap = argparse.ArgumentParser()
    # A LIST, so a cross-built sink can be run under an emulator:
    #   --sink "qemu-m68k build/mac_sink_m68k"
    ap.add_argument("--sink", default="build/mac_sink_asan")
    ap.add_argument("--case", action="append",
                    help="run only these cases (default: all); "
                         + ", ".join(n for n, _ in CASES))
    args = ap.parse_args()
    sink = shlex.split(args.sink)
    if not os.path.exists(sink[-1]):
        print("macnames: %s absent, skipped" % sink[-1])
        return 0
    if args.case:
        unknown = [c for c in args.case if c not in dict(CASES)]
        if unknown:
            print("macnames: no such case: %s" % ", ".join(unknown))
            return 2

    problems = []
    ran = 0
    tmp = tempfile.mkdtemp()
    try:
        for cname, fn in CASES:
            if args.case and cname not in args.case:
                continue
            ran += fn(sink, tmp, problems)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    for p in problems:
        print("MACNAMES FAIL " + p)
    print("macnames: %d case(s) checked, %d problem(s)" % (ran, len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
