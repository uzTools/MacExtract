#!/usr/bin/env python3
"""run_segments.py — differential tests for segmented (multi-part) archives.

Two schemes, generated into a temp directory and then extracted several
ways that have to agree byte for byte.

StuffIt segments (tools/synth_sitsplit.py), three ways:

  * what the generator wrote      (what the set is supposed to contain)
  * what `unar` extracts          (the oracle, XADStuffItSplitParser)
  * what our CLI extracts         (the thing under test)

The generator alone would be a closed loop — it is our own code stating
what our own code should produce — so the oracle is what makes a case
adjudicated. The generator is kept as a third opinion because it can
catch the case where we and unar are wrong in the same way.

Plain NAME.001 splits (tools/synth_split.py) are adjudicated by what
they were cut from, since nothing in the parts says anything:

  * the original file, byte for byte  (we did the cutting, so this is
    exact ground truth rather than an opinion)
  * `unar`, on the payloads it can join at all — a plain data file, but
    not an archive, whose first part its content parsers claim first.
    That asymmetry is the reason our discovery decides by NAME, so it
    is re-measured here on every run instead of quoted from a document
  * our own extraction of the unsplit archive, for the archive payload

and by what they CANNOT catch, which is asserted just as hard: see
split_behaviours().

Parts inside envelopes (tools/synth_wrapped.py) are the shape a real
download has — Archive.sit.1.hqx, Archive.sit.2.hqx — and are the same
StuffIt sets with a BinHex or MacBinary layer around each part. The
oracle contributes what it DOES rather than ground truth: it unwraps
the one part it was given and exits 0. See wrapped_case_run().

Spanned zip (tools/synth_zipsplit.py), four ways, because the generator
is Info-ZIP rather than us and that buys an extra one:

  * the source tree that was zipped   (ground truth, ours only in the
    sense that we chose the bytes)
  * `unar` on the set                 (the oracle, XADZipParser)
  * our CLI on the set, from the LAST part and from the FIRST
  * our CLI on the same content zipped WITHOUT splitting — an opinion
    that owes nothing to any of the segment code, so a joiner that is
    subtly wrong disagrees with our own engine and not merely with unar

ORACLE TRAP, measured 2026-08-08: `unar Part.1` joins NOTHING and
extracts part 1 alone, exit status 0-ish, while `unar ./Part.1` and
`unar /abs/Part.1` join the whole set. The cause is in the reference
source: +volumesForHandle: takes [name stringByDeletingLastPathComponent],
which is @"" for a bare relative name, and the `if(!dirname) dirname=@"."`
guard does not fire for an empty string, so the volume scan reads the
wrong directory. Ground truth built that way is silently truncated.
Every oracle call here therefore passes an ABSOLUTE path.

Usage: run_segments.py [--macextract build/dev/macextract] [--case NAME]
"""
import argparse, glob, json, os, re, shutil, struct, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FIXDIR = os.path.join(os.path.dirname(HERE), "fixtures")
sys.path.insert(0, HERE)
import synth_sitsplit as synth
import synth_zipsplit as zsynth
import synth_split as ssynth
import synth_wrapped as wsynth
import synth_cptsplit as csynth
import synth_ddsplit as dsynth
from make_manifests import parse_appledouble
import cliexit


def read_tree(d, appledouble=False):
    """{relative path: bytes} for every regular file under d.

    `unar` writes a resource fork as a real AppleDouble container while
    our CLI writes the raw fork bytes, so the oracle's "._X" sidecars
    are unwrapped here (parse_appledouble is make_manifests'; one home
    per finding). Zero-length files are dropped from both sides: the
    two extractors disagree about whether an EMPTY data fork is written
    at all — ours always writes one (cli/main.c sink_end), unar does
    not — and that is a file-creation policy, not bytes. Which means
    this comparison cannot see such a disagreement; the generator
    comparison, which encodes our policy, is what covers it.
    """
    out = {}
    for root, _dirs, files in os.walk(d):
        for f in files:
            p = os.path.join(root, f)
            rel = os.path.relpath(p, d)
            if appledouble and f.startswith("._"):
                rsrc = parse_appledouble(p)[0]
                blob = rsrc if rsrc is not None else open(p, "rb").read()
            else:
                blob = open(p, "rb").read()
            if blob:
                out[rel] = blob
    return out


def peel_left(outdir):
    """The folders the CLI decodes wrapped parts into, if any is left. Its
    name is unique per run (`.macextract-parts-XXXXXX`, mkdtemp) since
    2026-11-07, so a check for the old fixed name would pass whatever the
    CLI left behind."""
    if not os.path.isdir(outdir):
        return []
    return [f for f in os.listdir(outdir) if f.startswith(".macextract-parts")]


# The CLI under test, set by main(). Every check here that wants a part
# refused reads "nonzero" as that refusal, so a run of the CLI that is a
# crash instead ends the suite where it happens (tools/cliexit.py).
CLI = []


def crashguard(r):
    why = cliexit.crash((r.returncode, r.stdout))
    if why:
        raise SystemExit("run_segments: %s: %s\n%s" % (
            " ".join(map(str, r.args)), why,
            r.stdout.decode("utf-8", "replace")[-400:]))
    return r


def run(cmd, **kw):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       **kw)
    return crashguard(r) if cmd[:1] == CLI else r


def py_parts(d, name, fp):
    """{part number: path} for the files under d belonging to a set,
    decided in Python from the generator's own name and fingerprint.

    A second, independent implementation of the match rule: if the C
    matcher in src/fmt_sitseg.c grows too strict or too lax, the two
    disagree and the case fails. It is also what selects the files the
    oracle is allowed to see, so the oracle's input never depends on
    the binary under test.
    """
    found = {}
    for f in sorted(os.listdir(d)):
        p = os.path.join(d, f)
        if not os.path.isfile(p):
            continue
        with open(p, "rb") as fh:
            h = fh.read(synth.HEAD)
        if len(h) < synth.HEAD or h[:3] != synth.MAGIC:
            continue
        nl = h[4]
        if h[5:5 + nl] != name or h[68:94] != fp:
            continue
        found.setdefault(h[3], p)
    return found


def oracle_extract_renamed(parts, dest, workroot, tag):
    """Run the oracle on a copy of the set whose filenames follow the
    convention its volume scan requires.

    unar matches parts by content — but only among files whose name
    starts with the opened part's basename (XADStuffItSplitParser
    +volumesForHandle:, `[filename hasPrefix:basename]`). A set whose
    parts are not named alike is therefore invisible to it, however
    valid the headers are. Renaming keeps the BYTES identical and
    changes only what the oracle is able to find, so the payload stays
    adjudicated while our discovery is what the case tests.
    """
    stage = os.path.join(workroot, "_renamed-" + tag)
    os.makedirs(stage, exist_ok=True)
    for part, path in sorted(parts.items()):
        shutil.copyfile(path, os.path.join(stage, "Set.%03d" % part))
    return oracle_extract(os.path.join(stage, "Set.001"), dest)


def oracle_extract(part_path, dest):
    os.makedirs(dest, exist_ok=True)
    # Absolute path: see the ORACLE TRAP note above.
    # -nr: the parser marks the joined file as an archive when its name
    # ends in .sit/.sea, and unar would then extract THAT too. We stop at
    # the same layer (our CLI runs -nr here as well), so the two outputs
    # describe the same thing.
    r = run(["unar", "-q", "-nr", "-k", "hidden", "-o", dest,
             os.path.abspath(part_path)])
    return r.returncode, r.stdout.decode("utf-8", "replace")


def ours_extract(macextract, part_path, dest, extra=()):
    os.makedirs(dest, exist_ok=True)
    r = run([macextract, "x", "-nr", "--forks", "hidden", "-o", dest]
            + list(extra) + [part_path])
    return r.returncode, r.stdout.decode("utf-8", "replace")


class Failures(list):
    def check(self, cond, msg):
        if not cond:
            self.append(msg)
        return cond


def expected_tree(name, payload, rsrclen):
    """What the set is supposed to decode to, per the generator.

    Empty forks are omitted: read_tree drops zero-length files on both
    sides, so this is the same view.
    """
    t = {}
    rsrc, data = payload[:rsrclen], payload[rsrclen:]
    if rsrc:
        t["._" + name] = rsrc
    if data:
        t[name] = data
    return t


def case_run(macextract, case, workroot, fails):
    d = os.path.join(workroot, case)
    os.makedirs(d)
    rawname, payload, rsrclen, datalen = synth.CASES[case](d)
    name = rawname.decode("ascii")
    fp = struct.pack(">4s4sHIIII", synth.TYPE, synth.CREATOR, synth.FFLAGS,
                     synth.CREATED, synth.MODIFIED, rsrclen, datalen)

    parts = py_parts(d, rawname, fp)
    if not fails.check(1 in parts, "%s: no part 1 was generated" % case):
        return
    first = parts[1]
    want = expected_tree(name, payload, rsrclen)

    # `misnamed` deliberately breaks the naming the oracle's volume scan
    # needs, so it is adjudicated on a renamed copy of the same bytes.
    if case == "misnamed":
        rc, out = oracle_extract_renamed(parts, os.path.join(d, "_oracle"),
                                         workroot, case)
    else:
        rc, out = oracle_extract(first, os.path.join(d, "_oracle"))
    fails.check(rc == 0, "%s: oracle failed: %s" % (case, out.strip()))
    got_oracle = read_tree(os.path.join(d, "_oracle"), appledouble=True)

    rc, out = ours_extract(macextract, first, os.path.join(d, "_ours"))
    fails.check(rc == 0, "%s: macextract failed: %s" % (case, out.strip()))
    got_ours = read_tree(os.path.join(d, "_ours"))

    fails.check(got_oracle == want,
                "%s: oracle disagrees with the generator: %s vs %s"
                % (case, sorted(got_oracle), sorted(want)))
    fails.check(got_ours == want,
                "%s: ours disagrees with the generator: %s vs %s"
                % (case, sorted(got_ours), sorted(want)))
    fails.check(got_ours == got_oracle, "%s: ours disagrees with the oracle" % case)
    return d, first, name, want


# --- spanned zip ---------------------------------------------------------


def zip_stats(macextract, part_path, dest):
    """Extract with --stats and return (rc, output, the segments line)."""
    os.makedirs(dest, exist_ok=True)
    r = run([macextract, "x", "-nr", "--stats", "-o", dest,
             os.path.abspath(part_path)])
    out = r.stdout.decode("utf-8", "replace")
    line = "".join(l for l in out.splitlines() if l.startswith("segments:"))
    return r.returncode, out, line


def zip_floor(parts):
    """Fewest part opens (and backward crossings) the set can be read in,
    derived from the archive's OWN central directory.

    Computed here in Python rather than taken from the engine, for the
    same reason py_parts() re-implements the StuffIt match rule: a floor
    the engine calculates is a floor the engine cannot fail to meet.

    The model is what the format allows: open the last part for the
    end-of-central-directory record, read the directory from wherever
    that record says it starts, then visit each entry in the order the
    directory lists them, opening the part it starts on and rolling
    forward while its data spills into the next.

    The directory's own placement is part of the model and was left out
    of the first version of it, which then accused the engine of two
    extra opens on `zmany` — where the directory genuinely begins on
    part 11 and crosses into part 12. A floor that is too low is not a
    safe error: it reads as a defect in the thing being measured.
    """
    sizes = [os.path.getsize(p) for p in parts]
    data = b"".join(open(p, "rb").read() for p in parts)
    e = data.rfind(b"PK\x05\x06")
    if e < 0:
        return None
    cddisk, _nd, nent, cdsize, cdoff = struct.unpack_from("<HHHII", data, e + 6)
    base = lambda k: sum(sizes[:k])

    def part_of(logical):
        k = 0
        while k + 1 < len(sizes) and base(k + 1) <= logical:
            k += 1
        return k

    state = {"cur": len(parts) - 1, "opens": 1, "back": 0}

    def visit(first, last):
        for k in range(first, last + 1):
            if k != state["cur"]:
                if k < state["cur"]:
                    state["back"] += 1
                state["cur"] = k
                state["opens"] += 1

    # the directory, which need not start on the last part
    cdstart = base(cddisk) + cdoff
    visit(cddisk, part_of(cdstart + cdsize - 1))

    p = cdstart
    ents = []
    for _ in range(nent):
        if data[p:p + 4] != b"PK\x01\x02":
            return None
        csize = struct.unpack_from("<I", data, p + 20)[0]
        nl, el, cl, sd = struct.unpack_from("<HHHH", data, p + 28)
        lho = struct.unpack_from("<I", data, p + 42)[0]
        ents.append((sd, lho, csize))
        p += 46 + nl + el + cl

    for sd, lho, csize in ents:
        # 30 = the local header, whose name and extra add more; using the
        # minimum keeps the floor a floor.
        visit(sd, part_of(base(sd) + lho + 30 + csize))
    return state["opens"], state["back"]


# Cases the oracle cannot read, and why: they are graded the other three
# ways (the source tree, ours from either end, ours unsplit).
ZIP_NO_ORACLE = {
    # XADZipParser.m's +volumesForHandle: matches .z[0-9]{2} only, so
    # unar stops at .z99 where Zip 3.0 goes on to .z100 (measured
    # 2026-11-22; src/unc_segment.c, unc_segment_name_part).
    "zhundred": "unar joins .z01-.z99 only",
}


def zip_case_run(macextract, case, workroot, fails):
    d = os.path.join(workroot, case)
    os.makedirs(d)
    src, parts, whole = zsynth.CASES[case](d)

    # The archives were built by zipping the directory, so every stored
    # path carries its name; the tree read off disk does not.
    stem = os.path.basename(src)
    want = dict(("%s/%s" % (stem, k), v) for k, v in read_tree(src).items())
    if not fails.check(bool(parts), "%s: no parts were generated" % case):
        return
    last, first = parts[-1], parts[0]

    # The oracle. Absolute path: see the ORACLE TRAP note above, which
    # is a property of XADMaster's volume scan and so applies here too.
    if case in ZIP_NO_ORACLE:
        print("  %s: no oracle (%s)" % (case, ZIP_NO_ORACLE[case]))
        got_oracle = want
    else:
        rc, out = oracle_extract(last, os.path.join(d, "_oracle"))
        fails.check(rc == 0, "%s: oracle failed: %s" % (case, out.strip()))
        got_oracle = read_tree(os.path.join(d, "_oracle"))

    # Ours, from the last part and from the first. A user has whichever
    # one they double-clicked, so both have to reach the same set.
    rc, out = ours_extract(macextract, os.path.abspath(last),
                           os.path.join(d, "_last"))
    fails.check(rc == 0, "%s: macextract failed on the last part: %s"
                % (case, out.strip()))
    got_last = read_tree(os.path.join(d, "_last"))

    rc, out = ours_extract(macextract, os.path.abspath(first),
                           os.path.join(d, "_first"))
    fails.check(rc == 0, "%s: macextract failed on the first part: %s"
                % (case, out.strip()))
    got_first = read_tree(os.path.join(d, "_first"))

    # The same content, not split: no joiner, no address translation.
    rc, out = ours_extract(macextract, whole, os.path.join(d, "_whole"))
    fails.check(rc == 0, "%s: macextract failed on the unsplit archive: %s"
                % (case, out.strip()))
    got_whole = read_tree(os.path.join(d, "_whole"))

    fails.check(got_oracle == want,
                "%s: oracle disagrees with the source tree: %s vs %s"
                % (case, sorted(got_oracle), sorted(want)))
    fails.check(got_whole == want,
                "%s: our unsplit read disagrees with the source tree"
                % case)
    fails.check(got_last == want, "%s: ours (from the last part) disagrees "
                "with the source tree: %s vs %s"
                % (case, sorted(got_last), sorted(want)))
    fails.check(got_first == got_last,
                "%s: opening the first part gave different bytes" % case)
    return d, src, parts, whole, want


def zip_behaviours(macextract, case, d, parts, whole, want, workroot, fails):
    """The parts of the scheme that byte-exactness cannot see."""
    last, first = parts[-1], parts[0]
    multi = len(parts) > 1

    # What the join costs in part opens, which on removable media is what
    # a disk swap costs. Required to MATCH the floor the archive's own
    # directory allows, not merely to be reported: this number was 3-4x
    # the floor for a day, written up as the format's doing, because
    # nothing compared it against anything (DECISIONS.md 2026-08-10).
    if multi:
        rc, out, line = zip_stats(macextract, last, os.path.join(d, "_stats"))
        floor = zip_floor(parts)
        if fails.check(bool(line) and floor is not None,
                       "%s: no segment line or no floor" % case):
            got = tuple(int(x) for x in re.findall(r"\d+", line))
            print("  %-9s %s  (floor: %d part opens, %d backward)"
                  % (case + ":", line, floor[0], floor[1]))
            fails.check(got == floor,
                        "%s: %d opens / %d backward, floor is %d / %d"
                        % ((case,) + got + floor))

    if not multi:
        # `zip -s` that did not split: an ordinary archive with a marker
        # in front of it. It must extract with the part machinery
        # explicitly turned OFF, because nothing is missing.
        rc, out = ours_extract(macextract, os.path.abspath(last),
                               os.path.join(d, "_np"), extra=["--no-parts"])
        fails.check(rc == 0, "%s: --no-parts refused a one-file archive: %s"
                    % (case, out.strip()))
        fails.check(read_tree(os.path.join(d, "_np")) == want,
                    "%s: --no-parts gave different bytes" % case)
        r = run([macextract, "sniff", os.path.abspath(last)])
        fails.check(r.stdout.decode().strip() == "Zip",
                    "%s: a set of one sniffed as %r"
                    % (case, r.stdout.decode().strip()))
        return

    # The directory is buffered when it fits and read a record at a time
    # when it does not, and the second path is reachable only under a
    # budget too small to hold it. Squeeze it there and require the SAME
    # BYTES out, at a visibly worse cost in part opens — which is what
    # the buffering buys and the only place the difference shows.
    #
    # Only on the cases that STORE. The budget is aimed one byte under
    # the run's own high-water mark, which lands on the directory buffer
    # exactly when nothing else is competing for the heap; a deflated
    # entry allocates a window on top and the same budget would starve
    # the decoder instead, testing something else entirely.
    if case in zsynth.STORED:
        peak = re.search(r"high-water (\d+)", out)
        if fails.check(peak is not None, "%s: --stats printed no peak" % case):
            lean = os.path.join(d, "_lean")
            os.makedirs(lean, exist_ok=True)
            r = run([macextract, "x", "-nr", "--budget",
                     str(int(peak.group(1)) - 1), "--stats", "--forks",
                     "hidden", "-o", lean, os.path.abspath(last)])
            lout = r.stdout.decode("utf-8", "replace")
            fails.check(r.returncode == 0,
                        "%s: refused to extract without room for the "
                        "directory: %s" % (case, lout.strip()))
            fails.check(read_tree(lean) == want,
                        "%s: the un-buffered directory walk gave different "
                        "bytes" % case)
            fails.check("1 refused" in lout,
                        "%s: nothing was refused, so the fallback was never "
                        "taken and this case proved nothing" % case)
            lean_line = "".join(l for l in lout.splitlines()
                                if l.startswith("segments:"))
            lean_opens = tuple(int(x) for x in re.findall(r"\d+", lean_line))
            fails.check(lean_opens > floor,
                        "%s: the un-buffered walk cost %s, no more than the "
                        "buffered one — buffering the directory is doing "
                        "nothing" % (case, lean_opens))

    # A middle part identifies itself as nothing; the oracle refuses one
    # (MEASURED, and still checked so that a change there is noticed).
    # Ours places it by NAME and joins the set from it, as it does every
    # other part when the set is opened from its .zip, and as the Mac
    # shell does: membership is by name for the whole family, so refusing
    # the middle ones protected nothing (DECISIONS.md 2026-10-30).
    if len(parts) > 2:
        mid = parts[1]
        r = run(["unar", "-q", "-o", os.path.join(d, "_omid"),
                 os.path.abspath(mid)])
        fails.check(r.returncode != 0,
                    "%s: the oracle accepted a middle part; the premise "
                    "that it cannot be identified is wrong" % case)
        rc, out = ours_extract(macextract, os.path.abspath(mid),
                               os.path.join(d, "_mid"))
        fails.check(rc == 0, "%s: a middle part did not open its set: %s"
                    % (case, out.strip()))
        fails.check(read_tree(os.path.join(d, "_mid")) == want,
                    "%s: opened from a middle part, different bytes" % case)
        # Alone, it says which part it needs, not "format not recognized".
        alone = os.path.join(workroot, case + "-mid-alone")
        os.makedirs(alone)
        shutil.copy(mid, alone)
        rc, out = ours_extract(macextract,
                               os.path.join(alone, os.path.basename(mid)),
                               os.path.join(alone, "_o"))
        fails.check(rc != 0 and "named .zip" in out,
                    "%s: a middle part alone refused as %r"
                    % (case, out.strip()))

    # --no-parts must refuse, not extract a truncated archive.
    rc, out = ours_extract(macextract, os.path.abspath(last),
                           os.path.join(d, "_np"), extra=["--no-parts"])
    fails.check(rc != 0, "%s: --no-parts must not extract a spanned set" % case)
    fails.check("segment" in out.lower(),
                "%s: --no-parts reported %r" % (case, out.strip()))

    # A missing part: named as a segment problem, not as a broken zip.
    hidden = os.path.join(workroot, "hidden-" + case)
    shutil.move(first, hidden)
    rc, out = ours_extract(macextract, os.path.abspath(last),
                           os.path.join(d, "_gap"))
    fails.check(rc != 0, "%s: a missing part must fail" % case)
    fails.check("segment" in out.lower(),
                "%s: missing part reported as %r" % (case, out.strip()))

    # --ask puts it back, over the same engine callback the Mac dialog
    # uses. This is the only way a part outside the folder is reachable.
    r = subprocess.run([macextract, "x", "-nr", "--ask", "-o",
                        os.path.join(d, "_ask"), os.path.abspath(last)],
                       input=(hidden + "\n").encode(),
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    fails.check(r.returncode == 0, "%s: --ask failed: %s"
                % (case, r.stdout.decode("utf-8", "replace").strip()))
    fails.check(read_tree(os.path.join(d, "_ask")) == want,
                "%s: --ask produced different bytes" % case)
    shutil.move(hidden, first)

    # --- the check that carries this whole scheme ---------------------
    # The parts were placed by their filenames, which prove nothing. So
    # swap two of them and require the extraction to FAIL. If it can
    # succeed here, then filenames are the only thing standing between a
    # user and silently wrong output.
    if len(parts) > 2:
        a, b = parts[0], parts[1]
        ba, bb = open(a, "rb").read(), open(b, "rb").read()
        open(a, "wb").write(bb)
        open(b, "wb").write(ba)
        rc, out = ours_extract(macextract, os.path.abspath(last),
                               os.path.join(d, "_swapped"))
        fails.check(rc != 0,
                    "%s: parts in the wrong order extracted cleanly" % case)
        open(a, "wb").write(ba)
        open(b, "wb").write(bb)

        # And a part replaced by something entirely foreign.
        foreign = os.urandom(os.path.getsize(a))
        open(a, "wb").write(foreign)
        rc, out = ours_extract(macextract, os.path.abspath(last),
                               os.path.join(d, "_foreign"))
        fails.check(rc != 0, "%s: a foreign part extracted cleanly" % case)

        # --part names the right one, from elsewhere: it wins over the
        # foreign file of that number beside the set. The scan ran first
        # and the first record won, so --part was dropped in silence
        # (review of 2026-12-23).
        good = os.path.join(workroot, case + "-good")
        os.makedirs(good)
        goodpath = os.path.join(good, os.path.basename(a))
        open(goodpath, "wb").write(ba)
        rc, out = ours_extract(macextract, os.path.abspath(last),
                               os.path.join(d, "_part"),
                               extra=["--part", goodpath])
        fails.check(rc == 0 and read_tree(os.path.join(d, "_part")) == want,
                    "%s: --part lost to a same-numbered file beside the "
                    "set: %s" % (case, out.strip()[-200:]))
        open(a, "wb").write(ba)

    # Back to health, so a mutation that leaked would be caught here.
    rc, out = ours_extract(macextract, os.path.abspath(last),
                           os.path.join(d, "_again"))
    fails.check(rc == 0 and read_tree(os.path.join(d, "_again")) == want,
                "%s: the set did not survive the mutation tests" % case)


# --- plain NAME.001 splits -----------------------------------------------


def joined_file(dest, whole):
    """The one entry a split yields: the parts' name minus ".NNN"."""
    p = os.path.join(dest, os.path.basename(whole))
    return open(p, "rb").read() if os.path.exists(p) else None


def ours_join(macextract, part_path, dest, extra=()):
    """Extract with -nr, which stops at the joined file itself."""
    return ours_extract(macextract, os.path.abspath(part_path), dest, extra)


def run_full(macextract, path, dest):
    """Extract WITHOUT -nr: a joined archive is unwrapped in place, the
    way a user gets it."""
    os.makedirs(dest, exist_ok=True)
    r = run([macextract, "x", "--forks", "hidden", "-o", dest,
             os.path.abspath(path)])
    return r.returncode, r.stdout.decode("utf-8", "replace")


def split_case_run(macextract, case, workroot, fails):
    d = os.path.join(workroot, case)
    os.makedirs(d)
    kind, whole, parts, src = ssynth.CASES[case](d)
    original = open(whole, "rb").read()
    if not fails.check(len(parts) > 1, "%s: no parts were generated" % case):
        return

    # Ours, from part 1. The comparison is against the bytes that were
    # cut up, so this case needs no oracle to be adjudicated at all.
    rc, out = ours_join(macextract, parts[0], os.path.join(d, "_ours"))
    fails.check(rc == 0, "%s: macextract failed: %s" % (case, out.strip()))
    fails.check(joined_file(os.path.join(d, "_ours"), whole) == original,
                "%s: the join is not the file that was cut up" % case)

    # The oracle, and which half of it applies is the whole point.
    rc, out = oracle_extract(parts[0], os.path.join(d, "_oracle"))
    got = joined_file(os.path.join(d, "_oracle"), whole)
    if kind == "blob":
        fails.check(rc == 0, "%s: oracle failed: %s" % (case, out.strip()))
        fails.check(got == original,
                    "%s: the oracle's join disagrees with the original"
                    % case)
    else:
        # MEASURED, not assumed: XADSplitFileParser is tried after the
        # content parsers, so part 1 of a split archive is read as the
        # truncated archive it is a slice of. If this ever starts
        # passing, deciding by name before the sniff is no longer a
        # capability the reference lacks and the CLI's rule wants
        # revisiting (cli/main.c, UNC_FORMAT_SPLIT).
        fails.check(got != original,
                    "%s: the oracle joined an archive-payload split after "
                    "all; the premise for deciding by name is wrong" % case)

    # An archive payload can be checked all the way through, against an
    # opinion that owes nothing to the joiner: our own unsplit read.
    if src is not None:
        rc, out = run_full(macextract, parts[0], os.path.join(d, "_full"))
        fails.check(rc == 0, "%s: joined archive did not extract: %s"
                    % (case, out.strip()))
        rc, out = run_full(macextract, whole, os.path.join(d, "_unsplit"))
        fails.check(rc == 0, "%s: unsplit archive did not extract: %s"
                    % (case, out.strip()))
        stem = os.path.basename(src)
        want = dict(("%s/%s" % (stem, k), v) for k, v in read_tree(src).items())
        got_full = read_tree(os.path.join(d, "_full"))
        # The joined archive is left behind by the unwrap only if it
        # failed; where it succeeded the layer is removed, so the trees
        # compare directly.
        fails.check(got_full == want,
                    "%s: the joined archive extracted to something else: "
                    "%s vs %s" % (case, sorted(got_full), sorted(want)))
        fails.check(got_full == read_tree(os.path.join(d, "_unsplit")),
                    "%s: joined and unsplit reads disagree" % case)
    return d, kind, whole, parts, original


def split_alone_cases(macextract, workroot, fails):
    """A family of one is not a set. A NAME.NNN alone, whose bytes are
    no format, is refused as unrecognized rather than "joined" into a
    one-part split; what makes a split is ANOTHER member beside it
    (cli/main.c, split_family_present). Nothing asserted this until
    2026-11-08: a walk that counted the file itself as its own sibling
    passed every other case here. The control beside it — the same
    file with a second member — has to join, or the refusal would be
    vacuous."""
    d = os.path.join(workroot, "split-alone")
    data = ssynth._payload(41, 5000)
    for n in (1, 2):
        sub = os.path.join(d, "alone%d" % n)
        os.makedirs(sub)
        p = os.path.join(sub, "Lone.bin.%03d" % n)
        open(p, "wb").write(data)
        dest = os.path.join(sub, "_out")
        rc, out = ours_join(macextract, p, dest)
        fails.check(rc != 0 and joined_file(dest, "Lone.bin") is None,
                    "split-alone: Lone.bin.%03d alone was joined as a set "
                    "(exit %d)" % (n, rc))
    sub = os.path.join(d, "pair")
    os.makedirs(sub)
    for n in (1, 2):
        open(os.path.join(sub, "Lone.bin.%03d" % n), "wb").write(data)
    dest = os.path.join(sub, "_out")
    rc, out = ours_join(macextract, os.path.join(sub, "Lone.bin.001"), dest)
    fails.check(rc == 0 and joined_file(dest, "Lone.bin") == data + data,
                "split-alone: the control, .001 with .002 beside it, did "
                "not join (exit %d)" % rc)


def split_part_cases(macextract, workroot, fails):
    """--part wins over a file of the same number beside the anchor: the
    user named it. The scan ran first and the first record won, so a
    stale Part.bin.002 beside .001 was joined and the --part named
    elsewhere dropped without a word (review of 2026-12-23). The anchor
    itself still wins over a --part of its own number."""
    d = os.path.join(workroot, "split-part")
    k = 6001
    whole = ssynth._payload(43, 2 * k)
    for sub in ("set", "good"):
        os.makedirs(os.path.join(d, sub))
    first = os.path.join(d, "set", "Part.bin.001")
    open(first, "wb").write(whole[:k])
    open(os.path.join(d, "set", "Part.bin.002"), "wb").write(
        ssynth._payload(44, k))                          # the stale one
    good = os.path.join(d, "good", "Part.bin.002")
    open(good, "wb").write(whole[k:])
    other1 = os.path.join(d, "good", "Part.bin.001")
    open(other1, "wb").write(ssynth._payload(45, k))
    dest = os.path.join(d, "_o")
    rc, out = ours_join(macextract, first, dest,
                        extra=["--part", good, "--part", other1])
    fails.check(rc == 0 and joined_file(dest, "Part.bin") == whole,
                "split-part: --part did not win over the .002 beside .001, "
                "or a --part .001 won over the anchor (exit %d): %s"
                % (rc, out.strip()[-200:]))
    print("  split --part: wins over a same-numbered file beside the set, "
          "not over the anchor")


def split_huge_cases(macextract, workroot, fails):
    """A part of 4 GB or more is refused, not wrapped: its length is a
    uint32_t to the joiner, and the CLI narrowed st_size into one, so a
    sparse .001 of 4 GiB + 10 B and a 5 B .002 joined to 15 bytes, exit 0
    (review of 2026-12-23). The part is a hole, so it costs no disk; a
    filesystem without sparse files skips the case rather than write
    4 GB. What this CANNOT see: a part just under the line, which would
    mean reading 4 GB of zeros."""
    d = os.path.join(workroot, "split-huge")
    os.makedirs(d)
    p1 = os.path.join(d, "Big.dat.001")
    with open(p1, "wb") as f:
        f.truncate(4 * 1024 ** 3 + 10)
    if os.stat(p1).st_blocks * 512 > 1024 * 1024:
        os.remove(p1)
        print("  split, a 4 GB part: skipped (no sparse files here)")
        return
    open(os.path.join(d, "Big.dat.002"), "wb").write(b"12345")
    for cmd in ("l", "x"):
        dest = os.path.join(d, "_o" + cmd)
        r = subprocess.run([macextract, cmd, "-nr", "-o", dest, p1],
                           capture_output=True)
        err = r.stderr.decode("utf-8", "replace")
        fails.check(r.returncode != 0 and "4 GB or larger" in err,
                    "split-huge: `%s` on a 4 GiB + 10 B part 1 exited %d: "
                    "%r" % (cmd, r.returncode, err.strip()[-200:]))
        fails.check(b"Big.dat" not in r.stdout and
                    joined_file(dest, "Big.dat") is None,
                    "split-huge: `%s` joined a 4 GiB + 10 B part: %r" %
                    (cmd, r.stdout[-200:]))
    os.remove(p1)
    print("  split, a 4 GB part: l and x asked to refuse it")


def split_ask_cases(macextract, workroot, fails):
    """--ask makes a split OPEN-ENDED, as the Mac shell does: the set is
    asked for one part at a time as the join reaches it, and whether
    there is another is asked only where the set may go on — after .001,
    or after a part as long as the one before it. Each case below fails
    if that rule, or the join under it, is wrong."""
    d = os.path.join(workroot, "split-ask")
    os.makedirs(d)
    k = 7001
    whole = ssynth._payload(31, 3 * k)               # three EQUAL parts
    short = ssynth._payload(32, 3 * k - 999)         # the last one shorter
    def cut(data, dirs, name="Ask.bin"):
        paths = []
        for i in range(3):
            sub = os.path.join(d, dirs[i])
            os.makedirs(sub, exist_ok=True)
            p = os.path.join(sub, "%s.%03d" % (name, i + 1))
            open(p, "wb").write(data[i * k:(i + 1) * k])
            paths.append(p)
        return paths
    def ask(first, answers, dest):
        r = crashguard(subprocess.run(
            [macextract, "x", "-nr", "--ask", "-o", dest, first],
            input=answers.encode(), stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT))
        return r.returncode, r.stdout.decode("utf-8", "replace")

    # 1. Equal parts, one folder: asked about part 4 (after part 3, which
    #    is as long as part 2), the empty answer ends the set.
    p1 = cut(whole, ["one"] * 3)
    rc, out = ask(p1[0], "\n", os.path.join(d, "_o1"))
    fails.check(rc == 0, "split-ask: equal parts failed: %s" % out.strip())
    fails.check("part 4" in out and "if the set has one" in out,
                "split-ask: equal parts: part 4 was not asked about: %r" % out)
    fails.check(joined_file(os.path.join(d, "_o1"), os.path.join(d, "Ask.bin"))
                == whole, "split-ask: equal parts joined to different bytes")

    # 2. A lone .001, the rest in another folder: part 2 by path, part 3
    #    found beside it without a question, then part 4 asked about.
    p2 = cut(whole, ["a", "b", "b"], name="Two.bin")
    rc, out = ask(p2[0], p2[1] + "\n\n", os.path.join(d, "_o2"))
    fails.check(rc == 0, "split-ask: two folders failed: %s" % out.strip())
    fails.check("part 3" not in out,
                "split-ask: part 3 was asked for, not found beside part 2")
    fails.check(joined_file(os.path.join(d, "_o2"), os.path.join(d, "Two.bin"))
                == whole, "split-ask: two folders joined to different bytes")

    # 3. The last part shorter: the set ends there and NOTHING is asked
    #    (stdin is closed, so a question would also read EOF and end it;
    #    the prompt's absence is what is checked).
    sp = []
    for i, n in enumerate((k, k, k - 999)):
        p = os.path.join(d, "short", "Short.bin.%03d" % (i + 1))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        open(p, "wb").write(short[i * k:i * k + n])
        sp.append(p)
    rc, out = ask(sp[0], "", os.path.join(d, "_o3"))
    fails.check(rc == 0, "split-ask: short last part failed: %s" % out.strip())
    fails.check("if the set has one" not in out,
                "split-ask: asked after a shorter part: %r" % out)
    fails.check(joined_file(os.path.join(d, "_o3"), os.path.join(d, "Short.bin"))
                == short, "split-ask: short last part joined to different bytes")
    print("  split --ask: equal parts asked about part 4, a lone .001 asked "
          "for part 2 only, a shorter last part asked nothing")


def split_behaviours(macextract, case, d, kind, whole, parts, original,
                     workroot, fails):
    """What byte-exactness cannot see — including, deliberately, the two
    things this scheme cannot promise."""
    n = len(parts)

    # Any part reaches the same set: the numbering is a total order and
    # the run is walked from .001 whichever member was opened.
    for i in (1, n - 1):
        dest = os.path.join(d, "_from%d" % (i + 1))
        rc, out = ours_join(macextract, parts[i], dest)
        fails.check(rc == 0 and joined_file(dest, whole) == original,
                    "%s: opening part %d gave a different join" % (case, i + 1))

    # A flat join is read strictly forward, so the floor is one open per
    # part and no backward crossing. Unlike a spanned zip there is no
    # directory at the end to reach first.
    r = run([macextract, "x", "-nr", "--stats", "-o", os.path.join(d, "_stats"),
             os.path.abspath(parts[0])])
    out = r.stdout.decode("utf-8", "replace")
    line = "".join(l for l in out.splitlines() if l.startswith("segments:"))
    if fails.check(bool(line), "%s: --stats printed no segment line" % case):
        got = tuple(int(x) for x in re.findall(r"\d+", line))
        print("  %-7s %s  (floor: %d part opens, 0 backward)"
              % (case + ":", line, n))
        fails.check(got == (n, 0), "%s: %d opens / %d backward, floor is "
                    "%d / 0" % ((case,) + got + (n,)))

    # --no-parts hands the file back to the sniff, which sees one slice.
    rc, out = ours_join(macextract, parts[0], os.path.join(d, "_np"),
                        extra=["--no-parts"])
    fails.check(joined_file(os.path.join(d, "_np"), whole) is None,
                "%s: --no-parts produced the joined file" % case)

    # A member numbered past the end of the run says a part is missing.
    # The reference appends it instead (MEASURED here, both halves).
    #
    # Numbered n+2, deliberately inside the 256-part ceiling: at .900
    # this "passed" against the ceiling check instead, which is a
    # different branch and would have gone on passing with the run
    # rule removed entirely.
    stray = "%s.%03d" % (whole, n + 2)
    open(stray, "wb").write(b"JUNKJUNK")
    rc, out = ours_join(macextract, parts[0], os.path.join(d, "_stray"))
    fails.check(rc != 0, "%s: a stray numbered member was joined" % case)
    fails.check("part %d" % (n + 1) in out,
                "%s: stray member reported as %r" % (case, out.strip()))
    if kind == "blob":
        rc, oout = oracle_extract(parts[0], os.path.join(d, "_ostray"))
        fails.check(joined_file(os.path.join(d, "_ostray"), whole)
                    == original + b"JUNKJUNK",
                    "%s: the oracle did not append the stray member; the "
                    "departure this rule exists for is gone" % case)
    os.remove(stray)

    # ...and one past the ceiling, which is its own branch and its own
    # message: three digits reach 999 and the joiner stops at 256.
    stray = "%s.900" % whole
    open(stray, "wb").write(b"JUNKJUNK")
    rc, out = ours_join(macextract, parts[0], os.path.join(d, "_over"))
    fails.check(rc != 0 and "256" in out,
                "%s: a member numbered 900 reported as %r" % (case, out.strip()))
    os.remove(stray)

    # A gap with something beyond it: refused, and named.
    hidden = os.path.join(workroot, "hidden-%s" % case)
    shutil.move(parts[1], hidden)
    rc, out = ours_join(macextract, parts[0], os.path.join(d, "_gap"))
    fails.check(rc != 0, "%s: a missing middle part must fail" % case)
    fails.check("part 2" in out, "%s: missing part reported as %r"
                % (case, out.strip()))

    # --ask puts it back, over the engine callback the Mac dialog uses.
    dest = os.path.join(d, "_ask")
    os.makedirs(dest, exist_ok=True)
    r = subprocess.run([macextract, "x", "-nr", "--ask", "-o", dest,
                        os.path.abspath(parts[0])],
                       input=(hidden + "\n").encode(),
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    fails.check(r.returncode == 0, "%s: --ask failed: %s"
                % (case, r.stdout.decode("utf-8", "replace").strip()))
    fails.check(joined_file(dest, whole) == original,
                "%s: --ask produced a different join" % case)
    shutil.move(hidden, parts[1])

    # --- the two things this scheme cannot promise --------------------
    # Both are asserted rather than written down, so that "a wrong part
    # cannot pass silently" is never quietly assumed of this scheme the
    # way it is true of a spanned zip.

    # 1. A missing TAIL. No part count exists anywhere, so a set that
    #    stops early looks exactly like a complete one — unless what it
    #    joins into notices, which only an archive does.
    tail = os.path.join(workroot, "tail-%s" % case)
    shutil.move(parts[-1], tail)
    dest = os.path.join(d, "_tail")
    rc, out = ours_join(macextract, parts[0], dest)
    if kind == "blob":
        got = joined_file(dest, whole)
        fails.check(rc == 0 and got is not None and len(got) < len(original)
                    and got == original[:len(got)],
                    "%s: a set missing its tail did not join into a short "
                    "prefix — nothing in this scheme can detect that, so "
                    "find out what did before believing it" % case)
    else:
        rc2, out2 = run_full(macextract, parts[0], os.path.join(d, "_tailfull"))
        fails.check(rc2 != 0,
                    "%s: an archive missing its tail extracted cleanly" % case)
    shutil.move(tail, parts[-1])

    # 2. Parts in the wrong ORDER — a user's floppies labelled wrongly,
    #    which here means two parts' CONTENTS swapped. What catches it
    #    is entirely the payload's doing, and the two swaps below are
    #    the two halves of that:
    def swap(i, j):
        pi, pj = parts[i], parts[j]
        bi, bj = open(pi, "rb").read(), open(pj, "rb").read()
        open(pi, "wb").write(bj)
        open(pj, "wb").write(bi)
        return lambda: (open(pi, "wb").write(bi), open(pj, "wb").write(bj))

    #    (a) a swap that leaves part 1 alone. The joined file still
    #        LOOKS like its format, so the reader runs and its own
    #        offsets and checksums throw it out.
    if kind != "blob" and n > 3:
        undo = swap(1, 2)
        rc2, out2 = run_full(macextract, parts[0], os.path.join(d, "_swapmid"))
        fails.check(rc2 != 0, "%s: parts 2 and 3 swapped extracted cleanly; "
                    "the payload is what adjudicates a split and it did not"
                    % case)
        undo()

    #    (b) a swap involving part 1, which is where the payload's own
    #        header lived. The join no longer sniffs as anything, so it
    #        is emitted as the plain file this scheme is entitled to
    #        produce and NOTHING objects. Asserted so that the limit is
    #        re-measured rather than remembered: a wrong part cannot
    #        pass silently only while what it joins into can still be
    #        recognized (DECISIONS.md 2026-08-10).
    undo = swap(0, 1)
    dest = os.path.join(d, "_swapped")
    rc, out = ours_join(macextract, parts[0], dest)
    fails.check(rc == 0 and joined_file(dest, whole) != original,
                "%s: a swap across part 1 was caught; nothing in this "
                "scheme can do that, so find out what did before "
                "believing it" % case)
    undo()

    # Back to health, so a mutation that leaked would be caught here.
    dest = os.path.join(d, "_again")
    rc, out = ours_join(macextract, parts[0], dest)
    fails.check(rc == 0 and joined_file(dest, whole) == original,
                "%s: the set did not survive the mutation tests" % case)


# --- StuffIt segments that StuffIt wrote -------------------------------------

# Every set above is tools/synth_sitsplit.py's, and so was every set this
# suite ever graded: a generator and an oracle (`unar`) that both require
# XADMaster's B0 56, so neither could notice that StuffIt does not write
# it (BLOCKERS.md, *Withdrawn claims*, 2026-10-24). Seven were cut by
# StuffIt itself, on emulated Macs, by MacStamp's session (its DECISIONS.md,
# *StuffIt segments named*), and the eighth is Now Utilities 6.0's two
# installer disks of 1996; `unar` refuses all of them, so they are
# graded by what they must join to: the file they were cut from, where it
# is kept, and otherwise the running CRC-16/ARC every part stores at 98 —
# the DATA fork's, whole in the last part. The four sets cut from files
# with a resource fork (rsrca-rsrcd: StuffIt Deluxe 2.0.1, run here by
# tools/vmac/sitopt.py --segment small and big) carry that fork's
# SHA-256 as a sixth field and are graded on it, and on the resource
# fork's own running CRC at 96; rsrcc's part 1 ends inside its resource
# fork. The eight sets of 42 parts before them were all cut from files
# with no resource fork, which is how "96-97 is zero" and one sum over
# both forks passed for the rule until the evening of 2026-10-24
# (DECISIONS.md, *the two bytes the writer drew*).
#   (directory under SPECIMENS/sitseg-real, part 1, SHA-256 of the joined
#    DATA fork, parts, what[, SHA-256 of the joined resource fork])
REAL_SITSEG = {
    "lite1": ("lite1", "Subject.1",
              "2dc051415ab02da4a0075f749a78fa33ff8279295b3b872135c9935cbcde1ac2",
              4, "StuffIt Lite 3.0.5, 24K parts of derived-Education7.1.cpt"),
    "lite8": ("lite8", "Eight.1",
              "2dc051415ab02da4a0075f749a78fa33ff8279295b3b872135c9935cbcde1ac2",
              11, "StuffIt Lite 3.0.5, 8K parts of the same file"),
    "dlx5": ("dlx5", "Subject.1",
             "b5923c87aa50b20d07a6069789cfa8be2f8877358858b65b646e1c0a1da5e0f6",
             13, "StuffIt Deluxe 5.0, 24K parts of 300,000 bytes kept beside"),
    "sea": ("sea", "Sea.1",
            "adb8f81e1de965e2b8a264b351236869a6bc9b5f006f3d9d96af0137983f4c8e",
            3, "DropSegment 5.0, self-extracting: part 1 is the data fork of "
               "an APPL/AUs2; the joined StuffIt 5 archive holds dlx5's file"),
    "im": ("im", "MyProduct.1",
           "173ff3a490b4391f5f9fc64ce67b9f29889940481ca44dc73a8c4c794874d940",
           3, "InstallerMaker 2.0: part 1 is the data fork of the APPL/STi1 "
              "installer, parts 2-3 Seg2/STi1 and Seg3/STi1"),
    "segm": ("segm", "Empire.sit.1",
             "2683df40fc33603e60a0017eae5a1e981ec44db5d7c5970f335d2c9ed9add2f9",
             4, "StuffIt Deluxe 2.0.1, 75K parts of "
                "derived-EmpireBuilderDemo.sit, every part typed SegM/SIT!"),
    "flop": ("flop", "Archive.sit.1",
             "db89afe5c3331fa44d3a709eda9a051be86298a2575afbb0dfe2e367932ed365",
             2, "StuffIt Deluxe 5.0's Save As onto two 800K floppies, "
                "Seg1/SIT! and Seg2/SIT!"),
    "rsrca": ("rsrca", "SubjA.1",
              "cdd87f09828fb093537eaa2eeffe6f5e70568285f2b6e2c171df50510adc24f1",
              1, "StuffIt Deluxe 2.0.1 over a file with a 323-byte resource "
                 "fork and 50,000 bytes of data, one part: 96-97 is the "
                 "resource fork's CRC, 98-99 the data fork's",
              "ec0c379f4f895f4161a58f6456c90ee27102d18d99b6ffc91fa196f5fe7fc58d"),
    "rsrcb": ("rsrcb", "SubjB.1",
              "70defa37bc5290bdc7de17ce7d464aaf9257a23d0cc51c41e7518c3d0d9d0486",
              1, "the same writer over a 30,266-byte resource fork and 50,000 "
                 "bytes of data, one part; its bytes 0-1 are 3A F1, the "
                 "second value of QuickDraw Random's sequence, cut second "
                 "in one launch",
              "cac30e5c9fc89a00235f062dd96f71dfef61b388bde47ab931b2278d8b1fd6a3"),
    "rsrcc": ("rsrcc", "SubjC.1",
              "4972bb56f8255b7dd65652cf40de4e1edfd8be3f38c508b1fe1928d70e8cebdf",
              2, "StuffIt Deluxe 2.0.1 at its default part size over a "
                 "900,211-byte resource fork and 300,000 bytes of data: "
                 "part 1 ends inside the resource fork and stores 0 as "
                 "its data sum",
              "6c029530f92b1dbc20779f38412c5dc75949b38f91f93728785e5513f468a352"),
    "rsrcd": ("rsrcd", "SubjD.1",
              "d2ab680b931d2189f5f11e4ac361f24fbdf8374710e8b962cdeb06ef3ef81b80",
              2, "the same over a 100,211-byte resource fork and 1,000,000 "
                 "bytes of data: part 1 holds the whole resource fork",
              "7990c154591d97292a8bab159973653f1b2cdd715391529199ea7b2399edc1c2"),
    "fat": ("fat", "Now Utilities 6.0 Disk 1",
            "3433f1c94e707e16c20bdce9343b35e7e2752828adc0e2e017fa5da02d5d6d7a",
            2, "Now Utilities 6.0 (1996), a fat installer: part 1's data fork "
               "goes on past the segment with PowerPC code, and its resource "
               "fork (the .rsrc beside it) has the 'endD' that says where "
               "the segment stops"),
}


def arc_crc(data, crc=0):
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


def real_sitseg_run(macextract, case, workroot, fails):
    sub, first, want, nparts, _what = REAL_SITSEG[case][:5]
    want_rsrc = REAL_SITSEG[case][5] if len(REAL_SITSEG[case]) > 5 else None
    src = os.path.join(SPECIMENS, "sitseg-real", sub)
    d = os.path.join(workroot, "real-" + case)
    shutil.copytree(src, d)
    allfiles = sorted(os.listdir(d))
    parts = [p for p in allfiles if not p.endswith(".rsrc")]
    fails.check(len(parts) == nparts, "%s: %d parts, not %d"
                % (case, len(parts), nparts))
    rc, out = ours_extract(macextract, os.path.join(d, first),
                           os.path.join(d, "_out"))
    fails.check(rc == 0, "%s: extraction failed: %s" % (case, out.strip()))
    outs = [f for f in os.listdir(os.path.join(d, "_out"))
            if not f.startswith("._")] if os.path.isdir(
        os.path.join(d, "_out")) else []
    got = open(os.path.join(d, "_out", outs[0]), "rb").read() if outs else b""
    import hashlib
    fails.check(hashlib.sha256(got).hexdigest() == want,
                "%s: joined file is not the one StuffIt cut (%d bytes)"
                % (case, len(got)))
    # The format fact the grade leans on where no original is kept.
    last = max((os.path.join(d, p) for p in parts),
               key=lambda p: open(p, "rb").read(4)[3])
    stored = struct.unpack(">H", open(last, "rb").read(100)[98:100])[0]
    fails.check(arc_crc(got) == stored,
                "%s: running CRC %04x, the last part stores %04x"
                % (case, arc_crc(got), stored))
    # A set cut from a file WITH a resource fork: that fork comes back
    # as the ._NAME beside the data fork (`--forks hidden` writes it
    # raw), and the last part's bytes 96-97
    # are its own running CRC-16/ARC. (A set cut from a file without one
    # stores 0 there, the sum of nothing, which the probe requires.)
    if want_rsrc is not None:
        rpath = os.path.join(d, "_out", "._" + outs[0])
        rgot = open(rpath, "rb").read() if os.path.exists(rpath) else b""
        fails.check(hashlib.sha256(rgot).hexdigest() == want_rsrc,
                    "%s: joined resource fork is not the one StuffIt cut "
                    "(%d bytes)" % (case, len(rgot)))
        rstored = struct.unpack(">H", open(last, "rb").read(100)[96:98])[0]
        fails.check(arc_crc(rgot) == rstored,
                    "%s: resource fork's running CRC %04x, the last part "
                    "stores %04x" % (case, arc_crc(rgot), rstored))
    # A set graded with a resource fork beside a part must fail without
    # it, or the fork is not what the grade above tested.
    sidecars = [p for p in allfiles if p.endswith(".rsrc")]
    if sidecars:
        for p in sidecars:
            os.remove(os.path.join(d, p))
        bare = os.path.join(d, "_bare")
        brc, _ = ours_extract(macextract, os.path.join(d, first), bare)
        bouts = [f for f in os.listdir(bare) if not f.startswith("._")]
        bgot = open(os.path.join(bare, bouts[0]), "rb").read() if bouts \
            else b""
        fails.check(hashlib.sha256(bgot).hexdigest() != want,
                    "%s: joins right without %s, so the grade does not "
                    "test it" % (case, ", ".join(sidecars)))
        # The fork must also survive the CLI's own peel: part 1 and its
        # fork inside one envelope beside a later part, which is what a
        # download of the set looks like, opened through that later
        # part. Both envelopes carry a resource fork, and the peel used
        # to write only the data fork (DECISIONS.md, *the fork the peel
        # dropped*).
        others = [p for p in parts if p != first]
        for env in ("bin", "hqx"):
            wd = os.path.join(d, "_wrapped_" + env)
            os.makedirs(wd)
            for p in others:
                shutil.copy(os.path.join(src, p), wd)
            data = open(os.path.join(src, first), "rb").read()
            rsrc = open(os.path.join(src, first + ".rsrc"), "rb").read()
            fn, ext = wsynth.ENVELOPES[env]
            with open(os.path.join(wd, "Disk1" + ext), "wb") as f:
                f.write(fn(first, data, rsrc))
            wout = os.path.join(d, "_wrapped_out_" + env)
            wrc, wtxt = ours_extract(macextract, os.path.join(wd, others[0]),
                                     wout)
            fails.check(wrc == 0, "%s: part 1 wrapped in %s beside part 2 "
                        "failed: %s" % (case, ext, wtxt.strip()))
            wouts = [f for f in os.listdir(wout)
                     if not f.startswith("._") and
                     not f.startswith(".macextract-parts")] \
                if os.path.isdir(wout) else []
            wgot = open(os.path.join(wout, wouts[0]), "rb").read() if wouts \
                else b""
            fails.check(hashlib.sha256(wgot).hexdigest() == want,
                        "%s: part 1 unwrapped from %s joins to %d bytes, "
                        "not the file StuffIt cut" % (case, ext, len(wgot)))
            fails.check(not peel_left(wout),
                        "%s: the peel left its decoded part 1 behind" % case)
    return rc == 0


# --- Compact Pro segments -------------------------------------------------


CPT_CASES = {
    "cpt4": ("derived-Education7.1.cpt", 24576,
             "folders, and entries either side of a cut"),
    "cpt5": ("derived-BiPlane__2_Share.cpt", 24576,
             "ONE entry, whose data crosses every boundary"),
}

SPECIMENS = os.path.join(
    os.environ.get("UNC_VMAC_HOME",
                   os.path.expanduser("~/.cache/macextract/vmac")), "specimens")


def cpt_parts(d):
    return sorted(glob.glob(os.path.join(d, "*.cpt.#*")),
                  key=lambda p: int(p.rsplit("#", 1)[1]))


def cpt_floor(fixture_path, seg_size):
    """The fewest segment opens the format allows, derived in Python from
    the archive's OWN directory rather than asked of the engine.

    The index is in the last segment, so that one is opened first; then
    the entries are visited in directory order, each starting in the
    segment its (volume, offset) names and rolling forward while its
    data spills into the next. Same reasoning as zip_floor(), and for
    the same reason: a floor the engine calculates is a floor the engine
    cannot fail to meet.
    """
    src = open(fixture_path, "rb").read()
    idx, ents, _end = csynth.parse_index(src)
    body = seg_size - csynth.HDR
    payload = len(src) - csynth.HDR
    nseg = max(1, (payload + body - 1) // body)
    def vol_of(flat):
        return min(nseg, flat // body + 1)
    seq = [nseg]
    for kind, _name, _vol, off, at in ents:
        if kind != "f":
            continue
        # rsrc+data run consecutively from the entry's offset
        j = ents.index((kind, _name, _vol, off, at))
        start = off - csynth.HDR
        span = 0
        # lengths live in the 45-byte record; re-read them here
        nl = src[at]
        q = at + 1 + (nl & 0x7f) + 1
        rcl, dcl = struct.unpack(">II", src[q + 36:q + 44])
        span = rcl + dcl
        if span == 0:
            continue
        first, last = vol_of(start), vol_of(start + span - 1)
        seq.extend(range(first, last + 1))
    opens = 1
    back = 0
    for a, b in zip(seq, seq[1:]):
        if b != a:
            opens += 1
            if b < a:
                back += 1
    return opens, back


def cpt_case_run(macextract, case, workroot, fails):
    """A segmented Compact Pro set, cut in Python the way the application
    cuts one.

    Adjudicated against the archive it was cut FROM — which the
    differential suite already grades against `unar` and `macunpack` —
    so nothing here rests on the segment code being right. The oracle
    appears for what it CANNOT do, which is the reason this scheme
    needed generating in the first place: handed the final segment,
    `unar` calls it a whole Compact Pro archive, reads every entry at an
    offset belonging to another volume, and exits 0 having written
    garbage (MEASURED 2026-08-14).
    """
    fixture, seg_size, _why = CPT_CASES[case]
    src = os.path.join(FIXDIR, fixture)
    if not os.path.exists(src):
        print(f"run_segments: SKIP {case} ({fixture} absent)")
        return None
    d = os.path.join(workroot, case)
    os.makedirs(d)
    setdir = os.path.join(d, "set")
    csynth.write_set(src, setdir, seg_size, base="Source.cpt")
    parts = cpt_parts(setdir)
    if not fails.check(len(parts) > 1, "%s: nothing was segmented" % case):
        return None

    # What the archive holds, by a path with no joiner in it.
    rc, out = run_full(macextract, src, os.path.join(d, "_whole"))
    fails.check(rc == 0, "%s: the unsegmented archive failed: %s"
                % (case, out.strip()))
    want = read_tree(os.path.join(d, "_whole"))

    rc, out = run_full(macextract, parts[-1], os.path.join(d, "_ours"))
    fails.check(rc == 0, "%s: the segmented set failed: %s" % (case, out.strip()))
    got = read_tree(os.path.join(d, "_ours"))
    fails.check(got == want,
                "%s: the set does not hold what the archive did: %s vs %s"
                % (case, sorted(got), sorted(want)))

    # The oracle, for what it does. If this ever starts agreeing, unar
    # has learned the scheme and OPEN_ITEMS.md wants revisiting.
    rc, out = oracle_extract(parts[-1], os.path.join(d, "_oracle"))
    got_oracle = read_tree(os.path.join(d, "_oracle"), appledouble=True)
    fails.check(got_oracle != want,
                "%s: the oracle read a segmented set correctly after all"
                % case)
    return d, setdir, parts, want


def cpt_behaviours(macextract, case, d, setdir, parts, want, workroot, fails):
    fixture, seg_size, _why = CPT_CASES[case]

    # ANY segment reaches the set. The application itself requires the
    # final one ("you must open the FINAL segment"); every part carries
    # the set's identity, so there is no reason a reader should.
    for i in (0, len(parts) // 2):
        dest = os.path.join(d, "_from%d" % (i + 1))
        rc, out = run_full(macextract, parts[i], dest)
        fails.check(rc == 0 and read_tree(dest) == want,
                    "%s: opening segment %d gave a different result: %s"
                    % (case, i + 1, out.strip()))

    # A segment of ANOTHER set, named exactly like the missing one. The
    # identity is two bytes, so this is the check that has to hold.
    other = os.path.join(d, "_other")
    os.makedirs(other, exist_ok=True)
    alt = os.path.join(FIXDIR, CPT_CASES["cpt5" if case == "cpt4" else "cpt4"][0])
    if os.path.exists(alt):
        csynth.write_set(alt, other, seg_size, base="Other.cpt")
        decoy = os.path.join(d, "_decoy")
        shutil.copytree(setdir, decoy)
        victim = os.path.basename(parts[1])
        os.remove(os.path.join(decoy, victim))
        shutil.copyfile(cpt_parts(other)[1], os.path.join(decoy, victim))
        rc, out = run_full(macextract, os.path.join(decoy, os.path.basename(parts[-1])),
                           os.path.join(d, "_decoyout"))
        fails.check(rc != 0, "%s: a segment of another set was accepted" % case)
        fails.check("segment" in out.lower(),
                    "%s: foreign segment reported as %r" % (case, out.strip()))

    # A missing middle segment, and --no-parts.
    gap = os.path.join(d, "_gap")
    shutil.copytree(setdir, gap)
    os.remove(os.path.join(gap, os.path.basename(parts[1])))
    rc, out = run_full(macextract, os.path.join(gap, os.path.basename(parts[-1])),
                       os.path.join(d, "_gapout"))
    fails.check(rc != 0, "%s: a missing segment must fail" % case)
    rc, out = run_full_with(macextract, parts[-1], os.path.join(d, "_np"),
                            ["--no-parts"])
    fails.check(rc != 0, "%s: --no-parts must not extract a set" % case)

    # The index buffer is an allocation, so it can be refused — and then
    # the walk reads each record where it lies, which costs part opens
    # and changes nothing else. Run one byte under the run's own
    # high-water mark, which lands on exactly that block because it is
    # allocated last (src/fmt_cpt.c).
    r = run([macextract, "x", "--forks", "hidden", "--stats", "-o",
             os.path.join(d, "_hw"), os.path.abspath(parts[-1])])
    hw = re.search(r"high-water (\d+)", r.stdout.decode("utf-8", "replace"))
    if fails.check(bool(hw), "%s: --stats printed no high-water" % case):
        dest = os.path.join(d, "_tight")
        rc, out = run_full_with(macextract, parts[-1], dest,
                                ["--stats", "--budget",
                                 str(int(hw.group(1)) - 1)])
        fails.check(rc == 0, "%s: refusing the index buffer broke the read: %s"
                    % (case, out.strip()))
        fails.check(read_tree(dest) == want,
                    "%s: the record-at-a-time walk gave different bytes" % case)
        tight = re.search(r"segments: (\d+) part opens, (\d+)", out)
        if fails.check(bool(tight),
                       "%s: no segment stats under the tight budget" % case):
            print("  %-7s without the index buffer: %s part opens, %s backward"
                  % (case + ":", tight.group(1), tight.group(2)))
            fails.check("1 refused" in out,
                        "%s: the tight budget refused nothing, so the "
                        "fallback was never taken" % case)

    # Part opens against a floor derived from the archive's own directory.
    r = run([macextract, "x", "--forks", "hidden", "--stats", "-o",
             os.path.join(d, "_stats"), os.path.abspath(parts[-1])])
    out = r.stdout.decode("utf-8", "replace")
    line = [l for l in out.splitlines() if l.startswith("segments:")]
    floor = cpt_floor(os.path.join(FIXDIR, fixture), seg_size)
    if fails.check(bool(line), "%s: --stats printed no segment line" % case):
        got = tuple(int(w) for w in re.findall(r"(\d+) part opens, (\d+)",
                                               line[0])[0])
        print("  %-7s %s  (floor: %d part opens, %d backward)"
              % (case + ":", line[0], floor[0], floor[1]))
        fails.check(got == floor,
                    "%s: %d/%d opens against a floor of %d/%d"
                    % (case, got[0], got[1], floor[0], floor[1]))


def cpt_specimens(macextract, workroot, fails):
    """The real thing, when it is here: sets cut by Compact Pro 1.51
    itself (tools/vmac/cptsegment.py). The generator above is checked
    against these byte for byte by `cptsegment.py --verify`; this checks
    the READER against them, which is a different question."""
    if not os.path.isdir(SPECIMENS):
        print("run_segments: no Compact Pro specimens (tools/vmac/cptsegment.py)")
        return 0
    ran = 0
    for case in sorted(os.listdir(SPECIMENS)):
        meta_path = os.path.join(SPECIMENS, case, "case.json")
        if not os.path.exists(meta_path):
            continue
        meta = json.load(open(meta_path))
        src = os.path.join(FIXDIR, meta["source_fixture"])
        if not os.path.exists(src):
            continue
        parts = cpt_parts(os.path.join(SPECIMENS, case))
        d = os.path.join(workroot, "specimen-" + case)
        os.makedirs(d)
        rc, out = run_full(macextract, src, os.path.join(d, "_whole"))
        fails.check(rc == 0, "specimen %s: the archive failed" % case)
        rc, out = run_full(macextract, parts[-1], os.path.join(d, "_ours"))
        fails.check(rc == 0, "specimen %s: the real set failed: %s"
                    % (case, out.strip()))
        fails.check(read_tree(os.path.join(d, "_ours"))
                    == read_tree(os.path.join(d, "_whole")),
                    "specimen %s: the real set gave something else" % case)
        ran += 1
        print("  specimen %s: %d segments cut by Compact Pro 1.51 — same bytes"
              % (case, len(parts)))
    return ran


# --- parts that arrived inside an envelope --------------------------------


WRAPPED_CASES = {
    # case: {part basename: (envelope, name the wrapper is given)}
    "wrapped-hqx": {},
    "wrapped-bin": {},
    "wrapped-mixed": {
        "Test.sit.2": ("bin", "zzz-download"),
        "Test.sit.3": ("hqx", "Other.sit.9"),
    },
}


def wrapped_layout(case):
    """(default envelope, per-part overrides, per-part renames)."""
    over = WRAPPED_CASES[case]
    default = "bin" if case == "wrapped-bin" else "hqx"
    return (default,
            dict((k, v[0]) for k, v in over.items()),
            dict((k, v[1]) for k, v in over.items()))


def wrapper_name(case, part):
    """What the wrapper around `part` is called on disk. The reader is
    not allowed to care; the harness has to, since it puts the files
    there and takes them away again."""
    default, per_part, rename = wrapped_layout(case)
    env = per_part.get(part, default)
    return rename.get(part, part) + wsynth.ENVELOPES[env][1]


def wrapped_case_run(macextract, case, workroot, fails):
    """A set whose parts are each in their own envelope — what a real
    download of one looks like: Archive.sit.1.hqx, Archive.sit.2.hqx.

    Adjudicated three ways, none of which is the peel path being tested:

      * the generator, which knows the joined bytes exactly;
      * our own read of the SAME set unwrapped, which reaches the joiner
        by a route that never opens an envelope;
      * `unar`, for what it does rather than for ground truth. MEASURED
        2026-08-13: handed part 1 of a wrapped set it unwraps that one
        part, writes it out and exits 0 — success, with a fragment. If
        that ever changes, the reference has gained a capability this
        program was built because it lacks, and the note in
        OPEN_ITEMS.md wants revisiting.
    """
    d = os.path.join(workroot, case)
    plain = os.path.join(d, "plain")
    os.makedirs(plain)
    rawname, payload, rsrclen, datalen = synth.CASES["basic3"](plain)
    name = rawname.decode("ascii")
    want = expected_tree(name, payload, rsrclen)

    default, per_part, rename = wrapped_layout(case)
    wrapped = os.path.join(d, "wrapped")
    wsynth.wrap_dir(plain, wrapped, default, per_part, rename)
    first = os.path.join(wrapped, wrapper_name(case, "Test.sit.1"))
    if not fails.check(os.path.exists(first),
                       "%s: part 1 was not wrapped" % case):
        return

    # Ours, the way a user gets it: no -nr, because taking the envelope
    # off is the layer under test.
    rc, out = run_full(macextract, first, os.path.join(d, "_ours"))
    fails.check(rc == 0, "%s: macextract failed: %s" % (case, out.strip()))
    got = read_tree(os.path.join(d, "_ours"))
    fails.check(got == want,
                "%s: ours disagrees with the generator: %s vs %s"
                % (case, sorted(got), sorted(want)))

    # The same set, unwrapped: an opinion that owes nothing to the peel.
    rc, out = run_full(macextract, os.path.join(plain, "Test.sit.1"),
                       os.path.join(d, "_plain"))
    fails.check(rc == 0, "%s: the unwrapped set failed: %s" % (case, out.strip()))
    fails.check(got == read_tree(os.path.join(d, "_plain")),
                "%s: wrapped and unwrapped reads disagree" % case)

    # Nothing of ours is left in the output directory.
    fails.check(not peel_left(os.path.join(d, "_ours")),
                "%s: the decoded parts were left behind" % case)

    rc, out = oracle_extract(first, os.path.join(d, "_oracle"))
    got_oracle = read_tree(os.path.join(d, "_oracle"), appledouble=True)
    fails.check(got_oracle != want,
                "%s: the oracle joined a wrapped set after all" % case)
    return d, plain, wrapped, first, want


def wrapped_behaviours(macextract, case, d, plain, wrapped, first, want, fails):
    """What byte-exactness cannot see: what gets in, and what does not."""
    # A wrapped part of a DIFFERENT set, named exactly like the one that
    # is missing. The envelope comes off and the fingerprint decides, so
    # the name buys it nothing.
    other = os.path.join(d, "_other")
    os.makedirs(other)
    synth.CASES["many12"](other)
    decoy = os.path.join(d, "decoy")
    shutil.copytree(wrapped, decoy)
    default, per_part, _r = wrapped_layout(case)
    gone = wrapper_name(case, "Test.sit.2")
    os.remove(os.path.join(decoy, gone))
    wsynth.wrap_file(os.path.join(other, sorted(os.listdir(other))[1]),
                     decoy, per_part.get("Test.sit.2", default),
                     dest_name=gone.rsplit(".", 1)[0])
    rc, out = run_full(macextract,
                       os.path.join(decoy, wrapper_name(case, "Test.sit.1")),
                       os.path.join(d, "_decoy"))
    fails.check(rc != 0, "%s: a foreign wrapped part was accepted" % case)
    fails.check("segment" in out.lower(),
                "%s: foreign wrapped part reported as %r" % (case, out.strip()))
    fails.check(not peel_left(os.path.join(d, "_decoy")),
                "%s: a failed join left its decoded parts behind" % case)

    # Parts collected from three directories, under three names, in two
    # envelopes: the set is what the headers say it is.
    scat = os.path.join(d, "_scattered")
    for i, sub in ((1, "a"), (2, "b"), (3, "c")):
        os.makedirs(os.path.join(scat, sub))
        wsynth.wrap_file(os.path.join(plain, "Test.sit.%d" % i),
                         os.path.join(scat, sub),
                         "hqx" if i != 2 else "bin",
                         dest_name="disk%d" % i)
    rc, out = run_full_with(macextract,
                            os.path.join(scat, "a", "disk1.hqx"),
                            os.path.join(d, "_scat"),
                            ["--part", os.path.join(scat, "b", "disk2.bin"),
                             "--part", os.path.join(scat, "c", "disk3.hqx")])
    fails.check(rc == 0, "%s: --part with wrapped parts failed: %s"
                % (case, out.strip()))
    fails.check(read_tree(os.path.join(d, "_scat")) == want,
                "%s: scattered wrapped parts gave different bytes" % case)

    # What the search is rationed by: a set that is COMPLETE opens
    # nothing beside it, however many envelopes are lying there. The
    # "looked inside" line is the decode itself reporting, so this
    # measures the cost and not a consequence of it.
    beside = os.path.join(d, "_beside")
    shutil.copytree(plain, beside)
    wsynth.wrap_file(os.path.join(plain, "Test.sit.2"), beside, "hqx",
                     dest_name="spare")
    r = run([macextract, "x", "-v", "--forks", "hidden", "-o",
             os.path.join(d, "_beside_out"), os.path.join(beside, "Test.sit.1")])
    out = r.stdout.decode("utf-8", "replace")
    fails.check(r.returncode == 0,
                "%s: the unwrapped set failed beside an envelope: %s"
                % (case, out.strip()))
    fails.check("looked inside" not in out,
                "%s: a complete set opened the envelopes beside it" % case)
    fails.check(read_tree(os.path.join(d, "_beside_out")) == want,
                "%s: the unwrapped set gave different bytes" % case)

    # ...and a set that is SHORT does pay, which is how a half-unstuffed
    # download joins: two parts unwrapped on disk, the third still in
    # its envelope.
    half = os.path.join(d, "_half")
    shutil.copytree(plain, half)
    os.remove(os.path.join(half, "Test.sit.2"))
    wsynth.wrap_file(os.path.join(plain, "Test.sit.2"), half, "hqx",
                     dest_name="whatever-it-was-called")
    r = run([macextract, "x", "-v", "--forks", "hidden", "-o",
             os.path.join(d, "_half_out"), os.path.join(half, "Test.sit.1")])
    out = r.stdout.decode("utf-8", "replace")
    fails.check(r.returncode == 0, "%s: a half-unstuffed set failed: %s"
                % (case, out.strip()))
    fails.check("looked inside" in out,
                "%s: a set short of a part did not look inside anything"
                % case)
    fails.check(read_tree(os.path.join(d, "_half_out")) == want,
                "%s: the half-unstuffed set gave different bytes" % case)


def run_full_with(macextract, path, dest, extra):
    os.makedirs(dest, exist_ok=True)
    r = run([macextract, "x", "--forks", "hidden", "-o", dest]
            + list(extra) + [os.path.abspath(path)])
    return r.returncode, r.stdout.decode("utf-8", "replace")



# --------------------------------------------------------------------
# DiskDoubler `SPLT` sets (tools/synth_ddsplit.py)
#
# The one scheme here with NO oracle at all: `unar` 1.10.8 does not
# recognize a part, and does not recognize the parts concatenated
# either — asserted below rather than quoted, because it is a claim
# about the reference and those go stale. So a case is adjudicated
# against the bytes that were cut up, and, where the payload is an
# archive, against our own read of the unsplit one.
#
# What grades the FORMAT is elsewhere: tools/run_ddtf.py replays the
# four real specimens against the original files they were made from.
# This file grades the READER against the layout in src/fmt_ddseg.c.
# --------------------------------------------------------------------

def ddseg_joined(dest, part_path):
    """The one entry a `SPLT` set yields. The format stores no name, so
    it is the OPENED part's, minus a trailing ".N"."""
    base = os.path.basename(part_path)
    stem, _, ext = base.rpartition(".")
    if stem and ext.isdigit():
        base = stem
    data = os.path.join(dest, base)
    rsrc = os.path.join(dest, "._" + base)
    return (open(data, "rb").read() if os.path.exists(data) else None,
            open(rsrc, "rb").read() if os.path.exists(rsrc) else b"")


def ddseg_case_run(macextract, case, workroot, fails):
    d = os.path.join(workroot, "ddseg-" + case)
    os.makedirs(d)
    whole, rsrc, parts, src = dsynth.CASES[case](d)
    original = open(whole, "rb").read()

    # From the first part and from the last: the part's own index is in
    # its header, so the set is reachable from any member.
    for which in sorted({0, len(parts) - 1}):
        dest = os.path.join(d, "_ours%d" % which)
        rc, out = ours_join(macextract, parts[which], dest)
        fails.check(rc == 0, "ddseg/%s: macextract failed from part %d: %s"
                    % (case, which + 1, out.strip()))
        gotd, gotr = ddseg_joined(dest, parts[which])
        fails.check(gotd == original,
                    "ddseg/%s: the join is not the file that was cut up "
                    "(from part %d)" % (case, which + 1))
        fails.check(gotr == rsrc,
                    "ddseg/%s: the joined resource fork is wrong (from part "
                    "%d): %d bytes vs %d, %s"
                    % (case, which + 1, len(gotr), len(rsrc),
                       "same length, different bytes" if len(gotr) == len(rsrc)
                       else "wrong length"))

    # The oracle cannot join this scheme, and the case says so rather
    # than assuming it: if this ever starts passing, `SPLT` has a second
    # implementation and everything here can be graded against it.
    rc, out = oracle_extract(parts[0], os.path.join(d, "_oracle"))
    fails.check(rc != 0 or not out.strip().startswith("Test.dd"),
                "ddseg/%s: the oracle read a SPLT part after all" % case)

    if src is not None:
        rc, out = run_full(macextract, parts[0], os.path.join(d, "_full"))
        fails.check(rc == 0, "ddseg/%s: joined archive did not extract: %s"
                    % (case, out.strip()))
        rc, out = run_full(macextract, whole, os.path.join(d, "_unsplit"))
        fails.check(rc == 0, "ddseg/%s: unsplit archive did not extract: %s"
                    % (case, out.strip()))
        fails.check(read_tree(os.path.join(d, "_full")) ==
                    read_tree(os.path.join(d, "_unsplit")),
                    "ddseg/%s: joined and unsplit reads disagree" % case)
    return d, whole, rsrc, parts, original


def ddseg_behaviours(macextract, case, d, whole, rsrc, parts, original,
                     workroot, fails):
    """What byte-exactness cannot see: the four ways a set can be wrong,
    and the two properties no other scheme here has."""
    n = len(parts)

    # --no-parts on a set of more than one must FAIL. A `SPLT` part
    # declares the part count, so a reader that quietly emitted the one
    # part it was handed would be discarding a fact it had.
    dest = os.path.join(d, "_alone")
    rc, out = ours_join(macextract, parts[0], dest, extra=("--no-parts",))
    if n > 1:
        fails.check(rc != 0, "ddseg/%s: --no-parts must fail on a %d-part set"
                    % (case, n))
    else:
        # A set of ONE is a whole file with a 94-byte hat: it extracts
        # with no volume source at all, through unc_ddseg_extract, which
        # hands the part to the joiner as a set of one (the Macintosh's
        # image has no joiner and its shell joins every part: its copy
        # of the function is not run there).
        fails.check(rc == 0, "ddseg/%s: --no-parts on a set of one failed: %s"
                    % (case, out.strip()))
        gotd, gotr = ddseg_joined(dest, parts[0])
        fails.check(gotd == original and gotr == rsrc,
                    "ddseg/%s: the lone-part path gave different bytes" % case)
        # And its stored CRC is held to: one flipped payload byte is a
        # checksum error alone as it is in a set (until 2026-12-25 the
        # lone part exited 0 with the wrong byte).
        body = open(parts[0], "rb").read()
        if len(body) > dsynth.HEAD + 4:
            with open(parts[0], "wb") as f:
                f.write(body[:dsynth.HEAD + 3] +
                        bytes([body[dsynth.HEAD + 3] ^ 0x01]) +
                        body[dsynth.HEAD + 4:])
            rc, out = ours_join(macextract, parts[0],
                                os.path.join(d, "_alone-flip"),
                                extra=("--no-parts",))
            fails.check(rc != 0 and "checksum" in out.lower(),
                        "ddseg/%s: --no-parts on a set of one with a wrong "
                        "payload byte: exit %d, %r" % (case, rc, out.strip()))
            with open(parts[0], "wb") as f:
                f.write(body)

    if n < 2:
        return

    # A part of a DIFFERENT set, sitting in the same directory, must be
    # ignored: parts are matched by the 26 identity bytes, never by name.
    other = os.path.join(d, os.path.basename(parts[1]) + ".other")
    pay = b"\xEE" * 200
    with open(other, "wb") as f:
        f.write(dsynth.part_header(0x1234567, 200, 0, 1, n, pay) + pay)
    dest = os.path.join(d, "_intruder")
    rc, out = ours_join(macextract, parts[0], dest)
    fails.check(rc == 0, "ddseg/%s: an intruder broke the set: %s"
                % (case, out.strip()))
    fails.check(ddseg_joined(dest, parts[0])[0] == original,
                "ddseg/%s: an intruder changed the join" % case)
    os.remove(other)

    # A missing part must fail, and say what is wrong with it.
    hidden = os.path.join(workroot, "ddseg-hidden-" + case)
    shutil.move(parts[1], hidden)
    rc, out = ours_join(macextract, parts[0], os.path.join(d, "_gap"))
    fails.check(rc != 0, "ddseg/%s: a missing part must fail" % case)
    fails.check("segment" in out.lower(),
                "ddseg/%s: missing part reported as %r" % (case, out.strip()))
    shutil.move(hidden, parts[1])

    # A part that declares more payload than it holds is truncated, and
    # must be refused rather than read to the end of the file.
    body = open(parts[1], "rb").read()
    pay = body[dsynth.HEAD:]
    lie = dsynth.part_header(0x0009BE6, len(original), len(rsrc), 1, n, pay,
                             paylen=len(pay) + 4096)
    with open(parts[1], "wb") as f:
        f.write(lie + pay)
    rc, out = ours_join(macextract, parts[0], os.path.join(d, "_short"))
    fails.check(rc != 0,
                "ddseg/%s: a part declaring more payload than it holds must "
                "fail" % case)
    with open(parts[1], "wb") as f:
        f.write(body)

    # The payload CRC every `SPLT` part carries: one flipped payload
    # byte must fail the join rather than produce a wrong file quietly.
    # Both halves are checked, because a reader that ignored the stored
    # CRC and one that ignored the payload would each pass one of them.
    for tag, what, mutate in (("pay", "payload", lambda b: b[:dsynth.HEAD + 3] +
                          bytes([b[dsynth.HEAD + 3] ^ 0x01]) +
                               b[dsynth.HEAD + 4:]),
                              ("crc", "stored CRC", lambda b: b[:48] +
                               bytes([b[48] ^ 0x80]) + b[49:])):
        body = open(parts[1], "rb").read()
        if len(body) <= dsynth.HEAD + 4:
            continue
        with open(parts[1], "wb") as f:
            f.write(mutate(body))
        rc, out = ours_join(macextract, parts[0],
                            os.path.join(d, "_crc-" + tag))
        fails.check(rc != 0, "ddseg/%s: a wrong %s must fail the join"
                    % (case, what))
        fails.check("checksum" in out.lower(),
                    "ddseg/%s: wrong %s reported as %r"
                    % (case, what, out.strip()))
        with open(parts[1], "wb") as f:
            f.write(body)

    # And the join still works afterwards, so the mutations above
    # are testing the mutation rather than the directory.
    rc, out = ours_join(macextract, parts[0], os.path.join(d, "_again"))
    fails.check(rc == 0 and
                ddseg_joined(os.path.join(d, "_again"), parts[0])[0] == original,
                "ddseg/%s: the set stopped joining after it was restored"
                % case)


# Sets DiskDoubler itself cut, published in
# `ssokolow/diskdoubler-test-files` and registered as fixtures by
# `tools/run_ddtf.py --register`. base fixture -> the AppleDouble
# sidecar holding the original's resource fork, or None where the
# original had none. What these grade that the generated sets cannot:
# the generator writes headers this project derived, so a set built
# from it grades the READER against our own reading of the layout.
# These were cut by DiskDoubler Pro 4.1.1 and DiskDoubler 3.7.7, and
# the file each one joins back into is published beside it.
DDSEG_SPECIMENS = {
    "ddtf-dd377ad.dd": None,
    "ddtf-ddpro411ad1.dd": "ddtf-ddpro411ad1.dd.ad",
    "ddtf-ddpro411ad1.sea": "ddtf-ddpro411ad1.sea.ad",
}


def ddseg_specimens(macextract, workroot, fails):
    """Join the real sets and compare with the file that was cut up."""
    ran = 0
    for base in sorted(DDSEG_SPECIMENS):
        whole = os.path.join(FIXDIR, base)
        parts = sorted(glob.glob(whole + ".[0-9]"))
        if not os.path.exists(whole) or not parts:
            continue
        side = DDSEG_SPECIMENS[base]
        rsrc = b""
        if side:
            sp = os.path.join(FIXDIR, side)
            if not os.path.exists(sp):
                continue
            rsrc = parse_appledouble(sp)[0]
        original = open(whole, "rb").read()
        d = os.path.join(workroot, "ddseg-real-" + base)
        os.makedirs(d)
        # From the first part and from the last, as for the generated
        # sets: the index is in the header, so either reaches the set.
        for which in sorted({0, len(parts) - 1}):
            dest = os.path.join(d, "_ours%d" % which)
            rc, out = ours_join(macextract, parts[which], dest)
            fails.check(rc == 0, "ddseg/%s: the real set failed from part "
                        "%d: %s" % (base, which + 1, out.strip()))
            gotd, gotr = ddseg_joined(dest, parts[which])
            fails.check(gotd == original,
                        "ddseg/%s: the join is not the published file "
                        "(from part %d)" % (base, which + 1))
            fails.check(gotr == rsrc,
                        "ddseg/%s: the joined resource fork is wrong (from "
                        "part %d): %d bytes vs %d"
                        % (base, which + 1, len(gotr), len(rsrc)))
        # And the archive inside it reads the same way whether it
        # arrived in one piece or in several.
        rc, out = run_full(macextract, parts[0], os.path.join(d, "_full"))
        fails.check(rc == 0, "ddseg/%s: the joined archive did not extract: "
                    "%s" % (base, out.strip()))
        rc, out = run_full(macextract, whole, os.path.join(d, "_unsplit"))
        fails.check(rc == 0, "ddseg/%s: the unsplit archive did not extract: "
                    "%s" % (base, out.strip()))
        # Unless the joined file is an APPLICATION: a chain of layers
        # stops there (DECISIONS.md 2026-10-16, *the installer that was a
        # layer*), so the full read is the join itself, while the unsplit
        # file, opened directly, is extracted.
        # The type is the split header's; the sidecar records none.
        lst = run([macextract, "l", parts[0]]).stdout.decode("mac_roman")
        typ = "APPL" if re.search(r"\sAPPL/", lst) else None
        want = os.path.join(d, "_ours0" if typ == "APPL" else "_unsplit")
        fails.check(read_tree(os.path.join(d, "_full")) == read_tree(want),
                    "ddseg/%s: joined and %s reads disagree"
                    % (base, "plain-join" if typ == "APPL" else "unsplit"))
        # The CRC DiskDoubler itself put in the header, checked against
        # DiskDoubler's own payload: one flipped byte in a COPY of the
        # last part must fail the join. The generated cases check the
        # same thing against a CRC this project computed.
        mut = os.path.join(d, "_mut")
        os.makedirs(mut)
        for p in parts:
            shutil.copy(p, mut)
        last = os.path.join(mut, os.path.basename(parts[-1]))
        body = open(last, "rb").read()
        with open(last, "wb") as f:
            f.write(body[:200] + bytes([body[200] ^ 0x01]) + body[201:])
        rc, out = ours_join(macextract, os.path.join(mut,
                            os.path.basename(parts[0])),
                            os.path.join(d, "_mutout"))
        fails.check(rc != 0, "ddseg/%s: a flipped payload byte in a real "
                    "part must fail the join" % base)
        fails.check("checksum" in out.lower(),
                    "ddseg/%s: a corrupt real part reported as %r"
                    % (base, out.strip()))

        ran += 1
        print("  specimen %s: %d parts cut by DiskDoubler — the published "
              "file, byte for byte%s, and the part CRC catches a flipped "
              "byte" % (base, len(parts), " (both forks)" if rsrc else ""))
    if not ran:
        print("run_segments: no real SPLT sets in fixtures/ "
              "(tools/run_ddtf.py --register)")
    return ran


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--macextract", default="build/dev/macextract")
    ap.add_argument("--case", action="append")
    ap.add_argument("--keep", action="store_true")
    a = ap.parse_args()

    macextract = os.path.abspath(a.macextract)
    CLI.append(macextract)
    if not os.path.exists(macextract):
        print("run_segments: no such binary: %s" % macextract)
        return 2
    if shutil.which("unar") is None:
        print("run_segments: unar not found; skipping (oracle unavailable)")
        return 0

    selected = a.case
    cases = [c for c in (selected or sorted(synth.CASES)) if c in synth.CASES]
    zipcases = [c for c in (selected or sorted(zsynth.CASES))
                if c in zsynth.CASES]
    if zipcases and not zsynth.available():
        print("run_segments: `zip` not found; skipping the spanned-zip cases")
        zipcases = []
    wrapcases = [c for c in (selected or sorted(WRAPPED_CASES))
                 if c in WRAPPED_CASES]
    cptcases = [c for c in (selected or sorted(CPT_CASES)) if c in CPT_CASES]
    realcases = [c for c in (selected or sorted(REAL_SITSEG))
                 if c in REAL_SITSEG]
    if realcases and not os.path.isdir(os.path.join(SPECIMENS, "sitseg-real")):
        print("run_segments: NO real StuffIt sets at %s; skipping them "
              "(TESTING.md, *Segmented archives*, says where they come from)"
              % os.path.join(SPECIMENS, "sitseg-real"))
        realcases = []
    splitcases = [c for c in (selected or sorted(ssynth.CASES))
                  if c in ssynth.CASES]
    ddsegcases = [c for c in (selected or sorted(dsynth.CASES))
                  if c in dsynth.CASES]
    if ddsegcases and not dsynth.available():
        print("run_segments: `zip` not found; skipping the zip4 SPLT case")
        ddsegcases = [c for c in ddsegcases if c != "zip4"]
    if splitcases and not ssynth.available():
        print("run_segments: `zip` not found; skipping the zip5 split case")
        splitcases = [c for c in splitcases if c != "zip5"]

    nspec = nddspec = 0
    fails = Failures()
    workroot = tempfile.mkdtemp(prefix="unc-seg-")
    try:
        results = {}
        for c in cases:
            r = case_run(macextract, c, workroot, fails)
            if r:
                results[c] = r

        # --- behaviours beyond byte-exactness ---------------------------
        if "basic3" in results:
            d, first, name, want = results["basic3"]

            # Opening a part other than the first still extracts the set:
            # the part number comes from the header, so discovery walks
            # back to part 1 on its own.
            third = os.path.join(d, "Test.sit.3")
            rc, out = ours_extract(macextract, third, os.path.join(d, "_from3"))
            fails.check(rc == 0, "basic3: opening part 3 failed: %s" % out.strip())
            fails.check(read_tree(os.path.join(d, "_from3")) == want,
                        "basic3: opening part 3 gave different bytes")

            # A missing part is an error, and names the format's problem
            # rather than dying as a generic I/O failure.
            hidden = os.path.join(workroot, "hidden-part2")
            shutil.move(os.path.join(d, "Test.sit.2"), hidden)
            rc, out = ours_extract(macextract, first, os.path.join(d, "_gap"))
            fails.check(rc != 0, "basic3: a missing part must fail")
            fails.check("segment" in out.lower(),
                        "basic3: missing part reported as %r" % out.strip())

            # --ask: the CLI stand-in for the Mac dialog. Same engine
            # callback, driven from stdin.
            r = subprocess.run([macextract, "x", "-nr", "--forks", "hidden",
                                "--ask", "-o", os.path.join(d, "_ask"), first],
                               input=(hidden + "\n").encode(),
                               stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT)
            fails.check(r.returncode == 0, "basic3: --ask failed: %s"
                        % r.stdout.decode("utf-8", "replace").strip())
            fails.check(read_tree(os.path.join(d, "_ask")) == want,
                        "basic3: --ask produced different bytes")

            # A wrong file offered to --ask is refused by fingerprint,
            # not accepted because it is next in line.
            solo = os.path.join(workroot, "single", "Solo.sit.1")
            if os.path.exists(solo):
                r = crashguard(subprocess.run(
                    [macextract, "x", "-nr", "--ask", "-o",
                     os.path.join(d, "_askbad"), first],
                    input=(solo + "\n\n").encode(), stdout=subprocess.PIPE,
                    stderr=subprocess.STDOUT))
                out = r.stdout.decode("utf-8", "replace")
                fails.check(r.returncode != 0,
                            "basic3: --ask accepted a foreign file")
                fails.check("not part of" in out,
                            "basic3: foreign file rejected as %r" % out.strip())
            shutil.move(hidden, os.path.join(d, "Test.sit.2"))

            # --part, and how many times the joiner moved between parts.
            r = run([macextract, "x", "-nr", "--forks", "hidden", "--stats",
                     "-o", os.path.join(d, "_stats"), first])
            out = r.stdout.decode("utf-8", "replace")
            line = [l for l in out.splitlines() if l.startswith("segments:")]
            fails.check(bool(line), "basic3: --stats printed no segment line")
            if line:
                print("  " + line[0])
                fails.check("0 of them backward" in line[0],
                            "basic3: the join seeks backwards: %s" % line[0])

            # The running CRC every part stores at 98: one flipped payload
            # byte in part 2, then one flipped byte of the CRC part 2
            # stores, must each fail the join as a checksum mismatch — as
            # part 2 ends, before part 3 is opened — and never produce a
            # wrong file quietly. Both halves, as for `SPLT` below: a
            # reader that ignored the stored CRC and one that ignored the
            # payload would each pass one of them.
            second = os.path.join(d, "Test.sit.2")
            body = open(second, "rb").read()
            for tag, what, mutate in (
                    ("pay", "payload byte", lambda b: b[:synth.HEAD + 3] +
                     bytes([b[synth.HEAD + 3] ^ 0x01]) + b[synth.HEAD + 4:]),
                    ("crc", "stored CRC", lambda b: b[:99] +
                     bytes([b[99] ^ 0x80]) + b[100:])):
                with open(second, "wb") as f:
                    f.write(mutate(body))
                rc, out = ours_extract(macextract, first,
                                       os.path.join(d, "_crc-" + tag),
                                       extra=["--stats"])
                fails.check(rc != 0, "basic3: a wrong %s must fail the join"
                            % what)
                fails.check("checksum" in out.lower(),
                            "basic3: wrong %s reported as %r"
                            % (what, out.strip()))
                fails.check("2 part opens" in out,
                            "basic3: wrong %s was not caught as part 2 "
                            "ended: %r" % (what, out.strip()))
            # The header's own CRC-16/ARC at 94, over bytes 0..93, which
            # the probe requires since the evening of 2026-10-24: part 2
            # with one bit of it flipped, then with one byte it covers
            # that nothing else reads flipped (40, the name buffer past
            # the name), is not a part of the set, so the join stops at
            # part 1 with a missing segment and never opens it. The
            # binary before the check joined both, exit 0, three opens
            # (DECISIONS.md, *the check the header carries*). And part 1
            # with the same bit flipped sniffs as nothing.
            for tag, what, off in (("hcrc", "header CRC", 95),
                                   ("hpad", "name-buffer byte", 40)):
                with open(second, "wb") as f:
                    f.write(body[:off] + bytes([body[off] ^ 0x01]) +
                            body[off + 1:])
                rc, out = ours_extract(macextract, first,
                                       os.path.join(d, "_" + tag),
                                       extra=["--stats"])
                fails.check(rc != 0, "basic3: part 2 with a wrong %s was "
                            "accepted as a part" % what)
                fails.check("missing" in out.lower(),
                            "basic3: part 2 with a wrong %s reported as %r"
                            % (what, out.strip()))
                fails.check("1 part opens" in out,
                            "basic3: part 2 with a wrong %s was opened: %r"
                            % (what, out.strip()))
            with open(second, "wb") as f:
                f.write(body)
            # Part 1 ends past the resource fork (9,000 of its 11,000
            # payload bytes), so its stored resource sum at 96 is the
            # one the fork's last byte is judged by, mid-part: one bit
            # flipped in the fork's bytes, at file offset 200, must fail
            # as that byte goes past, with part 1 the only one opened.
            # The binary before this check reset the sum there without
            # looking: exit 0, a wrong .rsrc. The sums are the rule four
            # real sets with a resource fork follow, on all seven of
            # their parts (the comment in seg_read).
            head1 = open(first, "rb").read()
            with open(first, "wb") as f:
                f.write(head1[:200] + bytes([head1[200] ^ 0x01]) +
                        head1[201:])
            rc, out = ours_extract(macextract, first,
                                   os.path.join(d, "_rsrcmid"),
                                   extra=["--stats"])
            fails.check(rc != 0, "basic3: a flipped resource byte in the "
                        "part the fork ends in was joined")
            fails.check("checksum" in out.lower(),
                        "basic3: a flipped resource byte in part 1 "
                        "reported as %r" % out.strip())
            fails.check("1 part opens" in out,
                        "basic3: a flipped resource byte in part 1 was not "
                        "caught within part 1: %r" % out.strip())
            with open(first, "wb") as f:
                f.write(head1)
            with open(first, "wb") as f:
                f.write(head1[:95] + bytes([head1[95] ^ 0x01]) + head1[96:])
            r = run([macextract, "sniff", first])
            fails.check(r.stdout.decode("utf-8", "replace").strip()
                        == "unknown",
                        "basic3: part 1 with a wrong header CRC sniffed as %r"
                        % r.stdout.decode("utf-8", "replace").strip())
            with open(first, "wb") as f:
                f.write(head1)
            rc, out = ours_extract(macextract, first, os.path.join(d, "_again"))
            fails.check(rc == 0 and
                        read_tree(os.path.join(d, "_again")) == want,
                        "basic3: the set stopped joining after it was restored")

        if "single" in results:
            d, first, name, want = results["single"]
            # One part is a whole set: no volume source needed, so even
            # --no-parts extracts it.
            rc, out = ours_extract(macextract, first, os.path.join(d, "_np"),
                                   extra=["--no-parts"])
            fails.check(rc == 0, "single: --no-parts failed: %s" % out.strip())
            fails.check(read_tree(os.path.join(d, "_np")) == want,
                        "single: --no-parts gave different bytes")

        if "basic3" in results:
            d, first, _n, _w = results["basic3"]
            # ...while a multi-part set under --no-parts must refuse
            # rather than extract a truncated file.
            rc, out = ours_extract(macextract, first, os.path.join(d, "_np"),
                                   extra=["--no-parts"])
            fails.check(rc != 0, "basic3: --no-parts must not extract")
            fails.check("segment" in out.lower(),
                        "basic3: --no-parts reported %r" % out.strip())

        if "misnamed" in results:
            d, first, name, want = results["misnamed"]
            # The intruder shares the set's name and differs in the
            # fingerprint; picking it up would corrupt the output.
            fails.check(read_tree(os.path.join(d, "_ours")) == want,
                        "misnamed: a name-alike part was used")

        if "many12" in results:
            d, first, _n, _w = results["many12"]
            r = run([macextract, "x", "-nr", "--stats", "-o",
                     os.path.join(d, "_stats"), first])
            out = r.stdout.decode("utf-8", "replace")
            line = [l for l in out.splitlines() if l.startswith("segments:")]
            if line:
                print("  many12: " + line[0])
                fails.check("12 part opens" in line[0],
                            "many12: unexpected part opens: %s" % line[0])

        # --- spanned zip ------------------------------------------------
        for c in zipcases:
            r = zip_case_run(macextract, c, workroot, fails)
            if r:
                d, _src, parts, whole, want = r
                zip_behaviours(macextract, c, d, parts, whole, want,
                               workroot, fails)

        # --- StuffIt segments StuffIt wrote ------------------------------
        nreal = 0
        for c in realcases:
            nreal += 1 if real_sitseg_run(macextract, c, workroot, fails) else 0
        if realcases:
            print("  real StuffIt sets: %d of %d joined to what was cut"
                  % (nreal, len(realcases)))

        # --- Compact Pro segments ---------------------------------------
        for c in cptcases:
            r = cpt_case_run(macextract, c, workroot, fails)
            if r:
                d, setdir, parts, want = r
                cpt_behaviours(macextract, c, d, setdir, parts, want,
                               workroot, fails)
        nspec = cpt_specimens(macextract, workroot, fails)

        # --- parts inside envelopes -------------------------------------
        for c in wrapcases:
            r = wrapped_case_run(macextract, c, workroot, fails)
            if r:
                d, plain, wrapped, first, want = r
                wrapped_behaviours(macextract, c, d, plain, wrapped, first,
                                   want, fails)

        # --- plain NAME.001 splits --------------------------------------
        for c in splitcases:
            r = split_case_run(macextract, c, workroot, fails)
            if r:
                d, kind, whole, parts, original = r
                split_behaviours(macextract, c, d, kind, whole, parts,
                                 original, workroot, fails)
        if splitcases and not selected:
            split_ask_cases(macextract, workroot, fails)
            split_alone_cases(macextract, workroot, fails)
            split_huge_cases(macextract, workroot, fails)
            split_part_cases(macextract, workroot, fails)

        # --- DiskDoubler `SPLT` sets ------------------------------------
        for c in ddsegcases:
            r = ddseg_case_run(macextract, c, workroot, fails)
            if r:
                d, whole, rsrc, parts, original = r
                ddseg_behaviours(macextract, c, d, whole, rsrc, parts,
                                 original, workroot, fails)
        nddspec = ddseg_specimens(macextract, workroot, fails)
    finally:
        if a.keep:
            print("kept: %s" % workroot)
        else:
            shutil.rmtree(workroot, ignore_errors=True)

    for f in fails:
        print("FAIL " + f)
    print("segments: %d StuffIt + %d spanned-zip + %d split + %d wrapped + "
          "%d Compact Pro + %d DiskDoubler SPLT cases, %d real sets, "
          "%d failures"
          % (len(cases), len(zipcases), len(splitcases), len(wrapcases),
             len(cptcases), len(ddsegcases), nspec + nddspec, len(fails)))
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
