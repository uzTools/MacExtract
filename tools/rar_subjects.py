#!/usr/bin/env python3
"""rar_subjects.py — archives of RAR 3, 5 and 7's formats, packed by RAR itself.

    rar_subjects.py OUTDIR [--rar DIR]      write every archive of MATRIX
    rar_subjects.py --list                  what they are

The files packed are made here, byte for byte the same each time, so what an
archive holds is known without asking a second reader. The programs are
RARLAB's own trial versions for Linux, 3.93, 5.40, 6.24 and 7.11, under DIR as
r3.9.3/rar, rx64-5.4.0/rar... (fixtures/SOURCES.md has the addresses). They run
only in tools/sandbox.py.

Each archive names the switch that forces what it is there for (rar.txt,
-mc): a filter, PPMd and its memory, a dictionary, a cipher.
"""
import math
import os
import random
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import synth_rar  # noqa: E402

RARS = os.path.expanduser("~/.cache/macextract/specimens/rar3")
R3, R5, R6, R7 = "r3.9.3", "rx64-5.4.0", "rx64-624", "rx64-711"
WHEN = 899553600                                # 1998-07-04 12:00 UTC
LONGPW = "a password longer than twenty-eight letters"


def text(n, seed=1):
    r = random.Random(seed)
    words = [bytes(r.choice(b"abcdefghijklmnoprstuvw")
                   for _ in range(r.randint(2, 9))) for _ in range(1500)]
    out = bytearray()
    while len(out) < n:
        out += b" ".join(r.choice(words) for _ in range(r.randint(5, 12))) + b".\r"
    return bytes(out[:n])


def x86(n, seed=2):
    """Calls and jumps to a few places among other bytes."""
    r = random.Random(seed)
    to = [r.randrange(n) for _ in range(40)]
    out = bytearray(b"MZ" + b"\0" * 62)
    while len(out) < n:
        out += bytes(r.choice(b"\x55\x8b\xec\x83\xc4\x50\x51\x33\xc0\x5d\xc3")
                     for _ in range(r.randint(3, 14)))
        a = (r.choice(to) - len(out) - 5) & 0xFFFFFFFF
        out += struct.pack("<BI", r.choice(b"\xe8\xe8\xe9"), a)
    return bytes(out[:n])


def ia64(n, seed=3):
    """Bundles of 16 bytes whose template says a branch, and others."""
    r = random.Random(seed)
    to = [r.randrange(n >> 4) << 4 for _ in range(30)]
    out = bytearray()
    while len(out) < n:
        t = r.choice([0x10, 0x11, 0x12, 0x13, 0x16, 0x17, 0x18, 0x19, 0x1c,
                      0x1d, 0, 1, 8, 9, 10, 12, 14])
        b = t
        for s in range(3):
            d = ((r.choice(to) - len(out)) >> 4) & 0xFFFFF
            op = 5 if r.random() < .7 else r.randrange(16)
            ins = op << 37 | r.randrange(8) << 33 | d << 13 | r.randrange(4) << 6
            b |= ins << (5 + 41 * s)
        out += b.to_bytes(16, "little")
    return bytes(out[:n])


def picture(w=160, h=120):
    """24-bit pixels, a smooth ramp with an edge in it."""
    out = bytearray(b"BM" + struct.pack("<IIIIiiHHIIiiII", 54 + w * h * 3, 0,
                                        54, 40, w, h, 1, 24, 0, w * h * 3,
                                        2835, 2835, 0, 0))
    for y in range(h):
        for x in range(w):
            v = 60 if (x // 40 + y // 30) & 1 else 0
            out += bytes(((x + y) & 255, (2 * x + v) & 255, (y * 2 + v) & 255))
    return bytes(out)


def noise(n, seed=4):
    return random.Random(seed).randbytes(n)


def table(n):
    """Records of eight bytes that change slowly: delta's."""
    return b"".join(struct.pack("<HHI", i & 0xFFFF, (i * 3) & 0xFFFF, i * 1000)
                    for i in range(n))


def big():
    """5 MB with matches 4 MB back: the whole of RAR 3's window."""
    a, b = noise(300000, 5), noise(1200000, 6)
    t = text(2600000, 7)
    return a + t + b + a + b[:400000] + t[:300000]


FILES = {
    "text.txt": lambda: text(120000), "code.exe": lambda: x86(90000),
    "ia64.bin": lambda: ia64(64000), "photo.bmp": picture,
    "sound.wav": synth_rar.sound, "table.dat": lambda: table(6000),
    "noise.bin": lambda: noise(9000), "tiny.txt": lambda: b"Hi.\r",
    "empty": lambda: b"", "small.txt": lambda: text(3000, 9),
    "big.bin": big, "long.txt": lambda: text(1500000, 11),
    "Box/in.txt": lambda: text(5000, 12), "Box/Deep/er.bin": lambda: x86(4000, 13),
    "Café ф •.txt": lambda: text(2000, 14),
}
MIX = ["text.txt", "code.exe", "tiny.txt", "empty", "photo.bmp", "sound.wav",
       "small.txt", "table.dat", "noise.bin", "Box/in.txt", "Box/Deep/er.bin"]
SMALL = ["small.txt", "tiny.txt", "empty", "table.dat", "code.exe"]
UNI = ["Café ф •.txt", "tiny.txt"]
A4 = "-ma4"
#   name: (program, switches, files, password)
MATRIX = {
    # RAR 3's method, by the program of its day
    "r3-mix.rar": (R3, "-m3", MIX, None),
    "r3-best.rar": (R3, "-m5", MIX, None),
    "r3-lz.rar": (R3, "-m5 -mc-", MIX, None),
    "r3-fast.rar": (R3, "-m1", MIX, None),
    "r3-store.rar": (R3, "-m0", SMALL, None),
    "r3-solid.rar": (R3, "-m5 -s", MIX, None),
    "r3-solidlz.rar": (R3, "-m3 -s -mct-", MIX, None),
    "r3-ppm.rar": (R3, "-m5 -mc16:1t+", ["text.txt", "code.exe", "small.txt"], None),
    "r3-ppmhi.rar": (R3, "-m5 -mc63:1t+", ["text.txt", "sound.wav"], None),
    "r3-ppmbig.rar": (R3, "-m5 -mc12:1t+", ["long.txt"], None),
    "r3-ppmsolid.rar": (R3, "-m5 -s -mc8:1t+", MIX, None),
    "r3-e8.rar": (R3, "-m5 -mct- -mce+", ["code.exe", "text.txt"], None),
    "r3-ia64.rar": (R3, "-m5 -mct- -mci+", ["ia64.bin", "text.txt"], None),
    "r3-rgb.rar": (R3, "-m5 -mct- -mcc+", ["photo.bmp", "text.txt"], None),
    "r3-audio.rar": (R3, "-m5 -mct- -mc4a+", ["sound.wav", "photo.bmp"], None),
    "r3-delta.rar": (R3, "-m5 -mct- -mc8d+", ["table.dat", "text.txt"], None),
    "r3-delta31.rar": (R3, "-m5 -mct- -mc31d+", ["table.dat", "tiny.txt"], None),
    "r3-ppme8.rar": (R3, "-m5 -mc10:1t+ -mce+", ["code.exe"], None),
    "r3-two.rar": (R3, "-m5 -mct- -mce+ -mc4d+", ["code.exe", "table.dat"], None),
    "r3-big.rar": (R3, "-m3 -mct- -mdg", ["big.bin"], None),
    "r3-big64.rar": (R3, "-m3 -mct- -mda", ["big.bin"], None),
    "r3-uni.rar": (R3, "-m3", UNI, None),
    "r3-crypt.rar": (R3, "-m3 -phushnow", SMALL, "hushnow"),
    "r3-cryptst.rar": (R3, "-m0 -phushnow", SMALL, "hushnow"),
    "r3-cryptlong.rar": (R3, ["-m3", "-p" + LONGPW], ["small.txt"], LONGPW),
    "r3-hp.rar": (R3, "-m3 -hphushnow", SMALL, "hushnow"),
    "r3-solidhp.rar": (R3, "-m3 -s -hphushnow", SMALL, "hushnow"),
    "r3-vol.rar": (R3, "-m3 -v60k", MIX, None),
    "r3-volold.rar": (R3, "-m3 -vn -v60k", MIX, None),
    "r3-volhp.rar": (R3, "-m3 -s -v60k -hphushnow", MIX, "hushnow"),
    "r3-cmt.rar": (R3, "-m3 -z/in/small.txt", ["tiny.txt"], None),
    "r3-sfx.rar": (R3, "-m3 -sfx/r/default.sfx", SMALL, None),
    "r3-small.rar": (R3, "-m5 -mct-", ["small.txt", "table.dat", "tiny.txt",
                                       "Box/in.txt", "Box/Deep/er.bin"], None),
    "r3-text.rar": (R3, "-m5 -mct+", ["small.txt", "tiny.txt"], None),
    # the same format from later programs
    "r4-mix.rar": (R6, A4 + " -m5", MIX, None),
    "r4-solidhp.rar": (R6, A4 + " -m5 -s -hphushnow", SMALL, "hushnow"),
    "r4-ppm.rar": (R5, A4 + " -m5 -mc10:2t+", ["text.txt", "small.txt"], None),
    # RAR 5
    "r5-mix.rar": (R5, "-m3", MIX, None),
    "r5-best.rar": (R6, "-m5", MIX, None),
    "r5-solid.rar": (R6, "-m5 -s", MIX, None),
    "r5-small.rar": (R6, "-m5", ["small.txt", "table.dat", "tiny.txt",
                                 "Box/in.txt", "Box/Deep/er.bin"], None),
    "r5-store.rar": (R6, "-m0", SMALL, None),
    "r5-e8.rar": (R6, "-m5 -mce+", ["code.exe", "text.txt"], None),
    "r5-delta.rar": (R6, "-m5 -mc8d+", ["table.dat", "photo.bmp"], None),
    "r5-big.rar": (R6, "-m3 -md4m", ["big.bin"], None),
    "r5-big128.rar": (R6, "-m3 -md128k", ["big.bin"], None),
    "r5-uni.rar": (R6, "-m3", UNI, None),
    "r5-blake.rar": (R6, "-m3 -htb", SMALL + ["text.txt"], None),
    "r5-crypt.rar": (R6, "-m3 -phushnow", SMALL, "hushnow"),
    "r5-cryptst.rar": (R6, "-m0 -phushnow", SMALL, "hushnow"),
    "r5-cryptblake.rar": (R6, "-m3 -htb -phushnow", SMALL, "hushnow"),
    "r5-hp.rar": (R6, "-m3 -hphushnow", SMALL, "hushnow"),
    "r5-solidhp.rar": (R6, "-m3 -s -hphushnow", SMALL, "hushnow"),
    "r5-vol.rar": (R6, "-m3 -v60k", MIX, None),
    "r5-volhp.rar": (R6, "-m3 -s -v60k -hphushnow", MIX, "hushnow"),
    "r5-cmt.rar": (R6, "-m3 -z/in/small.txt", ["tiny.txt"], None),
    "r5-qo.rar": (R6, "-m3 -qo+ -rr5p", SMALL, None),
    "r5-sfx.rar": (R6, "-m3 -sfx/r/default.sfx", SMALL, None),
    "r7-mix.rar": (R7, "-m5", MIX, None),
    "r7-solidhp.rar": (R7, "-m5 -s -hphushnow", MIX, "hushnow"),
}


def tree(where):
    for name, make in FILES.items():
        p = os.path.join(where, name)
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "wb") as f:
            f.write(make())
        os.utime(p, (WHEN, WHEN))


def parts(outdir, name):
    """The files RAR wrote for `name`: itself, or a set's in order."""
    stem = name[:-4]
    if os.path.exists(os.path.join(outdir, name)):
        return [name] + sorted(f for f in os.listdir(outdir)
                               if f.startswith(stem + ".r") and f != name)
    return sorted(f for f in os.listdir(outdir)
                  if f.startswith(stem + ".part") or f == stem + ".sfx"
                  or f == stem + ".exe")


def build(outdir, names=None, rars=RARS):
    src = os.path.join(HERE, "..", ".tmp", "rar-in")
    shutil.rmtree(src, ignore_errors=True)
    os.makedirs(src)
    tree(src)
    os.makedirs(outdir, exist_ok=True)
    bad = []
    for name in names or MATRIX:
        prog, sw, files, _ = MATRIX[name]
        sw = sw if isinstance(sw, list) else sw.split()
        exe = "/r/rar_static" if prog == R3 else "/r/rar"
        for f in parts(outdir, name):
            os.unlink(os.path.join(outdir, f))
        lang = "C" if prog == R3 else "C.UTF-8"
        cmd = [sys.executable, os.path.join(HERE, "sandbox.py"),
               "--ro", os.path.join(rars, prog, "rar") + ":/r",
               "--ro", src + ":/in", "--rw", os.path.abspath(outdir) + ":/out",
               "--cwd", "/in", "--", "/usr/bin/env", "LC_ALL=" + lang, exe,
               "a", "-idq", "-y", "-cfg-", "-r-",
               *([] if prog == R3 else ["-mt1"]), *sw,
               "/out/" + name, *files]
        r = subprocess.run(cmd, capture_output=True, text=True, errors="replace")
        if r.returncode or not parts(outdir, name):
            bad.append((name, r.returncode, (r.stdout + r.stderr)[-300:]))
    return bad


if __name__ == "__main__":
    if sys.argv[1:] == ["--list"]:
        for k, v in MATRIX.items():
            print(k, v)
        sys.exit(0)
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    where = sys.argv[3] if sys.argv[2:3] == ["--rar"] else RARS
    out = build(sys.argv[1], rars=where)
    for b in out:
        print("FAILED", *b)
    sys.exit(bool(out))
