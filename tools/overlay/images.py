#!/usr/bin/env python3
"""images.py — which sources make up each overlay image, read from the TABLE.

`src/unc_images.h` is where the images are declared, one row each, and the
only place that list may live: a second copy is a host-side test grading
images that are not the ones the Macintosh runs. This reads it (through
tools/unc_images.py) and fails loudly if what it holds is not consistent:
the roles, the files, the calls, the ids.

    tools/overlay/images.py            # one line per image: ID source...
    tools/overlay/images.py --check    # just assert the table
    tools/overlay/images.py --names    # their names, in id order (the build's)
    tools/overlay/images.py --count    # how many; --shell-count, the shell's
    tools/overlay/images.py --c-ids    # their ids as a C list (the loader test)
    tools/overlay/images.py --resident # the sources the images TAKE OUT of
                                       # the resident link, one per line

Used by tests/run_overlay_host.sh, which builds the same images with the
m68k-linux toolchain and runs the real loader against them off the Macintosh
(tests/ovlbox/README.md). The Macintosh build's own rules are written from the
same rows by tools/overlay/gen_images.py.
"""
import functools
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
if not os.path.isdir(os.path.join(ROOT, "mac")):
    ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import unc_images  # noqa: E402

# What the build writes into its directory (mkforwards.py, mkcalls.py): the
# `$B/` files an image's row may name; a shared image's forwards file is its
# own.
FORWARDS = ["ovl_forwards_gen.c", "ovl_forwards_sniff_gen.c"] + [
    "ovl_forwards_%s_gen.c" % n.lower() for n in unc_images.shared()]


def shell_images():
    """The shell's own images, which are Toolbox code."""
    return [i.name.lower() for i in unc_images.image_rows()
            if i.role == "SHELL"]


def problems(root=ROOT, text=None):
    """What is inconsistent in the table (the file's, or `text`), one line
    each."""
    rows = unc_images.image_rows(text)
    calls = unc_images.calls(text)
    out = []
    ids = [r.id for r in rows]
    if len(set(ids)) != len(ids):
        out.append("two images share an id")
    if min(ids) != 128:
        out.append("ids do not start at OVL_ID_BUNDLE (128)")
    meth = {i for _g, i, _m in unc_images.methods(text)}
    roles = {}
    for r in rows:
        roles.setdefault(r.role, []).append(r.name)
        if (r.role == "METHOD") != (r.name in meth):
            out.append("%s: role %s, and it %s a UNC_METHOD_IMAGES row"
                       % (r.name, r.role,
                          "has" if r.name in meth else "has no"))
        gen = [f.path for f in r.files if f.build]
        made = FORWARDS + unc_images.calls_generated(calls)
        for g in gen:
            if g not in made:
                out.append("%s: $B/%s is written by nothing" % (r.name, g))
        for f in r.files:
            if not f.build and not os.path.isfile(os.path.join(root, f.path)):
                out.append("%s: no file %s" % (r.name, f.path))
        if r.files[0].path != "tools/overlay/ovl_%s.c" % r.name.lower():
            out.append("%s: its first file is not ovl_%s.c"
                       % (r.name, r.name.lower()))
        if r.role == "SHELL" and gen:
            out.append("%s: a shell image links no host forwards" % r.name)
        if r.role in ("CONTAINER", "METHOD", "VECTOR") and not [g for g in gen if "forwards" in g]:
            out.append("%s: no host forwards file" % r.name)
    for want, n in (("SHELL", 3),):
        if len(roles.get(want, [])) != n:
            out.append("%d %s images, expected %d"
                       % (len(roles.get(want, [])), want, n))
    vec = [r for r in sorted(rows, key=lambda r: r.id) if r.role == "VECTOR"]
    if not vec or len(vec) > 8:
        out.append("%d VECTOR images: a shared image is a bit of an eight-bit "
                   "mask (UNC_IMAGE_USES)" % len(vec))
    if vec and [r.id for r in vec] != list(range(vec[0].id,
                                                 vec[0].id + len(vec))):
        out.append("the VECTOR images' ids are not consecutive: the bit of "
                   "one is its id less the first's")
    if vec and any(vec[0].id <= r.id <= vec[-1].id
                   for r in rows if r.role != "VECTOR"):
        out.append("an image that is not a VECTOR image has an id among "
                   "theirs")
    for r in vec:
        if "$B/ovl_forwards_%s_gen.c" % r.name.lower() not in \
                [f.token for f in r.files]:
            out.append("%s: a shared image links its own "
                       "ovl_forwards_%s_gen.c, which leaves out what it "
                       "defines" % (r.name, r.name.lower()))
    # a source that leaves the resident link does so in every image that
    # compiles it, or two images would disagree what the application keeps
    seen = {}
    for r in rows:
        for f in r.files:
            if not f.build and not f.dep:
                seen.setdefault(f.path, set()).add(f.resident)
    out += ["%s: `!` in one image's row and not another's" % p
            for p, v in seen.items() if len(v) > 1]
    out += uses_problems(root, rows, text)
    names = {r.name for r in rows}
    bundle = {r.name: [f.path for f in r.files] for r in rows}
    for c in calls:
        if c.image not in names:
            out.append("call %s: no image %s" % (c.func, c.image))
        if not any(f.path.endswith("ovl_%s.c" % c.shim) for r in rows
                   for f in r.files):
            out.append("call %s: no image links ovl_%s.c" % (c.func, c.shim))
    return out


@functools.lru_cache(maxsize=None)
def _code(root, path):
    """A source's text without its comments and its `#ifndef OVL_IMAGE`
    blocks (what only a build without OVL_IMAGE, the CLI or the resident
    shell, compiles is not the image's)."""
    with open(os.path.join(root, path), encoding="utf-8") as f:
        text = re.sub(r"/\*.*?\*/|//[^\n]*", " ", f.read(), flags=re.S)
    return re.sub(r"^[ \t]*#\s*ifndef\s+OVL_IMAGE\b.*?^[ \t]*#\s*endif\b",
                  " ", text, flags=re.S | re.M)


def _with_includes(root, path, seen):
    """The comment-free text of `path` and of the quoted includes it reaches
    in src/ and tools/overlay/ (unc_internal.h is read by `_aliases`)."""
    if path in seen:
        return ""
    seen.add(path)
    text = _code(root, path)
    out = text
    for inc in re.findall(r'^\s*#\s*include\s+"([^"]+)"', text, re.M):
        if inc == "unc_internal.h":
            continue
        for d in ("src", "tools/overlay"):
            q = d + "/" + inc
            if os.path.isfile(os.path.join(root, q)):
                out += _with_includes(root, q, seen)
                break
    return out


def _aliases(root, names):
    return _aliases_of(root, frozenset(names))


@functools.lru_cache(maxsize=None)
def _aliases_of(root, names):
    """The names a source can reach `names` by without writing one: the
    macros (UNC_CK_CRC32) and inline functions (unc_canon_build_le) of
    src/unc_internal.h whose bodies name one."""
    hdr = _code(root, "src/unc_internal.h")
    out = set()
    for m in re.finditer(r"^[ \t]*#\s*define\s+(\w+)(?:\([^)]*\))?"
                         r"((?:[^\n]|\\\n)*)", hdr, re.M):
        if any(re.search(r"\b%s\b" % n, m.group(2)) for n in names):
            out.add(m.group(1))
    for m in re.finditer(r"static\s+(?:inline|UNC_INLINE)\b[^;{]*?\b"
                         r"(unc_\w+)\s*\([^;{]*\)\s*\{", hdr):
        depth, i = 1, m.end()
        while depth and i < len(hdr):
            depth += {"{": 1, "}": -1}.get(hdr[i], 0)
            i += 1
        if any(re.search(r"\b%s\b" % n, hdr[m.end():i]) for n in names):
            out.add(m.group(1))
    return out


def uses_problems(root, rows, text=None):
    """What each image's UNC_IMAGE_USES row lists against what its sources
    call: a shared image called and not listed is a vector slot nobody
    patches (the call jumps to zero), one listed and not called is bytes
    kept for nothing, and a row must be closed (an image that uses HUFF lists
    BITIN, which HUFF's own row says it calls). A shell image's own are the
    vector members its sources name."""
    out = []
    try:
        listed = unc_images.uses(text)
    except SystemExit as e:
        return ["%s" % e]
    byname = {r.name: r for r in rows}
    shared = [r.name for r in rows if r.role == "VECTOR"]
    exports = {}
    for r in rows:
        if r.role == "VECTOR":
            exports[r.name] = set(unc_images.defined_symbols(
                [f.path for f in r.files if f.path.startswith("src/")
                 and not (f.dep and f.resident)], root))
    reach = {n: syms | _aliases(root, syms) for n, syms in exports.items()}
    called = {}
    for r in rows:
        if r.role == "SHELL":
            # A shell image links no host forwards file; one that calls a
            # shared image writes the forward itself, through the host
            # vector (ovl_segrun.c's `gF->crc16_arc`), and that member
            # access is what says it calls the image.
            body = ""
            for f in r.files:
                if not f.build and not f.dep:
                    body += _code(root, f.path)
            called[r.name] = {n for n in shared if any(
                re.search(r"->%s\b" % s[4:], body) for s in exports[n])}
            continue
        srcs = [f.path for f in r.files if not f.build and not f.dep]
        seen, body = set(), ""
        for p in srcs:
            body += _with_includes(root, p, seen)
        # what the image defines itself, an `.inc` part it includes too
        own = set(re.findall(r"^(?!static|typedef|#)[A-Za-z_][\w \t*]*?\b"
                             r"(unc_\w+)\s*\([^;{]*\)\s*\{", body, re.M))
        words = set(re.findall(r"[A-Za-z_]\w*", body))
        called[r.name] = {n for n in shared
                          if n != r.name and (reach[n] - own) & words}
    for r in rows:
        if r.name not in called:
            continue
        want = set(called[r.name])
        for n in list(want):
            want |= set(listed.get(n, []))
        have = set(listed.get(r.name, []))
        for n in sorted(have - set(shared)):
            out.append("%s: its USES row names %s, which is not a shared "
                       "(VECTOR) image" % (r.name, n))
        for n in sorted(want - have):
            out.append("%s: its sources call %s (or an image it uses does) "
                       "and its USES row does not list it" % (r.name, n))
        for n in sorted((have & set(shared)) - want):
            out.append("%s: its USES row lists %s and nothing it compiles "
                       "calls it" % (r.name, n))
    for n in listed:
        if n not in byname:
            out.append("a USES row names %s, which is not an image" % n)
    return out


def images():
    """[(OVL_ID_NAME, [source path or generated file's bare name])], for the
    decoders' images, in the table's order."""
    return [("OVL_ID_" + r.name, [f.path for f in r.files if not f.dep])
            for r in unc_images.image_rows() if r.role != "SHELL"]


def excluded():
    return unc_images.resident_out()


def main():
    if "--resident" in sys.argv:
        ex = excluded()
        if len(ex) < 20:
            print("images.py: parsed %d excluded sources, expected 20+"
                  % len(ex), file=sys.stderr)
            return 1
        for name in ex:
            print(name)
        return 0
    bad = problems()
    if bad:
        for b in bad:
            print("images.py: src/unc_images.h: " + b, file=sys.stderr)
        print("images.py: fix the table before trusting any host-side "
              "overlay result", file=sys.stderr)
        return 1
    ids = unc_images.images()
    imgs = sorted(images(), key=lambda r: ids[r[0][len("OVL_ID_"):]])
    if "--names" in sys.argv:          # the build's lazy list, in id order
        print(" ".join(i[len("OVL_ID_"):].lower() for i, _ in imgs))
        return 0
    if "--count" in sys.argv:
        print(len(imgs))
        return 0
    if "--shell-count" in sys.argv:
        print(len(shell_images()))
        return 0
    if "--c-ids" in sys.argv:          # tests/ovlbox/ovl_load_test.c's kIds
        print("#define OVL_TEST_IDS " + ", ".join(i for i, _ in imgs))
        return 0
    if "--check" in sys.argv:
        print("images.py: %d images, ok" % len(imgs))
        return 0
    for ident, srcs in imgs:
        print("%s %s" % (ident, " ".join(srcs)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
