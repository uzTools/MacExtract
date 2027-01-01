#!/usr/bin/env python3
"""run_crypt.py — decryption, adjudicated by `unar` and by Info-ZIP.

Five formats here can encrypt an entry and **one corpus fixture does**,
since 2026-10-07: `sitcrypt-wild-F7Menus.sit.bin`, whose password
nobody published, so it grades a refusal rather than a decryption
(FORMATS.md, *The one wild archive here that is encrypted* — which also
has why `lsar -j` still reports `XADIsEncrypted` 0 for every fixture
including that one). Every archive that is DECRYPTED here is generated,
and every one is required to agree THREE ways, exactly as the ARC suite
is:

  1. the bytes that went into the generator;
  2. what `unar -p` (or `unzip -P`) extracts — a different
     implementation of the same cipher, which is the check a shared
     misreading cannot survive;
  3. what our CLI extracts.

Where the encoder is somebody else's, it is used: `zip -P` writes the
PKWARE-cipher fixtures, `7z -mem=AES256` the WinZip AES ones and `arc
g<password>` the garbled ARC ones, so those owe nothing at all to this
project's reading. WinZip AES has no second READER here — Debian's
`unar` 1.10.8 cannot open one at any key length — so its cases are
graded by the encoder and the bytes that went in, plus a flipped
ciphertext byte that the ten-byte authentication code must catch. StuffIt
classic, StuffIt 5 and PackIt have no encoder available on this
machine, so tools/synth_crypt.py writes them and point 2 is what makes
them worth having.

Also checked here, because they are the behaviours a user actually
meets: a wrong password is REPORTED (never decoded to rubbish), no
password at all leaves the archive walkable, and the retry callback is
asked again after a refusal.

The StuffIt archive key's fold count was a divergence between the two
references and is now MEASURED: three archives StuffIt Deluxe 3.5.1
wrote, with passwords of 8, 9 and 17 characters, say it is ceil(len/8)
folds — which neither reference implements (BLOCKERS.md). Those three
archives are replayed here whenever the emulator has produced them.
"""
import glob
import os
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.join(os.path.dirname(__file__), "..")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import synth_crypt as SC                              # noqa: E402
import cliexit                                        # noqa: E402

from arc_bin import arc_bin                           # noqa: E402
ARC_BIN = arc_bin()
SHORT_PW = "hushnow"          # seven bytes: see the note above
LONG_PW = "swordfish-and-more"


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, **kw)


def forkbytes(path):
    """The bytes of a resource fork as written by either extractor.
    Ours writes the fork raw; `unar` wraps it in AppleDouble, so unwrap
    that (magic 0x00051607, then a count and id/offset/length triples;
    entry id 2 is the resource fork)."""
    b = open(path, "rb").read()
    if len(b) < 26 or b[:4] != b"\x00\x05\x16\x07":
        return b
    n = int.from_bytes(b[24:26], "big")
    for i in range(n):
        e = 26 + i * 12
        if len(b) < e + 12:
            break
        eid = int.from_bytes(b[e:e + 4], "big")
        off = int.from_bytes(b[e + 4:e + 8], "big")
        ln = int.from_bytes(b[e + 8:e + 12], "big")
        if eid == 2:
            return b[off:off + ln]
    return b


def extracted(outdir, name):
    """unar drops multi-entry archives into a subdirectory of its own."""
    direct = os.path.join(outdir, name)
    if os.path.exists(direct):
        return forkbytes(direct)
    for sub in sorted(os.listdir(outdir)):
        p = os.path.join(outdir, sub, name)
        if os.path.exists(p):
            return forkbytes(p)
    return None


def check_one(label, archive, want, password, macextract, problems,
              oracle=True):
    """`want` maps output name -> bytes. Names ending in .rsrc are
    resource forks, which both extractors write under that name."""
    cmds = [("us", [macextract, "x", "-o", None, "-p", password, archive])]
    if oracle:
        cmds.insert(0, ("unar", ["unar", "-q", "-f", "-p", password,
                                 "-o", None, archive]))
    for who, cmd in cmds:
        out = tempfile.mkdtemp()
        try:
            r = run([c if c is not None else out for c in cmd])
            if r.returncode != 0:
                problems.append("%s: %s exited %d (%s)"
                                % (label, who, r.returncode,
                                   r.stderr.decode("utf-8", "replace")
                                   .strip()[:120]))
            for name, content in want.items():
                got = extracted(out, name)
                if got is None:
                    problems.append("%s: %s did not write %s"
                                    % (label, who, name))
                elif got != content:
                    problems.append(
                        "%s: %s wrote %d bytes for %s, wanted %d%s"
                        % (label, who, len(got), name, len(content),
                           " — same length, different bytes"
                           if len(got) == len(content) else ""))
        finally:
            shutil.rmtree(out, ignore_errors=True)


def crc16_arc(data, crc=0):
    """CRC-16/ARC, as `synth_crypt.py` and the format use it."""
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0xa001 if crc & 1 else crc >> 1
    return crc


def check_refusal(label, archive, macextract, problems, args=(),
                  expect="wrong password"):
    """A wrong or missing password must be reported per entry, and must
    never produce output. `t` decodes and discards, so a success here
    would mean the CRC passed on rubbish."""
    r = run([macextract, "t", archive] + list(args))
    why = cliexit.refusal(r)       # a crash is no refusal (tools/cliexit.py)
    if why:
        problems.append("%s: %s was not refused: %s" % (label, expect, why))
    msg = r.stderr.decode("utf-8", "replace")
    if expect not in msg:
        problems.append("%s: expected %r, got %r"
                        % (label, expect, msg.strip()[:160]))


def check_sit_method_message(macextract, problems, tmp):
    """The method number in "method N is not supported yet" is the method,
    not the method byte: StuffIt classic's listing reports 0x80 (encrypted)
    in method_data since the release reads it (mac/release_plan.inc.c), and
    the CLI must mask it. A one-entry archive, data fork method 4 (nothing
    decodes it) — plain, and with 0x80 and PassLock's id 2, which enciphers
    nothing (sixteen key bytes follow the stream) — says "method 4" both
    times."""
    for label, meth in (("plain", 0x04), ("encrypted", 0x84)):
        data = b"x" * 20
        h = bytearray(112)
        h[1] = meth
        h[2] = 1
        h[3] = ord("a")
        struct.pack_into(">I", h, 88, len(data))
        comp = data + (b"\x00" * 16 if meth & 0x80 else b"")
        struct.pack_into(">I", h, 96, len(comp))
        if meth & 0x80:
            h[107] = 2                          # PassLock
        struct.pack_into(">H", h, 110, crc16_arc(bytes(h[:110])))
        body = bytes(h) + comp
        arc = bytearray(22)
        arc[0:4] = b"SIT!"
        struct.pack_into(">H", arc, 4, 1)
        struct.pack_into(">I", arc, 6, 22 + len(body))
        arc[10:14] = b"rLau"
        struct.pack_into(">I", arc, 16, 22)
        path = os.path.join(tmp, "meth-%s.sit" % label)
        open(path, "wb").write(bytes(arc) + body)
        r = run([macextract, "t", path])
        msg = r.stderr.decode("utf-8", "replace")
        if "method 4 is not supported yet" not in msg:
            problems.append("sit method message (%s): got %r"
                            % (label, msg.strip()[:160]))


def noise(n):
    """n bytes no coder can shrink much: a 31-bit LCG's high byte."""
    out, x = bytearray(), 12345
    for _ in range(n):
        x = (x * 1103515245 + 12345) & 0x7FFFFFFF
        out.append(x >> 23)
    return bytes(out)


def synth(kind, path, password):
    run([sys.executable, os.path.join(ROOT, "tools", "synth_crypt.py"),
         "--kind", kind, "-o", path, "--password", password], check=True)


def check_encinfo(_macextract, problems, tmp):
    """unc_archive_encrypted(): does the archive's own directory say so?

    The Macintosh shell releases the cipher overlay on a NO and cannot get it
    back, so this checks both answers AND the cases that must refuse to
    answer. The multi-part ones are the reason it exists: a zip keeps its
    directory at the END, so the first part of a spanned set — the part a
    user opens — has none, and answering NO there would drop the ciphers for
    an archive that needs them.
    """
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    probe = os.path.join(tmp, "encinfo_probe")
    src = [os.path.join(root, "tools", "encinfo_probe.c")]
    src += sorted(glob.glob(os.path.join(root, "src", "*.c")))
    src += sorted(glob.glob(os.path.join(root, "third_party", "zlib", "*.c")))
    inc = ["-I" + os.path.join(root, "include"),
           "-I" + os.path.join(root, "src"),
           "-I" + os.path.join(root, "third_party", "zlib")]
    cc = subprocess.run(["cc", "-o", probe] + inc + src,
                        capture_output=True, text=True)
    if cc.returncode != 0:
        problems.append("encinfo: probe did not build: "
                        + cc.stderr.strip().split("\n")[-1])
        return
    check_encinfo_sit5(probe, _macextract, problems, tmp)
    check_zip_methods(probe, problems, tmp)
    check_zip_ciphers(probe, problems, tmp)

    payload = os.path.join(tmp, "payload.bin")
    with open(payload, "wb") as f:
        f.write(os.urandom(400 * 1024))
    plain = os.path.join(tmp, "plain.zip")
    enc = os.path.join(tmp, "enc.zip")
    span = os.path.join(tmp, "span.zip")
    for cmd in (["zip", "-q", "-j", plain, payload],
                ["zip", "-q", "-j", "-P", "secret", enc, payload],
                ["zip", "-q", "-j", "-s", "64k", "-P", "secret", span,
                 payload]):
        if subprocess.run(cmd, capture_output=True).returncode != 0:
            print("run_crypt: no usable `zip`, encinfo checks skipped")
            return

    cases = [(plain, "no", ()), (enc, "yes", ())]
    # Every part of the spanned set, with the format FORCED: the segment
    # probe would otherwise claim them and the guard would never be reached.
    for part in sorted(glob.glob(os.path.join(tmp, "span.z*"))):
        cases.append((part, "unknown", ("-f", "zip")))

    for path, want, extra in cases:
        out = subprocess.run([probe] + list(extra) + [path],
                             capture_output=True, text=True).stdout.split()
        got = out[0] if out else "(nothing)"
        if got != want:
            problems.append("encinfo: %s answered %s, wanted %s"
                            % (os.path.basename(path), got, want))
    print("encinfo: %d case(s) checked, including %d part(s) of a spanned set"
          % (len(cases), len(cases) - 2))


def check_zip_ciphers(probe, problems, tmp):
    """unc_zip_scan()'s third answer: which ciphers the encrypted records
    need, from the directory's method (99 is WinZip's AES) and its flag bit
    0. The Macintosh release keeps the traditional cipher's image and the AES
    one's only for those (src/unc_images.h, CRYPTZIP and CRYPTAES), so a wrong
    answer is an entry that fails where it worked, and it is graded against
    Python's zipfile, which reads the same two fields with no code of ours:
    a plain zip (none), `zip -P` (the traditional one), WinZip AES at both
    key lengths as SYNTH_CRYPT writes them (AES), and a zip that is both
    (`zip -P` adding to a plain one: the traditional one beside a plain
    entry). Each is also graded as an answer: 1 and 2 must differ."""
    import zipfile
    payload = os.path.join(tmp, "cipher-payload.bin")
    with open(payload, "wb") as f:
        f.write(os.urandom(5000))
    other = os.path.join(tmp, "cipher-other.bin")
    with open(other, "wb") as f:
        f.write(b"x" * 3000)
    cases = []
    for kind in ("zip-crypt", "zip-aes", "zip-aes128", "zip-ses"):
        z = os.path.join(tmp, "cipher-" + kind + ".zip")
        synth(kind, z, "secret")
        cases.append((kind, z))
    if shutil.which("zip"):
        plain = os.path.join(tmp, "cipher-plain.zip")
        enc = os.path.join(tmp, "cipher-info.zip")
        mixed = os.path.join(tmp, "cipher-mixed.zip")
        run(["zip", "-q", "-j", plain, payload], check=True)
        run(["zip", "-q", "-j", "-P", "secret", enc, payload], check=True)
        run(["zip", "-q", "-j", mixed, other], check=True)
        run(["zip", "-q", "-j", "-P", "secret", mixed, payload], check=True)
        cases += [("plain", plain), ("zip -P", enc), ("mixed", mixed)]
    seen = set()
    for label, path in cases:
        want = 0
        with zipfile.ZipFile(path) as z:
            for i in z.infolist():
                if i.flag_bits & 1:
                    want |= (4 if i.flag_bits & 0x40 else
                             2 if i.compress_type == 99 else 1)
        out = subprocess.run([probe, "--methods", path], capture_output=True,
                             text=True).stdout.split()
        got = out[2] if len(out) > 2 else "(nothing)"
        seen.add(want)
        if got != str(want):
            problems.append("zip ciphers: %s answered %s, zipfile says %d"
                            % (label, got, want))
    if not {0, 1, 2, 4} <= seen:
        problems.append("zip ciphers: the cases name %s, which leaves a "
                        "cipher or none unchecked" % sorted(seen))
    print("zip ciphers: %d zip(s) graded against zipfile" % len(cases))


def check_zip_methods(probe, problems, tmp):
    """unc_zip_scan(): the methods a zip's directory names, a bit each by
    the method's low four bits, which the Macintosh release keeps Shrink,
    Reduce and Implode for (src/unc_images.h, the ZIPOLD group). Graded
    against Python's zipfile, which reads the same directory with no code of
    ours, over every zip in the corpus it can open; and a directory the walk
    cannot read (a part of a spanned set, forced as zip) answers -1, which
    keeps every method; and an encrypted zip is still found when it is the
    methods that are asked for."""
    import zipfile
    n = 0
    seen = 0
    aes = os.path.join(tmp, "methods-aes.zip")
    synth("zip-aes", aes, "secret")
    for path in [aes] + sorted(glob.glob(os.path.join(ROOT, "fixtures", "*"))):
        if not os.path.isfile(path):
            continue
        with open(path, "rb") as f:
            if f.read(4) != b"PK\x03\x04":
                continue
        try:
            with zipfile.ZipFile(path) as z:
                want = 0
                for i in z.infolist():
                    # An AES record (99) hides its method: every one.
                    want |= (0x7FFF if i.compress_type == 99
                             else 1 << (i.compress_type & 15))
        except Exception:
            continue
        out = subprocess.run([probe, "--methods", path], capture_output=True,
                             text=True).stdout.split()
        got = out[0] if out else "(nothing)"
        n += 1
        seen |= want
        if got != "%x" % want:
            problems.append("zip methods: %s answered %s, zipfile says %x"
                            % (os.path.basename(path), got, want))
        # The same walk's encryption answer is the one unc_archive_encrypted
        # gives (nothing in the corpus but the generated cases is encrypted).
        enc = subprocess.run([probe, path], capture_output=True,
                             text=True).stdout.split()
        if len(out) < 2 or not enc or out[1] != enc[0]:
            problems.append("zip methods: %s says %s, unc_archive_encrypted "
                            "%s" % (os.path.basename(path), out[1:2],
                                    enc[:1]))
    # The corpus must name every method the release keeps an image for, or
    # this cannot fail on their bits.
    if seen & 0x127E != 0x127E:
        problems.append("zip methods: the corpus names methods %x, which "
                        "leaves one of 1 to 6, 9 and 12 unchecked" % seen)
    span = os.path.join(tmp, "methods-span.zip")
    payload = os.path.join(tmp, "methods-payload.bin")
    with open(payload, "wb") as f:
        f.write(os.urandom(300 * 1024))
    if subprocess.run(["zip", "-q", "-j", "-s", "64k", span, payload],
                      capture_output=True).returncode == 0:
        for part in sorted(glob.glob(os.path.join(tmp, "methods-span.z*"))):
            out = subprocess.run([probe, "--methods", "-f", "zip", part],
                                 capture_output=True, text=True).stdout.split()
            if not out or out[0] != "-1":
                problems.append("zip methods: part %s answered %s, wanted -1"
                                % (os.path.basename(part), out[:1]))
    print("zip methods: %d zip(s) graded against zipfile" % n)


def check_encinfo_sit5(probe, macextract, problems, tmp):
    """StuffIt 5 answers from header byte 83, bit 7: the reader reads the
    password hash only under it, so with it clear nothing is decrypted and
    the ciphers may go. Three things, each able to fail on its own: an
    encrypted archive says yes; the same bytes with the bit cleared say no
    AND are refused as encrypted with the right password given, which is
    what makes that no safe; and every StuffIt 5 archive in the corpus says
    no (none is encrypted)."""
    enc = os.path.join(tmp, "encinfo-sit5.sit")
    synth("sit5-rc4", enc, LONG_PW)
    with open(enc, "rb") as f:
        d = bytearray(f.read())
    d[83] &= 0x7F
    clear = os.path.join(tmp, "encinfo-sit5-clear.sit")
    with open(clear, "wb") as f:
        f.write(d)
    cases = [(enc, "yes"), (clear, "no")]
    for path in sorted(glob.glob(os.path.join(ROOT, "fixtures", "*"))):
        if not os.path.isfile(path):
            continue
        with open(path, "rb") as f:
            head = f.read(84)
        if head.startswith(b"StuffIt (c)1997-") and len(head) == 84:
            cases.append((path, "no"))
    for path, want in cases:
        out = subprocess.run([probe, path], capture_output=True,
                             text=True).stdout.split()
        got = out[0] if out else "(nothing)"
        if got != want:
            problems.append("encinfo: %s answered %s, wanted %s"
                            % (os.path.basename(path), got, want))
    check_refusal("sit5 hash bit cleared", clear, macextract, problems,
                  args=("-p", LONG_PW),
                  expect="encrypted by a scheme we cannot read")
    print("encinfo: %d StuffIt 5 case(s) checked" % len(cases))


# ---------------------------------------------------------------------
# The one WILD encrypted archive in the corpus.
#
# Everything else in this suite is generated or came out of an emulator
# here. `fixtures/sitcrypt-wild-F7Menus.sit.bin` is a MacBinary-wrapped
# version-1 StuffIt archive stamped 1991-06-03 whose single entry's
# resource fork carries method byte 0x12 — `NewDE` over method 2 —
# found 2026-10-07 by walking wild archives' entry chains (TESTING.md,
# *Searching somebody else's index by content*).
#
# **Its password is not published**, and nobody's is: of the 27 disc
# images with a wild encrypted classic StuffIt archive on them, the one
# read-me that addresses the question says the author mailed a password
# on payment. So this fixture grades a REFUSAL, and the refusal has two
# different branches which the same bytes reach depending on whether
# the resource fork came with them.
WILD_SIT = "sitcrypt-wild-F7Menus.sit.bin"


def macbinary_forks(path):
    data = open(path, "rb").read()
    dl = int.from_bytes(data[83:87], "big")
    rl = int.from_bytes(data[87:91], "big")
    off = 128 + ((dl + 127) // 128) * 128
    return data[128:128 + dl], data[off:off + rl]


def check_wild_sit(macextract, problems, tmp):
    """Returns the number of cases run, 0 if the fixture is absent."""
    path = os.path.join(ROOT, "fixtures", WILD_SIT)
    if not os.path.exists(path):
        print("run_crypt: no %s — the one wild encrypted archive is not "
              "graded (fixtures/SOURCES.md)" % WILD_SIT)
        return 0
    arc, rsrc = macbinary_forks(path)

    # The header, because the published table would make this entry a
    # FOLDER: it calls 0x10 the folder marker, and a folder carries no
    # fork. This one declares 5,944 bytes of resource fork.
    hdr = arc[22:22 + 112]
    if hdr[0] != 0x12:
        problems.append("wild sit: the entry's resource method byte is "
                        "0x%02x, and this fixture is here for 0x12 — the "
                        "`NewDE` bit over method 2" % hdr[0])
    if int.from_bytes(hdr[84:88], "big") != 5944:
        problems.append("wild sit: the entry declares %d B of resource "
                        "fork, not 5,944"
                        % int.from_bytes(hdr[84:88], "big"))
    # The key material the scheme needs is the ARCHIVE's own 'MKey'
    # resource, and until this fixture that was measured on three
    # archives StuffIt Deluxe 3.5.1 wrote here. A 1991 archive carries
    # one too.
    if b"MKey" not in rsrc:
        problems.append("wild sit: no 'MKey' in the archive's resource "
                        "fork, so the branch this fixture is for is not "
                        "the branch it reaches")

    # 1. Through the envelope, the resource fork comes with it, the
    #    'MKey' is readable and the engine asks for a password.
    ran = 0
    for n, (label, args) in enumerate((("no password", ()),
                                       ("wrong password",
                                        ("-p", "notthepassword")))):
        # A fresh directory per case: the envelope's payload IS written
        # — the inner archive is what failed — so the second run would
        # otherwise meet the first run's files and report a name clash
        # instead of the refusal.
        out = os.path.join(tmp, "wildsit%d" % n)
        os.makedirs(out, exist_ok=True)
        r = run([macextract, "x", "-o", out, path] + list(args))
        msg = r.stderr.decode("utf-8", "replace")
        why = cliexit.refusal(r)
        if why:
            problems.append("wild sit (%s): not refused: %s" % (label, why))
        if "wrong password, or none given" not in msg:
            problems.append("wild sit (%s): expected 'wrong password, or "
                            "none given', got %r" % (label, msg.strip()[:160]))
        # and nothing that could be the decrypted fork
        for root, _d, files in os.walk(out):
            for f in files:
                if os.path.getsize(os.path.join(root, f)) == 5944:
                    problems.append("wild sit (%s): a 5,944-byte fork was "
                                    "written, which is the plaintext this "
                                    "cannot have" % label)
        ran += 1

    # 2. The same archive WITHOUT its resource fork — which is how it
    #    sits on a Unix disk — reaches the other branch, and that one is
    #    the engine saying WHY: the 'MKey' is not in the stream at all,
    #    so there is no password that could work and none is asked for.
    raw = os.path.join(tmp, "wild-noforks.sit")
    open(raw, "wb").write(arc)
    r = run([macextract, "t", raw])
    msg = r.stderr.decode("utf-8", "replace")
    why = cliexit.refusal(r)
    if why:
        problems.append("wild sit (no resource fork): not refused: %s" % why)
    if "encrypted by a scheme we cannot read" not in msg:
        problems.append("wild sit (no resource fork): expected 'encrypted "
                        "by a scheme we cannot read', got %r"
                        % msg.strip()[:160])
    ran += 1

    # 3. The oracle, asserted for what it cannot do: `unar` does not
    #    know the bit, reads the fork as plain LZW and fails on the
    #    ciphertext, and `lsar -j` sets no encryption flag. If either
    #    ever changes, this is where it is noticed.
    if shutil.which("unar"):
        o = os.path.join(tmp, "wild-unar")
        os.makedirs(o, exist_ok=True)
        r = run(["unar", "-D", "-f", "-q", "-k", "hidden", "-e",
                 "macintosh", "-o", o, path])
        out_txt = (r.stdout + r.stderr).decode("utf-8", "replace")
        if "Error on decrunching" not in out_txt:
            problems.append("`unar` no longer fails with 'Error on "
                            "decrunching' on the wild encrypted archive: %r"
                            % out_txt.strip()[-160:])
        ran += 1
    if shutil.which("lsar"):
        r = run(["lsar", "-j", path])
        if b"XADIsEncrypted" in r.stdout:
            problems.append("`lsar` now reports XADIsEncrypted on the wild "
                            "archive — it used to be blind to the `NewDE` "
                            "bit, and FORMATS.md's corpus claim rests on "
                            "that")
        ran += 1
    return ran


# Aladdin's Shortcut 1.5.3 Update: an InstallerMaker 1.0.3 application
# whose data fork is a StuffIt archive of thirteen method-13 forks under
# the built-in scheme, two of which carry stray bytes at 109 — 3, which
# is `NewDEx`'s id, and 5, which is nobody's. The password is the
# archive key read off the running installer under Mini vMac and
# unfolded (DECISIONS.md 2026-10-10, *the installer's own key*). The
# hashes are of what the INSTALLER wrote to the emulated disk —
# SHA-256 of the data fork, and of the resource fork with the reserved
# header bytes 16..127 zeroed (vmac_check.mask_reserved), because the
# Resource Manager rewrites those once it has opened the file.
SHORTCUT_DIR = os.path.join(os.path.expanduser("~/.cache/macextract"),
                            "specimens", "shortcut-updater")
SHORTCUT_PW = "PeekAB00"
SHORTCUT_WANT = {
    # name: (rsrc byte 109, data sha256[:16], masked rsrc sha256[:16])
    "Shortcut™": (3, None, "3d74ebe7525795c9"),
    "Viewer Engine™": (5, None, "c948c560e4bd56ba"),
    "Aladdin/Viewers/PICT Viewer": (0, None, "975166b87fc27f0c"),
    "Aladdin/Viewers/Text Viewer": (0, None, "d747131608808968"),
    "Read Us First!/Shortcut Read Me": (0, "2050ce83c97c78f9", None),
    "Read Us First!/What's New in Shortcut 1.5.3":
        (0, "7d7929405c3ded8f", "357d523f2e30dfdf"),
}
# Damaged in the archive itself: Aladdin's installer says "may be
# damaged" of it and writes 238,917 B against the 210,162 declared.
SHORTCUT_DAMAGED = "Read Us First!/Shortcut 1.5 Addendum"


def sit_file_headers(sit):
    """The 112-byte file-entry headers of a StuffIt classic archive,
    folder markers skipped — the walk `tools/vmac/sitopt.py` prints."""
    out = []
    if sit[:4] != b"SIT!" or sit[10:14] != b"rLau":
        return out
    pos, total = 22, int.from_bytes(sit[6:10], "big")
    while pos + 112 <= min(len(sit), total):
        h = sit[pos:pos + 112]
        if (h[1] & 0x6F) in (0x20, 0x21):
            pos += 112
            continue
        out.append(h)
        pos += 112 + int.from_bytes(h[92:96], "big") + \
            int.from_bytes(h[96:100], "big")
    return out


def check_sit351(macextract, problems):
    """StuffIt Deluxe 3.5.1 asked for every cipher it can name, with
    2.0's NewDEx, DESex and PassLock installed (tools/vmac/sitenc351.py).

    `sit_enc_id` ignores the encryptor id on a method-13 fork, which is
    safe only while nothing writes a real id there (FORMATS.md, *Where an
    archive names the module*). These are the archives that measured it:
    `des`, `newde`, `encrypt`, and `encrypt` after `Set encryptor`, all
    of them method 13 and id 4. So the header is asserted as well as the
    bytes — a re-run whose 3.5.1 writes anything else beside method 13 is
    exactly the archive that would overturn the rule, and fails here.
    Returns the number of cases run."""
    import json
    root = os.path.join(os.environ.get("UNC_VMAC_HOME",
                        os.path.expanduser("~/.cache/macextract/vmac")),
                        "specimens", "sitenc351")
    ran = 0
    for tag in sorted(os.listdir(root)) if os.path.isdir(root) else []:
        meta = os.path.join(root, tag, "made.json")
        if not os.path.exists(meta):
            continue
        m = json.load(open(meta))
        sub = m["subject"]
        want = {sub["name"]: bytes.fromhex(sub["data"]),
                sub["name"] + ".rsrc": bytes.fromhex(sub["rsrc"])}
        for name in m["encrypted"] + m["plain"]:
            arch = os.path.join(root, tag, name)
            label = "stuffit deluxe 3.5.1 %s/%s" % (tag, name)
            if not os.path.exists(arch):
                problems.append("%s: missing" % label)
                continue
            enc = name in m["encrypted"]
            heads = sit_file_headers(macbinary_forks(arch)[0])
            if len(heads) != 1:
                problems.append("%s: %d file entries, wanted 1"
                                % (label, len(heads)))
            for h in heads:
                for fork, meth, eid in (("rsrc", h[0], h[109]),
                                        ("data", h[1], h[107])):
                    if meth & 0x0F != 13 or bool(meth & 0x80) != enc:
                        problems.append("%s: %s fork method 0x%02x"
                                        % (label, fork, meth))
                    if eid != (4 if enc else 0):
                        problems.append("%s: %s fork encryptor id %d — "
                                        "3.5.1 wrote 4 when measured"
                                        % (label, fork, eid))
            check_one(label, arch, want, m["password"] if enc else "",
                      macextract, problems, oracle=False)
            ran += 1
            if enc:
                # Through `x`: `t` and `l` act on the MacBinary envelope
                # alone, so a `t` with any password at all exits 0 here.
                out = tempfile.mkdtemp()
                try:
                    r = run([macextract, "x", "-o", out, "-p", "nope", arch])
                    msg = r.stderr.decode("utf-8", "replace")
                    if cliexit.refusal(r, "wrong password") \
                            or extracted(out, sub["name"]) is not None:
                        problems.append("%s: a wrong password was not "
                                        "refused (%r)" % (label,
                                                          msg.strip()[:120]))
                finally:
                    shutil.rmtree(out, ignore_errors=True)
                ran += 1
    if not ran:
        print("run_crypt: no StuffIt Deluxe 3.5.1 cipher specimens in %s "
              "— tools/vmac/sitenc351.py --script writes them" % root)
    return ran


def check_installermaker(macextract, problems, tmp):
    """Returns the number of cases run, 0 if the specimen is absent."""
    import hashlib
    from vmac_check import mask_reserved
    from synth_wrapped import macbinary
    data_p = os.path.join(SHORTCUT_DIR, "Shortcut 1.5.3 Update")
    if not (os.path.exists(data_p) and os.path.exists(data_p + ".rsrc")):
        print("run_crypt: no Shortcut 1.5.3 Update in %s — the "
              "InstallerMaker archive is not graded" % SHORTCUT_DIR)
        return 0
    arc = open(data_p, "rb").read()
    # The case is only a test of the stray ids while the archive still
    # carries them, so walk the headers and say so if it does not.
    seen, p = {}, 22
    while p + 112 <= len(arc):
        h = arc[p:p + 112]
        rc, dc = (int.from_bytes(h[92:96], "big"),
                  int.from_bytes(h[96:100], "big"))
        if h[0] & 0x6f in (0x20, 0x21):
            p += 112
            continue
        seen[h[3:3 + h[2]].decode("mac_roman")] = (h[0], h[109])
        p += 112 + rc + dc
    for name, (rid, _d, _r) in SHORTCUT_WANT.items():
        base = name.split("/")[-1]
        if rid and seen.get(base) != (0x8d, rid):
            problems.append("shortcut updater: %s is (method, byte 109) "
                            "%r, not (0x8d, %d)" % (name, seen.get(base), rid))
    # MacBinary, so the 'MKey' comes with it.
    mb = os.path.join(tmp, "shortcut-update.bin")
    open(mb, "wb").write(macbinary(
        "Shortcut Update", arc, open(data_p + ".rsrc", "rb").read(),
        ftype=b"APPL", creator=b"STi0"))
    # The MacBinary leaves the installer, an application, where a chain
    # of layers stops (DECISIONS.md 2026-10-16, *the installer that was a
    # layer*); it is then opened directly, its 'MKey' read from the
    # resource fork beside it.
    app = os.path.join(tmp, "shortcut-app")
    os.makedirs(app)
    r = run([macextract, "x", "-o", app, mb])
    if r.returncode != 0 or sorted(os.listdir(app)) != [
            "Shortcut Update", "Shortcut Update.rsrc"]:
        problems.append("shortcut updater: the MacBinary did not stop at "
                        "the installer: %r" % sorted(os.listdir(app)))
    out = os.path.join(tmp, "shortcut-out")
    os.makedirs(out)
    r = run([macextract, "x", "-o", out, "-p", SHORTCUT_PW,
             os.path.join(app, "Shortcut Update")])
    msg = r.stderr.decode("utf-8", "replace")
    # One failure, the damaged one, and it must be reported as such.
    if "1 of 13 entries failed" not in msg or \
            SHORTCUT_DAMAGED + ": checksum mismatch" not in msg:
        problems.append("shortcut updater: expected only %s to fail, "
                        "with a checksum mismatch; got %r"
                        % (SHORTCUT_DAMAGED, msg.strip()[:300]))

    def digest(path, rsrc):
        if not os.path.exists(path):
            return "absent"
        b = open(path, "rb").read()
        return hashlib.sha256(mask_reserved(b) if rsrc else b).hexdigest()[:16]
    ran = 0
    for name, (_rid, dsum, rsum) in SHORTCUT_WANT.items():
        f = os.path.join(out, *name.split("/"))
        for label, path, want, rsrc in (("data", f, dsum, False),
                                        ("rsrc", f + ".rsrc", rsum, True)):
            if want is None:
                continue
            got = digest(path, rsrc)
            if got != want:
                problems.append("shortcut updater: %s %s fork is %s, "
                                "Aladdin's installer wrote %s"
                                % (name, label, got, want))
            ran += 1
    return ran


def main():
    macextract = os.path.join(ROOT, "build", "macextract")
    args = sys.argv[1:]
    if "--macextract" in args:
        macextract = args[args.index("--macextract") + 1]
    if not os.path.exists(macextract):
        print("run_crypt: no CLI at %s" % macextract)
        return 1
    if shutil.which("unar") is None:
        print("run_crypt: SKIPPED — no `unar` to adjudicate with")
        return 0

    problems = []
    ran = 0
    tmp = tempfile.mkdtemp()
    try:
        # ---- StuffIt classic (StuffItDES) -----------------------------
        # The password verifier is the archive's 'MKey' resource, so the
        # oracle needs the resource fork and therefore the MacBinary
        # form; our CLI reads the same resource out of the sidecar file
        # it writes itself, so it gets the bare .sit and its .rsrc.
        want = {}
        for name, data, rsrc in SC.SIT_CASES:
            if data or not rsrc:
                want[name] = data
            if rsrc:
                want[name + ".rsrc"] = rsrc
        p = os.path.join(tmp, "sit-des.sit")
        synth("sit-des", p, SHORT_PW)
        synth("sit-des", p + ".bin", SHORT_PW)
        check_one("sit-des (unar, MacBinary)", p + ".bin", want, SHORT_PW,
                  macextract, problems)
        check_one("sit-des (us, sidecar fork)", p, want, SHORT_PW, macextract,
                  problems, oracle=False)
        check_refusal("sit-des wrong password", p, macextract, problems,
                      ["-p", "nothush"])
        # Without the resource fork there is no verifier and no key: the
        # entry must say "encrypted", not "wrong password".
        bare = os.path.join(tmp, "nokey.sit")
        shutil.copyfile(p, bare)
        check_refusal("sit-des without 'MKey'", bare, macextract, problems,
                      ["-p", SHORT_PW], expect="encrypted")

        check_sit_method_message(macextract, problems, tmp)
        ran += 1

        # An encryptor module this engine does not implement. The
        # container is identical — sixteen bytes of key after the
        # ciphertext, the pad count at 104/105, an 'MKey' in the
        # archive's own resource fork — and the ONLY thing that tells
        # them apart is the encryptor id at header 107/109: StuffIt
        # Deluxe 3.5.1 writes 4 there and `PassLock`, 2.x's plug-in,
        # writes 2 (FORMATS.md, *Encryption*). Without this the built-in
        # cipher runs on the other scheme's bytes and the rubbish it
        # produces is reported as a corrupt archive, which sends the
        # user looking for a damaged file. Graded on a BENT copy because
        # the real specimen is emulator output and is not committed; the
        # archive `sitopt.py --psencgui` wrote is the measurement behind
        # the number.
        other = os.path.join(tmp, "unknown-enc.sit")
        raw = bytearray(open(p, "rb").read())
        # id 5, which is NOT one this engine knows what to do with: 0
        # (the field unset), 1 and 64 (`DES`, `DESex`), 2 (`PassLock`),
        # 3 (`NewDEx`) and 4 (StuffItDES). 2 was the id here until
        # `PassLock` was measured, and 3 until 2026-10-11 — implemented
        # since 2026-10-02, and the case passed anyway, because the bent
        # copy had no resource fork: with no 'MKey' every id is refused
        # the same way. So it gets the sidecar fork now, and with it id 3
        # decodes (into rubbish, *truncated*) and id 5 is refused —
        # measured both ways (DECISIONS.md 2026-10-11, *the constant was a
        # square*).
        raw[22 + 107] = 5                       # data fork's encryptor
        raw[22 + 109] = 5                       # resource fork's
        # AND optimized, which is the shape that actually broke: an
        # entry carrying both reported only its Optimizer, so the
        # encryptor was never noticed and the built-in cipher ran on
        # another scheme's bytes. Bent to 0x40|method with `JPEG Lossy`
        # at 106 because the real archive cannot be committed; without
        # these two bytes this case passes whether or not the engine
        # has the fix.
        raw[22 + 1] = 0xc0              # encrypted + optimized + stored
        raw[22 + 106] = 3               # `JPEG Lossy`, as the real one is
        raw[22 + 0] = 0x82              # and the resource fork encrypted
        # bytes 0..109 of an entry header are covered by its own CRC-16
        # at 110, so a bent byte is a corrupt archive until this is
        # re-taken — which is the engine reading the header honestly and
        # was worth one run to be reminded of.
        hdr_crc = crc16_arc(bytes(raw[22:22 + 110]))
        raw[22 + 110] = (hdr_crc >> 8) & 0xff
        raw[22 + 111] = hdr_crc & 0xff
        open(other, "wb").write(bytes(raw))
        shutil.copyfile(p + ".rsrc", other + ".rsrc")   # the 'MKey'
        # What this case CANNOT see: that the engine refuses BEFORE
        # trying the cipher. On this bent archive the entry is turned
        # away either way; on the real one (`run_sitopt.py`, section 9)
        # a supplied password made it decrypt rubbish and report a
        # corrupt archive until `fmt_sit.c` checked the id at the
        # decode site as well.
        check_refusal("sit-des by an unimplemented encryptor", other,
                      macextract, problems, ["-p", SHORT_PW],
                      expect="encrypted")
        ran += 5

        # The long-password case: our own round trip only, because the
        # oracle here predates the iteration XADMaster now uses.
        pl = os.path.join(tmp, "sit-des-long.sit")
        synth("sit-des", pl, LONG_PW)
        check_one("sit-des (long password, no oracle)", pl, want, LONG_PW,
                  macextract, problems, oracle=False)
        ran += 1

        # ---- StuffIt 5 (RC4) ------------------------------------------
        want = {}
        for name, data, rsrc in SC.SIT5_CASES:
            want[name] = data
            if rsrc:
                want[name + ".rsrc"] = rsrc
        p = os.path.join(tmp, "sit5-rc4.sit")
        synth("sit5-rc4", p, LONG_PW)
        check_one("sit5-rc4", p, want, LONG_PW, macextract, problems)
        check_refusal("sit5 wrong password", p, macextract, problems,
                      ["-p", "wrong"])
        check_refusal("sit5 no password", p, macextract, problems)
        ran += 3

        # ---- PackIt PMa5 (XOR) and PMa6 (DES) -------------------------
        want = {"Read Me": b"not a secret\n",
                "Trailer": b"after the secret\n"}
        for name, data, rsrc in SC.PIT_CASES:
            want[name] = data
            if rsrc:
                want[name + ".rsrc"] = rsrc
        for kind in ("packit-xor", "packit-des"):
            p = os.path.join(tmp, kind + ".pit")
            synth(kind, p, LONG_PW)
            check_one(kind, p, want, LONG_PW, macextract, problems)
            # A wrong password must not stop the walk: the two clear
            # entries either side of the encrypted ones still come out.
            out = tempfile.mkdtemp()
            r = run([macextract, "x", "-o", out, "-p", "wrong", p])
            why = cliexit.refusal(r)
            if why:
                problems.append("%s: a wrong password was not refused: %s"
                                % (kind, why))
            for n in ("Read Me", "Trailer"):
                if extracted(out, n) != want[n]:
                    problems.append("%s: %s was lost when the password was "
                                    "wrong" % (kind, n))
            shutil.rmtree(out, ignore_errors=True)
            ran += 2
        # PMa5 longer than one 4 KB refill: the key position carries
        # across refills, and 4,096 is not a multiple of 7. The cases
        # above all fit in one, so a decoder that restarted the key at
        # every refill passed them (2026-11-10).
        want = {"Read Me": b"not a secret\n", "Long Note": noise(6000),
                "Trailer": b"after the secret\n"}
        blob, _ = SC.build_packit(LONG_PW.encode("mac_roman"), False,
                                  [("Long Note", want["Long Note"], b"")])
        p = os.path.join(tmp, "packit-xor-long.pit")
        open(p, "wb").write(blob)
        check_one("packit-xor past a refill", p, want, LONG_PW, macextract,
                  problems)
        ran += 1

        # ---- zip, from Info-ZIP itself --------------------------------
        if shutil.which("zip"):
            src = tempfile.mkdtemp()
            payload = {"deflated.txt": b"the same line, over and over\n" * 40,
                       "random.bin": bytes((i * 37 + 11) & 0xFF
                                           for i in range(5000)),
                       "tiny.txt": b"x"}
            for n, b in payload.items():
                open(os.path.join(src, n), "wb").write(b)
            for label, zargs in (("zip-deflate", []), ("zip-store", ["-0"])):
                z = os.path.join(tmp, label + ".zip")
                run(["zip", "-q", "-j", "-P", LONG_PW] + zargs +
                    [z] + [os.path.join(src, n) for n in payload])
                check_one(label, z, payload, LONG_PW, macextract, problems)
                check_refusal("%s wrong password" % label, z, macextract,
                              problems, ["-p", "nope"])
                check_refusal("%s no password" % label, z, macextract,
                              problems)
                ran += 3
            shutil.rmtree(src, ignore_errors=True)
        else:
            print("run_crypt: no `zip`, PKWARE-cipher fixtures skipped")

        # ---- zip's two, as SYNTH_CRYPT writes them --------------------
        # `zip -P` and 7-Zip are above, and they are the oracles; these
        # are the same two ciphers written HERE, because tools/fuzz.py
        # needs one encrypted seed per cipher that is the same bytes on
        # every machine, and both of those encoders pick a random salt or
        # seed from the clock (TESTING.md, *Fuzzing*). A seed nobody
        # grades might not be an archive at all — so each one goes
        # straight back to an outside implementation: `unar` for the
        # traditional cipher, 7-Zip for AES, which is the only thing here
        # that reads one at all.
        want = {n: pl for n, _m, pl in SC.ZIP_CASES}
        for kind in ("zip-crypt", "zip-aes", "zip-aes128", "zip-ses",
                     "zip-ses128"):
            z = os.path.join(tmp, "synth-" + kind + ".zip")
            synth(kind, z, LONG_PW)
            check_one("synthetic " + kind, z, want, LONG_PW, macextract,
                      problems, oracle=(kind == "zip-crypt"))
            check_refusal("synthetic %s wrong password" % kind, z,
                          macextract, problems, ["-p", "nope"])
            ran += 2
            if kind != "zip-crypt" and shutil.which("7z"):
                # `t` on an AE-2 entry verifies the authentication code,
                # which is the only thing in the format that grades the
                # bytes: AE-2 stores no CRC.
                r = run(["7z", "t", "-p" + LONG_PW, z])
                if r.returncode != 0:
                    problems.append("synthetic %s: 7z would not verify it "
                                    "(%s)" % (kind, r.stdout
                                              .decode("utf-8", "replace")
                                              .strip()[-160:]))
                ran += 1

        # ---- zip's strong encryption, the shapes the two kinds above leave --
        # A 192-bit key, and no IV, where the entry's CRC-32 and size stand
        # for one: 7-Zip verifies each, and must refuse another password.
        # Then what is refused without a password being asked for: another
        # algorithm, and a certificate's key. And one bit of an entry's data.
        for label, args in (("192", dict(keybytes=24)),
                            ("no IV", dict(iv=False)),
                            ("no IV, 128", dict(keybytes=16, iv=False))):
            z = os.path.join(tmp, "ses.zip")
            blob, _ = SC.build_zip_ses(LONG_PW.encode(), **args)
            open(z, "wb").write(blob)
            check_one("strong " + label, z, want, LONG_PW, macextract,
                      problems, oracle=False)
            check_refusal("strong %s wrong password" % label, z, macextract,
                          problems, ["-p", "nope"])
            ran += 2
            if shutil.which("7z"):
                if run(["7z", "t", "-p" + LONG_PW, z]).returncode != 0 or \
                        run(["7z", "t", "-pnope", z]).returncode == 0:
                    problems.append("strong %s: 7z does not read it as this "
                                    "does" % label)
                ran += 1
        for label, args in (("3DES", dict(algid=0x6603)),
                            ("a certificate's", dict(flags=2))):
            z = os.path.join(tmp, "ses-no.zip")
            blob, _ = SC.build_zip_ses(LONG_PW.encode(), **args)
            open(z, "wb").write(blob)
            r = run([macextract, "t", "-p", LONG_PW, z])
            if r.returncode == 0 or b"scheme we cannot read" not in r.stderr:
                problems.append("strong, %s: not refused by its scheme (%s)"
                                % (label, r.stderr[-120:]))
            ran += 1
        blob, ranges = SC.build_zip_ses(LONG_PW.encode())
        for n, (lo, hi) in enumerate(ranges):
            bent = bytearray(blob)
            bent[(lo + hi) // 2 - 16] ^= 4
            z = os.path.join(tmp, "ses-bent.zip")
            open(z, "wb").write(bent)
            r = run([macextract, "t", "-p", LONG_PW, z])
            if r.returncode == 0 or b"1 of 3" not in r.stderr:
                problems.append("strong, entry %d bent: %s"
                                % (n, r.stderr[-120:]))
            ran += 1

        # ---- ARC's garble, as SYNTH_CRYPT writes it -------------------
        # `arc g<password>` above is the oracle-grade encoder and reaches
        # only its own four methods; this one garbles three of
        # synth_arc.py's, and `unar -p` reads it back. It is here because
        # the fuzzer needs a garbled seed at all — ARC's cipher was the
        # eighth of eight with none — and writing it found a real defect:
        # a garbled entry whose ungarbled stream ran SHORT was refused
        # without the password being tried, because the retry set was
        # {CRC, CORRUPT} and not TRUNCATED (DECISIONS.md 2026-09-26).
        want = {name: data for name, _method, data in SC.ARC_CASES}
        g = os.path.join(tmp, "synth-arc-garble.arc")
        synth("arc-garble", g, LONG_PW)
        check_one("synthetic arc-garble", g, want, LONG_PW, macextract,
                  problems)
        # No password at all must not silently hand over the garbled
        # bytes: every entry fails, and the archive says so.
        r = run([macextract, "t", g])
        why = cliexit.refusal(r)
        if why:
            problems.append("synthetic arc-garble: with no password, not "
                            "refused: %s" % why)
        ran += 2

        # ---- StuffIt classic, against archives ALADDIN wrote ----------
        # Three of them, with passwords of 8, 9 and 17 characters,
        # written by StuffIt Deluxe 3.5.1 under Mini vMac
        # (tools/vmac/sitcrypt.py). They are the only encrypted .sit
        # files here that this project did not generate, and the reason
        # they exist is that the archive key's fold count is not what
        # either reference implements: 8 needs one fold, 9 needs two, 17
        # needs three, and both XADMaster and `unar` get one of those
        # wrong. Absent, this skips and says so.
        sitdir = os.path.join(os.environ.get("UNC_VMAC_HOME",
                              os.path.expanduser("~/.cache/macextract/vmac")),
                              "specimens", "sitcrypt")
        seen = 0
        for tag in sorted(os.listdir(sitdir)) if os.path.isdir(sitdir) else []:
            meta = os.path.join(sitdir, tag, "made.json")
            arch = os.path.join(sitdir, tag, "Secret.sit.bin")
            if not (os.path.exists(meta) and os.path.exists(arch)):
                continue
            import json
            m = json.load(open(meta))
            sub = m["subject"]
            want = {sub["name"]: bytes.fromhex(sub["data"]),
                    sub["name"] + ".rsrc": bytes.fromhex(sub["rsrc"])}
            check_one("stuffit deluxe 3.5.1 (%d-character password)"
                      % len(m["password"]), arch, want, m["password"],
                      macextract, problems, oracle=False)
            seen += 1
            ran += 1
        if not seen:
            print("run_crypt: no StuffIt Deluxe specimens in %s — "
                  "tools/vmac/sitcrypt.py writes them" % sitdir)
        ran += check_sit351(macextract, problems)

        # ---- Compact Pro, against archives IT wrote -------------------
        # No second implementation of this cipher exists anywhere, so
        # the grading is the application's own: tools/vmac/cptcrypt.py
        # --make has Compact Pro 1.51 encrypt known subjects under Mini
        # vMac and keeps the archive beside the emulator's other state.
        # Absent, this skips and says so; present, it is the only test
        # here whose oracle is the software that invented the format.
        made = os.path.join(os.environ.get("UNC_VMAC_HOME",
                            os.path.expanduser("~/.cache/macextract/vmac")),
                            "specimens", "cptmade")
        meta = os.path.join(made, "made.json")
        # `--plain` writes the same made.json with a null password (the
        # comment specimen is one), and an unencrypted archive proves
        # nothing about a cipher — so the password, not the file, is
        # what says there is something here to grade.
        import json
        m = json.load(open(meta)) if os.path.exists(meta) else {}
        if m.get("password"):
            want = {}
            for sub in m["subjects"]:
                want[sub["name"]] = bytes.fromhex(sub["data"])
                if sub.get("rsrc"):
                    want[sub["name"] + ".rsrc"] = bytes.fromhex(sub["rsrc"])
            check_one("compact pro (its own archive)",
                      os.path.join(made, "Made.cpt"), want, m["password"],
                      macextract, problems, oracle=False)
            check_refusal("compact pro wrong password",
                          os.path.join(made, "Made.cpt"), macextract, problems,
                          ["-p", "nope"])
            ran += 2
        else:
            print("run_crypt: no ENCRYPTED Compact Pro specimen in %s — "
                  "tools/vmac/cptcrypt.py --make --probe writes one" % made)

        # ---- PackIt, against blocks PACKIT'S OWN CODE encrypted --------
        # The two above are this project's own output, and until
        # 2026-10-05 the only oracle for them was `unar` — which is
        # XADMaster, the reference both ciphers were transcribed from, so
        # that grading could not fail. Packit III 1.3's `CODE` 1 runs
        # under `qemu-m68k`, and `tools/derive_pitcrypt.py --make` has it
        # encrypt the blocks instead. One of the three specimens carries
        # a false 'PMag' five bytes into its ciphertext: the resync is on
        # an eight-byte grid because PackIt pads to one, and a reader
        # that scans byte-wise parses that and loses the entry after it.
        pitdir = os.path.join(os.environ.get("UNC_VMAC_HOME",
                              os.path.expanduser("~/.cache/macextract/vmac")),
                              "specimens", "pitcrypt")
        meta = os.path.join(pitdir, "made.json")
        m = json.load(open(meta)) if os.path.exists(meta) else {}
        if m:
            subjects = {s["name"]: s for s in m["subjects"]}
            for arch in sorted(m["archives"]):
                rec = m["archives"][arch]
                want = {n: bytes.fromhex(m["clear"][n]) for n in m["clear"]}
                for n in rec["subjects"]:
                    want[n] = bytes.fromhex(subjects[n]["data"])
                    if subjects[n]["rsrc"]:
                        want[n + ".rsrc"] = bytes.fromhex(subjects[n]["rsrc"])
                path = os.path.join(pitdir, arch)
                if rec["subjects"]:
                    check_one("packit %s (its own code encrypted it)"
                              % rec["magic"], path, want, m["password"],
                              macextract, problems, oracle=False)
                    ran += 1
                # Right key or wrong, the two clear entries either side
                # must come out: that is the resync, and the trap
                # specimen has nothing else to grade.
                for pw in (m["password"], "nope"):
                    out = tempfile.mkdtemp()
                    run([macextract, "x", "-o", out, "-p", pw, path])
                    for n in m["clear"]:
                        if extracted(out, n) != bytes.fromhex(m["clear"][n]):
                            problems.append("packit %s: %s lost with the %s "
                                            "key" % (arch, n,
                                                     "right" if pw ==
                                                     m["password"] else
                                                     "wrong"))
                    shutil.rmtree(out, ignore_errors=True)
                    ran += 1
        else:
            print("run_crypt: no PackIt specimens in %s — "
                  "tools/derive_pitcrypt.py --make writes them" % pitdir)

        # ---- WinZip AES, from 7-Zip -----------------------------------
        # `unar` 1.10.8 cannot open one of these at ALL — every key
        # length, stored or deflated, comes back "Missing or wrong
        # password" — so the oracle here is the ENCODER plus the bytes
        # that went in, and 7-Zip's own `t` on the same archive.
        if shutil.which("7z"):
            src = tempfile.mkdtemp()
            payload = {"deflated.txt": b"a line that compresses\n" * 50,
                       "random.bin": bytes((i * 53 + 29) & 0xFF
                                           for i in range(4000))}
            for n, b in payload.items():
                open(os.path.join(src, n), "wb").write(b)
            for label, zargs in (("aes256", ["-mem=AES256"]),
                                 ("aes192", ["-mem=AES192"]),
                                 ("aes128", ["-mem=AES128"]),
                                 ("aes256-stored", ["-mem=AES256", "-mx=0"])):
                z = os.path.join(tmp, label + ".zip")
                r = run(["7z", "a", "-tzip", "-p" + LONG_PW] + zargs + [z] +
                        [os.path.join(src, n) for n in payload])
                if r.returncode != 0 or not os.path.exists(z):
                    problems.append("%s: 7z would not write it" % label)
                    continue
                check_one(label, z, payload, LONG_PW, macextract, problems,
                          oracle=False)
                check_refusal("%s wrong password" % label, z, macextract,
                              problems, ["-p", "nope"])
                # The ten-byte authentication code is what grades an AES
                # entry — AE-2 stores no CRC at all — so a flipped
                # ciphertext byte must be caught.
                blob = bytearray(open(z, "rb").read())
                blob[len(blob) // 2] ^= 0x01
                bad = os.path.join(tmp, label + "-bad.zip")
                open(bad, "wb").write(bytes(blob))
                r = run([macextract, "t", "-p", LONG_PW, bad])
                why = cliexit.refusal(r)
                if why:
                    problems.append("%s: a flipped byte was not refused: %s"
                                    % (label, why))
                ran += 3
            shutil.rmtree(src, ignore_errors=True)
        else:
            print("run_crypt: no `7z`, WinZip AES fixtures skipped")

        # ---- ARC, from Debian's `arc` if it is here -------------------
        if ARC_BIN:
            src = tempfile.mkdtemp()
            # noise.bin is stored and longer than a 4 KB refill, which
            # the 18-byte key does not divide: the garble's position
            # must carry from one refill to the next.
            payload = {"crunched.txt": b"quick brown fox " * 30,
                       "stored.bin": bytes((i * 91 + 7) & 0xFF
                                           for i in range(3000)),
                       "noise.bin": noise(9000)}
            for n, b in payload.items():
                open(os.path.join(src, n), "wb").write(b)
            garbled = os.path.join(tmp, "garbled.arc")
            run([ARC_BIN, "ag" + LONG_PW, garbled] + list(payload), cwd=src)
            # `arc` upper-cases the password before garbling with it,
            # so the archive is keyed on the CAPITALS: the oracle only
            # opens it with those, and we must open it with either.
            check_one("arc garble (as `arc` keyed it)", garbled, payload,
                      LONG_PW.upper(), macextract, problems)
            check_one("arc garble (as the user typed it)", garbled, payload,
                      LONG_PW, macextract, problems, oracle=False)
            ran += 2
            # And with no password at all it must fail, not emit rubbish.
            # Garbled input reaches the decoder as nonsense, so which of
            # the two failures comes out depends on the method.
            r = run([macextract, "t", garbled])
            why = cliexit.refusal(r)
            if why:
                problems.append("arc garble: without a password, not "
                                "refused: %s" % why)
            ran += 1
            shutil.rmtree(src, ignore_errors=True)
        else:
            print("run_crypt: no `arc` encoder (tools/get_arc.sh) — the "
                  "garble is still graded, on the archive synth_crypt.py "
                  "garbles itself")
        check_encinfo(macextract, problems, tmp)
        ran += check_wild_sit(macextract, problems, tmp)
        ran += check_installermaker(macextract, problems, tmp)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)

    for p in problems:
        print("run_crypt: " + p)
    print("crypt: %d case(s) checked, %d problem(s)" % (ran, len(problems)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
