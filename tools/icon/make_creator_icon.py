#!/usr/bin/env python3
"""A helper's document icon: MacExtract's archive icon (mac/
macextract_archive_icons.r, ID 129, whose cartouche says "MExt") with the
cartouche redrawn to say the helper's creator code. companion/make_stub.py
puts it on each helper; tools/check_helpers.py checks the helpers carry it.

    python3 tools/icon/make_creator_icon.py 'SIT!' --ascii    # look at one

Only the cartouche's text area changes - rows 8-12 of columns 1-21, and
the descenders of p and q on row 13, the shadow row - in all three large
members; the small members, whose cartouche is too small to letter, are the
archive icon's. The ground under the text is put back from the cartouche's
own first two columns, which "MExt" leaves blank, so a checkerboard stays
in phase; the letters are white, the cartouche dark in every member. The
maintainer's design, 2026-12-02/04 (DECISIONS.md 2026-12-04,
*the creator on the icon*); the letters are a 3x5 font of our own, five of
them (E X T R A) as the designer drew them.
"""
import argparse, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_archive_icon as A                                 # noqa: E402

# Rows 0-4 sit on the icon's rows 8-12; a sixth row, p and q's descender,
# on row 13. Variable width: M, W and N would not read at three columns.
GLYPHS = {
    'A': [".#.", "#.#", "###", "#.#", "#.#"],
    'B': ["##.", "#.#", "##.", "#.#", "##."],
    'C': [".##", "#..", "#..", "#..", ".##"],
    'D': ["##.", "#.#", "#.#", "#.#", "##."],
    'E': ["###", "#..", "##.", "#..", "###"],
    'F': ["###", "#..", "##.", "#..", "#.."],
    'G': [".##", "#..", "#.#", "#.#", ".##"],
    'H': ["#.#", "#.#", "###", "#.#", "#.#"],
    'I': ["###", ".#.", ".#.", ".#.", "###"],
    'J': ["..#", "..#", "..#", "#.#", ".#."],
    'K': ["#.#", "#.#", "##.", "#.#", "#.#"],
    'L': ["#..", "#..", "#..", "#..", "###"],
    'M': ["#...#", "##.##", "#.#.#", "#...#", "#...#"],
    'N': ["#..#", "##.#", "#.##", "#..#", "#..#"],
    'O': [".#.", "#.#", "#.#", "#.#", ".#."],
    'P': ["##.", "#.#", "##.", "#..", "#.."],
    'Q': [".#.", "#.#", "#.#", "#.#", ".##"],
    'R': ["##.", "#.#", "##.", "#.#", "#.#"],
    'S': [".##", "#..", ".#.", "..#", "##."],
    'T': ["###", ".#.", ".#.", ".#.", ".#."],
    'U': ["#.#", "#.#", "#.#", "#.#", "###"],
    'V': ["#.#", "#.#", "#.#", "#.#", ".#."],
    'W': ["#...#", "#...#", "#.#.#", "##.##", "#...#"],
    'X': ["#.#", "#.#", ".#.", "#.#", "#.#"],
    'Y': ["#.#", "#.#", ".#.", ".#.", ".#."],
    'Z': ["###", "..#", ".#.", "#..", "###"],
    '1': [".#.", "##.", ".#.", ".#.", "###"],
    '2': ["##.", "..#", ".#.", "#..", "###"],
    '6': [".##", "#..", "##.", "#.#", ".#."],
    '9': [".#.", "#.#", ".##", "..#", "##."],
    '!': ["#", "#", "#", ".", "#"],
    '*': ["..#..", "#.#.#", ".###.", "#.#.#", "..#.."],
    'a': ["...", "...", ".##", "#.#", ".##"],
    'c': ["...", "...", ".##", "#..", ".##"],
    'b': ["#..", "#..", "##.", "#.#", "##."],
    'd': ["..#", "..#", ".##", "#.#", ".##"],
    'i': ["#", ".", "#", "#", "#"],
    'k': ["#..", "#..", "#.#", "##.", "#.#"],
    'h': ["#..", "#..", "##.", "#.#", "#.#"],
    'n': ["...", "...", "##.", "#.#", "#.#"],
    'p': ["...", "...", "##.", "#.#", "##.", "#.."],
    'q': ["...", "...", ".##", "#.#", ".##", "..#"],
    'r': ["..", "..", "##", "#.", "#."],
    's': ["...", "...", ".##", ".#.", "##."],
    't': [".#.", ".#.", "###", ".#.", ".##"],
    'u': ["...", "...", "#.#", "#.#", ".##"],
    'x': ["...", "...", "#.#", ".#.", "#.#"],
    'z': ["...", "...", "##.", ".#.", ".##"],
}
X0, X1, Y0 = 1, 21, 8          # the cartouche's text area: columns 1-21 from row 8
# The ink, in each depth's own palette: white on the dark cartouche in every
# member (black in black and white, navy at 256 colours, dark grey at 16;
# DECISIONS.md 2026-12-06, *the application icon, redrawn on the
# maintainer's LC 475*).
INK = {1: 0, 4: 0, 8: 0}


def _get(d, depth, x, y):
    k = y * 32 + x
    if depth == 1:
        return (d[k // 8] >> (7 - k % 8)) & 1
    if depth == 4:
        return (d[k // 2] >> (4 if k % 2 == 0 else 0)) & 15
    return d[k]


def _set(d, depth, x, y, v):
    k = y * 32 + x
    if depth == 1:
        d[k // 8] = (d[k // 8] | (0x80 >> (k % 8))) if v else (d[k // 8] & ~(0x80 >> (k % 8)) & 0xFF)
    elif depth == 4:
        sh = 4 if k % 2 == 0 else 0
        d[k // 2] = (d[k // 2] & ~(15 << sh) & 0xFF) | (v << sh)
    else:
        d[k] = v


def letter(member, depth, code):
    """`member` (a 32x32 'ICN#', 'icl4' or 'icl8') with the text area
    blanked and `code` drawn in it, centred on its visible characters."""
    d = bytearray(member)
    for y in range(Y0, Y0 + 5):
        for x in range(X0, X1 + 1):
            # the ground: column 1 or 2, whichever has this pixel's phase
            _set(d, depth, x, y, _get(member, depth, 1 + (x - 1) % 2, y))
    glyphs = [GLYPHS[c] for c in code.rstrip(" ")]
    width = sum(len(g[0]) for g in glyphs) + len(glyphs) - 1
    if width > X1 - X0 + 1 - 2:
        raise SystemExit("make_creator_icon: %r is %d columns wide, more than %d"
                         % (code, width, X1 - X0 - 1))
    x = X0 + (X1 - X0 + 1 - width) // 2
    for g in glyphs:
        for r, row in enumerate(g):
            for c, ch in enumerate(row):
                if ch == "#":
                    _set(d, depth, x + c, Y0 + r, INK[depth])
        x += len(g[0]) + 1
    return bytes(d)


def family(creator):
    """The six members, bytes keys as make_archive_icon.resources(), for
    `creator` (four bytes or a str)."""
    code = creator.decode("mac_roman") if isinstance(creator, bytes) else creator
    base = A.resources()
    # The template's own cartouche must say "MExt" with columns 1-2 free of
    # the ink in every member, or the ground taken from them is not ground.
    for t, depth in ((b"ICN#", 1), (b"icl4", 4), (b"icl8", 8)):
        for y in range(Y0, Y0 + 5):
            for x in (1, 2):
                if _get(base[t], depth, x, y) == INK[depth]:
                    raise SystemExit("make_creator_icon: the archive icon's "
                                     "cartouche has ink in column %d of %s"
                                     % (x, t.decode()))
    out = dict(base)
    for t, depth in ((b"ICN#", 1), (b"icl4", 4), (b"icl8", 8)):
        out[t] = letter(base[t], depth, code)
    if code == "MExt" and out != base:
        raise SystemExit("make_creator_icon: relettering \"MExt\" changed the "
                         "archive icon: the font or the template moved")
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("creator")
    ap.add_argument("--ascii", action="store_true", help="print the 1-bit icon")
    a = ap.parse_args()
    fam = family(a.creator)
    if a.ascii:
        for y in range(32):
            print("".join("#" if _get(fam[b"ICN#"], 1, x, y) else
                          ("." if _get(fam[b"ICN#"][128:], 1, x, y) else " ") for x in range(32)))


if __name__ == "__main__":
    main()
