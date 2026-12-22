#!/usr/bin/env python3
"""Check that the three CRC tables (src/unc_crc_*.c) ARE their polynomials.

The tables were transcribed from reference/XADMaster/CRC.m and
reference/macutils, and the file said all along that they were
"generated mechanically from the polynomials".  Nothing checked that.
This does: it rebuilds each table from the polynomial the PUBLISHED
description states, compares it entry for entry with what the source
carries, and asserts the standard check value.  A table that is one
entry off, or a polynomial someone edited, fails here.

Where each polynomial is published, none of it from an implementation:

  * CRC-16/XMODEM, poly 0x1021, init 0x0000, MSB-first, no final xor.
    reference/notes/binhex40_lewis.txt, section "CRCs", states the
    bitwise algorithm step by step: shift the register left, xor the
    polynomial when the bit shifted out was 1.  Used by MacBinary
    II/III, BinHex 4 and PackIt.

  * CRC-32, poly 0x04C11DB7 reflected -> table constant 0xEDB88320.
    reference/notes/zip_appnote.txt states the polynomial and the
    0xdebb20e3 residue.  Used by zip, gzip, Arsenic and Compact Pro.

  * CRC-16/ARC, poly 0x8005 reflected -> 0xA001, init 0, no final xor.
    reference/deark/modules/... and reference/lhasa each BUILD this
    table from 0xA001 rather than listing it; the polynomial is the
    same 0x8005 every description of ARC's CRC gives.  Used by
    StuffIt classic's header and fork CRCs.

  * The MacBinary probe's bit-at-a-time CRC-16/XMODEM
    (src/fmt_macbinary_probe.c, mb_crc): the one CRC the resident build
    still computes (the probe is resident for two images), with no table.
    The check compiles that function with `cc` and runs it on the check
    value and on 4,000 seeded buffers against the table-driven result of
    the polynomial above.

  * The ciphers' image's four-bit versions (tools/overlay/ovl_crcsmall.c, 16
    entries a table): each table rebuilt from the same polynomial, and the
    two functions compiled with `cc` and run against the byte-wide ones on
    4,000 seeded buffers from seeded starting values, so a four-bit loop
    that disagreed with the byte-wide one on any input would show.

Run standalone, or from ci.sh.  --selftest proves it can fail.
"""

import re
import sys
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC_X = ROOT / "src" / "unc_crc_xmodem.c"
SRC_A = ROOT / "src" / "unc_crc_arc.c"
SRC_32 = ROOT / "src" / "unc_crc_32.c"
SRCS = [SRC_X, SRC_A, SRC_32]
MB_SRC = ROOT / "src" / "fmt_macbinary_probe.c"
SMALL_SRC = ROOT / "tools" / "overlay" / "ovl_crcsmall.c"


def gen_msb16(poly):
    """MSB-first 16-bit table, the shape binhex40_lewis.txt describes."""
    t = []
    for n in range(256):
        c = n << 8
        for _ in range(8):
            c = ((c << 1) ^ poly) & 0xFFFF if c & 0x8000 else (c << 1) & 0xFFFF
        t.append(c)
    return t


def gen_reflected(poly, width):
    """Reflected table: CRC-32 with 0xEDB88320, CRC-16/ARC with 0xA001."""
    mask = (1 << width) - 1
    t = []
    for n in range(256):
        c = n
        for _ in range(8):
            c = ((c >> 1) ^ poly) if c & 1 else (c >> 1)
            c &= mask
        t.append(c)
    return t


def crc_msb16(table, data, init=0):
    c = init
    for b in data:
        c = ((c << 8) ^ table[((c >> 8) ^ b) & 0xFF]) & 0xFFFF
    return c


def crc_reflected(table, data, init, width):
    mask = (1 << width) - 1
    c = init
    for b in data:
        c = (table[(c ^ b) & 0xFF] ^ (c >> 8)) & mask
    return c


def parse_table(text, name, size=256):
    """Pull `static const ... name[size] = { ... };` out of the source."""
    m = re.search(r"\b" + re.escape(name) + r"\[%d\]\s*=\s*\{(.*?)\};" % size,
                  text, re.S)
    if not m:
        raise SystemExit("check_crc_tables: %s not found" % name)
    vals = [int(v, 16) for v in re.findall(r"0x([0-9a-fA-F]+)", m.group(1))]
    if len(vals) != size:
        raise SystemExit("check_crc_tables: %s has %d entries, want %d"
                         % (name, len(vals), size))
    return vals


def build_mb_crc(poly="0x1021u"):
    """The probe's mb_crc, cut out of its source, compiled with the system
    cc into a shared object and returned as a Python callable.  `poly`
    replaces the literal so the selftest can bend it."""
    import ctypes
    import subprocess
    import tempfile
    text = MB_SRC.read_text()
    m = re.search(r"static uint16_t mb_crc\(.*?\n}\n", text, re.S)
    if not m:
        raise SystemExit("check_crc_tables: mb_crc not found in %s" % MB_SRC)
    body = m.group(0).replace("0x1021u", poly, 1)
    if poly in ("0x1021u",) and body != m.group(0):
        raise SystemExit("check_crc_tables: mb_crc's polynomial changed")
    (ROOT / ".tmp").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=str(ROOT / ".tmp")) as d:
        src = pathlib.Path(d) / "mbcrc.c"
        src.write_text("#include <stdint.h>\n" + body.replace(
            "static uint16_t mb_crc", "uint16_t mb_crc_test") + "\n")
        so = pathlib.Path(d) / "mbcrc.so"
        subprocess.run(["cc", "-std=c99", "-shared", "-fPIC", "-o", str(so),
                        str(src)], check=True)
        lib = ctypes.CDLL(str(so))
    lib.mb_crc_test.restype = ctypes.c_uint16
    lib.mb_crc_test.argtypes = [ctypes.c_char_p, ctypes.c_int32]
    return lambda data: lib.mb_crc_test(bytes(data), len(data))


def gen_nibble(poly, width, msb):
    """The four-bit table of a polynomial: entry i is i, in the register's
    top nibble for an MSB-first CRC and its bottom one for a reflected CRC,
    shifted out four bits through the polynomial."""
    t = []
    mask = (1 << width) - 1
    for n in range(16):
        if msb:
            c = n << (width - 4)
            for _ in range(4):
                c = ((c << 1) ^ poly) & mask if c >> (width - 1) else (c << 1) & mask
        else:
            c = n
            for _ in range(4):
                c = ((c >> 1) ^ poly) if c & 1 else c >> 1
        t.append(c)
    return t


def build_lib(sources, tag):
    """Compile C sources into a shared object and load it."""
    import ctypes
    import subprocess
    import tempfile
    (ROOT / ".tmp").mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=str(ROOT / ".tmp")) as d:
        so = pathlib.Path(d) / (tag + ".so")
        subprocess.run(["cc", "-std=c99", "-shared", "-fPIC", "-I" + str(ROOT / "src"),
                        "-I" + str(ROOT / "include"), "-o", str(so)]
                       + [str(x) for x in sources], check=True)
        return ctypes.CDLL(str(so))


def check_small(bad, small_text, wide, small, quiet=False):
    """The ciphers' image's four-bit tables and functions against the polynomials
    and against the byte-wide functions."""
    import ctypes
    import random
    want = {"crcs_xmodem": gen_nibble(0x1021, 16, True),
            "crcs_crc32": gen_nibble(0xEDB88320, 32, False)}
    for name, w in want.items():
        got = parse_table(small_text, name, 16)
        if got != w:
            i = next(i for i in range(16) if got[i] != w[i])
            bad.append("%s differs from its polynomial at entry %d" % (name, i))
    sig = {"unc_crc16_xmodem": (ctypes.c_uint16, ctypes.c_uint16),
           "unc_crc32": (ctypes.c_uint32, ctypes.c_uint32)}
    for lib in (wide, small):
        for fn, (r, a) in sig.items():
            f = getattr(lib, fn)
            f.restype = r
            f.argtypes = [a, ctypes.c_char_p, ctypes.c_int32]
    rnd = random.Random(2026)
    for fn, (r, a) in sig.items():
        bits = 32 if a is ctypes.c_uint32 else 16
        for _ in range(4000):
            d = bytes(rnd.randrange(256) for _ in range(rnd.randrange(0, 70)))
            seed = rnd.randrange(1 << bits)
            if getattr(wide, fn)(seed, d, len(d)) != getattr(small, fn)(seed, d, len(d)):
                bad.append("ovl_crcsmall.c's %s differs from the byte-wide one on "
                           "%d bytes" % (fn, len(d)))
                break


def check(tables, quiet=False):
    """Returns a list of failure strings; empty means every table agrees."""
    bad = []
    nine = b"123456789"

    want = gen_msb16(0x1021)
    if tables["unc_crc16_table"] != want:
        i = next(i for i in range(256) if tables["unc_crc16_table"][i] != want[i])
        bad.append("unc_crc16_table differs from poly 0x1021 at entry %d "
                   "(source 0x%04x, polynomial 0x%04x)"
                   % (i, tables["unc_crc16_table"][i], want[i]))
    elif crc_msb16(want, nine) != 0x31C3:
        bad.append("CRC-16/XMODEM check value is 0x%04x, want 0x31C3"
                   % crc_msb16(want, nine))

    want = gen_reflected(0xEDB88320, 32)
    if tables["unc_crc32_table"] != want:
        i = next(i for i in range(256) if tables["unc_crc32_table"][i] != want[i])
        bad.append("unc_crc32_table differs from poly 0xEDB88320 at entry %d "
                   "(source 0x%08x, polynomial 0x%08x)"
                   % (i, tables["unc_crc32_table"][i], want[i]))
    else:
        v = crc_reflected(want, nine, 0xFFFFFFFF, 32) ^ 0xFFFFFFFF
        if v != 0xCBF43926:
            bad.append("CRC-32 check value is 0x%08x, want 0xCBF43926" % v)

    want = gen_reflected(0xA001, 16)
    if tables["unc_crc16_arc_table"] != want:
        i = next(i for i in range(256)
                 if tables["unc_crc16_arc_table"][i] != want[i])
        bad.append("unc_crc16_arc_table differs from poly 0xA001 at entry %d "
                   "(source 0x%04x, polynomial 0x%04x)"
                   % (i, tables["unc_crc16_arc_table"][i], want[i]))
    elif crc_reflected(want, nine, 0, 16) != 0xBB3D:
        bad.append("CRC-16/ARC check value is 0x%04x, want 0xBB3D"
                   % crc_reflected(want, nine, 0, 16))

    mb = tables["mb_crc"]
    if mb(nine) != 0x31C3:
        bad.append("mb_crc check value is 0x%04x, want 0x31C3" % mb(nine))
    else:
        import random
        rnd = random.Random(1021)
        ref = gen_msb16(0x1021)
        for _ in range(4000):
            d = bytes(rnd.randrange(256) for _ in range(rnd.randrange(0, 130)))
            if mb(d) != crc_msb16(ref, d):
                bad.append("mb_crc differs from the 0x1021 table's CRC on "
                           "%d bytes" % len(d))
                break

    if "small" in tables:
        check_small(bad, *tables["small"])

    if not bad and not quiet:
        print("check_crc_tables: ok (3 tables, 768 entries, 3 check values; the probe\'s bitwise CRC and the ciphers' four-bit tables and loops agree)")
    return bad


def main():
    text = SRC_X.read_text() + SRC_A.read_text() + SRC_32.read_text()
    names = ("unc_crc16_table", "unc_crc32_table", "unc_crc16_arc_table")
    tables = {n: parse_table(text, n) for n in names[:2]}
    # CRC-16/ARC is stored as its entries' low and high bytes, two
    # tables (src/unc_crc_arc.c); checked as the words they make.
    lo = parse_table(text, "unc_crc16_arc_lo")
    hi = parse_table(text, "unc_crc16_arc_hi")
    if max(lo + hi) > 0xFF:
        raise SystemExit("check_crc_tables: an unc_crc16_arc_lo/_hi entry "
                         "is wider than a byte")
    tables["unc_crc16_arc_table"] = [h << 8 | l for l, h in zip(lo, hi)]
    tables["mb_crc"] = build_mb_crc()
    tables["small"] = (SMALL_SRC.read_text(), build_lib(SRCS, "wide"),
                       build_lib([SMALL_SRC], "small"))

    if "--selftest" in sys.argv:
        # Establish that this check CAN fail: bend one entry of each table
        # and confirm each is caught. CLAUDE.md, "a test that passes may
        # not be testing anything".
        for n in names:
            hurt = {k: (list(v) if k != "mb_crc" else v)
                    for k, v in tables.items()}
            hurt[n][137] ^= 0x01
            if not check(hurt, quiet=True):
                raise SystemExit("check_crc_tables: SELFTEST FAILED — a bent "
                                 "%s passed" % n)
        # The probe's CRC: the same function with its polynomial bent.
        hurt = dict(tables)
        hurt["mb_crc"] = build_mb_crc(poly="0x1020u")
        if not check(hurt, quiet=True):
            raise SystemExit("check_crc_tables: SELFTEST FAILED — a bent "
                             "mb_crc passed")
        # The four-bit file with one entry of each table bent.
        for name in ("crcs_xmodem", "crcs_crc32"):
            txt = tables["small"][0]
            i = txt.index(name)
            j = txt.index("0x", i) + 2
            bent = txt[:j] + ("1" if txt[j] != "1" else "2") + txt[j + 1:]
            hurt = dict(tables)
            hurt["small"] = (bent, tables["small"][1], tables["small"][2])
            if not check(hurt, quiet=True):
                raise SystemExit("check_crc_tables: SELFTEST FAILED — a bent "
                                 "%s passed" % name)
        print("check_crc_tables: selftest ok (3 bent tables, a bent mb_crc "
              "and 2 bent four-bit tables, all caught)")

    bad = check(tables)
    if bad:
        for b in bad:
            print("check_crc_tables: FAIL: " + b)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
