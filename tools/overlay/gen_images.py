#!/usr/bin/env python3
"""gen_images.py — write mac/CMakeLists.txt's rules for the overlay images.

src/unc_images.h is the one place an image is declared (its files, its role);
this turns the rows into the two files CMake includes at configure time, so
that no image is also a rule written by hand:

    ovl_images_vars.cmake    OVL_FORMAT_IMAGES   the decoders' images, by name,
                                                 in id order (the bundle's and
                                                 the lazy build's list)
                             OVL_SHELL_IMAGES    the shell's own, likewise
                             OVL_RESIDENT_OUT    the engine sources the images
                                                 take out of the resident link
                             OVL_CALLS_GEN       what mkcalls.py writes
    ovl_images_rules.cmake   one add_custom_command an image: mkoverlay.sh
                             over its files, depending on them, on the files
                             mkforwards.py writes (a shell image's own
                             `+` files instead) and on ${OVL_DEPS}

    tools/overlay/gen_images.py <outdir>

mac/CMakeLists.txt defines ENGINE_DIR and OVL_DEPS and includes the second
file after them; the first it includes at once.
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import unc_images  # noqa: E402

E_ = "${ENGINE_DIR}/"
B_ = "${CMAKE_CURRENT_BINARY_DIR}/"
# What mkforwards.py writes besides the forwards the images name: every
# non-shell image's sources include some of it.
GENERATED = ["ovl_host_gen.h", "ovl_forwards_gen.c",
             "ovl_forwards_sniff_gen.c", "ovl_vector_exports_gen.h"]


def vector_forwards(rows):
    """The forwards file of each shared image (mkforwards.py)."""
    return ["ovl_forwards_%s_gen.c" % i.name.lower()
            for i in sorted(rows, key=lambda r: r.id) if i.role == "VECTOR"]


def path(f):
    return (B_ + f.path) if f.build else (E_ + f.path)


def rule(im, gen):
    name = im.name.lower()
    src = [f for f in im.files if not f.dep]
    shell = im.role == "SHELL"
    out = B_ + "ovl_%s.r" % name
    env = ["OVL_ID=OVL_ID_%s" % im.name, "OVL_INC=" + B_.rstrip("/")]
    if shell:
        env.append('"OVL_DEFS=${OVL_SHELL_DEFS}"')
    if im.name == "PIECES":         # it relocates the others (ovl_part.inc.c)
        env.append("OVL_NORELOC=1")
    r = ["add_custom_command(", "    OUTPUT " + out,
         "    COMMAND ${CMAKE_COMMAND} -E env " + env[0]]
    r += ["            " + e for e in env[1:]]
    r += ["            sh ${ENGINE_DIR}/tools/overlay/mkoverlay.sh",
          "            " + out]
    r += ["            " + path(f) for f in src]
    deps = [path(f) for f in im.files]
    if not shell:
        deps += [B_ + g for g in gen if g not in
                 [f.path for f in im.files if f.build]]
    r += ["    DEPENDS " + deps[0]] + ["            " + d for d in deps[1:]]
    r.append("            ${OVL_DEPS})")
    return "\n".join(r) + "\n"


def write(outdir, name, text):
    p = os.path.join(outdir, name)
    try:
        if open(p).read() == text:
            return
    except OSError:
        pass
    with open(p, "w") as f:
        f.write(text)


def main():
    if len(sys.argv) != 2:
        raise SystemExit("usage: gen_images.py <outdir>")
    outdir = sys.argv[1]
    rows = unc_images.image_rows()
    calls = unc_images.calls()
    gen = GENERATED + vector_forwards(rows) + \
        unc_images.calls_generated(calls)
    fmt = sorted((i for i in rows if i.role != "SHELL"), key=lambda i: i.id)
    shell = sorted((i for i in rows if i.role == "SHELL"), key=lambda i: i.id)
    head = "# written by tools/overlay/gen_images.py from src/unc_images.h\n"
    v = [head, "set(OVL_FORMAT_IMAGES %s)" %
         " ".join(i.name.lower() for i in fmt),
         "set(OVL_SHELL_IMAGES %s)" % " ".join(i.name.lower() for i in shell),
         "set(OVL_RESIDENT_OUT %s)" % " ".join(
             n[:-2] for n in unc_images.resident_out()),
         "set(OVL_CALLS_GEN %s)" % " ".join(
             B_ + g for g in unc_images.calls_generated(calls)),
         "set(OVL_VECTOR_GEN %s)" % " ".join(
             B_ + g for g in vector_forwards(rows)), ""]
    write(outdir, "ovl_images_vars.cmake", "\n".join(v))
    r = [head] + [rule(i, gen) for i in fmt + shell]
    write(outdir, "ovl_images_rules.cmake", "\n".join(r))
    return 0


if __name__ == "__main__":
    sys.exit(main())
