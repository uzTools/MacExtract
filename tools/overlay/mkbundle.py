#!/usr/bin/env python3
"""mkbundle.py — the seventeen overlay images as ONE resource.

**One read at launch, while the boot disk is certainly still in**, and then
everything the archive cannot want is thrown away before the engine asks for
memory: on a Mac Plus with one drive the application's own floppy may have
been swapped by the time the archive is chosen (FORMATS.md, *Overlays*). One
resource rather than one an image because each `GetResource` is a read, and
the whole point is to pay for the disk once.

Layout — chosen so the shim can find an image without a parser:

    +0  uint16  how many images are in memory: all of them, as written
    +2  uint16  how many there are
    +4  per entry, 12 bytes each, in the order of the offsets:
            uint16 id        the OVL_ID_* the image answers to
            uint8  uses      the shared images it calls: its own byte 2
                             (tools/overlay/mkoverlay.sh)
            uint8  keeps     0; the release counts in it
            uint32 offset    from the start of the resource
            uint16 unpacked  the image's length, or 0 for one not packed
            uint16 length    of its bytes here
        then the images, each aligned to 4.

The decoders are PACKED, one by one (tools/overlay/ovlpack.c, which has the
format), with the bundle's first image as their dictionary; that image, which
unpacks them (mac/ovl_part.inc.c), and what runs before an archive's format is
known are not (RAW, below). DECISIONS.md 2026-12-29, *the decoders packed in
the bundle*. Each stream is unpacked here again by a second program, `unpack`,
which also holds it to PART_MARGIN: how far past its own end an image unpacked
over its packed bytes needs those to reach.

The ORDER is what a Macintosh short of memory reads first and gives up last
(mac/ovl_part.inc.c): the image that reads the others, what runs before an
archive's format is known (EARLY, below), the set code, the decoders of the
commonest archives (COMMON), and the rest by their ids. A dialog takes images
back from the end, and stops at the destination dialog's own.

`--first` writes the resource that is read where the bundle does not fit: the
same bytes cut after the first image, and a count that says so.

All big-endian, which is both the 68000's order and this project's rule about
byte-wise reads.

    tools/overlay/mkbundle.py out.r  OVL_ID_CRYPT:image.bin  OVL_ID_LZH:...

Ids are NAMES, resolved from overlay.h by tools/overlay/ovlid.py: the
directory this writes is what the shim searches with the OVL_ID_* constants,
so a number written here would be a second copy of that table, and a
disagreement between the two is a run-time miss rather than a build error.
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ovlid
import unc_images  # noqa: E402  (ovlid.py puts tools/ on the path)

FIRST = "PIECES"
# The sniffer after the dialog, which it is done with by then: what is lent to
# the dialog goes from the end.
EARLY = ["CRC32", "CRCARC", "CRCXM", "PLAN", "DESTDLG", "SNIFF", "SEGRUN",
         "SEGSETUP"]
# Each with the shared images it calls (src/unc_images.h, UNC_IMAGE_USES).
COMMON = ["STUFFIT", "SITDEC", "SIT13", "CPT", "BINHEX", "MACBIN", "SIT5",
          "ARSENIC", "CRYPT"]


# Not packed: called at every launch, or beside a dialog that wants the memory
# unpacking would take.
RAW = [FIRST] + EARLY
# mac/ovl_part.inc.c has both, PART_MARGIN and PART_DICT_LESS: the room past an
# image unpacked in place, and what of the first image's end is no dictionary,
# its .data, which changes (mkoverlay.sh holds that to less).
MARGIN = 32
DICT_LESS = 64


def unpack(src, size, dictionary):
    """The image, and how far writing it came to overtake reading it."""
    out = bytearray(dictionary)
    end = len(out) + size
    at, bits, left, over = 0, 0, 0, 0

    def byte():
        nonlocal at
        at += 1
        return src[at - 1]

    def bit():
        nonlocal bits, left
        if left == 0:
            bits, left = byte(), 8
        left -= 1
        return bits >> left & 1

    def gamma(v=1, first=None):
        while not (bit() if first is None else first):
            first = None
            v = v * 2 + bit()
        return v

    off, literal = 1, False
    while len(out) < end:
        if bit():
            high = gamma()
            c = byte()
            off = ((high - 1) << 7 | c >> 1) + 1
            n, literal = gamma(first=c & 1) + 1, False
        else:
            n, literal = gamma(), not literal
            if literal:
                out += src[at:at + n]
                at += n
        if not literal:
            for _ in range(n):
                out.append(out[-off])
        over = max(over, (len(out) - end) - (at - len(src)))
    if at != len(src) or len(out) != end:
        raise SystemExit("mkbundle: a packed image does not end where it should")
    return bytes(out[len(dictionary):]), over


def pack_all(items):
    """{id: packed bytes} for every image but RAW's."""
    raw = [ovlid.resolve("OVL_ID_" + n) for n in RAW]
    first = [img for sid, img in items if sid == raw[0]]
    dictionary = first[0][:-DICT_LESS] if first else b""
    d = tempfile.mkdtemp()
    done = {}
    try:
        tool = os.path.join(d, "ovlpack")
        subprocess.check_call(
            [os.environ.get("HOSTCC", "cc"), "-O2", "-o", tool,
             os.path.join(os.path.dirname(os.path.abspath(__file__)),
                          "ovlpack.c")])
        with open(os.path.join(d, "dict"), "wb") as f:
            f.write(dictionary)
        run = []
        for sid, img in items:
            if sid in raw:
                continue
            names = [os.path.join(d, n) for n in
                     ("dict", "in%d" % sid, "out%d" % sid)]
            with open(names[1], "wb") as f:
                f.write(img)
            run.append((sid, img, names[2], subprocess.Popen([tool] + names)))
        for sid, img, name, job in run:
            if job.wait() != 0:
                raise SystemExit("mkbundle: image %d was not packed" % sid)
            with open(name, "rb") as f:
                done[sid] = f.read()
            back, over = unpack(done[sid], len(img), dictionary)
            if back != img:
                raise SystemExit("mkbundle: image %d does not unpack" % sid)
            # Three bytes of alignment and one to read at an even address.
            if over + 4 > MARGIN or not 256 <= len(img) <= 32768 or \
                    len(img) & 1 or len(done[sid]) >= len(img):
                raise SystemExit("mkbundle: image %d, %d B packed to %d, wants "
                                 "%d B past its end: mac/ovl_part.inc.c cannot"
                                 % (sid, len(img), len(done[sid]), over))
    finally:
        shutil.rmtree(d)
    return done


def order():
    """Every image's id, in the bundle's order."""
    ids, uses = unc_images.images(), unc_images.uses()
    head = [ids[n] for n in [FIRST] + EARLY]
    for n in COMMON:
        head += [ids[i] for i in [n] + uses.get(n, []) if ids[i] not in head]
    return head + sorted(i for i in ids.values() if i not in head)


def rez(out, name, title, blob):
    with open(out, "w") as f:
        f.write("/* GENERATED by tools/overlay/mkbundle.py — do not edit. */\n")
        f.write('data \'OVLY\' (%d, "%s") {\n' % (ovlid.resolve(name), title))
        hexed = blob.hex()
        for i in range(0, len(hexed), 64):
            f.write('    $"%s"\n' % hexed[i:i + 64])
        f.write("};\n")


def main():
    if len(sys.argv) < 3:
        print(__doc__.strip().split("\n")[-1], file=sys.stderr)
        return 2
    out = sys.argv[1]
    # --bin <path> writes the bundle's RAW bytes as well as the Rez source.
    # tests/run_overlay_host.sh needs the bytes: its mock Resource Manager
    # serves them to the real eager loader, and a second implementation of
    # this layout inside the harness is the one thing that would make that
    # lane grade something other than what the Macintosh reads.
    raw = None
    argv = sys.argv[2:]
    # The same for `--first`, whose raw bytes go beside it in both cases.
    first = None
    while len(argv) >= 2 and argv[0] in ("--bin", "--first"):
        if argv[0] == "--bin":
            raw = argv[1]
        else:
            first = argv[1]
        argv = argv[2:]
    items = []
    for arg in argv:
        sid, path = arg.split(":", 1)
        with open(path, "rb") as f:
            items.append((ovlid.resolve(sid), f.read()))
    items.sort(key=lambda i, o=order(): o.index(i[0]))

    packed = pack_all(items)
    head = 4 + 12 * len(items)
    off = head
    dir_bytes, body = b"", b""
    for sid, img in items:
        body_img = packed.get(sid, img)
        pad = (-len(body_img)) % 4
        dir_bytes += struct.pack(">HBBIHH", sid, img[2], 0, off,
                                 len(img) if sid in packed else 0,
                                 len(body_img))
        body += body_img + b"\0" * pad
        off += len(body_img) + pad
    if len(items) > 255:
        raise SystemExit("mkbundle: mac/ovl_part.inc.c counts in a byte")
    blob = struct.pack(">HH", len(items), len(items)) + dir_bytes + body

    if raw:
        with open(raw, "wb") as f:
            f.write(blob)
    rez(out, "OVL_ID_BUNDLE", "overlay bundle", blob)
    if first:
        # The host lane's bundle has no shell image: the directory alone.
        n = int(items[0][0] == ovlid.resolve("OVL_ID_" + FIRST))
        part = struct.pack(">H", n) + blob[2:head + n * (len(items[0][1]) + 3
                                                         & ~3)]
        rez(first, "OVL_ID_FIRST", "overlay loader", part)
        with open(os.path.splitext(first)[0] + ".bin", "wb") as f:
            f.write(part)
    print("mkbundle: %s — %d image(s), %d B; %d of them packed, %d B in %d" %
          (out, len(items), len(blob), len(packed),
           sum(len(i) for s, i in items if s in packed),
           sum(map(len, packed.values()))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
