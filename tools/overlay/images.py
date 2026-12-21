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
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
if not os.path.isdir(os.path.join(ROOT, "mac")):
    ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import unc_images  # noqa: E402

# What the build writes into its directory (mkforwards.py, mkcalls.py): the
# `$B/` files an image's row may name.
FORWARDS = ["ovl_forwards_gen.c", "ovl_forwards_codecs_gen.c",
            "ovl_forwards_sniff_gen.c"]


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
    for want, n in (("VECTOR", 1), ("SHELL", 3)):
        if len(roles.get(want, [])) != n:
            out.append("%d %s images, expected %d"
                       % (len(roles.get(want, [])), want, n))
    if roles.get("VECTOR") and not any(
            f.path == "ovl_forwards_codecs_gen.c" for r in rows
            if r.role == "VECTOR" for f in r.files):
        out.append("the VECTOR image links no ovl_forwards_codecs_gen.c")
    # a source that leaves the resident link does so in every image that
    # compiles it, or two images would disagree what the application keeps
    seen = {}
    for r in rows:
        for f in r.files:
            if not f.build and not f.dep:
                seen.setdefault(f.path, set()).add(f.resident)
    out += ["%s: `!` in one image's row and not another's" % p
            for p, v in seen.items() if len(v) > 1]
    names = {r.name for r in rows}
    bundle = {r.name: [f.path for f in r.files] for r in rows}
    for c in calls:
        if c.image not in names:
            out.append("call %s: no image %s" % (c.func, c.image))
        if not any(f.path.endswith("ovl_%s.c" % c.shim) for r in rows
                   for f in r.files):
            out.append("call %s: no image links ovl_%s.c" % (c.func, c.shim))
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
