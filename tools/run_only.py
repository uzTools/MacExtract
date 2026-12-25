#!/usr/bin/env python3
"""run_only.py — `--only`: acting on the entries the user named.

`--only NAME` restricts `l`, `x` and `t` to the entries named, and is
the CLI half of selective extraction. Underneath it is the one thing
`UncSink.begin_entry` could always do and no host had ever asked for:
return >0 for SOME entries and 0 for others while writing. Listing
returned >0 for every entry, and both hosts returned it for every
directory, so the branch was live in all 25 format files — but never
mixed, which is the shape a selection has.

What is asserted, and why it is not graded against our own output:

  a selected entry is byte-identical to the same entry from the FULL
  extraction of the same archive, fork for fork

which is transitive to `unar`, because the full extraction is what the
932-fixture differential suite grades (TESTING.md). `unar` has no
per-file selection of its own, so there is no direct oracle for a
subset, and this is the nearest thing that is not circular.

  the selection is a STRICT subset

is the assertion that can fail. Without it a `--only` that was ignored
entirely — the whole archive extracted every time — passes every
byte comparison above it, since a superset contains every file it is
compared against.

  a selector that matches nothing exits nonzero

because a mistyped name would otherwise extract nothing, say nothing
and exit 0.

The generated cases carry folders and resource forks on purpose: a
FOLDER is the entry both hosts have always skipped, and the two formats
that called `end_entry` for a skipped one anyway — Now Compress and
DiskDoubler, corrected 2026-08-28 — are the two built here.

What this CANNOT see:

  * whether skipping an entry SAVED anything. A format that seeks past
    a skipped entry (Compact Pro, StuffIt, zip, Now Compress) and one
    that decodes and discards it (PackIt, whose compressed entries state
    no end) pass this identically; nothing here measures time or I/O.
  * a defect that corrupts the full extraction and the selective one
    the same way. The reference side is our own full run; `unar` is
    what grades that, in the diff suite.
  * the Macintosh shell, which has no selection UI and does not use
    this option.
  * a Tome layer pair other than the one fixture `tome_cases` names
    (a Tome's resource fork read after its data fork is the only place
    a selector is judged across two layers).
  * encrypted entries and segmented sets, neither of which the sweep
    reaches: the corpus has no encrypted archive, and a part of a set
    is exempt from filtering (it unwraps into the archive first).
  * anything about a fixture whose names had to be SHORTENED to reach
    this filesystem — the sweep skips those, because the path on disk
    is then not the name `--only` matches against.
"""
import argparse
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import synth_dd                                        # noqa: E402
import synth_now                                       # noqa: E402

TIMEOUT = 180


def run(mac, args, timeout=TIMEOUT):
    return subprocess.run([mac] + args, capture_output=True, timeout=timeout)


def tree(out):
    """{relative path: contents} for every file under `out`."""
    got = {}
    for root, _, files in os.walk(out):
        for f in files:
            p = os.path.join(root, f)
            with open(p, "rb") as fh:
                got[os.path.relpath(p, out)] = fh.read()
    return got


def rows(stdout):
    """The entry names of an `l` listing."""
    out = []
    for line in stdout.decode("utf-8", "replace").splitlines():
        parts = line.split(None, 4)
        if len(parts) == 5 and parts[0] in ("f", "d"):
            out.append(parts[4])
    return out


def check(problems, cond, msg):
    if not cond:
        problems.append(msg)
    return cond


def under(path, sel):
    """Is `path` what selecting `sel` may produce? The entry itself, its
    resource-fork sidecar, or something inside it when it is a folder."""
    return path == sel or path == sel + ".rsrc" or path.startswith(sel + "/")


def selective(mac, problems, label, archive, full, sel, extra=(), allow=()):
    """Extract `archive` with --only `sel` and hold it against `full`.

    `allow` names files that may appear outside the selection because
    they are not entries at all — the archive's own comment is the only
    one, and `comment_cases` below asserts that rule from both sides.
    """
    out = tempfile.mkdtemp()
    try:
        run(mac, ["x", archive, "-o", out, "--only", sel] + list(extra))
        got = tree(out)
    finally:
        shutil.rmtree(out, ignore_errors=True)

    if not check(problems, got, "%s: --only %r wrote nothing" % (label, sel)):
        return
    check(problems, len(got) < len(full),
          "%s: --only %r wrote %d of %d files — not a strict subset"
          % (label, sel, len(got), len(full)))
    for path, data in sorted(got.items()):
        if not check(problems, under(path, sel) or path in allow,
                     "%s: --only %r also wrote %r" % (label, sel, path)):
            continue
        if not check(problems, path in full,
                     "%s: --only %r wrote %r, which the full extraction "
                     "did not" % (label, sel, path)):
            continue
        check(problems, data == full[path],
              "%s: --only %r: %r differs from the full extraction "
              "(%d bytes vs %d)" % (label, sel, path, len(data),
                                    len(full[path])))


def full_extract(mac, archive, extra=()):
    """(files, stderr) for a whole archive."""
    out = tempfile.mkdtemp()
    try:
        r = run(mac, ["x", archive, "-o", out] + list(extra))
        return tree(out), r.stderr.decode("utf-8", "replace")
    finally:
        shutil.rmtree(out, ignore_errors=True)


# ------------------------------------------------------------------
# Generated cases: run everywhere, fixtures or no fixtures
# ------------------------------------------------------------------

def zip_cases(mac, tmp, problems):
    """A plain zip: names, folders, several selectors, and the misses."""
    p = os.path.join(tmp, "only.zip")
    with zipfile.ZipFile(p, "w") as z:
        z.writestr("top.txt", b"the one at the top\n")
        z.writestr("a/x.txt", b"first inside a\n")
        z.writestr("a/y.txt", b"second inside a\n")
        z.writestr("b/z.txt", b"the one inside b\n")

    full, _ = full_extract(mac, p)
    if not check(problems, len(full) == 4,
                 "zip: the full extraction wrote %d files, expected 4"
                 % len(full)):
        return 0

    selective(mac, problems, "zip", p, full, "top.txt")
    selective(mac, problems, "zip", p, full, "a/x.txt")
    selective(mac, problems, "zip", p, full, "a")        # a folder

    # Two at once, from two different folders.
    out = os.path.join(tmp, "two")
    os.mkdir(out)
    run(mac, ["x", p, "-o", out, "--only", "a/y.txt", "--only", "b/z.txt"])
    check(problems, sorted(tree(out)) == ["a/y.txt", "b/z.txt"],
          "zip: two selectors wrote %s" % sorted(tree(out)))

    # A name that matches nothing: reported, and nonzero.
    out = os.path.join(tmp, "miss")
    os.mkdir(out)
    r = run(mac, ["x", p, "-o", out, "--only", "a/nope.txt"])
    check(problems, r.returncode != 0,
          "zip: --only with a name that matches nothing exited 0")
    check(problems, b"no entry of this archive has that name" in r.stderr,
          "zip: a selector that matched nothing was not reported")
    check(problems, not tree(out),
          "zip: a selector that matched nothing still wrote files")

    # A miss names the entries with that LAST part in any ASCII case, so
    # `--only "Read Me"` points at "a/read me" (review of 2026-12-23);
    # what it selects is unchanged.
    q = os.path.join(tmp, "only-near.zip")
    with zipfile.ZipFile(q, "w") as z:
        z.writestr("a/read me", b"in a folder, other capitals\n")
        z.writestr("Read Me.txt", b"not the same last part\n")
    out = os.path.join(tmp, "near")
    os.mkdir(out)
    r = run(mac, ["x", q, "-o", out, "--only", "Read Me"])
    err = r.stderr.decode("utf-8", "replace")
    check(problems, r.returncode != 0 and not tree(out) and
          '"a/read me"' in err and "Read Me.txt" not in err,
          "zip: --only \"Read Me\" (exit %d, wrote %s) hinted %r"
          % (r.returncode, sorted(tree(out)), err))

    # One hit and one miss is still a miss — the run exits nonzero, and
    # the entry that DID match is extracted.
    out = os.path.join(tmp, "half")
    os.mkdir(out)
    r = run(mac, ["x", p, "-o", out, "--only", "top.txt", "--only", "nope"])
    check(problems, r.returncode != 0, "zip: one miss among two exited 0")
    check(problems, sorted(tree(out)) == ["top.txt"],
          "zip: the selector that matched was not extracted: %s"
          % sorted(tree(out)))

    # l and t take it too, and l stays a listing: no question, no prompt.
    r = run(mac, ["l", p])
    check(problems, len(rows(r.stdout)) == 4,
          "zip: an unfiltered listing has %d rows" % len(rows(r.stdout)))
    r = run(mac, ["l", p, "--only", "a"])
    check(problems, rows(r.stdout) == ["a/x.txt", "a/y.txt"],
          "zip: `l --only a` listed %s" % rows(r.stdout))
    r = run(mac, ["l", p, "--only", "nope"])
    check(problems, r.returncode != 0, "zip: `l --only nope` exited 0")
    r = run(mac, ["t", p, "--only", "a/x.txt"])
    check(problems, r.returncode == 0,
          "zip: `t --only a/x.txt` exited %d" % r.returncode)
    return 1


def comment_cases(mac, tmp, problems):
    """The archive's own comment, which `--only` neither filters nor
    lets itself be named by.

    It is written as `<archive>.comment.txt` beside the extracted items,
    because it belongs to the ARCHIVE and to no entry of it (cli/main.c,
    sink_comment). So a selective extraction writes it too, and the way
    to decline it is `--no-comment` — not a narrower selector. Asserted
    here from both sides, because the sweep above has to permit the file
    and a permission nothing grades is a hole.
    """
    p = os.path.join(tmp, "only-comment.zip")
    note = b"a comment belonging to the archive\n"
    with zipfile.ZipFile(p, "w") as z:
        z.writestr("top.txt", b"the one at the top\n")
        z.writestr("a/x.txt", b"first inside a\n")
        z.comment = note

    name = "only-comment.zip.comment.txt"
    full, _ = full_extract(mac, p)
    if not check(problems, sorted(full) == ["a/x.txt", name, "top.txt"],
                 "comment: the full extraction wrote %s" % sorted(full)):
        return 0
    check(problems, full[name] == note,
          "comment: the saved comment is %r" % full[name])

    selective(mac, problems, "comment", p, full, "top.txt", allow=(name,))

    out = os.path.join(tmp, "withcomment")
    os.mkdir(out)
    run(mac, ["x", p, "-o", out, "--only", "top.txt"])
    check(problems, sorted(tree(out)) == [name, "top.txt"],
          "comment: --only top.txt wrote %s, and the archive's comment "
          "belongs to no entry" % sorted(tree(out)))

    out = os.path.join(tmp, "nocomment")
    os.mkdir(out)
    run(mac, ["x", p, "-o", out, "--only", "top.txt", "--no-comment"])
    check(problems, sorted(tree(out)) == ["top.txt"],
          "comment: --no-comment with --only wrote %s" % sorted(tree(out)))

    # And it cannot be selected: it is not an entry, so naming it is a
    # selector that matches nothing.
    out = os.path.join(tmp, "selcomment")
    os.mkdir(out)
    r = run(mac, ["x", p, "-o", out, "--only", name])
    check(problems, r.returncode != 0,
          "comment: --only %r exited 0" % name)
    return 1


def mac_tree():
    """A folder holding two forked files, and one file beside it. The
    folder is what makes this worth building: it is the entry a host
    skips, and the entry two formats used to report the end of anyway."""
    return [
        synth_dd.folder("Folder", [
            synth_dd.file("one.txt", data=b"one's data fork\n",
                          rsrc=b"one's resource fork\n"),
            synth_dd.file("two.txt", data=b"two's data fork\n",
                          rsrc=b"two's resource fork\n"),
        ]),
        synth_dd.file("beside.txt", data=b"not in the folder\n"),
    ]


def dd_cases(mac, tmp, problems):
    """DiskDoubler, both containers. `DDAR` and `DDA2` each honoured a
    skipped FOLDER only from 2026-08-28; before that they called
    end_entry for one, against the contract in macextract.h."""
    ran = 0
    for kind in ("ddar", "dda2"):
        p, _ = synth_dd.write_one(tmp, "only-dd-" + kind, mac_tree(), kind)
        full, err = full_extract(mac, p)
        if not check(problems, len(full) == 5,
                     "dd/%s: the full extraction wrote %d files, expected 5 "
                     "(%s)" % (kind, len(full), err.strip())):
            continue
        selective(mac, problems, "dd/" + kind, p, full, "Folder/one.txt")
        selective(mac, problems, "dd/" + kind, p, full, "Folder")
        selective(mac, problems, "dd/" + kind, p, full, "beside.txt")
        ran += 1
    return ran


def now_cases(mac, tmp, problems):
    """Now Compress, whose entries are reached by stored offset — so a
    skip here costs nothing and must still land on the right entry."""
    tree_ = [
        synth_now.folder("Folder", [
            synth_now.file("one.txt", data=b"one's data fork\n",
                           rsrc=b"one's resource fork\n"),
            synth_now.file("two.txt", data=b"two's data fork\n",
                           rsrc=b"two's resource fork\n"),
        ]),
        synth_now.file("beside.txt", data=b"not in the folder\n"),
    ]
    p, _ = synth_now.write_one(tmp, "only-now", tree_)
    full, err = full_extract(mac, p)
    if not check(problems, len(full) == 5,
                 "now: the full extraction wrote %d files, expected 5 (%s)"
                 % (len(full), err.strip())):
        return 0
    selective(mac, problems, "now", p, full, "Folder/two.txt")
    selective(mac, problems, "now", p, full, "Folder")
    selective(mac, problems, "now", p, full, "beside.txt")
    return 1


def tty_listing(mac, archive):
    """`l` with stdout on a pseudo-terminal, which is what a person sees:
    name_show escapes every control byte there (cli/main.c)."""
    import pty
    m, s = pty.openpty()
    try:
        subprocess.run([mac, "l", archive], stdout=s,
                       stderr=subprocess.DEVNULL, timeout=TIMEOUT)
    finally:
        os.close(s)
    out = b""
    while True:
        try:
            chunk = os.read(m, 65536)
        except OSError:                  # EIO: the child's side is closed
            break
        if not chunk:
            break
        out += chunk
    os.close(m)
    return out.replace(b"\r\n", b"\n")


def ctl_rows(stdout):
    """The names of an `l` listing, split on newlines alone: a CR is a
    legal Macintosh name byte (`Icon\\r`), and splitlines() cuts it."""
    return [l.split(None, 4)[4] for l in stdout.split(b"\n")
            if l[:2] in (b"f ", b"d ") and len(l.split(None, 4)) == 5]


def ctl_cases(mac, tmp, problems):
    """Names holding control bytes (review of 2026-12-23): `l` printed
    them raw, so a zip entry named "a\\nf 9 0 TEXT/ttxt forged.txt" listed
    a forged row and ESC reached the terminal. A newline and ESC are now
    shown as \\xHH everywhere, every control byte on a terminal; `Icon\\r`
    on a pipe is byte for byte what it was, because the suites read it so.
    And the row as shown, from either, is still a selector: --only takes
    the raw name or either shown form, which is what this asserts.

    What this CANNOT see: the names on stderr (`x`'s per-entry messages),
    which are still raw, and a C1 control (U+0080..U+009F), which is
    escaped by the same code path and has no case here."""
    p = os.path.join(tmp, "only-ctl.zip")
    names = {"a\nf          9          0 TEXT/ttxt forged.txt": b"forged\n",
             "e\x1b[31mred": b"escape\n", "Icon\r": b"icon\n",
             "plain.txt": b"plain\n"}
    with zipfile.ZipFile(p, "w") as z:
        for n, d in names.items():
            z.writestr(n, d)
        z.comment = b"note\x1b]0;title\x07 end"
    pipe = run(mac, ["l", p]).stdout
    tty = tty_listing(mac, p)
    want_pipe = [b"a\\x0af          9          0 TEXT/ttxt forged.txt",
                 b"e\\x1b[31mred", b"Icon\r", b"plain.txt"]
    want_tty = want_pipe[:2] + [b"Icon\\x0d", b"plain.txt"]
    check(problems, ctl_rows(pipe) == want_pipe,
          "ctl: the piped listing's rows are %r" % ctl_rows(pipe))
    check(problems, ctl_rows(tty) == want_tty,
          "ctl: the terminal listing's rows are %r" % ctl_rows(tty))
    for label, out in (("piped", pipe), ("terminal", tty)):
        check(problems, b"\x1b" not in out,
              "ctl: the %s listing holds a raw ESC: %r" % (label, out))
        check(problems, b"comment: note\\x1b]0;title" in out,
              "ctl: the %s listing's comment is %r" % (label, out))
    # Each row, as shown, selects that entry and only it. The forged row
    # is a path: its '/' is a folder, as in the full extraction.
    full, _ = full_extract(mac, p, ["--no-comment"])
    for shown, raw in zip(want_pipe + want_tty[2:3],
                          list(names) + ["Icon\r"]):
        out = tempfile.mkdtemp()
        try:
            r = run(mac, ["x", p, "-o", out, "--no-comment", "--only",
                          os.fsdecode(shown)])
            got = tree(out)
        finally:
            shutil.rmtree(out, ignore_errors=True)
        check(problems, r.returncode == 0 and got == {raw: full[raw]},
              "ctl: --only %r (exit %d) wrote %r" % (shown, r.returncode,
                                                     sorted(got)))
    return 1


# ------------------------------------------------------------------
# The corpus sweep
# ------------------------------------------------------------------

TOME = "tomeparts-wild-install3.bin"


def tome_cases(mac, fixdir, problems):
    """An Installer Tome whose RESOURCE fork holds parts too: `l` prints
    that fork's entries after the data fork's, as a layer of its own, and
    --only takes the name `l` prints. Until 2026-12-25 the second layer
    was not read under --only, so `--only Courier` (a font suitcase out of
    Installation Tome 3's resource fork) answered "no entry of this
    archive has that name" and left the Tome itself on the disk. The
    fixture is the Tome in MacBinary, so the selection also crosses an
    envelope written whole."""
    path = os.path.join(fixdir, TOME)
    if not os.path.isfile(path):
        print("only: no %s, the Tome case skipped" % path)
        return 0
    full, _ = full_extract(mac, path)
    check(problems, "Courier.rsrc" in full and "Apple Color SW Pro" in full,
          "tome: the full extraction no longer holds the two entries this "
          "case selects: %s..." % sorted(full)[:4])
    # One name from each layer, alone and together.
    selective(mac, problems, "tome/rsrc-layer", path, full, "Courier")
    selective(mac, problems, "tome/data-layer", path, full,
              "Apple Color SW Pro")
    out = tempfile.mkdtemp()
    try:
        r = run(mac, ["x", path, "-o", out, "--only", "Courier",
                      "--only", "Apple Color SW Pro"])
        got = tree(out)
        check(problems, r.returncode == 0 and
              {p.split(".rsrc")[0] for p in got} ==
              {"Courier", "Apple Color SW Pro"},
              "tome: one name from each layer (exit %d) wrote %s"
              % (r.returncode, sorted(got)))
    finally:
        shutil.rmtree(out, ignore_errors=True)
    # A name neither layer holds is still a miss, said once, with a name
    # the second layer does hold beside it.
    out = tempfile.mkdtemp()
    try:
        r = run(mac, ["x", path, "-o", out, "--only", "Courier",
                      "--only", "No Such Entry"])
        err = r.stderr if isinstance(r.stderr, str) else \
            r.stderr.decode("utf-8", "replace")
        check(problems, r.returncode == 1 and
              err.count("no entry of this archive has that name") == 1 and
              '"No Such Entry"' in err and '"Courier"' not in err,
              "tome: a selector neither layer holds (exit %d) said %r"
              % (r.returncode, err.strip()))
    finally:
        shutil.rmtree(out, ignore_errors=True)
    return 4


def sweep(mac, fixdir, stride, problems):
    """Real archives, sampled. Every format the corpus holds reaches
    this, including the ones that must DECODE an entry to skip past it."""
    names = sorted(f for f in os.listdir(fixdir)
                   if not f.endswith(".md") and
                   os.path.isfile(os.path.join(fixdir, f)))
    ran = skipped = 0
    for n in names[::stride]:
        path = os.path.join(fixdir, n)
        try:
            full, err = full_extract(mac, path)
        except subprocess.TimeoutExpired:
            skipped += 1
            continue
        # A name the filesystem shortened is no longer the name --only
        # matches against, so this fixture cannot source its selectors
        # from disk.
        if "did not fit and" in err or len(full) < 3:
            skipped += 1
            continue
        # The archive's own COMMENT is not an entry: it belongs to the
        # archive, so it is written whatever was selected (cli/main.c,
        # sink_comment) and cannot be selected itself. Nothing in this
        # sweep met one until 2026-09-20, when two new fixtures moved
        # the stride onto compact-pro-151.hqx — whose comment is named
        # after the archive INSIDE the BinHex envelope, so guessing the
        # name from the fixture's would have been wrong. It is asked
        # for instead: --no-comment writes everything but that file, and
        # what the two runs differ by is the comment, by definition.
        cands = [p for p in full
                 if "/" not in p and p.endswith(".comment.txt")]
        comments = ()
        if cands:
            bare, _ = full_extract(mac, path, ["--no-comment"])
            comments = tuple(p for p in cands if p not in bare)
        # An envelope layer the CLI KEEPS because the layer inside it
        # failed (cli/main.c: the previous layer's file is removed only
        # when this one "extracted cleanly") is not an entry either, and
        # it is kept whatever was selected. Asked for the same way: what
        # `-nr` writes, the layer itself, and that the full run kept too.
        # A layer that unwrapped cleanly is gone from `full`, so this
        # allows nothing there. Met 2026-10-18, when two new fixtures moved
        # the stride onto uu-wild-terrainman.uu, a cut uuencode whose
        # StuffIt archive is truncated (DECISIONS.md 2026-10-18, *the
        # comment Spotlight kept*).
        kept = ()
        if "truncated" in err or "failed" in err:
            layer, _ = full_extract(mac, path, ["-nr"])
            kept = tuple(p for p in layer if "/" not in p and p in full)
        comments = comments + kept
        # Data forks only: a sidecar is not an entry of its own, it
        # rides along with the entry whose fork it is.
        picks = [p for p in sorted(full)
                 if not p.endswith(".rsrc") and p not in comments]
        if len(picks) < 2:
            skipped += 1
            continue
        for sel in (picks[0], picks[len(picks) // 2]):
            try:
                selective(mac, problems, n, path, full, sel,
                          allow=comments)
            except subprocess.TimeoutExpired:
                problems.append("%s: --only %r timed out" % (n, sel))
        ran += 1
    return ran, skipped


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--macextract", default="build/macextract")
    ap.add_argument("--fixtures", default="fixtures")
    ap.add_argument("--stride", type=int, default=16,
                    help="sweep every Nth fixture (1 = all of them)")
    args = ap.parse_args()

    if not os.path.exists(args.macextract):
        print("only: no CLI at %s" % args.macextract)
        return 1

    problems = []
    ran = 0
    tmp = tempfile.mkdtemp()
    try:
        ran += zip_cases(args.macextract, tmp, problems)
        ran += comment_cases(args.macextract, tmp, problems)
        ran += dd_cases(args.macextract, tmp, problems)
        ran += now_cases(args.macextract, tmp, problems)
        ran += ctl_cases(args.macextract, tmp, problems)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    swept = skipped = 0
    if os.path.isdir(args.fixtures):
        ran += tome_cases(args.macextract, args.fixtures, problems)
        swept, skipped = sweep(args.macextract, args.fixtures, args.stride,
                               problems)
    else:
        print("only: no %s/, corpus sweep skipped" % args.fixtures)

    for p in problems:
        print("ONLY FAIL " + p)
    print("only: %d generated case(s), %d fixture(s) swept, %d passed over, "
          "%d problem(s)" % (ran, swept, skipped, len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
