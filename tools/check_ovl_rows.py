#!/usr/bin/env python3
"""Check that every format and scheme the Macintosh build dispatches has a row.

On the Macintosh build with images every reader is found by UncCtx.fmt
(DECISIONS.md 2026-11-11, *the release decided in the bundle*, and
2026-11-12, *the format table that became three bitmaps*): mac/ovl_shim.c's
gRun names the image and entry point, unc_run_file sends one format to
resident readers instead, and unc_segment_match asks the image gRun names
for a scheme flagged RUN_MATCH. A format with no row reads zero: the
ciphers' image at entry 0, its self-test, which returns 0x4F4B — an error
the shell reports with no name, on the Macintosh only. Nothing on Linux
calls any of it, so no host suite would notice.

What it reads: src/unc_formats.h, through tools/unc_formats.py, and
mac/ovl_shim.c's unc_run_file.

  * every FILE or ENVELOPE format is sent to unc_run_file by
    unc_extract_as, and needs a run row or one of unc_run_file's
    comparisons; one with a run row needs its extractor among the
    DECODER aliases, which is what reaches ovl_run;
  * every JOIN_READ scheme is sent to unc_run by unc_extract_segments with
    fmt = the scheme, and needs a run row, and its reader among the
    aliases;
  * every image a run row names has an id that fits the row's 5-bit image
    field (mac/ovl_shim.c, RUN: `(id - OVL_ID_CRYPT) << 8`, and the
    flags start at bit 13): an id of 160 or more shifts out of it and
    the row names another image or loads none, on the Macintosh only
    (5f599883 moved the old ids of tar and the zip methods for it, after
    tar at 162 failed every tar with -3);
  * every alias is some format's or scheme's: one left behind by a
    removal is a name nothing dispatches;
  * a SEGID with a match whose set the release reduces to a keep row keeps
    no sniffer, so its run row needs RUN_MATCH and must name an image that
    compiles the match (tools/overlay/images.py) and answers
    OVL_SEG_MATCH.

WHAT IT CANNOT SEE: whether a row names the RIGHT entry point (the
emulator tiers and tests/run_overlay_host.sh do); a decoder called by name
from inside the engine with some other fmt (there is none: a direct call
to a DECODER() alias is grepped for below); and a list written in a shape
tools/unc_formats.py does not parse — which fails there rather than
passing.

--selftest removes each run row, each RUN_MATCH flag, each alias and each
of unc_run_file's comparisons in turn, and moves each image a run row names
to the first id past the image field, and requires every one to fail.
Costs no shipped byte: nothing here is compiled.
"""

import pathlib
import functools
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SHIM = ROOT / "mac" / "ovl_shim.c"
HEADER = ROOT / "src" / "unc_formats.h"
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "overlay"))
import images  # noqa: E402
import unc_formats  # noqa: E402
import unc_images  # noqa: E402

IMAGES = ROOT / "src" / "unc_images.h"


@functools.lru_cache(maxsize=None)
def strip_comments(s):
    return re.sub(r"/\*.*?\*/", " ", s, flags=re.S)


# The engine's sources are the same for every row --selftest changes, so
# each is searched once a run (192 s of a ci.sh run went on searching them
# again: DECISIONS.md 2026-12-26, *the checks that were run twice*).
@functools.lru_cache(maxsize=None)
def sources():
    return [(p, strip_comments(p.read_text()))
            for p in sorted((ROOT / "src").glob("*.c"))]


@functools.lru_cache(maxsize=None)
def called_by_name(fn):
    """The files that call `fn` other than by defining it, one per call."""
    out = []
    for p, body in sources():
        for m in re.finditer(r"\b%s\s*\(" % fn, body):
            line = body[body.rfind("\n", 0, m.start()) + 1:
                        body.find("\n", m.start())]
            if not re.match(r"\s*int\s+%s\s*\(" % fn, line):
                out.append(p)
    return out


def block(text, opener, where, closer="};"):
    i = text.find(opener)
    if i < 0:
        raise SystemExit("check_ovl_rows: %s has no %r — this check has "
                         "stopped checking" % (where, opener))
    j = text.index(closer, i + len(opener))
    return text[i + len(opener):j]


# The image field of a run row: the id's offset from OVL_ID_CRYPT, in the
# seven bits under the flags (mac/ovl_shim.c, RUN; the `& 0x7f` of its
# readers; five until 2026-12-22, when MAR, the LZ4 frame, Apple Backup and
# the Tome needed ids past 159, and six until 2027-01-01, when shell
# archives' was 197).
RUN_ID_BITS = 7


def image_ids(img_text):
    """OVL_ID_* -> number, from src/unc_images.h (overlay.h's enum is made
    from the same rows)."""
    return {"OVL_ID_" + n: i for n, i in unc_images.images(img_text).items()}


# The images two method groups may both name. A plan asks one group, its
# format's (mac/release_plan.inc.c, meth_images), so a shared image is kept
# once; one shared by mistake is still refused.
# ShrinkIt's, zip 9 and 12, and a shell archive's gzip and bzip2
SHARED_METHODS = {"NUFXZ": {"NUFXZ", "ZIPOLD", "SHARPACK"}}


def table_problems(img_text, fmts):
    """src/unc_images.h itself (tools/overlay/images.py: its roles, files and
    calls), and against the format rows: every group and image a row names
    listed, and a keep word's four bits for the group number."""
    out = ["src/unc_images.h: " + e
           for e in images.problems(ROOT, img_text)]
    try:
        imgs = unc_images.images(img_text)
        groups = unc_images.groups(img_text)
        methods = unc_images.methods(img_text)
    except SystemExit as e:
        return ["src/unc_images.h: %s" % e]
    if len(set(imgs.values())) != len(imgs):
        out.append("src/unc_images.h: two images share an id")
    names = [g for g, _ in groups]
    if len(names) != len(set(names)) or len(names) > 15:
        out.append("src/unc_images.h: %d method groups, which a keep word's "
                   "four bits number from 1 to 15 once each" % len(names))
    seen = {}
    for g, i, m in methods:
        if g not in names:
            out.append("src/unc_images.h: a method row names group %s, "
                       "which is not listed" % g)
        if i not in imgs:
            out.append("src/unc_images.h: a method row names image %s, "
                       "which is not listed" % i)
        if m <= 0 or m >= 1 << 31:
            out.append("src/unc_images.h: %s/%s has mask %#x" % (g, i, m))
        had = seen.setdefault(i, set())
        if g in had or (had and not had | {g} <= SHARED_METHODS.get(i, set())):
            out.append("src/unc_images.h: image %s is a method of two "
                       "groups" % i)
        had.add(g)
    for f in fmts:
        if f.group is not None and f.group not in names:
            out.append("src/unc_formats.h: %s keeps group %s, which "
                       "src/unc_images.h does not list" % (f.id, f.group))
    for g in names:
        if not any(f.group == g for f in fmts):
            out.append("src/unc_images.h: group %s is kept by no format" % g)
    return out


def problems(shim_text, hdr_text, img_text=None):
    shim = strip_comments(shim_text)
    out = []
    if img_text is None:
        img_text = IMAGES.read_text()
    out += table_problems(img_text, unc_formats.formats(hdr_text))
    ids_of = image_ids(img_text)
    base = ids_of.get("OVL_ID_CRYPT")
    if base is None or len(ids_of) < 20:
        out.append("src/unc_images.h: parsed %d image ids and no "
                   "OVL_ID_CRYPT — this check has stopped checking"
                   % len(ids_of))
    fmts = unc_formats.formats(hdr_text)
    aliases = set(unc_formats.decoders(hdr_text))
    ids = unc_formats.segids(hdr_text)
    grun = {f.id: f.run for f in fmts if f.run}
    keep = {f.id for f in fmts if f.keep is not None}
    here = set(re.findall(r"c->fmt\s*==\s*(UNC_FORMAT_\w+)",
                          block(shim, "int unc_run_file(UncCtx *c)",
                                "mac/ovl_shim.c", "\n}")))
    if "UNC_FORMATS(GRUN_ROW)" not in shim or \
            "UNC_DECODERS(DECODER)" not in shim:
        out.append("mac/ovl_shim.c no longer expands gRun and the aliases "
                   "from src/unc_formats.h — this check has stopped "
                   "checking")
    if len(here) < 1:
        out.append("parsed %d resident readers in unc_run_file — this check "
                   "has stopped checking" % len(here))

    # The run rows' images. A row with a run column of its own, a set's too
    # (the same table), is read here once per format.
    if base is not None:
        for f in fmts:
            if not f.run:
                continue
            n = ids_of.get(f.run[0])
            if n is None:
                out.append("src/unc_formats.h: %s's run row names %s, which "
                           "src/unc_images.h does not list"
                           % (f.id, f.run[0]))
            elif not 0 <= n - base < (1 << RUN_ID_BITS):
                out.append("src/unc_formats.h: %s's run row names %s = %d, "
                           "an offset of %d from OVL_ID_CRYPT that does not "
                           "fit the row's %d-bit image field (0 to %d)"
                           % (f.id, f.run[0], n, n - base, RUN_ID_BITS,
                              (1 << RUN_ID_BITS) - 1))

    # The readers of the field name the same width: a mask narrower than
    # the table's ids reads an image that is not the one the row names, and
    # nothing else says so (5f599883 swapped ids to stay inside it).
    masks = re.findall(r"\(how\s*>>\s*8\)\s*&\s*(0x[0-9a-fA-F]+)", shim)
    if len(masks) < 2:
        out.append("mac/ovl_shim.c: parsed %d readers of a run row's image "
                   "field — this check has stopped checking" % len(masks))
    for m in masks:
        if int(m, 16) != (1 << RUN_ID_BITS) - 1:
            out.append("mac/ovl_shim.c: a reader of a run row's image field "
                       "masks it with %s, not %#x (RUN_ID_BITS = %d)"
                       % (m, (1 << RUN_ID_BITS) - 1, RUN_ID_BITS))

    used = set()
    for f in fmts:
        if f.kind == "PART":
            continue
        if f.id in here:
            continue
        if f.run is None:
            out.append("src/unc_formats.h: %s (%s) is sent to unc_run_file, "
                       "and has no run row and no resident reader in "
                       "mac/ovl_shim.c" % (f.id, f.extract))
        elif f.extract not in aliases:
            out.append("src/unc_formats.h: %s's extractor %s reaches no "
                       "image: it is not a DECODER" % (f.id, f.extract))
        used.add(f.extract)
    for f in fmts:
        if not f.join or f.join[0] != "READ":
            continue
        if f.run is None:
            out.append("src/unc_formats.h: the set %s (%s) is sent to "
                       "unc_run, and has no run row" % (f.id, f.join[2]))
        if f.join[2] not in aliases:
            out.append("src/unc_formats.h: the set %s's reader %s reaches "
                       "no image: it is not a DECODER" % (f.id, f.join[2]))
        used.add(f.join[2])
    for fn in sorted(aliases - used):
        out.append("src/unc_formats.h: DECODER(%s) is no format's extractor "
                   "nor any set's reader" % fn)

    # Where each match is defined, and which images compile that file.
    defined = {}
    for p, body in sources():
        for m in re.finditer(r"^int\s+(unc_\w+_match)\s*\(",
                             body, flags=re.M):
            defined[m.group(1)] = "src/" + p.name
    img_srcs = dict(images.images())
    for scheme, _describe, match in ids:
        if match is None or scheme not in keep:
            continue
        row = grun.get(scheme)
        if row is None or "RUN_MATCH" not in row[2]:
            out.append("%s's set keeps its keep row and not the sniffer, "
                       "and its run row has no RUN_MATCH: its parts would be "
                       "matched in an image the release gave back" % scheme)
            continue
        src = defined.get(match)
        img = row[0]
        if src is None or src not in img_srcs.get(img, ()):
            out.append("%s's run row names %s for its match, which does "
                       "not compile %s (%s)" % (scheme, img, match, src))
            continue
        top = [s for s in img_srcs[img] if s.startswith("tools/overlay/")]
        if not any("OVL_SEG_MATCH" in (ROOT / s).read_text() for s in top):
            out.append("%s's run row names %s for its match, whose "
                       "dispatch has no OVL_SEG_MATCH" % (scheme, img))

    # The two tables are the only places fmt is set before a decoder runs;
    # a decoder called by name elsewhere in the engine would bypass them.
    for fn in sorted(aliases):
        for p in called_by_name(fn):
            out.append("%s calls %s by name: its fmt is not one "
                       "this check reads" % (p.relative_to(ROOT), fn))
    return out


def main():
    shim, hdr = SHIM.read_text(), HEADER.read_text()
    errs = problems(shim, hdr)
    for e in errs:
        print("check_ovl_rows: " + e)
    if errs:
        return 1
    if "--selftest" in sys.argv[1:]:
        hcuts = [(m.group(0), "NORUN") for m in
                 re.finditer(r"\bRUN\(OVL_ID_\w+,[^)]*\)", hdr)]
        flags = [(m.group(0), m.group(0).replace(" | RUN_MATCH", "")
                  .replace("RUN_MATCH", "0")) for m in
                 re.finditer(r"\bRUN\(OVL_ID_\w+,[^)]*RUN_MATCH[^)]*\)",
                             hdr)]
        decs = [(m.group(0), "") for m in
                re.finditer(r"DECODER\(\w+\)", hdr)
                if not m.group(0).startswith("DECODER(fn")]
        here = re.findall(r"^\s*if \(c->fmt == UNC_FORMAT_\w+\).*\n", shim,
                          flags=re.M)
        if len(hcuts) < 25 or len(flags) < 2 or len(decs) < 20 or \
                len(here) < 1:
            print("check_ovl_rows: selftest found %d run rows, %d RUN_MATCH "
                  "flags, %d aliases, %d resident readers"
                  % (len(hcuts), len(flags), len(decs), len(here)))
            return 1
        for old, new in hcuts + flags + decs:
            if not problems(shim, hdr.replace(old, new, 1)):
                print("check_ovl_rows: SELFTEST FAILED — %r -> %r was not "
                      "caught" % (old.strip(), new.strip()))
                return 1
        # Each image a run row names, given an id past the field in turn.
        table = IMAGES.read_text()
        ids = image_ids(table)
        named = sorted({m.group(1) for m in
                        re.finditer(r"\bRUN\((OVL_ID_\w+),", hdr)})
        for name in named:
            to = ids["OVL_ID_CRYPT"] + (1 << RUN_ID_BITS)
            moved = re.sub(r"(\bIMAGE\(%s, )\d+\b" % name[len("OVL_ID_"):],
                           lambda m: m.group(1) + str(to), table, count=1)
            if moved == table or not problems(shim, hdr, moved):
                print("check_ovl_rows: SELFTEST FAILED — %s at id %d was "
                      "not caught" % (name, to))
                return 1
        # The image table: each id changed, each group renamed in its
        # method rows, each method row's image renamed.
        # each image given the id of its neighbour
        img = table
        rows = list(re.finditer(r"\bIMAGE\((\w+), (\d+), ", img))
        cuts = [(m.group(0), "IMAGE(%s, %s, " % (
                    m.group(1), rows[k - 1 if k else 1].group(2)))
                for k, m in enumerate(rows)]
        cuts += [(m.group(0), m.group(0).replace(m.group(1), "NOSUCH", 1))
                 for m in re.finditer(r"\bMETHOD\(([A-Z]\w+), [A-Z]\w+, 0x\w+\)",
                                      img)]
        # The shared images each image calls (UNC_IMAGE_USES): each row
        # taken out, each name taken out of its row, and each row given a
        # shared image its image and what that uses do not call.
        shared = unc_images.shared()
        uses = unc_images.uses(img)
        for m in re.finditer(r"^    USES\((\w+), ([^\n]*?)\)(?: \\)?\n"
                             r"(?:(?!    USES)[ \t]+[^\n]*\n)*", img, re.M):
            row, names = m.group(1), uses[m.group(1)]
            whole = m.group(0)
            cuts.append((whole, ""))
            for n in names:
                gone = re.sub(r"UNC_SHARED\(%s\)(?: \| ?\\?\s*)?" % n, "",
                              whole, count=1)
                if gone == whole:
                    gone = re.sub(r"(?: \| ?\\?\s*)?UNC_SHARED\(%s\)" % n,
                                  "", whole, count=1)
                if len(names) > 1:
                    cuts.append((whole, gone))
            closed = set(names)
            for n in names:
                closed |= set(uses.get(n, []))
            extra = [s for s in shared if s not in closed]
            if extra:
                cuts.append((whole, whole.replace(
                    "USES(%s, " % row,
                    "USES(%s, UNC_SHARED(%s) | " % (row, extra[0]), 1)))
        if len(cuts) < 40:
            print("check_ovl_rows: selftest found %d image rows" % len(cuts))
            return 1
        for old, new in cuts:
            if not problems(shim, hdr, img.replace(old, new, 1)):
                print("check_ovl_rows: SELFTEST FAILED — %r -> %r was not "
                      "caught" % (old, new))
                return 1
        for old in here:
            if not problems(shim.replace(old, "", 1), hdr):
                print("check_ovl_rows: SELFTEST FAILED — removing %r was not "
                      "caught" % old.strip())
                return 1
        print("check_ovl_rows: selftest — each of %d run rows, %d RUN_MATCH "
              "flags, %d aliases and %d resident readers removed, each "
              "caught; each of %d images a run row names, moved past the "
              "seven-bit field, caught; each of %d image-table, method and "
              "uses rows changed, caught"
              % (len(hcuts), len(flags), len(decs), len(here), len(named),
                 len(cuts)))
    print("check_ovl_rows: every format and set sent to ovl_run has a run "
          "row and an alias, every alias a format, and every set matched "
          "outside the sniffer its RUN_MATCH, every image a run row names an "
          "id inside its seven-bit field")
    return 0


if __name__ == "__main__":
    sys.exit(main())
