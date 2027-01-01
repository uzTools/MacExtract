#!/usr/bin/env python3
"""run_tiers.py — predict a Macintosh tier's memory refusals on Linux.

Every "N/71" in FORMATS.md's small-machine tables costs an emulator run:
one boot per fixture, minutes of host clock, an X server and a ROM. What
decides those numbers is not the Macintosh — it is the engine's
allocation profile against a budget, and the CLI's `--budget` applies
exactly the same rule the Mac shell's allocator does (a running total
against a cap, refused per entry).

`run_budget.py` beside this one is the other half: it sweeps the whole
CORPUS at one cap and reports per format. This file sweeps the Mac
SAMPLE at the tiers' own budgets and asserts the tallies.

One budget per tier PER FORMAT: the decoders and the sniffer are images read
as one bundle at launch, and everything the sniffed format cannot want is
released before the engine takes its budget (FORMATS.md, *Overlays*). Swept
in seconds:

    tools/run_tiers.py --check                # every tier, asserted by name
    tools/run_tiers.py --tier sys3-512K       # one tier, with the shortfalls
    tools/run_tiers.py --budget 129244 --list tools/vmac/sample.txt
    tools/run_tiers.py --tier floor-1M --macextract build/rel/macextract
    tools/run_tiers.py --check-code      # CODE and A5 against build/mac

`--budget` is one flat cap for every fixture, whatever its format.

How a budget per format is made
-------------------------------
Everything below is derived rather than restated: the keep set comes out
of `mac/release_plan.inc.c`'s own table, the format names out of the
engine's table, the image sizes out of the build. A second copy of any
of them would grade something other than what the Macintosh runs.

    budget(tier, format) = what the machine has - the application's CODE + A5
                           - the images the release keeps

A kept image is part of one locked block on the heap, and an envelope that
names nothing keeps the whole bundle instead. Each layer of a `.sit.hqx` gets
its OWN budget on the Macintosh, because the shell re-takes one per envelope
layer, so this sweeps a fixture layer by layer and a fixture passes only if
every layer does. Why it is built this way: DECISIONS.md 2026-09-26, *a budget
per format, and one per layer*.

Until 2026-12-29 a second lane swept the budgets of a build with every
decoder resident, which is gone (DECISIONS.md 2026-12-29, *the all-in-memory
build removed*).

What it CANNOT see, and why the emulator stays
----------------------------------------------
- **The budget itself, which is the one that has actually bitten.** It
  is `FreeMem() - 20,480` measured on the machine (FORMATS.md,
  *Budget*), so every constant here goes stale the moment the
  application's size does. `--check-code` notices that; it cannot notice a new
  System, emulator or ROM. All three were 16,888 B stale on 2026-10-09. All three were also
  stale on 2026-09-22 — two by 21,666 B — and the one-fixture
  System 6.0.8 / 512 KB disagreement that had been filed under
  fragmentation below was this, entirely.
- **Nothing about encryption it does not ask.** The shell drops the
  ciphers for the formats its release condition names when
  `unc_archive_encrypted` says NO; since 2026-11-03 this lane reads that
  condition out of `mac/release_plan.inc.c` and asks the same function
  through `tools/encinfo_probe.c`, layer by layer. Until then it kept the
  ciphers for Compact Pro and zip always and granted 10,252 B less than the
  machine (DECISIONS.md 2026-11-03, *the ciphers a header can refuse*).
- **Fragmentation.** The budget is one number; the Memory Manager also
  has to find ONE piece that big. The Mac shell reports that case
  separately (`gShortPiece`, "Memory is too broken up"), and nothing
  here models it. **No disagreement currently rests on it** — the one
  that did was the stale budget above — so this is a limit of the model
  with nothing yet standing on it.
- **Struct sizes.** A 68000 build packs differently: `derived-a2basic`
  peaks at 37,356 B before its block here and 37,372 B there. Tens of
  bytes, not thousands — but a fixture that misses by 20 bytes is not
  decided by this file.
- **The probe's own weight.** The machine's figures were read off a
  `-D UNC_AT_BUDGET` build, and that switch costs ~400 B of `CODE` + A5
  (measured 2026-09-27) that the sweeps run WITHOUT, so every prediction is
  about that much pessimistic; it is not corrected arithmetically, because
  that is how the floor budget was once made worse.
- **Anything that is not memory.** Names, CRCs, the File Manager, the
  interface. Those are `tools/vmac/run.py`'s.
- **What the shortfall means.** It is a floor: the first refused
  request's, not the entry's demand (which is why both front ends say
  "at least"). `synth-dd-m5.dd` at the 512 KB budget reports 928 B and
  wants 203,680.
"""
import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import budgets  # noqa: E402
import cliexit  # noqa: E402
import unc_formats  # noqa: E402
import unc_images  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)

# The figures below are tools/budgets.txt's (tools/budgets.py), with every
# other size this tree asserts about its builds: tools/retake_budgets.py
# rewrites the ones a build measures, and the machine's are re-taken on the
# emulator. Their history is that file's git log and DECISIONS.md; it was
# kept here, a paragraph a change, until 2026-11-13.

# What the MACHINE has for the application and the engine together: each
# tier's budget, `FreeMem() - 20,480`, measured 2026-11-11 with every decoder
# resident, plus that build's own CODE and A5 (FORMATS.md, *Budget*, *512 KB
# machines*). A change to the application cannot move these sums; only a
# re-take on the machine does, with any build whose keep set is known:
# budget + CODE + A5 + held(keep) - OVL_RESIDUE, from an autotest build
# (which takes no report block).
TIERS_MACHINE = {
    "sys3-512K": budgets.get("TIERS_MACHINE_SYS3_512K"),
    "sys6-512K": budgets.get("TIERS_MACHINE_SYS6_512K"),
    "floor-1M":  budgets.get("TIERS_MACHINE_FLOOR_1M"),
}

# The application's CODE + A5, which --check-code (in ci.sh) holds to the
# build. **What this cannot see: the autotest harness**, whose growth lowers
# what a sweep is granted and is not in build/mac.
RESIDENT = budgets.get("UNC_MAC_CODE") + budgets.get("UNC_MAC_A5")

# The report's first block, taken before the budget (mac/macextract_mac.c,
# kRepFirst, RepReset) by the interactive application and by no autotest
# build, which is what TIERS_MACHINE was read with: a handle, so its 8 B of
# header too. Read from the source, so the two cannot drift (2026-12-13,
# *the report the heap holds*).
REPORT_FIRST = int(re.search(
    r"#define kRepFirst\s+(\d+)",
    open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..",
                      "mac", "macextract_mac.c")).read()).group(1)) + 8

SHORT = re.compile(r"at least (\d+) bytes more memory")

# A relocatable block costs 8 bytes of header (Inside Macintosh: Memory).
# Since 2026-11-11 what a release keeps is ONE block, the bundle's own, cut
# down to a directory of 4 B and 12 B an image, then the images, each
# aligned to 4 as tools/overlay/mkbundle.py aligns them (mac/ovl_load_eager.c,
# ovl_pack); until then each kept image was a handle of its own.
OVL_HANDLE = 8
OVL_DIR_HEAD = 4
OVL_DIR_ENTRY = 12

# The constant the machine-measured granted budgets leave over the arithmetic
# above: the budget probe of this build and of one with every decoder
# resident, booted back to back on all three tiers, the measured budget less
# the machine's sum, CODE and A5, the images kept and their headers, the most
# pessimistic of the three. Part of
# it is attributed — the probe build is not the shipped build, and `-D
# UNC_AT_BUDGET` costs the two configurations different amounts — and the
# rest is reproducible (DECISIONS.md 2026-09-27, *the residue that was two
# numbers*; 2026-11-11, *the glue the shell expands*). Re-taken on the
# machine, never from a build.
OVL_RESIDUE = budgets.get("OVL_RESIDUE")

# What the engine would be granted on each tier with no image kept; a
# format's budget is this less held() of the images its release keeps.
def _base(tier):
    return TIERS_MACHINE[tier] - RESIDENT - REPORT_FIRST + OVL_RESIDUE


TIERS = {
    "sys3-512K": (_base("sys3-512K"), "System 3.0, Macintosh 512Ke"),
    "sys6-512K": (_base("sys6-512K"), "System 6.0.8, Macintosh 512Ke"),
    "floor-1M":  (_base("floor-1M"),
                  "System 6.0.8, 1 MB Mac Plus — the floor target"),
}

# The images and the bundle they are read as, in bytes, off `build/mac/`.
# check_images() below grades them against that build whenever it is
# present, so this table cannot drift from what the Macintosh reads.
IMAGES = budgets.images()
# The table's images (src/unc_images.h), by role. The budgets and the build
# are graded against it: an image added there and not here, or the other way
# round, is not a budget.
ROLE = {}
for _i in unc_images.image_rows():
    ROLE.setdefault(_i.role, []).append("OVL_ID_" + _i.name)
USES = unc_images.uses()         # the shared images each image calls
_table = {n for names in ROLE.values() for n in names}
if set(IMAGES) != _table:
    raise SystemExit("run_tiers: tools/budgets.txt and src/unc_images.h "
                     "differ in %s — run tools/retake_budgets.py after "
                     "building" % sorted(set(IMAGES) ^ _table))
BUNDLE = budgets.get("BUNDLE")


def bundle_gap():
    """The room held after a whole bundle for the decoders unpacked beside it
    (mac/ovl_part.inc.c, PART_GAP): at most this, less where a Macintosh has
    not 40 KB more, so a whole bundle is charged the most it can hold."""
    src = open(os.path.join(REPO, "mac", "ovl_part.inc.c"),
               encoding="utf-8").read()
    m = re.search(r"#define PART_GAP +\((\d+)L \* 1024\)", src)
    if not m:
        raise SystemExit("run_tiers: no PART_GAP in mac/ovl_part.inc.c")
    return int(m.group(1)) * 1024


BUNDLE_GAP = bundle_gap()

# What --check asserts, and it is the refused fixtures BY NAME
# rather than a tally: a tier that refuses two different fixtures and still
# counts 69 is exactly what a count cannot fail on. `sys3-512K` was run on
# the v0.33.0 binary on 2026-09-25 (`sys30.py --emu mv-512Ke`), the 1 MB
# floor on the v0.34.0 binary on 2026-09-26, and `sys6-512K` on v0.34.0 on
# 2026-09-27 (FORMATS.md, *512 KB machines* and *Floor target
# verification*).
#
# `sys6-512K` JOINED on 2026-09-27, and it is the one tier where this lane
# made a prediction before anything ran it: it said 66/71 and named five
# fixtures, and `run.py --emu mv-512Ke --system System6.hfv` on the v0.34.0
# binary returned 66/71 refusing those five and no others. That is the only
# unfalsified-then-tested prediction the model has, which is why the sweep
# was worth a boot (FORMATS.md, *512 KB machines*; DECISIONS.md 2026-09-27).
EXPECT = {
    "floor-1M": (),
    "sys3-512K": ("derived-Library_ISBN_Barcoder.sit", "synth-dd-m5.dd"),
    # a2ps.V4.3.tar.Z joined 2026-10-09: the machine refused it (66/72) where
    # this lane, on a base 16,888 B stale, had passed it (TIERS above).
    # derived-Cool_Tools__.sit and derived-a2basic.dmg.sit left 2026-11-03,
    # predicted here and then run on the machine: a StuffIt 5 header with no
    # password hash releases the ciphers (DECISIONS.md 2026-11-03, *the
    # ciphers a header can refuse*). a2ps.V4.3.tar.Z and popper-1.7.tar.Z
    # left the same day the same way: an envelope that names what it holds
    # keeps only that (*the envelope that said what it held*).
    "sys6-512K": ("derived-Library_ISBN_Barcoder.sit", "synth-dd-m5.dd"),
}

CCOMMENT = re.compile(r"/\*.*?\*/", re.S)


def formats():
    """Every format's printed name and whether it is an envelope layer.

    Read from the engine's own list (src/unc_formats.h, through
    tools/unc_formats.py), because `sniff` prints those names and the shell
    unwraps exactly the ENVELOPE rows: a copy here would be a model of a
    different program.
    """
    return {f.id: (f.name, f.kind == "ENVELOPE")
            for f in unc_formats.formats()}


PLAN = os.path.join(REPO, "mac", "release_plan.inc.c")


# The keep flags that say a format's entries may be encrypted, by the cipher
# set the plan's gCipherSet gives each (mac/release_plan.inc.c, KEEP_CIPHER
# codes): 0 is every cipher image, 1 CRYPT's alone.
CIPHER_FLAGS = {"KEEP_CRYPT_XOR": 1, "KEEP_CRYPT_DES": 2,
                "KEEP_CRYPT_RC4": 3, "KEEP_CRYPT_CPT": 4,
                "KEEP_CRYPT_ZIP": 5}
# And every image that holds a cipher, which a definite NO from the archive
# gives back together.
CIPHER_IMAGES = frozenset("OVL_ID_" + n for n in (
    "CRYPT", "CRYPTDES", "CRYPTRC4", "CRYPTCPT", "CRYPTZIP", "CRYPTAES",
    "CRYPTSES"))


def plan_rows(text):
    """The release table's rows as (format, image, set of flags): every
    FORMAT of src/unc_formats.h with a KEEP column, the image its run row
    names. `text` is the plan's own source, which must still build gKeepSet
    from that list (DECISIONS.md 2026-11-11, *the release decided in the
    bundle*)."""
    if "UNC_FORMATS(KEEP_SET_ROW)" not in text or \
            "UNC_FORMATS(KEEP_JOIN_ROW)" not in text:
        raise SystemExit("run_tiers: %s no longer builds gKeepSet from "
                         "src/unc_formats.h" % PLAN)
    out = []
    for f in unc_formats.formats():
        if f.keep is None:
            continue
        if f.run is None:
            raise SystemExit("run_tiers: %s keeps its run row's image and "
                             "has no run row" % f.id)
        fl = set(x.strip() for x in f.keep.split("|")) - {"0"}
        if fl - {"KEEP_PEEK", "KEEP_ZLIB", "KEEP_UUB64",
                 "KEEP_UNDER_SIT"} - set(CIPHER_FLAGS):
            raise SystemExit("run_tiers: a release flag this model does not "
                             "know: %s" % f.keep)
        if f.group is not None:
            fl.add("GROUP:" + f.group)
        if f.join is not None:
            fl.add("SET")
        out.append((f.id, f.run[0], fl))
    return out


def keep_sets(path=PLAN):
    """Which images each format keeps, read out of the plan the loader keeps.

    Returns {UNC_FORMAT_*: frozenset(OVL_ID_*)} plus the key "default" for
    everything the table does not name. An empty set means the BUNDLE is
    kept whole, which is what an envelope does.
    """
    text = CCOMMENT.sub(" ", open(path, encoding="utf-8").read())
    # The plan's keeps, one `*k++ =` each: the format's own image, the two a
    # peeked envelope adds (peek_keep()'s), zip's old methods, the ciphers
    # and a set scheme's shell code (gIsSet[as]: the rows with a join, a
    # layer under a peeked envelope as well, which keeps the set's setup too
    # until it has run: not charged here, no sample is one), and beside them the shared
    # images those use (shared_images(), which held() adds). A keep of another shape would be an image the model
    # under-charges, so anything else is refused rather than skipped.
    keeps = re.findall(r"(?:if\s*\(([^;{}]*?)\)\s*)?\*k\+\+\s*=\s*([^;]+);",
                       text)
    want = [("m & 1", "(unsigned char)(OVL_ID_CRC32 - OVL_ID_CRYPT + i)"),
            ("p->group == grp && meth_uses(m, p)", "p->image"),
            ("", "0"),
            ("cs & CS_DES", "OVL_ID_CRYPTDES - OVL_ID_CRYPT"),
            ("cs & CS_RC4", "OVL_ID_CRYPTRC4 - OVL_ID_CRYPT"),
            ("cs & CS_CPT", "OVL_ID_CRYPTCPT - OVL_ID_CRYPT"),
            ("cs & CS_ZIP", "OVL_ID_CRYPTZIP - OVL_ID_CRYPT"),
            ("cs & CS_AES", "OVL_ID_CRYPTAES - OVL_ID_CRYPT"),
            ("cs & CS_SES", "OVL_ID_CRYPTSES - OVL_ID_CRYPT"),
            ("", "(unsigned char)want"),
            ("", "(unsigned char)inner"),
            ("", "OVL_ID_SNIFF - OVL_ID_CRYPT"),
            ("", "OVL_ID_PLAN - OVL_ID_CRYPT"),
            ("row & KEEP_ZLIB", "OVL_ID_EXO - OVL_ID_CRYPT"),
            ("row & KEEP_UUB64", "OVL_ID_UUB64 - OVL_ID_CRYPT"),
            ("under", "OVL_ID_SIT5 - OVL_ID_CRYPT"),
            ("", "OVL_ID_SEGRUN - OVL_ID_CRYPT"),
            ("as != fmt", "OVL_ID_SEGSETUP - OVL_ID_CRYPT")]
    if [(c.strip(), v.strip()) for c, v in keeps] != want or \
            "if (row & KEEP_CRYPT) k = cipher_images(cs, k);" not in text or \
            "if (as < UNC_FORMAT__COUNT && gIsSet[as]) {" not in text or \
            "k = shared_images(out + 2, k);" not in text:
        raise SystemExit("run_tiers: the release plan's keeps changed shape "
                         "— this model reads the method loop and fourteen keeps, "
                         "and the shared images beside them: %r" % keeps)
    # The cipher images a code keeps beside CRYPT, read from the plan's own
    # table: gCipherSet's entries, bits CS_* by the images the plan lists
    # them for. A zip's three are all charged (its directory tells them
    # apart, which this model does not read).
    bits = {n: int(v) for n, v in re.findall(r"#define\s+(CS_\w+)\s+(\d+)",
                                             text)}
    text = re.sub(r"\bCS_ZIPS\b", "CS_ZIP | CS_AES | CS_SES", text)
    ci = dict(("CS_" + n, "OVL_ID_" + i) for n, i in
              re.findall(r"cs\s*&\s*CS_(\w+)\)\s*\*k\+\+\s*=\s*"
                         r"OVL_ID_(\w+)\s*-\s*OVL_ID_CRYPT;", text))
    m = re.search(r"gCipherSet\[8\]\s*=\s*\{([^}]*)\}", text)
    if not m or not bits or len(ci) != 6:
        raise SystemExit("run_tiers: the plan's gCipherSet changed shape")
    cset = []
    for e in m.group(1).split(","):
        e = e.strip()
        if e:
            cset.append(frozenset(ci[n] for n in re.findall(r"CS_\w+", e)))
    if len(cset) != 8 or {n for n in ci} != set(bits):
        raise SystemExit("run_tiers: the plan's gCipherSet changed shape")
    out = {"default": frozenset()}
    for fmt, image, fl in plan_rows(text):
        if "KEEP_PEEK" in fl:
            continue                     # an envelope: peek_rows()
        keep = {image}
        for flag, code in CIPHER_FLAGS.items():
            if flag in fl:
                keep.add("OVL_ID_CRYPT")
                keep |= cset[code]
        if "KEEP_ZLIB" in fl:
            keep.add("OVL_ID_EXO")
        if "KEEP_UUB64" in fl:
            keep.add("OVL_ID_UUB64")
        # A method group's images (src/unc_images.h): all of them. The
        # release keeps only those the archive's headers name
        # (mac/release_plan.inc.c, meth_images), which this model does not
        # read: it charges every one, so a StuffIt archive's budget here is
        # a lower bound.
        for g in [x[6:] for x in fl if x.startswith("GROUP:")]:
            keep |= {"OVL_ID_" + i for gg, i, _ in unc_images.methods()
                     if gg == g}
        if "SET" in fl:
            keep.add("OVL_ID_SEGRUN")
        out[fmt] = frozenset(keep)
    # Private File (KEEP_UNDER_SIT) is planned as an envelope that peeked a
    # classic StuffIt archive: that format's keep set, the reader of the
    # other kind, and the sniffer and the plan's image for the layer
    # (mac/release_plan.inc.c). Its method group is every image (above).
    for fmt, image, fl in plan_rows(text):
        if "KEEP_UNDER_SIT" in fl:
            out[fmt] = frozenset(out[fmt] | out["UNC_FORMAT_SIT"] | {
                "OVL_ID_SIT5", "OVL_ID_SNIFF", "OVL_ID_PLAN"})
    if len(out) < 15:
        raise SystemExit("run_tiers: parsed %d release rows, expected 15+"
                         % len(out))
    for keep in out.values():
        for image in keep:
            if image not in IMAGES:
                raise SystemExit("run_tiers: the loader keeps %s and this "
                                 "file has no size for it" % image)
    return out


def cipher_release(path=PLAN):
    """The formats whose ciphers the loader drops on a definite NO from
    unc_archive_encrypted, read out of the condition that does it."""
    text = CCOMMENT.sub(" ", open(path, encoding="utf-8").read())
    m = re.search(r"if\s*\(\s*\(row\s*&\s*KEEP_CRYPT\)\s*&&\s*\(([^;{}]*?)\)"
                  r"\s*\)\s*\{[^{}]*?OVL_ARCHIVE_ENCRYPTED[^{}]*?"
                  r"if\s*\(\s*enc\s*==\s*UNC_ENC_NO\s*\)\s*row\s*&=\s*"
                  r"~\(KEEP_CRYPT\s*\|\s*KEEP_CIPHERS\)",
                  text)
    if not m:
        raise SystemExit("run_tiers: the loader's cipher release changed "
                         "shape")
    return frozenset(re.findall(r"as\s*==\s*(UNC_FORMAT_\w+)", m.group(1)))


def peek_rows(path=PLAN):
    """The envelopes the loader peeks into, and the image each one's reader
    is in: the KEEP_PEEK rows of its table."""
    text = CCOMMENT.sub(" ", open(path, encoding="utf-8").read())
    return {fmt: image for fmt, image, fl in plan_rows(text)
            if "KEEP_PEEK" in fl}


def encinfo_probe(tmp):
    """tools/encinfo_probe.c, built once: the engine's own
    unc_archive_encrypted, which the CLI does not reach. Returns a function
    from a layer's path to "yes", "no" or "unknown"."""
    probe = os.path.join(tmp, "encinfo_probe")
    src = [os.path.join(HERE, "encinfo_probe.c")]
    src += sorted(glob.glob(os.path.join(REPO, "src", "*.c")))
    src += sorted(glob.glob(os.path.join(REPO, "third_party", "zlib", "*.c")))
    inc = ["-I" + os.path.join(REPO, d)
           for d in ("include", "src", os.path.join("third_party", "zlib"))]
    cc = subprocess.run(["cc", "-O1", "-o", probe] + inc + src,
                        capture_output=True, text=True)
    if cc.returncode != 0:
        raise SystemExit("run_tiers: encinfo_probe did not build: "
                         + cc.stderr.strip().split("\n")[-1])

    def ask(path, peek=False):
        if not peek:
            out = subprocess.run([probe, path], capture_output=True,
                                 text=True).stdout.split()
            return out[0] if out else "unknown"
        # "<inner format name> <yes|no|unknown> <peak> <path>", the name
        # possibly with spaces in it, "-" for none.
        line = subprocess.run([probe, "--peek", path], capture_output=True,
                              text=True).stdout.strip()
        if not line.endswith(path):
            return None, "unknown", 0
        name, enc, peak = line[:-len(path)].rstrip().rsplit(" ", 2)
        return (None if name == "-" else name), enc, int(peak)
    return ask


# The reserve the shell leaves when it takes a budget: `FreeMem() - 20,480`
# (FORMATS.md, *Budget*). The peek runs on NewPtr before the budget is
# taken, so what it can have is a budget plus this.
RESERVE = 20480


def unnamed_keeps(path=PLAN):
    """What an envelope whose payload's first bytes name nothing keeps beside
    its own reader: the plan's `gUnnamed` table (DECISIONS.md 2026-11-11,
    *the head that named nothing*), each entry an offset from OVL_ID_CRYPT."""
    text = CCOMMENT.sub(" ", open(path, encoding="utf-8").read())
    m = re.search(r"gUnnamed\[\]\s*=\s*\{([^}]*)\}", text)
    if not m:
        raise SystemExit("run_tiers: the plan's gUnnamed changed shape")
    out = set()
    for e in m.group(1).split(","):
        e = e.strip()
        if not e:
            continue
        if e == "0":
            out.add("OVL_ID_CRYPT")
            continue
        mm = re.fullmatch(r"(OVL_ID_\w+)\s*-\s*OVL_ID_CRYPT", e)
        if not mm or mm.group(1) not in IMAGES:
            raise SystemExit("run_tiers: a gUnnamed entry this model cannot "
                             "read: %r" % e)
        out.add(mm.group(1))
    return frozenset(out)


def peek_keep(ident, path, base, keep, peek, release, ask, fmts):
    """What an envelope layer keeps, as ovl_release_if_unwanted decides it:
    its own reader, the format its first bytes name and what that keeps, and
    the sniffer; its own reader and gUnnamed when the peek names nothing, or
    cannot run in the heap the bundle leaves (a peek that fails names
    nothing); or the whole bundle (an empty set) when it names a format this
    table does not keep, or another envelope."""
    name, enc, peak = ask(path, peek=True)
    if name is None or peak > base - held(frozenset()) + RESERVE:
        return frozenset(unnamed_keeps() | {peek[ident]})
    inner = next((k for k, (n, _env) in fmts.items() if n == name), None)
    if inner is None or inner not in keep or inner in peek:
        return frozenset()
    k = set(keep[inner]) | {peek[ident], "OVL_ID_SNIFF", "OVL_ID_PLAN"}
    if inner in release and enc == "no":
        k -= CIPHER_IMAGES
    return frozenset(k)


def check_images(builddir=os.path.join(REPO, "build", "mac")):
    """Grade IMAGES against the build, where there is one. Returns a note."""
    bundle = os.path.join(builddir, "ovl_bundle.bin")
    if not os.path.exists(bundle):
        return "image sizes not checked (no %s)" % builddir
    bad = []
    for ident, size in sorted(IMAGES.items()):
        p = os.path.join(builddir,
                         "ovl_" + ident[len("OVL_ID_"):].lower() + ".bin")
        if not os.path.exists(p):
            bad.append("%s: no %s" % (ident, os.path.basename(p)))
        elif os.path.getsize(p) != size:
            bad.append("%s: %d B built, %d B here"
                       % (ident, os.path.getsize(p), size))
    # And the other direction: an image the build has and this table does
    # not. Until 2026-10-11 only the table was walked, so a sixteenth image
    # showed up as nothing but a bundle that had grown.
    import glob
    for p in sorted(glob.glob(os.path.join(builddir, "ovl_*.bin"))):
        name = os.path.basename(p)[len("ovl_"):-len(".bin")]
        # the bundle and its Rez fork; the reader of its core, no image
        if name.startswith("bundle") or name.split(".")[0] == "first":
            continue
        if "OVL_ID_" + name.upper() not in IMAGES:
            bad.append("OVL_ID_%s: %d B built, not in tools/budgets.txt"
                       % (name.upper(), os.path.getsize(p)))
    if os.path.getsize(bundle) != BUNDLE:
        bad.append("bundle: %d B built, %d B here"
                   % (os.path.getsize(bundle), BUNDLE))
    if bad:
        raise SystemExit("run_tiers: the overlay images have moved —\n    "
                         + "\n    ".join(bad)
                         + "\n  Run tools/retake_budgets.py and say in the "
                           "commit what moved: a budget per format is made "
                           "of these numbers.")
    return "image sizes agree with %s" % os.path.relpath(builddir, REPO)


def code_and_a5(builddir):
    """`CODE` + A5 for one build, the way tools/build_mac.sh reads them.

    Returns None where the build or the m68k size tool is absent, which is
    every machine without Retro68 installed — this lane still runs there.
    """
    toolchain = os.environ.get("RETRO68", "/opt/Retro68-build/toolchain")
    size = os.path.join(toolchain, "bin", "m68k-apple-macos-size")
    gdb = os.path.join(builddir, "MacExtract.code.bin.gdb")
    if not os.access(size, os.X_OK) or not os.path.exists(gdb):
        return None
    out = subprocess.run([size, gdb], capture_output=True, text=True)
    row = out.stdout.splitlines()[1].split()          # text data bss ...
    # The stripped MacsBug names stay in the ELF as a NOLOAD section that
    # `size` still counts as text; no byte of it is resident. Same
    # subtraction as tools/build_mac.sh (DECISIONS.md 2026-10-22, *the
    # names in the code*).
    names = 0
    full = subprocess.run([size, "-A", gdb], capture_output=True, text=True)
    for line in full.stdout.splitlines():
        cols = line.split()
        if cols and cols[0] == ".strippedmacsbugnames":
            names = int(cols[1])
    return int(row[0]) + int(row[1]) + int(row[2]) - names


def check_code(ship=os.path.join(REPO, "build", "mac")):
    """Grade the application's CODE + A5 against the build: every format's
    budget has it subtracted, so a stale one is stale for all of them."""
    got = code_and_a5(ship)
    if got is None:
        return None
    if got != RESIDENT:
        raise SystemExit(
            "run_tiers: CODE + A5 is %d B in tools/budgets.txt and %d B in "
            "%s.\n  Run tools/retake_budgets.py, which re-takes it with the "
            "grants FORMATS.md\n  derives from it, and say in the commit what "
            "moved." % (RESIDENT, got, os.path.relpath(ship, REPO)))
    return "CODE + A5 agrees with %s (%d B)" % (os.path.relpath(ship, REPO),
                                                got)


def with_uses(keep):
    """The images a release keeps for `keep`: those and the shared images
    they call (src/unc_images.h, UNC_IMAGE_USES), each once, which is what
    the plan's shared_images() lists."""
    out = set(keep)
    for i in list(out):
        out |= {"OVL_ID_" + s for s in USES.get(i[len("OVL_ID_"):], [])}
    return out


def held(keep):
    """What a release holds of the heap for `keep`, in bytes."""
    if not keep:                          # the whole bundle stays
        return BUNDLE + BUNDLE_GAP + OVL_HANDLE
    keep = with_uses(keep)
    return (OVL_HANDLE + OVL_DIR_HEAD
            + sum((IMAGES[i] + 3) // 4 * 4 + OVL_DIR_ENTRY for i in keep))


# The formats that keep the whole bundle (the sets that join to a file, an
# envelope in an envelope) decode their own layer with every image held, so
# their grant is TIERS less held(()), and each image added to the bundle comes out of it.
# Their peaks are flat: a join's is 8,208 B (measured, DECISIONS.md
# 2026-12-19, *the formats that keep the whole bundle*). MIME, message/partial
# and Private File left them 2026-12-23 and keep what they need; the peak
# below is still MIME's 8,322 B, the larger, which they were held to. A grant
# below the largest refuses them on that tier, and no tally shows it: the Mac
# sample holds none of them. Since 2026-12-27 a joined set with too little
# free (PLAN_SHORT) keeps the join's images alone (gJoined); both are read out
# of mac/release_plan.inc.c, so a tier is charged what its plan keeps. The
# envelope in an envelope still keeps the bundle there, and is not a format
# this holds to a peak.
WHOLE_BUNDLE_PEAK = 8322


def joined_plan():
    """(images a joined set keeps when short, what free memory is short)."""
    src = open(os.path.join(REPO, "mac", "release_plan.inc.c"),
               encoding="utf-8").read()
    m = re.search(r"gJoined\[\] = \{(.*?)\};", src, re.S)
    k = re.search(r"define PLAN_SHORT\(\) \(FreeMem\(\) < (\d+)L \* 1024\)",
                  src)
    ids = [i for i in re.findall(r"OVL_ID_\w+", m.group(1) if m else "")
           if i != "OVL_ID_CRYPT"]
    if not ids or not k:
        raise SystemExit("run_tiers: gJoined or PLAN_SHORT is not where "
                         "joined_plan() reads it in mac/release_plan.inc.c")
    return frozenset(ids), int(k.group(1)) * 1024


def check_whole_bundle():
    """(failures, lines): each tier's whole-bundle grant against the peak."""
    bad, lines = 0, []
    joined, little = joined_plan()
    for tier in sorted(TIERS):
        grant, what = TIERS[tier][0] - held(()), "whole bundle"
        if grant + RESERVE < little:
            grant, what = TIERS[tier][0] - held(joined), "joined set  "
        short = grant < WHOLE_BUNDLE_PEAK
        bad += short
        lines.append("run_tiers: %s %-11s granted %d B, %s %d B"
                     % (what, tier, grant, "SHORT of the peak by" if short else
                        "the peak's margin", abs(grant - WHOLE_BUNDLE_PEAK)))
    return bad, lines


def names(listfile):
    out = []
    for line in open(listfile, encoding="utf-8"):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        out.append(line.split("#")[0].strip())
    return out


def sweep(binary, fixtures, budget, fixdir):
    fails = []
    for n in fixtures:
        p = os.path.join(fixdir, n)
        if not os.path.exists(p):
            print("run_tiers: missing fixture %s" % p, file=sys.stderr)
            return None
        r = subprocess.run([binary, "t", "--budget", str(budget), p],
                           capture_output=True, text=True)
        if r.returncode == 0 and not cliexit.crash(r):
            continue
        # Short of memory is exit 1 or 2 AND the line that says how short;
        # a crash, or a refusal of any other kind, is no tally of a tier
        # but a failure of the suite (tools/cliexit.py).
        why = cliexit.refusal(r, SHORT.pattern)
        if why:
            print("run_tiers: %s at %d B: %s" % (n, budget, why),
                  file=sys.stderr)
            return None
        fails.append((n, int(SHORT.search(r.stderr).group(1))))
    return fails


# --- a budget per format, layer by layer -------------------------------------------------------

def sniff(binary, path):
    r = subprocess.run([binary, "sniff", path], capture_output=True, text=True)
    return r.stdout.strip() or "unknown"


def peel(binary, path, tmp, fmts):
    """The layers the Mac shell would take this file apart in.

    One (format, file) per layer, outermost first. The shell calls its
    extractor once per envelope layer and re-takes a budget each time
    (mac/macextract_mac.c, ExtractOne), so each layer is measured against the
    budget the release leaves for ITS format — which is the whole reason this
    lane cannot sweep a fixture in one call.
    """
    env = {name: e for name, (_, e) in fmts.items()}
    byname = {n: ident for ident, (n, _) in fmts.items()}
    out, cur, depth = [], path, 0
    while True:
        shown = sniff(binary, cur)
        if shown == "unknown":
            break                    # an envelope's payload, not an archive
        ident = byname.get(shown)
        if ident is None:
            print("run_tiers: `sniff` said %r, which is in no format table"
                  % shown, file=sys.stderr)
            return None
        out.append((ident, shown, cur))
        if not env[ident]:
            break
        depth += 1
        if depth > 4:
            print("run_tiers: %s nests deeper than this model peels"
                  % os.path.basename(path), file=sys.stderr)
            return None
        d = os.path.join(tmp, "%s.L%d" % (os.path.basename(path), depth))
        shutil.rmtree(d, ignore_errors=True)
        os.makedirs(d)
        subprocess.run([binary, "x", "-nr", "-o", d, cur],
                       capture_output=True, text=True)
        got = [os.path.join(dp, f) for dp, _, fn in os.walk(d) for f in fn
               if not f.endswith(".rsrc")]
        if len(got) != 1:
            print("run_tiers: unwrapping %s gave %d files, and an envelope "
                  "layer is one" % (os.path.basename(cur), len(got)),
                  file=sys.stderr)
            return None
        cur = got[0]
    return out


def sweep_layers(binary, fixtures, base, fixdir, keep, fmts, tmp,
                  release=frozenset(), ask=None, peek=None):
    """Sweep at `base` less what each layer's format keeps. A layer of
    a format in `release` keeps no ciphers when `ask` says NO, as the
    loader does."""
    fails = []
    for n in fixtures:
        p = os.path.join(fixdir, n)
        if not os.path.exists(p):
            print("run_tiers: missing fixture %s" % p, file=sys.stderr)
            return None
        layers = peel(binary, p, tmp, fmts)
        if layers is None:
            return None
        if not layers:
            # Nothing to measure is not a pass: a sweep that peeled every
            # fixture to nothing would report the whole sample clear.
            print("run_tiers: %s sniffs as nothing this engine reads" % n,
                  file=sys.stderr)
            return None
        for ident, shown, path in layers:
            k = keep.get(ident, keep["default"])
            if peek and ident in peek:
                k = peek_keep(ident, path, base, keep, peek, release, ask,
                              fmts)
            elif ident in release and "OVL_ID_CRYPT" in k and \
                    ask(path) == "no":
                k = k - CIPHER_IMAGES
            budget = base - held(k)
            r = subprocess.run([binary, "t", "-nr", "--budget", str(budget),
                                path], capture_output=True, text=True)
            if r.returncode == 0 and not cliexit.crash(r):
                continue
            why = cliexit.refusal(r, SHORT.pattern)
            if why:                  # as in sweep(): a failure of the suite
                print("run_tiers: %s (%s) at %d B: %s" % (n, shown, budget,
                                                           why),
                      file=sys.stderr)
                return None
            fails.append((n, int(SHORT.search(r.stderr).group(1)), shown,
                          budget))
            break
    return fails


def report(fails, indent):
    for f in sorted(fails, key=lambda x: x[1]):
        short = "{:,}".format(f[1]) if f[1] >= 0 else "(other failure)"
        extra = "" if len(f) < 4 else "   [%s at %s B]" % (f[2],
                                                           "{:,}".format(f[3]))
        print("%s%-42s short by at least %s%s" % (indent, f[0], short, extra))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--macextract", default=os.path.join(REPO, "build",
                                                         "rel", "macextract"))
    ap.add_argument("--list", default=os.path.join(HERE, "vmac", "sample.txt"))
    ap.add_argument("--fixtures", default=os.path.join(REPO, "fixtures"))
    ap.add_argument("--tier", choices=sorted(TIERS))
    ap.add_argument("--budget", type=int,
                    help="one flat cap for every format, instead of a tier's")
    ap.add_argument("--check", action="store_true",
                    help="sweep every tier, fail on a change")
    ap.add_argument("--check-images", action="store_true",
                    help="grade IMAGES against build/mac and stop; `make "
                         "clean` means --check runs before that build exists")
    ap.add_argument("--check-code", action="store_true",
                    help="grade the application's CODE + A5 against "
                         "build/mac and stop")
    a = ap.parse_args()
    if a.check_images:
        print("run_tiers: %s" % check_images())
        return 0
    if a.check_code:
        # Asked for by name, so not being able to check is a failure.
        r = check_code()
        if r is None:
            raise SystemExit("run_tiers: --check-code needs build/mac and "
                             "the m68k size tool")
        print("run_tiers: %s" % r)
        return 0
    if not a.tier and not a.budget and not a.check:
        ap.error("give --tier, --budget or --check")
    if not os.path.exists(a.macextract):
        raise SystemExit("run_tiers: no %s — build it first" % a.macextract)

    fixtures = names(a.list)
    keep = fmts = tmp = ask = peek = None
    release = frozenset()
    if a.tier or a.check:
        fmts, keep, release = formats(), keep_sets(), cipher_release()
        peek = peek_rows()
        print("run_tiers: %s" % check_images())
        print("run_tiers: %s" % (check_code() or
                                 "CODE + A5 not checked (no m68k size tool, "
                                 "or no build/mac)"))
        tmp = tempfile.mkdtemp(prefix="run_tiers.")
        ask = encinfo_probe(tmp)
    try:
        if a.check:
            bad, lines = check_whole_bundle()
            for line in lines:
                print(line)
            for tier in sorted(TIERS):
                fails = sweep_layers(a.macextract, fixtures, TIERS[tier][0],
                                      a.fixtures, keep, fmts, tmp,
                                      release, ask, peek)
                if fails is None:
                    return 1
                got = len(fixtures) - len(fails)
                want = EXPECT.get(tier)
                note = "   (not asserted: no machine has run this tier)"
                if want is not None:
                    note = ("" if sorted(f[0] for f in fails) == sorted(want)
                            else "   EXPECTED %d, refusing %s"
                                 % (len(fixtures) - len(want),
                                    ", ".join(want) or "nothing"))
                    bad += bool(note)
                print("run_tiers: %-11s %d/%d pass, per format%s"
                      % (tier, got, len(fixtures), note))
                report(fails, "     ")
            return 1 if bad else 0

        if a.tier:
            budget, what = TIERS[a.tier]
            fails = sweep_layers(a.macextract, fixtures, budget, a.fixtures,
                                  keep, fmts, tmp, release, ask, peek)
            if fails is None:
                return 1
            print("run_tiers: %d of %d pass — %s"
                  % (len(fixtures) - len(fails), len(fixtures), what))
            print("   a budget per format: %d B less the %s B a format keeps"
                  % (budget, "{:,} to {:,}".format(
                      min(held(k) for k in keep.values()),
                      max(held(k) for k in keep.values()))))
            report(fails, "   ")
            return 0

        fails = sweep(a.macextract, fixtures, a.budget, a.fixtures)
        if fails is None:
            return 1
        print("run_tiers: %d of %d pass at %d bytes"
              % (len(fixtures) - len(fails), len(fixtures), a.budget))
        report(fails, "   ")
        return 0
    finally:
        if tmp:
            shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main())
