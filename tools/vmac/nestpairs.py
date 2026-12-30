#!/usr/bin/env python3
"""nestpairs.py — every envelope around every other, on a 512 KB Macintosh.

    tools/vmac/nestpairs.py                 # mv-512Ke, all 81 pairs, 3 min
    tools/vmac/nestpairs.py --only gz/mb Z/hqx

An envelope that holds an envelope is where the release keeps the most: the
outer reader, and what the layer under it is read with. The release has to
leave the outer reader the memory it decodes in, which is from 8 KB (BinHex)
to 121 KB (`.Z` at 16 bits), and no fixture in the corpus is such a file. On
2026-12-30 gzip around BinHex and around MacBinary were "not enough memory" on
a 512Ke for 460 B more of bundle, with every tier's tally unmoved (DECISIONS.md
of that day, *the envelope in an envelope*).

Each pair is `payload`, wrapped twice here; the autotest build takes off the
outer envelope and run.py --expect grades what comes out against the Linux
CLI, which is first held to the payload through both layers.

What it CANNOT see: the second layer coming off on the Macintosh (the autotest
does one; `interactive.py --chain` does all), three envelopes deep, btoa,
`.hex`/`.hcx`, `.dl` and Private File, which nothing here writes, and System 3.0.

SPDX-License-Identifier: 0BSD
"""
import argparse
import binascii
import base64
import gzip
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "tools"))
import synth_as                                         # noqa: E402
import synth_lz4                                        # noqa: E402
import synth_uu                                         # noqa: E402
import synth_wrapped                                    # noqa: E402


def unix_compress(name, d):
    # Exit 2: it grew, and was written all the same (-f).
    r = subprocess.run(["compress", "-f", "-c", "-b", "16"], input=d,
                       capture_output=True)
    if r.returncode not in (0, 2) or not r.stdout:
        raise SystemExit("nestpairs: compress(1) failed: %r" % r.stderr)
    return r.stdout


def base64_file(name, d):
    return (b"begin-base64 644 " + name.encode() + b"\n" +
            base64.encodebytes(d) + b"====\n")


def applesingle(name, d):
    # Source: reference/notes, RFC 1740 appendix A: magic, version, 16 bytes
    # of filler, a count, then 12 bytes an entry. Entry 1 is the data fork, 9
    # the Finder info, 3 the name.
    parts = [(3, name.encode()), (9, b"TEXTttxt" + b"\0" * 24), (1, d)]
    at = 26 + 12 * len(parts)
    head = struct.pack(">II16xH", 0x00051600, 0x00020000, len(parts))
    body = b""
    for n, b in parts:
        head += struct.pack(">III", n, at + len(body), len(b))
        body += b
    return head + body


def yenc(name, d):
    # Source: reference/notes, the yEnc draft: +42, and NUL, LF, CR and '='
    # escaped with '=' and +64; 128 to a line.
    out = [b"=ybegin line=128 size=%d name=%s\r\n" % (len(d), name.encode())]
    for i in range(0, len(d), 128):
        line = bytearray()
        for c in d[i:i + 128]:
            c = (c + 42) & 255
            if c in (0, 10, 13, 61):
                line += b"="
                c = (c + 64) & 255
            line.append(c)
        out.append(bytes(line) + b"\r\n")
    out.append(b"=yend size=%d crc32=%08x\r\n" % (len(d), binascii.crc32(d)))
    return b"".join(out)


ENV = {
    "gz": lambda n, d: gzip.compress(d, 9, mtime=0),
    "Z": unix_compress,
    "lz4": lambda n, d: synth_lz4.frame(d),
    "mb": lambda n, d: synth_wrapped.macbinary(n, d),
    "hqx": lambda n, d: synth_wrapped.binhex(n, d),
    "uu": lambda n, d: synth_uu.plain(n, d).encode("latin-1"),
    "b64": base64_file,
    "as": applesingle,
    "yenc": yenc,
}


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--emu", default="mv-512Ke")
    ap.add_argument("--payload", default=os.path.join(
        REPO, "fixtures", "derived-PackIt.pit"))
    ap.add_argument("--cli", default=os.path.join(REPO, "build", "rel", "macextract"))
    ap.add_argument("--only", nargs="*", default=[], metavar="OUTER/INNER")
    args = ap.parse_args()
    unknown = [p for p in args.only
               if len(p.split("/")) != 2 or not set(p.split("/")) <= set(ENV)]
    if unknown:
        raise SystemExit("nestpairs: no such pair: %s" % " ".join(unknown))

    data = open(args.payload, "rb").read()
    d = os.path.join(REPO, ".tmp", "nestpairs")
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    made = {}
    for outer in ENV:
        for inner in ENV:
            pair = outer + "/" + inner
            if args.only and pair not in args.only:
                continue
            p = os.path.join(d, "%s-%s.x" % (outer, inner))
            mid = ENV[inner]("in.pit", data)
            with open(p, "wb") as f:
                f.write(ENV[outer]("mid." + inner, mid))
            # The CLI, both layers: what is under them is the payload. The
            # payload is an archive the CLI would open too, so -nr twice.
            one, two = p + ".1", p + ".2"
            for src, dst in ((p, one), (None, two)):
                os.makedirs(dst)
                src = src or os.path.join(one, os.listdir(one)[0])
                subprocess.run([args.cli, "x", "-nr", "-o", dst, src],
                               capture_output=True, check=True)
            got = open(os.path.join(two, os.listdir(two)[0]), "rb").read()
            if got != data:
                raise SystemExit("nestpairs: the CLI does not give %s back" % pair)
            made[os.path.basename(p)] = pair
    r = subprocess.run([sys.executable, "-u", os.path.join(HERE, "run.py"),
                        "--emu", args.emu, "--expect", "--timeout", "300",
                        *(os.path.join(d, b) for b in made)],
                       stdout=subprocess.PIPE, text=True)
    bad = {}
    seen = set()
    for line in r.stdout.splitlines():
        w = line.split()
        if len(w) > 1 and w[1] in made:
            seen.add(w[1])
            if w[0] != "PASS":
                bad[made[w[1]]] = w[0]
    for pair, verdict in bad.items():
        print("nestpairs: %s: %s" % (pair, verdict))
    missing = [made[b] for b in made if b not in seen]
    if missing:
        print("nestpairs: no result for %s" % " ".join(missing))
    print("nestpairs: %d of %d pairs on %s"
          % (len(made) - len(bad) - len(missing), len(made), args.emu))
    shutil.rmtree(d, ignore_errors=True)
    return 1 if bad or missing or not made else 0


if __name__ == "__main__":
    sys.exit(main())
