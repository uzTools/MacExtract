#!/usr/bin/env python3
"""synth_macosx.py — archives laid out as Mac OS X writes them, with
AppleDouble sidecars whose every value is known by construction.

    tools/synth_macosx.py --kind zip -o fixtures/synth-macosx.zip
    tools/synth_macosx.py --kind tar -o fixtures/synth-macosx.tar
    tools/synth_macosx.py --kind zip-edge -o fixtures/synth-macosx-edge.zip
    tools/synth_macosx.py --kind tar-edge -o fixtures/synth-macosx-edge.tar
    tools/synth_macosx.py --kind zip-spot -o fixtures/synth-macosx-spot.zip
    tools/synth_macosx.py --kind tar-spot -o fixtures/synth-macosx-spot.tar
    tools/synth_macosx.py --describe zip

The archives are written by Info-ZIP zip and GNU tar (`zip -X`, `tar
--format=ustar`, fixed times, as tools/synth_exo.py), from a tree on disk
whose sidecars are files like any other — which is exactly what Mac OS X
hands those programs' own ports:

  zip  the Finder's layout (measured on `Aqua_Candy_Two.zip`, a Finder
       zip of 2006): `dir/name`, then the `__MACOSX/...` folder records
       not yet written, then `__MACOSX/dir/._name`. Departures, each a
       case: `Meta`'s sidecar comes BEFORE its file, `Far`'s at the very
       end, `Ghost`'s names no file, `._NotAD` is a file named like a
       sidecar that is not AppleDouble.
  tar  bsdtar's layout: `dir/._name` immediately before `dir/name`, a
       folder's too (reference/notes/libarchive_write_set_format_pax.c,
       archive_write_pax_header). `Ghost` again names nothing.

The sidecar bodies follow the writer: copyfile's two entries, Finder info
at 50 (32 bytes, then two of padding and the extended-attribute block,
counted in entry 9's length) and the resource fork after it
(reference/notes/copyfile.c, copyfile_pack). `Meta`'s is the RFC 1740
shape instead — entries 9, 4, 8, 10 and 2 — the one other writers of the
same file use, so that every entry the engine reads is exercised.

`--describe` prints, per name the engine must emit, the fields run_meta.py
holds it to; the absent names are the ones it must NOT emit.
"""
import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from synth_as import empty_rsrc, EPOCH_2000  # noqa: E402

MTIME = "199001010000"


def rsrc(tag):
    """An empty resource fork whose application area names the file."""
    f = bytearray(empty_rsrc())
    t = ("Resource fork of %s." % tag).encode().ljust(128, b"\0")
    f[128:256] = t
    return bytes(f)


def copyfile_sidecar(finfo, fork, xattrs=(), extra=()):
    """copyfile's layout: entry 9 at 50, entry 2 after the attributes.
    `extra` entries (id, bytes) go in the table after those two, and their
    data after the fork — not copyfile's, which writes only the two, but
    the shape of a sidecar some other writer added to."""
    attrs = b""
    f0 = 26 + 12 * (2 + len(extra))
    if xattrs:
        # The ATTR header (copyfile.c, attr_header_t after the AppleDouble
        # header): magic, debug_tag, total_size, data_start, data_length,
        # three reserved words, flags, num_attrs — then 4-aligned entries.
        ents, data = b"", b""
        start_ents = f0 + 32 + 2 + 36
        elen = sum((11 + len(n) + 1 + 3) & ~3 for n, _ in xattrs)
        dstart = start_ents + elen
        off = dstart
        for n, v in xattrs:
            nb = n.encode() + b"\0"
            e = struct.pack(">IIHB", off, len(v), 0, len(nb)) + nb
            ents += e + b"\0" * (((11 + len(nb) + 3) & ~3) - len(e))
            data += v
            off += len(v)
        total = dstart + len(data)
        attrs = b"\0\0" + struct.pack(">4sIIIIIIIHH", b"ATTR", 0, total,
                                      dstart, len(data), 0, 0, 0, 0,
                                      len(xattrs)) + ents + data
    flen = 32 + len(attrs)
    roff = f0 + flen
    hdr = struct.pack(">II16sH", 0x00051607, 0x00020000, b"Mac OS X        ",
                      2 + len(extra))
    hdr += struct.pack(">III", 9, f0, flen) + struct.pack(">III", 2, roff,
                                                          len(fork))
    tail, at = b"", roff + len(fork)
    for eid, b in extra:
        hdr += struct.pack(">III", eid, at + len(tail), len(b))
        tail += b
    return hdr + finfo + attrs + fork + tail


def rfc_sidecar(entries):
    """RFC 1740 appendix A: header, table, then the entries in order."""
    hdr = struct.pack(">II16sH", 0x00051607, 0x00020000, b"\0" * 16,
                      len(entries))
    off = 26 + 12 * len(entries)
    tab, body = b"", b""
    for eid, data in entries:
        tab += struct.pack(">III", eid, off + len(body), len(data))
        body += data
    return hdr + tab + body


def finfo(t, c, flags, v, h, fldr=0, fx=b"\0" * 16):
    return t + c + struct.pack(">HhhH", flags, v, h, fldr) + fx


DOC_FX = struct.pack(">H", 0x0102) + b"\0" * 6 + b"\x00\x00" \
    + struct.pack(">HI", 0, 0)
DINFO = struct.pack(">hhhhHhhH", 40, 30, 240, 330, 0x0100, 90, 120, 0x0100)
DXINFO = struct.pack(">hhI", -3, -5, 0) + b"\0\0" + struct.pack(">HI", 0, 0)
META_DATES = (0x12345678, 0x12345F00, 0x13000000, 0x80000000)
COMMENT = b"A Get Info comment, in a sidecar's entry 4."


def files():
    """(path in the tree, bytes) for the data files, and the sidecars."""
    doc = b"The data fork of Doc.\r" * 40
    data = {
        "Folder/Doc": doc,
        "Folder/Icon": b"",
        "Folder/Meta": b"Meta's data fork.\r" * 12,
        "Folder/Far": b"Far's data fork.\r" * 9,
        "Folder/Zero": b"Zero's data fork.\r" * 5,
        "Folder/NotAD": b"NotAD's data fork.\r" * 5,
    }
    side = {
        "Folder/Doc": copyfile_sidecar(
            finfo(b"TEXT", b"ttxt", 0x0120, 0x50, 0x64, 0, DOC_FX),
            rsrc("Doc"), [("com.apple.metadata:kMDItemWhereFroms",
                           b"bplist00\xa0\x08\0\0\0\0\0\0\x01\x01\0\0\0\0"
                           b"\0\0\0\x01\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\x09")]),
        "Folder/Icon": copyfile_sidecar(
            finfo(b"Icon", b"MACS", 0x4400, 0, 0), rsrc("Icon")),
        "Folder/Meta": rfc_sidecar([
            (9, finfo(b"APPL", b"MEta", 0x2000, 0x30, 0x40, 0,
                      struct.pack(">H", 0x0201) + b"\0" * 14)),
            (4, COMMENT),
            (8, struct.pack(">IIII", *META_DATES)),
            (10, b"\0\0\0\x01"),
            (2, rsrc("Meta")),
        ]),
        "Folder/Far": copyfile_sidecar(
            finfo(b"ttro", b"ttxt", 0x0000, 0x10, 0x20), rsrc("Far")),
        "Folder/Zero": copyfile_sidecar(b"\0" * 32, b""),
        "Folder": copyfile_sidecar(DINFO + DXINFO, b""),
        "Folder/Ghost": copyfile_sidecar(
            finfo(b"TEXT", b"ghst", 0, 0, 0), rsrc("Ghost")),
    }
    return data, side


# Mac OS X's Spotlight comment: the extended attribute
# com.apple.metadata:kMDItemFinderComment, a binary property list
# (reference/XADMaster/XADArchiveParser.m reads it as the comment). The
# lists are Python's plistlib's, which writes a str as CF does
# (reference/notes/CFBinaryPList.c, _appendString): ASCII where every
# character is, UTF-16BE otherwise. Each case: (the attribute's bytes, the
# comment the engine must state as UTF-8 bytes or None, a note).
SPOT_NAME = "com.apple.metadata:kMDItemFinderComment"
SPOT_ASCII = "A Spotlight comment, as Mac OS X 10.5 keeps it."
SPOT_ACCENTS = "Caf\u00e9 M\u00fcller \u00a9 2008, \u00e0 la carte"
SPOT_LACKS = "\u65e5\u672c\u8a9e and \U0001F600, \u20ac 5 \u2260 \u2260"
SPOT_FOLDER = "A folder's Spotlight comment."
SPOT_LONG_A = "".join("%04d" % i for i in range(75))           # 300 chars
SPOT_LONG_U = "\u00e9" * 130                     # 260 UTF-8 bytes: cut to 254
SPOT_HUGE = "x" * 900       # the list ends past the sidecar's first 1,024 B
SPOT_HUGE_U = "\u00e9" * 900                      # the same, as UTF-16
SPOT_LATE = "y" * 900       # after a 700-byte attribute: it starts inside
                            # the first 1,024 bytes and ends far past them
SPOT_PAST = "z" * 100       # after a 1,500-byte attribute: it STARTS past
                            # them (the engine's old window, UNC_AD_WIN)
AD_WIN = 1024
SPOT_ENTRY4 = b"The sidecar's own entry 4, which wins."


def bplist(v):
    import plistlib
    return plistlib.dumps(v, fmt=plistlib.FMT_BINARY)


def utf8_cut(text, cap=255):
    """The engine's cut: whole characters, at most `cap` UTF-8 bytes."""
    out = b""
    for ch in text:
        b = ch.encode("utf-8")
        if len(out) + len(b) > cap:
            break
        out += b
    return out


def spot_cases():
    """{path: (sidecar bytes, wanted comment bytes or None)} for Spot/."""
    fi = finfo(b"TEXT", b"ttxt", 0x0000, 0x10, 0x20)
    di = DINFO + DXINFO

    def side(v, others=(), fin=fi, extra=()):
        xa = sorted([(SPOT_NAME, v)] + list(others))
        return copyfile_sidecar(fin, b"", xa, extra)
    trunc = bplist("A comment cut short")
    pad = [("com.apple.Big", b"\x00" * 700)]
    late = side(bplist(SPOT_LATE), pad)
    past = side(bplist(SPOT_PAST), [("com.apple.Big", b"\x00" * 1500)])
    assert past.find(SPOT_PAST.encode()) >= AD_WIN
    # An ASCII string whose one byte with its top bit set lies past the
    # window: refused, as the same byte inside it is (HighBit).
    high = bytearray(side(bplist(SPOT_HUGE)))
    hat = high.find(SPOT_HUGE.encode()[:300]) + 880
    assert hat >= AD_WIN
    high[hat] = 0x80
    return {
        # Between two other attributes, in copyfile's sorted order.
        "Spot/Ascii": (side(bplist(SPOT_ASCII), [
            ("com.apple.lastuseddate#PS", b"\x01" * 16),
            ("com.apple.quarantine", b"0081;4b8c0e00;Safari;")]),
            SPOT_ASCII.encode()),
        "Spot/Accents": (side(bplist(SPOT_ACCENTS)),
                         SPOT_ACCENTS.encode("utf-8")),
        "Spot/Lacks": (side(bplist(SPOT_LACKS)), SPOT_LACKS.encode("utf-8")),
        "Spot/LongA": (side(bplist(SPOT_LONG_A)),
                       SPOT_LONG_A.encode()[:255]),
        "Spot/LongU": (side(bplist(SPOT_LONG_U)), utf8_cut(SPOT_LONG_U)),
        # Lists that end past the sidecar's first 1,024 bytes (the engine's
        # old window): cut at the engine's 255 bytes (DECISIONS.md 2026-11-07, *the
        # comment the Desktop Manager cut*).
        "Spot/Huge": (side(bplist(SPOT_HUGE)), SPOT_HUGE.encode()[:255]),
        "Spot/HugeU": (side(bplist(SPOT_HUGE_U)), utf8_cut(SPOT_HUGE_U)),
        "Spot/Late": (late, SPOT_LATE.encode()[:255]),
        "Spot/Past": (past, SPOT_PAST.encode()),
        "Spot/HighLate": (bytes(high), None),
        "Spot/Array": (side(bplist(["An array, not a string"])), None),
        "Spot/Number": (side(bplist(1990)), None),
        "Spot/Cut": (side(trunc[:-5]), None),
        # An ASCII string with a byte that is not ASCII, and a UTF-16 one
        # whose only unit is a high surrogate with no low one after it.
        "Spot/HighBit": (side(bplist("x").replace(b"\x51x", b"\x51\x80")),
                         None),
        "Spot/Lone": (side(bplist("\u00e9").replace(b"\x61\x00\xe9",
                                                    b"\x61\xd8\x00")), None),
        "Spot/Both": (side(bplist(SPOT_ASCII), extra=[(4, SPOT_ENTRY4)]),
                      SPOT_ENTRY4),
        "Spot": (side(bplist(SPOT_FOLDER), fin=di),
                 SPOT_FOLDER.encode()),
    }


def sidename(path, macosx):
    d, _, leaf = path.rpartition("/")
    n = (d + "/" if d else "") + "._" + leaf
    return "__MACOSX/" + n if macosx else n


def order(kind):
    """The archive's member order, as (name, is_dir). `zip` and `tar` are
    what `unar` can grade too; the `-edge` kinds hold the cases its
    manifests cannot state (make_manifests.py refuses a name starting
    "._", and every case there leaves one): a sidecar far from its file,
    one naming no file, a file named like a sidecar that is not one."""
    if kind == "zip":
        m = lambda p: sidename(p, True)
        return [("Folder/", 1), ("__MACOSX/", 1), (m("Folder"), 0),
                ("Folder/Doc", 0), ("__MACOSX/Folder/", 1),
                (m("Folder/Doc"), 0),
                ("Folder/Icon", 0), (m("Folder/Icon"), 0),
                (m("Folder/Meta"), 0), ("Folder/Meta", 0),
                ("Folder/Zero", 0), (m("Folder/Zero"), 0)]
    if kind == "zip-edge":
        m = lambda p: sidename(p, True)
        return [("Folder/", 1), ("Folder/Far", 0),
                ("Folder/._NotAD", 0), ("Folder/NotAD", 0),
                ("__MACOSX/", 1), ("__MACOSX/Folder/", 1),
                (m("Folder/Ghost"), 0), (m("Folder/Far"), 0)]
    if kind in ("zip-spot", "tar-spot"):
        z = kind == "zip-spot"
        out = [("Spot/", 1)]
        if z:
            out += [("__MACOSX/", 1), (sidename("Spot", True), 0),
                    ("__MACOSX/Spot/", 1)]
        else:
            out = [(sidename("Spot", False), 0)] + out
        for p in sorted(spot_cases()):
            if p == "Spot":
                continue
            out += [(p, 0), (sidename(p, True), 0)] if z else \
                [(sidename(p, False), 0), (p, 0)]
        return out
    s = lambda p: sidename(p, False)
    if kind == "tar":
        return [(s("Folder"), 0), ("Folder/", 1),
                (s("Folder/Doc"), 0), ("Folder/Doc", 0),
                (s("Folder/Icon"), 0), ("Folder/Icon", 0),
                (s("Folder/Meta"), 0), ("Folder/Meta", 0),
                (s("Folder/Zero"), 0), ("Folder/Zero", 0)]
    # tar-edge: a sidecar AFTER its file is not bsdtar's order and is not
    # paired here (unc_sidecar.c), so Far's comes out as itself.
    return [("Folder/", 1), ("Folder/._NotAD", 0), ("Folder/NotAD", 0),
            (s("Folder/Ghost"), 0), ("Folder/Far", 0), (s("Folder/Far"), 0)]


def build(kind, out):
    data, side = files()
    for p, (b, _w) in spot_cases().items():
        side[p] = b
        if p != "Spot":
            data[p] = ("%s's data fork.\r" % p[5:]).encode() * 3
    with tempfile.TemporaryDirectory() as tmp:
        tree = os.path.join(tmp, "t")
        names = order(kind)
        for n, isdir in names:
            p = os.path.join(tree, n)
            if isdir:
                os.makedirs(p, exist_ok=True)
                continue
            os.makedirs(os.path.dirname(p), exist_ok=True)
            leaf = os.path.basename(n)
            if n == "Folder/._NotAD":
                body = b"Not AppleDouble: a file whose name starts ._\n"
            elif leaf.startswith("._"):
                tgt = n[len("__MACOSX/"):] if n.startswith("__MACOSX/") \
                    else n
                d, _, l = tgt.rpartition("/")
                body = side[(d + "/" if d else "") + l[2:]]
            else:
                body = data[n]
            with open(p, "wb") as f:
                f.write(body)
        for base, dirs, fs in os.walk(tree):
            for x in dirs + fs:
                subprocess.run(["touch", "-t", MTIME, os.path.join(base, x)],
                               check=True, env=dict(os.environ, TZ="UTC"))
        env = dict(os.environ, TZ="UTC")
        lst = [n for n, _ in names]
        arc = os.path.join(tmp, "arc")
        if kind.startswith("zip"):
            # The folder records go in by name, where the list puts them:
            # the Finder writes them, `zip -r` would write them sorted.
            subprocess.run(["zip", "-X", "-q", "-9", arc + ".zip", "-@"],
                           cwd=tree, env=env, check=True,
                           input="\n".join(lst).encode())
            shutil.move(arc + ".zip", out)
        else:
            subprocess.run(["tar", "--format=ustar", "--owner=0", "--group=0",
                            "--numeric-owner", "--no-recursion",
                            "--mtime=1990-01-01 00:00:00 UTC",
                            "-cf", arc + ".tar", "-T", "-"], cwd=tree,
                           env=env, check=True,
                           input="\n".join(lst).encode())
            shutil.move(arc + ".tar", out)


def describe(kind):
    """{emitted name: fields}, and the names that must not be emitted."""
    if kind in ("zip-spot", "tar-spot"):
        return describe_spot(kind)
    data, side = files()
    sha = lambda b: hashlib.sha256(b).hexdigest()
    want = {}
    names = [n.rstrip("/") for n, _ in order(kind)]

    # The lock: every member is written mode 0644 or 0755, and a mode with
    # owner write is "not locked" (the zip and tar readers state it, since
    # 2026-10-17); Meta's sidecar locks it.
    def ent(p, fi=None, fx=None, rs=b"", lock="n", backup="-", comment="-"):
        want[p] = dict(finfo=fi.hex() if fi else "-",
                       fxinfo=fx.hex() if fx else "-", lock=lock,
                       backup=backup, comment=comment,
                       rsrc=sha(rs), rsrc_size=len(rs))

    def ad(p):
        b = side[p]
        roff, rlen = struct.unpack(">II", b[42:50])
        return b[50:66], b[66:82], b[roff:roff + rlen]

    for p in ("Folder/Doc", "Folder/Icon"):
        if p in names:
            ent(p, *ad(p))
    if kind == "zip-edge":
        # Far from its file, and paired all the same: a zip's directory
        # can be searched (src/unc_sidecar.c).
        ent("Folder/Far", *ad("Folder/Far"))
    elif kind == "tar-edge":
        # AFTER its file, which is not bsdtar's order: out as itself.
        ent("Folder/Far")
        ent(sidename("Folder/Far", False))
    if "Folder/Meta" in names:
        ent("Folder/Meta",
            finfo(b"APPL", b"MEta", 0x2000, 0x30, 0x40)[:16],
            struct.pack(">H", 0x0201) + b"\0" * 14, rsrc("Meta"), lock="L",
            # GMT (RFC 1740), so `l --meta` marks it Z.
            backup="%08x" % ((META_DATES[2] + EPOCH_2000) & 0xFFFFFFFF) + "Z",
            comment=COMMENT.hex())
    if "Folder/Zero" in names:
        ent("Folder/Zero")
    if "Folder/NotAD" in names:
        ent("Folder/NotAD")
        ent("Folder/._NotAD")
    fi, fx, _ = ad("Folder")
    if kind in ("zip", "tar"):
        want["Folder"] = dict(finfo=fi.hex(), fxinfo=fx.hex(), lock="n",
                              backup="-", comment="-")
    else:
        want["Folder"] = dict(finfo="-", fxinfo="-", lock="n", backup="-",
                              comment="-")
        ent(sidename("Folder/Ghost", kind == "zip-edge"))
    absent = [n for n in names if n not in want]
    return {"emit": want, "absent": absent}


def describe_spot(kind):
    """The Spotlight cases: every file's Finder info from its sidecar, and
    its comment, UTF-8 (`l --meta` marks it U) except the entry-4 one,
    which is the archive's own bytes."""
    want = {}
    for p, (b, c) in spot_cases().items():
        foff = struct.unpack(">I", b[30:34])[0]
        fi = b[foff:foff + 32]
        cm = "-" if c is None else c.hex() + ("" if c == SPOT_ENTRY4
                                               else "U")
        want[p] = dict(finfo=fi[:16].hex(), fxinfo=fi[16:].hex(), lock="n",
                       backup="-", comment=cm, rsrc=hashlib.sha256(b"")
                       .hexdigest(), rsrc_size=0)
    names = [n.rstrip("/") for n, _ in order(kind)]
    return {"emit": want, "absent": [n for n in names if n not in want]}


KINDS = ("zip", "tar", "zip-edge", "tar-edge", "zip-spot", "tar-spot")


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--kind", choices=KINDS)
    ap.add_argument("-o", "--output")
    ap.add_argument("--describe", choices=KINDS)
    a = ap.parse_args()
    if a.describe:
        json.dump(describe(a.describe), sys.stdout, indent=1, sort_keys=True)
        print()
        return 0
    if not a.kind or not a.output:
        ap.error("--kind and -o, or --describe")
    build(a.kind, os.path.abspath(a.output))
    return 0


if __name__ == "__main__":
    sys.exit(main())
