#!/usr/bin/env python3
"""unc_images.py — src/unc_images.h, read once for every tool that needs it.

src/unc_images.h is the one place an image is declared: its name, id, role and
files, the calls of one image into another, the method groups a format's keep
row can name, and the images each group chooses among with the method bits
that keep one. The C side (tools/overlay/overlay.h, mac/release_plan.inc.c)
expands the lists; the tools that write the build from them, or model or check
it, read them through this module, by the parser unc_formats.py uses.

    images()      -> {name: id}, in the list's order
    image_rows()  -> [Image(name, id, role, files)], in the list's order
    call_args()   -> {struct: [declaration]}, in the fields' order
    calls()       -> [Call(shim, image, func, op, struct, proto, assigns)]
    groups()      -> [(group, listed)], in the order that numbers them
    methods()     -> [(group, image, mask)], in the order the release keeps them
    uses()        -> {image: [shared image]}, the VECTOR images each calls
    shared()      -> [name], the VECTOR images in the order of their bits
    resident_out()-> the engine sources the images take out of the resident
                     link, in the table's order

A list that parses to nearly nothing raises SystemExit.

Run directly, it prints the lists.
"""
import collections
import pathlib
import re
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import unc_formats  # noqa: E402

HEADER = pathlib.Path(unc_formats.ROOT) / "src" / "unc_images.h"
LISTED = ("COUNT", "COUNT_ONLY", "ZIPSCAN")
ROLES = ("CONTAINER", "METHOD", "VECTOR", "INFRA", "SHELL")

Image = collections.namedtuple("Image", "name id role files")
File = collections.namedtuple("File", "token path build resident dep")
Call = collections.namedtuple("Call",
                              "shim image func op struct proto assigns")


def _text(text):
    return HEADER.read_text(encoding="utf-8") if text is None else text


def _rows(name, macro, text):
    body = unc_formats.list_body(name, _text(text))
    return unc_formats.calls(body, macro)


def _strings(arg):
    """The text of a C string literal, or of several joined."""
    return "".join(re.findall(r'"([^"]*)"', arg))


def parse_file(word):
    """One word of an image's `files`: its repository path, whether it is
    generated into the build directory (path is then the bare name), whether
    it leaves the resident link and whether it is only depended on. `!+` is
    both: the file the image includes a part of (unc_huffman.c)."""
    flags = re.match(r"[+!]*", word).group(0)
    dep, resident = "+" in flags, "!" in flags
    w = word[len(flags):]
    if w.startswith("$B/"):
        return File(word, w[3:], True, False, dep)
    if "/" in w:
        path = w
    elif w.startswith("ovl_"):
        path = "tools/overlay/" + w
    else:
        path = "src/" + w
    return File(word, path, False, resident, dep)


def image_rows(text=None):
    out = []
    for r in _rows("UNC_IMAGES", "IMAGE", text):
        if len(r) != 4 or r[2] not in ROLES:
            raise SystemExit("unc_images.py: image row %r changed shape" % r)
        out.append(Image(r[0], int(r[1]), r[2],
                         [parse_file(w) for w in _strings(r[3]).split()]))
    return out


def call_args(text=None):
    out = {}
    for st, decl in _rows("UNC_CALL_ARGS", "ARG", text):
        out.setdefault(st, []).append(_strings(decl))
    return out


def calls(text=None):
    out = []
    for r in _rows("UNC_CALLS", "CALL", text):
        if len(r) == 4 and r[3] == "HAND":
            out.append(Call(r[0], r[1], r[2], None, None, None, None))
        elif len(r) == 7:
            out.append(Call(r[0], r[1], r[2], r[3], r[4], _strings(r[5]),
                            _strings(r[6])))
        else:
            raise SystemExit("unc_images.py: call row %r changed shape" % r)
    return out


def calls_generated(calls):
    """The files tools/overlay/mkcalls.py writes: ovl_calls_gen.h, and a shim
    file for each shim a CALL row gives a prototype."""
    out = ["ovl_calls_gen.h"] if any(c.proto for c in calls) else []
    for c in calls:
        f = "ovl_%s.c" % c.shim
        if c.proto and f not in out:
            out.append(f)
    return out


def uses(text=None):
    """UNC_IMAGE_USES: the shared images (role VECTOR) each image calls, in
    the row's order. An image with no row calls none."""
    out = {}
    for img, mask in _rows("UNC_IMAGE_USES", "USES", text):
        if img in out:
            raise SystemExit("unc_images.py: image %s has two USES rows" % img)
        out[img] = re.findall(r"UNC_SHARED\((\w+)\)", mask)
        if not out[img]:
            raise SystemExit("unc_images.py: the USES row of %s names no "
                             "shared image" % img)
    if len(out) < 10:
        raise SystemExit("unc_images.py: the UNC_IMAGE_USES list changed "
                         "shape")
    return out


def shared(text=None):
    """The VECTOR images' names in the order of their bits: id order."""
    return [i.name for i in sorted(image_rows(text), key=lambda r: r.id)
            if i.role == "VECTOR"]


def defined_symbols(paths, root=None):
    """The unc_* functions the engine files in `paths` (repository paths)
    define, with their comments out: what a shared image exports, and what
    an image that carries a source of its own already has."""
    root = pathlib.Path(root or unc_formats.ROOT)
    out = []
    for p in paths:
        text = re.sub(r"/\*.*?\*/", " ",
                      (root / p).read_text(encoding="utf-8"), flags=re.S)
        out += re.findall(r"^(?!static|typedef|#)[A-Za-z_][\w \t*]*?\b"
                          r"(unc_\w+)\s*\([^;{]*\)\s*\{", text, re.M)
    return out


def resident_out(text=None):
    out = []
    for im in image_rows(text):
        for f in im.files:
            n = pathlib.PurePosixPath(f.path).name
            if f.resident and n not in out:
                out.append(n)
    return out


def images(text=None):
    out = {}
    for n, i, *_ in _rows("UNC_IMAGES", "IMAGE", text):
        if n in out:
            raise SystemExit("unc_images.py: image %s listed twice" % n)
        out[n] = int(i)
    if len(out) < 30:
        raise SystemExit("unc_images.py: parsed %d images — the list "
                         "changed shape" % len(out))
    return out


def groups(text=None):
    out = [tuple(a) for a in _rows("UNC_METHOD_GROUPS", "GROUP", text)]
    if len(out) < 5 or any(len(a) != 2 or a[1] not in LISTED for a in out):
        raise SystemExit("unc_images.py: the UNC_METHOD_GROUPS list changed "
                         "shape")
    return out


def methods(text=None):
    out = [(g, i, int(m.rstrip("lLuU"), 0))
           for g, i, m in _rows("UNC_METHOD_IMAGES", "METHOD", text)]
    if len(out) < 8:
        raise SystemExit("unc_images.py: the UNC_METHOD_IMAGES list changed "
                         "shape")
    return out


if __name__ == "__main__":
    for n, i in images().items():
        print("IMAGE", n, i)
    for g in groups():
        print("GROUP", *g)
    for m in methods():
        print("METHOD", m[0], m[1], hex(m[2]))
