#!/usr/bin/env python3
"""unc_images.py — src/unc_images.h, read once for every tool that needs it.

src/unc_images.h lists the overlay images (name, id), the method groups a
format's keep row can name, and the images each group chooses among with the
method bits that keep one. The C side (mac/release_plan.inc.c) expands the
lists into the eager release's tables; the tools that model or check them
read the same lists through this module, by the parser unc_formats.py uses.

    images()  -> {name: id}, in the list's order
    groups()  -> [(group, listed)], in the order that numbers them
    methods() -> [(group, image, mask)], in the order the release keeps them

A list that parses to nearly nothing raises SystemExit.

Run directly, it prints the three lists.
"""
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import unc_formats  # noqa: E402

HEADER = pathlib.Path(unc_formats.ROOT) / "src" / "unc_images.h"
LISTED = ("COUNT", "COUNT_ONLY", "ZIPSCAN")


def _text(text):
    return HEADER.read_text(encoding="utf-8") if text is None else text


def _rows(name, macro, text):
    body = unc_formats.list_body(name, _text(text))
    return unc_formats.calls(body, macro)


def images(text=None):
    out = {}
    for n, i in _rows("UNC_IMAGES", "IMAGE", text):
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
