#!/usr/bin/env python3
"""make_helpers.py — every helper companion/helpers.tsv lists, from one stub build.

    python3 companion/make_helpers.py build/stub/Stub.bin -o DIR
    python3 companion/make_helpers.py build/stub/Stub.bin --zip OUT.zip
    python3 companion/make_helpers.py build/stub/Stub.bin --targz OUT.tar.gz
    python3 companion/make_helpers.py build/stub/Stub.bin --desktop OUT.bin \
        --app dist/MacExtract.bin --dirid N
    python3 companion/make_helpers.py build/stub/Stub.bin --desktop OUT.bin \
        --app dist/MacExtract.bin --mfs

Writes DIR/<name>.bin, one MacBinary per row: the row's creator and types
stamped onto the build by make_stub.stamp, named in its header as the row
names it; tools/make_dist.sh puts them in the "MacExtract Helpers" folder of
both disk images. --zip writes the same twenty-eight as ONE download that
MacExtract itself opens: a zip laid out as the Mac OS X Finder writes one,
`MacExtract Helpers/<name>` (an empty data fork) and its sidecar
`__MACOSX/MacExtract Helpers/._<name>` holding the Finder info and the
resource fork, in copyfile's layout (tools/synth_macosx.py, copyfile_sidecar,
which run_meta.py grades MacExtract on). Fixed times, so the same tree
writes the same bytes. tools/check_helpers.py checks both.

--desktop writes, as MacBinary, the invisible Desktop file make_dist.sh puts
on both disks, so that a Mac without a hard disk finds the helpers on the
MacExtract floppy with it ejected: the Finders of System 3.0 to 7.x keep a
floppy's applications in that file, and the 3.0 Finder registers none on
insertion (DECISIONS.md 2026-11-04, *the floppy that is ready*). N is the
"MacExtract Helpers" folder's catalog ID. It carries every application's
bundle too, as System 6.0.8's Finder files them, because a Finder cannot
write them onto a locked floppy (2026-11-14, *the floppy that works
locked*); `--mfs` writes the 400K's, MacExtract's bundle alone.
"""
import argparse, calendar, gzip, io, os, struct, sys, tarfile, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import make_stub as S                                         # noqa: E402
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "tools"))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "tools", "vmac"))
import synth_macosx as X                                      # noqa: E402
import deskclaim as D                                         # noqa: E402

FOLDER = "MacExtract Helpers"
WHEN = (1990, 1, 1, 0, 0, 0)

TABLE = os.path.join(HERE, "helpers.tsv")


def rows(path=TABLE):
    """(creator, name, types) per row, the codes as four bytes each."""
    out = []
    for line in open(path, encoding="utf-8"):
        if line.startswith("#") or not line.strip():
            continue
        creator, name, _program, types, _source = line.rstrip("\n").split("\t")
        out.append((S.ostype(creator), name,
                    [S.ostype(t) for t in types.split(",")]))
    return out


def helpers(stub):
    """(name, MacBinary) for every row."""
    out = []
    for creator, name, types in rows():
        if len(name.encode("mac_roman")) > 8:
            raise SystemExit(f"make_helpers: {name!r} is over 8 characters")
        out.append((name, S.stamp(stub, creator, types, name)))
    return out


def sidecar(macbin):
    """The copyfile sidecar for a helper: its Finder info (type, creator,
    flags; no position) and its resource fork."""
    h, _d, r = D.macbin_split(macbin)
    flags = (h[73] << 8) | h[101]
    # Entry 8, the file dates (RFC 1740: seconds from 1 January 2000 GMT,
    # signed), before the fork so the zip reader's window holds it
    # (src/unc_sidecar.c, unc_ad_apply): a helper MacExtract extracts keeps
    # make_stub's old creation date, not the moment it was written.
    when = (S.DATE - 3029529600) & 0xFFFFFFFF
    dates = struct.pack(">IIII", when, when, 0x80000000, 0x80000000)
    return X.rfc_sidecar([(9, X.finfo(h[65:69], h[69:73], flags, 0, 0)),
                          (8, dates), (2, r)])


def write_zip(path, stub):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        def put(name, data):
            i = zipfile.ZipInfo(name, WHEN)
            i.compress_type = zipfile.ZIP_DEFLATED
            i.external_attr = (0o40755 << 16 | 0x10) if name.endswith("/") else 0o644 << 16
            z.writestr(i, data)
        put(FOLDER + "/", b"")
        hs = helpers(stub)
        for name, _mb in hs:
            put(f"{FOLDER}/{name}", b"")
        put("__MACOSX/", b"")
        put(f"__MACOSX/{FOLDER}/", b"")
        for name, mb in hs:
            put(f"__MACOSX/{FOLDER}/._{name}", sidecar(mb))


def write_targz(path, stub):
    """--targz: the same folder as one gzipped ustar tar, what the 400K
    floppy carries. The folder, then each helper as its sidecar and then the
    helper itself: tar_side (src/fmt_tar.c) holds a `._name` only when the
    member after it is the file it names, so the pair is written together,
    never the sidecars first. Its data fork is empty, as in the zip. Fixed
    times, owner 0, no names in the gzip header, so the same tree writes the
    same bytes."""
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode="w", format=tarfile.USTAR_FORMAT) as t:
        def put(name, data=b"", isdir=False):
            i = tarfile.TarInfo(name)
            i.mtime = calendar.timegm(WHEN)
            i.uid = i.gid = 0
            i.uname = i.gname = ""
            if isdir:
                i.type, i.mode, i.size = tarfile.DIRTYPE, 0o755, 0
                t.addfile(i)
            else:
                i.mode, i.size = 0o644, len(data)
                t.addfile(i, io.BytesIO(data))
        put(FOLDER + "/", isdir=True)
        for name, mb in sorted(helpers(stub)):
            put(f"{FOLDER}/._{name}", sidecar(mb))
            put(f"{FOLDER}/{name}", b"")
    with open(path, "wb") as f:
        with gzip.GzipFile(filename="", mode="wb", fileobj=f, mtime=0,
                           compresslevel=9) as g:
            g.write(raw.getvalue())


# The Finder's own stamp in the 6-byte signature resource it files beside
# each copied bundle: 77231199, then the BNDL's ID. The same four bytes in
# every copy on a disk System 6.0.8's Finder wrote here (2026-11-14) and on
# Apple's 1991 System 6.0.8 "System Tools" disk (tools/vmac/deskclaim.py,
# add_bundle).
STAMP = bytes.fromhex("77231199")


COLOUR = (b"ICN#", b"icl4", b"icl8", b"ics#", b"ics4", b"ics8")


def bundle_copy(macbin, nid, appl=True):
    """The resources a Finder files in a floppy's Desktop file for one
    application: the BNDL, one FREF copy per FREF, the 6-byte signature,
    all at attributes 0x24, as System 6.0.8's Finder wrote them (measured
    2026-11-14, DECISIONS.md *the floppy that works locked*). The icons
    differ from what any one Finder writes: 6.0.8's files one ICN# per FREF
    and 7.5.5's all six members per FREF (305,517 B for these 26 bundles),
    where this files each DISTINCT icon once, every member the
    application's family has, all at one ID, and points every FREF naming
    it at that copy, as an application's own BNDL does - so System 7 draws
    the colour members on a floppy, for 27 families rather than 128
    (DECISIONS.md 2026-12-04, *the colours the floppy lacked*). Local IDs
    are 1..n in the order the FREFs first name each icon. Resource IDs
    from nid(type), in order: the Finder's are UniqueID's, random, so the
    build picks its own.
    `appl=False` leaves out an 'APPL' FREF and its icon: a helper's
    creator is a real program's, and the Finder would draw the helper's
    icon for it (DECISIONS.md 2026-11-16, *the helper without an
    application icon*); the helpers carry none, so this is their guard."""
    _h, _d, r = D.macbin_split(macbin)
    res, _ = D.rsrc_read(r)
    by = {(t, i): dd for t, i, _a, _n, dd in res}
    bndl = next(dd for t, i, _a, _n, dd in res if t == b"BNDL")
    sig = bndl[:4]
    maps, p = {}, 8
    for _ in range(struct.unpack(">h", bndl[6:8])[0] + 1):
        t = bndl[p:p + 4]
        n = struct.unpack(">h", bndl[p + 4:p + 6])[0] + 1
        maps[t] = [struct.unpack(">hh", bndl[p + 6 + 4 * k:p + 10 + 4 * k]) for k in range(n)]
        p += 6 + 4 * n
    icn_of = dict(maps[b"ICN#"])
    out, icns, frefs = [], [], []
    bid = nid(b"BNDL")
    kept = [(l, r) for l, r in maps[b"FREF"] if appl or by[(b"FREF", r)][:4] != b"APPL"]
    local_of = {}                       # the application's icon ID -> its local ID here
    for _local, rid in kept:
        fr = by[(b"FREF", rid)]
        src = icn_of[struct.unpack(">h", fr[4:6])[0]]
        if src not in local_of:
            local_of[src] = k = len(local_of) + 1
            iid = nid(b"ICN#")
            icns.append((k, iid))
            out += [(t, iid, 0x24, None, by[(t, src)]) for t in COLOUR if (t, src) in by]
        fid = nid(b"FREF")
        frefs.append((len(frefs) + 1, fid))       # the FREF's own local ID, 1..n
        out.append((b"FREF", fid, 0x24, None, fr[:4] + struct.pack(">h", local_of[src]) + fr[6:]))
    body = sig + struct.pack(">hh", 0, 1)
    for t, m in ((b"ICN#", icns), (b"FREF", frefs)):
        body += t + struct.pack(">h", len(m) - 1) + b"".join(struct.pack(">hh", *e) for e in m)
    return [(b"BNDL", bid, 0x24, None, body),
            (sig, 0, 0x24, None, STAMP + struct.pack(">h", bid))] + out


def volume_apps(app, stub, dirid):
    """desktop()'s list for a floppy: MacExtract at the root (ID 2) and
    every helper in the folder whose catalog ID is `dirid`."""
    return [(app, 2)] + [(mb, dirid) for _n, mb in helpers(stub)]


def desktop(apps, appl=True):
    """The Desktop file, as MacBinary: 'STR ' 0 "Finder 1.0", attribute
    $04, as System 3.0's Finder writes it on a floppy (measured, the same
    entry); 'APPL' 0 listing each application with the catalog ID of its
    folder, in the layout tools/vmac/deskclaim.py measured off System
    6.0.8's (appl_build); and each one's bundle as bundle_copy() files it,
    which System 6.0.8's Finder does on an unlocked floppy and nothing can
    on a locked one, with an 'APPL' icon for MacExtract alone. `apps` is
    [(MacBinary, dirid)], MacExtract first.
    `appl=False` leaves the 'APPL' list out, as on an MFS floppy, where
    neither 3.0's Finder nor 6.0.8's writes one (measured 2026-11-14).
    Type FNDR, creator ERIK, invisible, as the Finder's own."""
    counter = {}

    def nid(t):
        counter[t] = counter.get(t, 999) + 1
        return counter[t]
    ents, copies = [], []
    for k, (mb, dirid) in enumerate(apps):
        h = mb[:128]
        ents.append((h[69:73], dirid, h[2:2 + h[1]]))
        copies += bundle_copy(mb, nid, appl=k == 0)
    res = [(b"STR ", 0, 0x04, None, b"\nFinder 1.0")]
    if appl:
        res.append((b"APPL", 0, 0x04, None, D.appl_build(ents)))
    res += copies
    h = bytearray(128)
    n = b"Desktop"
    h[1] = len(n)
    h[2:2 + len(n)] = n
    h[65:73] = b"FNDRERIK"
    h[73] = 0x40                                   # invisible ($4000)
    return D.macbin_join(bytes(h), b"", D.rsrc_write(res, 0))


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("stub", nargs="?", help="the stub build's MacBinary (Stub.bin)")
    ap.add_argument("-o", "--outdir")
    ap.add_argument("--zip")
    ap.add_argument("--targz", help="the helpers folder as a gzipped tar (the 400K floppy's)")
    ap.add_argument("--desktop")
    ap.add_argument("--dirid", type=int)
    ap.add_argument("--app", help="MacExtract's MacBinary, for --desktop")
    ap.add_argument("--mfs", action="store_true",
                    help="--desktop for the MFS floppy: MacExtract alone, no 'APPL' list")
    a = ap.parse_args()
    stub = open(a.stub, "rb").read()
    if a.desktop:
        app = open(a.app, "rb").read()
        d = desktop([(app, 2)], appl=False) if a.mfs else desktop(volume_apps(app, stub, a.dirid))
        open(a.desktop, "wb").write(d)
        return
    if a.outdir:
        os.makedirs(a.outdir, exist_ok=True)
        for name, mb in helpers(stub):
            open(os.path.join(a.outdir, name + ".bin"), "wb").write(mb)
        print(f"make_helpers: {len(rows())} helpers in {a.outdir}")
    if a.zip:
        write_zip(a.zip, stub)
        print(f"make_helpers: {a.zip}, {os.path.getsize(a.zip)} B")
    if a.targz:
        write_targz(a.targz, stub)
        print(f"make_helpers: {a.targz}, {os.path.getsize(a.targz)} B")


if __name__ == "__main__":
    main()
