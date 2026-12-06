#!/usr/bin/env python3
"""make_sit.py - write a classic StuffIt archive (the 1.5.1 container,
version 2), deterministically, from a tree of MacBinary files.

    python3 tools/make_sit.py OUT.sit DIR [--flags NAME=0x0400 ...]
                              [--date SECONDS] [--store]

DIR's own name becomes the archive's one top-level folder; each
subdirectory a folder inside it, nested as deep as the tree goes; each
file a MacBinary (I or II) whose header names the entry and gives its
type, creator and Finder flags, its two forks the entry's. Entries go in
the order the Finder lists them, by name, case-insensitive. `--flags`
sets a folder's Finder flags (frFlags), by its path from DIR's parent
with ':' between names; folders are 0 otherwise. tools/make_dist.sh
writes dist/MacExtract.sit with it (DECISIONS.md 2026-12-06, *the
MacExtract folder as a StuffIt archive*).

Every byte is fixed by the input: no clock is read, and every entry's
creation and modification date is DATE (--date, Mac seconds; default
below). A MacBinary's own dates are ignored, because make_dist's change
at every build.

THE CONTAINER. Sources, in the order they decide a field:
- reference/macutils/macunpack/sit.h: the 22-byte archive header ('SIT!'
  @0, the entry count @4, the archive length @6, 'rLau' @10, the version
  @14) and the 112-byte entry header (methods @0 and @1, the name as a
  Pascal string @2, type @66, creator @70, Finder flags @74, dates @76
  and @80, the four fork lengths @84..99, the fork CRCs @100 and @102,
  the header CRC @110); method 0 stored, 2 LZC, 32 a folder's start and
  33 its end; the resource fork's data before the data fork's. sit.c's
  sit() counts @4 in top-level entries: a folder's contents are read by
  sit_folder() up to its end marker.
- reference/XADMaster/XADStuffItParser.m: the name field 31 bytes, @34
  its CRC, @48 a folder's item count and @50/@54/@58/@62 the previous,
  next, parent and first-child links (SITFH_* comments); the header CRC
  over bytes 0..109 and each fork's over its uncompressed bytes, both
  CRC-16 with table a001 started at 0 (XADCalculateCRC, IBMCRC16, not
  conditioned); method 2 is XADCompressHandle with flags 0x8e.
- reference/notes/StuffIt.md: version 1 for StuffIt 1.5.x and before, 2
  for 1.6 to 4.5.
- MEASURED, where no source says (FORMATS.md, *Finder info in the
  archive*; DECISIONS.md 2026-10-17, *the window StuffIt kept in the
  name*, and 2026-11-22, *the edge Aladdin's reader drew*): StuffIt
  Expander 4.0.2 restores a folder's frFlags @74 and frView @68 only from
  a version-2 archive, so this writes version 2 - the folder's custom icon
  is its frFlags' 0x0400; it calls an archive whose header size @16 is not
  22 damaged; it walks a folder by its links. The links' meaning was read
  off the corpus's version-2 archives, offsets counted from the archive's
  first byte: a first child's previous link is its parent's start header, a last
  child's next link is its parent's end marker, the top-level folder's
  previous, next and parent links are 0, a folder's start header carries
  its uncompressed total @88 and the bytes from the end of its start
  header to the end of its end marker @96, and its end marker repeats the
  start header with methods 33, @48 1, the last child as its previous
  link, 0 as its next, the folder it closes as its parent, and @96 112
  less (ACInfo_Comm.sit.bin, RTF->TeX, sitopt-wild-DNAnalyze.sit). @34 is
  left 0, as Deluxe 2.0.1 leaves it: Expander then restores no position,
  rectangle or lock, so no file's position is stored and a file's inited
  flag (0x0100) is cleared, which Expander does too where it restores no
  position (FORMATS.md, the same table). Bytes 15 and 20-21 of the archive
  header are 0, unexplained in the corpus and accepted by Expander 4.0.2
  at 0 (*the edge Aladdin's reader drew*). frView @68 is 0x0100, icon
  view, as tools/make_dist.sh sets it on the floppies' folders.

METHOD 2, written here as the stream XADCompressHandle (flags 0x8e: block
mode, 14-bit codes) and macutils' de_compress(ibytes, 14) read, which is
Unix compress's without its 3-byte header: LZW over bytes, codes 0..255
the bytes themselves, 256 the table clear (never written here), new
entries from 257; codes packed least significant bit first, 9 bits wide
at first. The reader adds an entry after every code but the first, and
before reading a code widens it by one bit when its next free entry
exceeds the widest code of the current width (511 at 9 bits, ... ;
at 14 bits never again, the table full at 16,384 entries). It reads
codes eight at a time from a buffer of `width` bytes, and starts a new
buffer when it widens: so the codes of one width go in groups of eight,
and a group cut short by a widening is padded with zero bits to `width`
bytes. The last group is not padded, which would read as more codes. A
fork is written with method 2 only where that is smaller than storing
it (method 0). `selftest()` decodes every stream it writes with its own
reader of the same rules before the archive is written.

0BSD (LICENSE): written here from the layouts and rules cited above; no
code is transcribed from either reference.
"""
import argparse
import os
import struct
import sys

# 2026-12-06 00:00:00 in Mac seconds (since 1904-01-01): the day this
# writer was made. A fixed value, so two builds of the same input agree.
DATE = 3879360000

INITED = 0x0100
FOLDER_VIEW = 0x0100
START, END = 0x20, 0x21
STORED, LZC = 0, 2
MAXBITS = 14


def crc16(data, crc=0):
    """CRC-16 with table a001 (reflected 0x8005), started at 0."""
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xA001 if crc & 1 else crc >> 1
    return crc


# ------------------------------------------------------------------ LZW

def width_for(free):
    """The code width the reader uses when its next free entry is `free`."""
    n = 9
    while n < MAXBITS and free > (1 << n) - 1:
        n += 1
    return n


def lzc_codes(data):
    """LZW codes of `data`, each with the width the reader reads it at."""
    table = {bytes([i]): i for i in range(256)}
    nxt = 257                          # the next entry the writer adds
    out = []
    w = b""
    for b in data:
        wc = w + bytes([b])
        if wc in table:
            w = wc
            continue
        out.append(table[w])
        if nxt < 1 << 14:
            table[wc] = nxt
            nxt += 1
        w = bytes([b])
    if w:
        out.append(table[w])
    # The reader's free entry when it reads code k: 257 for k = 0 and 1,
    # one more for each code after, never past 16,384.
    return [(c, width_for(min(257 + max(0, k - 1), 1 << 14)))
            for k, c in enumerate(out)]


def lzc_pack(codes):
    """Groups of eight codes per width, LSB first; a group cut short by a
    widening padded to `width` bytes, the last group not."""
    out = bytearray()
    i = 0
    while i < len(codes):
        width = codes[i][1]
        group = []
        while i < len(codes) and len(group) < 8 and codes[i][1] == width:
            group.append(codes[i][0])
            i += 1
        acc = nbits = 0
        for c in group:
            acc |= c << nbits
            nbits += width
        nbytes = (nbits + 7) // 8 if i == len(codes) else width
        out += acc.to_bytes(width, "little")[:nbytes]
    return bytes(out)


def lzc_compress(data):
    return lzc_pack(lzc_codes(data))


def lzc_decompress(comp, outlen):
    """This writer's own reader of the rules in the docstring, for
    selftest(): not the engine's, not either reference's."""
    table = [bytes([i]) for i in range(256)] + [b""]
    free, width = 257, 9
    pos, buf, boff, first = 0, b"", 0, True
    out = bytearray()
    prev = None
    while len(out) < outlen:
        maxcode = (1 << width) - 1 if width < MAXBITS else 1 << MAXBITS
        newwidth = width + 1 if free > maxcode else width
        if boff + newwidth > len(buf) * 8 or newwidth != width:
            width = newwidth
            buf = comp[pos:pos + width]
            pos += len(buf)
            boff = 0
            if len(buf) * 8 < width:
                raise ValueError("lzc: stream ends early")
        v = int.from_bytes(buf, "little") >> boff & ((1 << width) - 1)
        boff += width
        if first:
            ent = table[v]
            first = False
        else:
            if v < free:
                ent = table[v]
                add = prev + ent[:1]
            elif v == free:
                add = prev + prev[:1]
                ent = add
            else:
                raise ValueError("lzc: code %d past the table" % v)
            if free < 1 << MAXBITS:
                table.append(add)
                free += 1
        out += ent
        prev = ent
    return bytes(out[:outlen])


# ------------------------------------------------------------- the tree

def macbinary(path):
    b = open(path, "rb").read()
    if len(b) < 128 or b[0] != 0 or not 1 <= b[1] <= 63:
        raise SystemExit("make_sit: %s: not a MacBinary" % path)
    name = b[2:2 + b[1]]
    dl, rl = struct.unpack(">II", b[83:91])
    data = b[128:128 + dl]
    roff = 128 + (dl + 127) // 128 * 128
    rsrc = b[roff:roff + rl]
    if len(data) != dl or len(rsrc) != rl:
        raise SystemExit("make_sit: %s: forks shorter than the header" % path)
    flags = b[73] << 8 | b[101]          # MacBinary II: high byte @73, low @101
    return {"name": name, "type": b[65:69], "creator": b[69:73],
            "flags": flags & ~INITED, "data": data, "rsrc": rsrc}


def mac_key(name):
    return name.lower()


def tree(path, macname):
    """A folder: its name and its children, sorted as the Finder lists
    them."""
    kids = []
    for n in os.listdir(path):
        p = os.path.join(path, n)
        if os.path.isdir(p):
            kids.append(tree(p, n.encode("mac_roman")))
        else:
            kids.append(macbinary(p))
    kids.sort(key=lambda k: mac_key(k["name"]))
    names = [k["name"] for k in kids]
    if len(set(map(mac_key, names))) != len(names):
        raise SystemExit("make_sit: two items named alike in %s" % path)
    return {"name": macname, "kids": kids}


# -------------------------------------------------------------- writing

def header(e, m_rsrc, m_data, lens, crcs, flags, ftype=b"\0" * 4,
           creator=b"\0" * 4, view=0, count=0, links=(0, 0, 0, 0)):
    h = bytearray(112)
    h[0], h[1] = m_rsrc, m_data
    if not 1 <= len(e["name"]) <= 31:
        raise SystemExit("make_sit: %r: a name is 1 to 31 bytes" % e["name"])
    h[2] = len(e["name"])
    h[3:3 + len(e["name"])] = e["name"]
    struct.pack_into(">H", h, 48, count)
    struct.pack_into(">IIIi", h, 50, *links)
    if view:
        struct.pack_into(">H", h, 68, view)
    else:
        h[66:70], h[70:74] = ftype, creator
    struct.pack_into(">HII", h, 74, flags, DATE, DATE)
    struct.pack_into(">IIII", h, 84, *lens)
    struct.pack_into(">HH", h, 100, *crcs)
    return h


def seal(h):
    struct.pack_into(">H", h, 110, crc16(bytes(h[:110])))
    return bytes(h)


def fork(data, store):
    if not data:
        return STORED, b""
    if not store:
        comp = lzc_compress(data)
        if len(comp) < len(data):
            return LZC, comp
    return STORED, data


def write(top, folder_flags, store):
    """Lay out every entry, then fill in the links, which point forward."""
    out = bytearray(22)
    recs = []          # (offset, header bytearray, entry, parent rec index)

    def walk(e, parent, path):
        off = len(out)
        if "kids" in e:
            flags = folder_flags.pop(path, 0)
            h = header(e, START, START, (0, 0, 0, 0), (0, 0), flags,
                       view=FOLDER_VIEW, count=len(e["kids"]))
            out.extend(h)
            me = len(recs)
            recs.append([off, h, e, parent, None])
            kids = [walk(k, me, path + b":" + k["name"]) for k in e["kids"]]
            end = len(out)
            out.extend(bytes(112))
            recs[me][4] = (end, kids)
            return me
        mr, rc = fork(e["rsrc"], store)
        md, dc = fork(e["data"], store)
        h = header(e, mr, md, (len(e["rsrc"]), len(e["data"]), len(rc), len(dc)),
                   (crc16(e["rsrc"]), crc16(e["data"])), e["flags"],
                   ftype=e["type"], creator=e["creator"])
        out.extend(h)
        out.extend(rc + dc)
        recs.append([off, h, e, parent, None])
        return len(recs) - 1

    walk(top, None, top["name"])
    if folder_flags:
        raise SystemExit("make_sit: no folder %s"
                         % ", ".join(p.decode("mac_roman") for p in folder_flags))

    def ulen(e):
        if "kids" in e:
            return sum(ulen(k) for k in e["kids"])
        return len(e["rsrc"]) + len(e["data"])

    # Links: previous, next, parent, first child (XADStuffItParser.m's
    # SITFH_PREVOFFS .. SITFH_CHILDOFFS), as the module docstring says.
    for i, (off, h, e, parent, fold) in enumerate(recs):
        if parent is None:
            prev = nxt = par = 0
        else:
            sibs = recs[parent][4][1]
            k = sibs.index(i)
            par = recs[parent][0]
            prev = recs[sibs[k - 1]][0] if k else par
            nxt = recs[sibs[k + 1]][0] if k + 1 < len(sibs) else recs[parent][4][0]
        child = recs[fold[1][0]][0] if fold and fold[1] else 0
        struct.pack_into(">IIIi", h, 50, prev, nxt, par, child)
        if fold:
            end, kids = fold
            struct.pack_into(">II", h, 88, ulen(e), end + 112 - (off + 112))
            out[off:off + 112] = seal(h)
            m = bytearray(h)
            m[0] = m[1] = END
            struct.pack_into(">H", m, 48, 1)
            last = recs[kids[-1]][0] if kids else off
            struct.pack_into(">III", m, 50, last, 0, off)
            struct.pack_into(">I", m, 96, end - (off + 112))
            out[end:end + 112] = seal(m)
        else:
            out[off:off + 112] = seal(h)

    out[0:4] = b"SIT!"
    struct.pack_into(">HI", out, 4, 1, len(out))
    out[10:14] = b"rLau"
    out[14] = 2
    struct.pack_into(">I", out, 16, 22)
    return bytes(out)


# ------------------------------------------------------------ checking

def selftest(arc):
    """Walk the archive as written, sequentially, and decode every fork
    with lzc_decompress(); every CRC must hold and every link must point
    at a header. Returns the number of entries."""
    tot = struct.unpack(">I", arc[6:10])[0]
    assert arc[:4] == b"SIT!" and arc[10:14] == b"rLau" and tot == len(arc)
    pos, n, heads = 22, 0, set()
    links = []
    while pos < tot:
        h = arc[pos:pos + 112]
        assert crc16(h[:110]) == struct.unpack(">H", h[110:112])[0], pos
        heads.add(pos)
        links.append(struct.unpack(">IIIi", h[50:66]) + (h[0],))
        n += 1
        pos += 112
        if h[0] in (START, END):
            continue
        rl, dl, rc, dc = struct.unpack(">IIII", h[84:100])
        for m, ulen_, clen, want in ((h[0], rl, rc, h[100:102]),
                                     (h[1], dl, dc, h[102:104])):
            raw = arc[pos:pos + clen]
            got = lzc_decompress(raw, ulen_) if m == LZC else raw
            assert len(got) == ulen_ and crc16(got) == struct.unpack(">H", want)[0], pos
            pos += clen
    assert pos == tot
    for prev, nxt, par, child, m in links:
        for v in (prev, nxt, par) + ((child,) if m == START else ()):
            assert v == 0 or v in heads, v
    return n


def selftest_lzc():
    """The writer against its reader over the cases that matter: every
    width, the table full, a KwKwK code, one byte, and nothing."""
    import random
    rnd = random.Random(1)
    cases = [b"a", b"abababababababab", bytes(range(256)) * 3,
             bytes(rnd.randrange(4) for _ in range(200000)),
             bytes(rnd.randrange(256) for _ in range(40000))]
    for c in cases:
        assert lzc_decompress(lzc_compress(c), len(c)) == c


def main():
    global DATE
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("dir")
    ap.add_argument("--flags", action="append", default=[],
                    help="PATH=HEX: a folder's Finder flags")
    ap.add_argument("--date", type=int, default=DATE)
    ap.add_argument("--store", action="store_true",
                    help="method 0 for every fork")
    a = ap.parse_args()
    DATE = a.date
    ff = {}
    for s in a.flags:
        p, v = s.rsplit("=", 1)
        ff[p.encode("mac_roman")] = int(v, 0)
    d = os.path.normpath(a.dir)
    top = tree(d, os.path.basename(d).encode("mac_roman"))
    selftest_lzc()
    arc = write(top, ff, a.store)
    n = selftest(arc)
    open(a.out, "wb").write(arc)
    print("make_sit: %s: %d entries, %d B" % (a.out, n, len(arc)))


if __name__ == "__main__":
    main()
