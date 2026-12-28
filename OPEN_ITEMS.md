# OPEN_ITEMS.md — what is missing, and what is deliberately not

1. **Part 1, out of scope** — decided or impossible, recorded so nobody
   re-litigates it. Read it before starting work on a format.
2. **Part 2, open items** — what is not done or not verified, each with
   what would close it. A closed item moves out (lesson to DECISIONS.md,
   withdrawn claim to BLOCKERS.md, numbers to FORMATS.md).

Nothing here stops the engine or the CLI, which are byte-exact against the
oracle across 1,023 fixtures in `./ci.sh`.

**Filing something here is a decision to stop looking, so ask first.** Each
of these questions has emptied a row at least once (BLOCKERS.md, *Withdrawn
claims*):

- Is there an implementation that could be **fed** (DECISIONS.md, methods 3, 4 and 5)?
- Is *"X does not survive"* a claim about somebody's **search**?
- Does the search name the **right tool**?
- **Have you looked at all?**
- **Was the search by name?** An index of magic sees what one of names
  cannot (DECISIONS.md 2026-09-26, *the magic in somebody else's index*).
- **Is the corpus the claim was measured on the corpus that is here now?**

---

# Part 1 — Out of scope

**Decided, or impossible. Not open.** "Out of scope" is today's answer, not a
refusal — the brief has grown before, on request.

## Out by the brief

| what | status | why it stays out |
|---|---|---|
| Compression | not implemented | an extractor |
| Get Info comments on a disk without a Desktop Manager — System 6 and 3.0 volumes, floppies under System 7 | **not written, silently**; under AppleShare's Desktop Manager on 6.0.8, written where Get Info does not show them (DECISIONS.md 2026-11-13, *the database that lists nothing*) | a second write path for some Systems, and none can write under MultiFinder or on a System 7 floppy (DECISIONS.md 2026-10-17, *the metadata, carried to the disk*; 2026-11-14, *the comment the Finder keeps in its Desktop file*) |
| Extracting onto an MFS disk | **out**; what happens is not documented | a second write path (DECISIONS.md 2026-10-15, *the File Manager a 64K ROM has*) |
| Invisible folders in the Open dialogs (`Move&Rename`, `TheVolumeSettingsFolder`) | **listed**; invisible files are not | only System 7's CustomGetFile filters folders, and one dialog serves every System (DECISIONS.md 2026-11-02, *the dialogs that became the application*) |
| A split or spanned-zip part renamed on a floppy | **ejected with the wrong disks** | the maintainer's call (DECISIONS.md 2026-10-31, *the disk Standard File took first*) |
| Choosing which entries come out, in the Macintosh application | **not implemented**; the CLI's `--only` ships | DECISIONS.md 2026-09-26, *the feature that was parked, and is now out*; BRANCHES.md |
| Hardware decoding — FPU, coprocessor, NuBus card | **not implemented** | integer work; Arsenic's divides are 0.72 % of a run (DECISIONS.md 2026-09-23, *hardware decoding*) |
| The Macintosh 512K — 64 KB of ROM — without a Hard Disk 20 | **runs, cannot extract**: no HFS (DECISIONS.md 2026-10-15) | with the `Hard Disk 20` file it extracts (FORMATS.md, *A true Macintosh 512K*; MANUAL_TESTS.md §3); a **128K** is out on the heap total (FORMATS.md, *A Macintosh 128K*) |
| StuffIt X (`.sitx`) | **not recognised** | DECISIONS.md 2026-10-18, *the formats it only named* |
| PKWARE "strong encryption" (zip flag 0x40) | **named, refused per entry** | key material in a record nothing here parses (FORMATS.md, *Encryption*) |
| Disk images (`.image`, `.img`, `.iso`, `.cdr`, `.toast`, `.dmg`, `.smi`), Disk Copy 4.2, DART | **not recognised** | a filesystem, not a codec; MacMount's (DECISIONS.md 2026-09-25, *the disk images that found another home*) |
| PMarc (`-pm0-`, `-pm1-`, `-pm2-`) and `-lhx-` | **not recognised** | another family behind an LZH-shaped header; neither reached a Macintosh |
| Self-extracting LZH | **not recognised** | nothing says where the first header is (DECISIONS.md 2026-10-05, *the scan that was already being paid for*) |
| RAR, 7z, bzip2, xz, Cabinet, Zoo, ar/`.deb`, cpio, ARJ, Zstandard, lzip, lrzip, WIM, Apple Archive | **not recognised** | not Macintosh formats (DECISIONS.md 2026-10-18, *the formats it only named*); held by `tools/run_foreign.py` (TESTING.md, *Archives this engine does not have*) |
| SuperDisk! method 13 | **not implemented** | its module refuses to decompress, so nothing could grade a decoder (FORMATS.md, *Module 13*) |
| A MIME part's `Content-MD5` | **not checked**; a wrong `message/partial` anchor comes out wrong with exit 0, as from munpack | declined by the maintainer (DECISIONS.md 2026-10-11, *the digest our own oracle could not compute*) |
| Zip64 past 4 GB | **over-4-GB fields refused** (per archive, or per entry) | a format change, not a type change (DECISIONS.md 2026-08-28, *what a width costs*; FORMATS.md, *Size limits*) |
| Archives opened in a quick burst while MacExtract is busy | **dropped silently**; one more at a time is queued | the maintainer (DECISIONS.md 2026-11-01, *the Open item MultiFinder looks for*) |
| A read error while the format is still being found | reads **"not a recognized archive"** | the maintainer: either way only a good copy helps (DECISIONS.md 2026-11-07, *the read error that read as end of file*) |
| The wait before the first callback — up to 2.8 s (BinHex) on a Mac Plus | **accepted** | the scan that finds a zip behind other bytes (DECISIONS.md 2026-11-08, *the scan made twice*; FORMATS.md, *How long a click waits*) |
| MacExtract as Internet Config's post-processor | **out**; `companion/icsetup` kept at 9e149a5 | Internet Config cannot say where a download goes; those are the post-processor's preferences, and MacExtract has none (DECISIONS.md 2026-11-09, *the helper Internet Config would call*) |
| One shared file for the code every helper carries | **not built**; each helper carries its own | the maintainer, 2026-12-12 |
| A click waiting for the next progress callback or write — about a second at most on a Mac Plus (FORMATS.md, *How long a click waits*); a short click on the menu bar lost; a menu held down pauses the extraction | **accepted** | input is queued; Cancel flashes when taken (DECISIONS.md 2026-11-06, *the step a click waits for*; 2026-12-11, *the click a write answers*) |

Nothing is detect-only: an unextractable file is `UNC_FORMAT_UNKNOWN`
(DECISIONS.md 2026-10-18, *the formats it only named*).

## Limits of the formats themselves

**What would change any of these: nothing in the format.**

- **An encrypted classic StuffIt archive without its resource fork cannot be
  decrypted**: the password verifier is its `'MKey'` (FORMATS.md,
  *Encryption*). With the password, a 2^32 search graded by the entries'
  CRCs recovers the IV (measured); not implemented.
- **A fat self-extracting StuffIt set's part 1 without its resource fork is
  refused** (*checksum mismatch*); the re-cuts that would read it were
  declined (DECISIONS.md 2026-10-24, *the sum each part carries*).
- **A fork from a third-party StuffIt compressor module (nibble 7)** is
  refused, the module id named; none has surfaced (FORMATS.md, *What an
  Optimizer did to the fork*).
- **A raw brotli stream cannot be identified**: RFC 7932 §9.1 has no magic.
- **A cut tar cannot be noticed**; every other format notices a cut
  (`tools/run_truncation.py`).
- **One 46-byte window of a DiskDoubler DDA2 archive is ambiguous**
  (DECISIONS.md 2026-08-29, *a cut archive*).
- **A uuencoded set missing a middle part decodes short, silently**
  (`tests/harness/run_uu.py` asserts it).
- **An mpack AppleSingle/AppleDouble's dates land shifted by the zone
  offset**: the RFC is followed (DECISIONS.md 2026-10-17, *dates in the
  Macintosh's own zone*).

---

# Part 2 — Open items

## Leaving XADMaster: the original programs as the oracle

No fact in the engine is read only in XADMaster, libxad or macutils (NOTICE). Every
graded fork but 146 has a second reader of record, the writer's own
program wherever one runs here (TESTING.md, *What `unar` alone vouches
for, per format*), and a disagreement between readers is decided case by
case (DECISIONS.md 2026-11-08, *the reader that disagrees*). **The 146
with `unar` as their sole oracle** are all in one archive:

| forks | fixture | tried | what would close it |
|---|---|---|---|
| 146 | `sit14-wild-sitdlx703.sit`: 145 empty data forks (144 of them entries it never writes), StuffIt Engine's resource fork | its own Installer installed the rest; Expanders 7.0.3 and 5.5 write nothing, typed `SIT5` or `SIT!`; deark has no StuffIt 5 reader | a reader of method 14 other than the Installer; none is known (hypothesis: it is the Installer's alone) |

## The metadata the archives hold and the readers drop

Every reader delivers what its format holds and the shell writes all of it
(DECISIONS.md 2026-10-17, *the metadata, carried to the disk*, *the archives'
own Finder info*), except what this table names. **Each needs its own source
or measurement before it is read.**

| format | stored, not read | oracle |
|---|---|---|
| LZH | 0x71 (a comment, as XADMaster reads it), 0xcc (`lha_os9_211c`: 12 bytes; lhasa reads only a u16 of permissions at +7, `ext_header.c:356-372`, "not clear what it's all for"), a level 0/1 name's bytes after a NUL | no writer known for 0x71 or the NUL name; not in UNLHA32's list; none in 155 LZH/LHA files; OS-9 LHa 2.11c's source not found (osk-freeware has its manual and an LHarc 1.x port only) |
| AppleSingle entry 11, in a MIME `multipart/appledouble` part or a Mac OS X sidecar | ProDOS file info, read in an AppleSingle or AppleDouble file (DECISIONS.md 2026-12-11, *the ProDOS file info*) but not through the resident record reader these two share, which every extraction's budget pays for | no writer known: Mac OS X's `copyfile` writes entries 9 and 2 only; no `applefile` part with 11 seen |

Closing a row: the reader delivers the field with a `Source:` and a grade,
and `tools/run_meta.py` holds it.

## Two-byte scripts: Japanese names on either System

Names reach HFS as the archive's bytes, so MacJapanese (Shift-JIS) names
read right on KanjiTalk (measured on KanjiTalk 6.0.7, Mini vMac's Plus:
zip, tar and UNLHA32's code-page-932 LZH, names whose second bytes are
`\`, byte for byte and drawn right; and a level-0 LZH name with no dirname
header, 表示.txt one name and 表示`\`a.txt a folder 表示 holding a.txt).
HFS folds two names into one as its own comparison has it, on either
System: the second is numbered `~1` and nothing is overwritten, and that
includes two different kana whose second bytes differ only in case, ア
(`83 41`) and ヂ (`83 61`), measured on both. What breaks is a byte read
alone: second bytes run 0x40–0xFC, so `\` and `a`–`z` fall inside a
character; `/` and `:` cannot.

| what | on a Japanese System | on a Roman System | status |
|---|---|---|---|
| **a name cut to 31 bytes**, or shortened for `~N` | ends on a lone lead byte, drawn as a box (measured: a 33-byte zip name), or the lead byte takes the `~` of `~N` for its second (measured: 26 × `A` + 表示 numbered `~1` is cut after `8E`, and `8E 7E` draws as 止: "…表止1") | broken once moved to a Japanese Mac | both measured; a fix (+120 B resident) is on tag `archive/sjis-name-cut`, parked by the maintainer until a user reports it |
| **UTF-8 names folded to MacRoman** (StuffIt 5; DECISIONS.md 2026-09-22, *a name an HFS volume can hold*) | a kana or kanji name is lost | lost | read in the code; a Unicode-to-JIS table is ~14 KB (ESTIMATE), which could be an overlay image (hypothesis, not priced); on a PowerPC Mac the System's Text Encoding Converter converts it, reached from 68K code (measured on Mac OS 9.2 under QEMU; `~/.cache/macextract/specimens/tec-probe/`); a 68K Mac has none |
| **LZH 0x44/0x45, the UTF-16 name and path** (UNLHA32 under a Western code page stores テスト.txt as `___.txt` and the real name only there) | the name is recoverable only from 0x44 | folds to the same `___` | measured; a reader is on tag `archive/lzh-utf16-names` (the LZH image +680 B, resident 0), to land with a Unicode-to-JIS conversion |
| **the menus' ellipsis** (`0xC9`) | half-width ﾉ (measured: *Save as Text…*); the Open and destination dialogs are the System's and draw right | right | kept by the maintainer until a user reports it |
| **a Finder comment cut to the Desktop Manager's length** | can end on a lone lead byte | invisible | hypothesis |
| **a set's part names matched with `EqualString`** | a second byte in `a`–`z` folded | — | hypothesis, unlikely to matter |

**Closes** row by row: a fix graded against LHa for UNIX with
`MULTIBYTE_CHAR` (in `tools/sandbox.py`), or a run on KanjiTalk 6.0.7
(tools/vmac/README.md, *A KanjiTalk 6.0.7 boot floppy*). Safe, read in the
code: the `/`↔`:` swaps (both below 0x40); zip, which never splits on `\`.
Not run on KanjiTalk: StuffIt 5's UTF-8 names (no writer here), comments
(System 6 has no Desktop Manager), part names.

## Mac OS X's sidecars: what they hold and the engine does not read

Sidecars are put back on their file (DECISIONS.md, *the sidecars Mac OS X
left beside the file*). Left, none with a specimen:

- **A tar sidecar written after its file** comes out as itself; bsdtar never
  writes that order.
- **The sidecar is decoded twice** (`zip_side`); about 8 % of
  `MacburgerHelper.zip`'s instructions (ESTIMATE, `tools/m68kprof.py`);
  `UncSink.set_info` taking the Finder info late would drop the first. On
  the Mac that zip's time is mostly file work (161 of 295 s), which this
  does not touch.
- **A pax header between a tar file and its sidecar** is stepped over; no
  specimen (hypothesis: bsdtar writes one for a non-ASCII name). A pax
  `path` there is not read by the look-ahead either, so a sidecar named
  only by one is not paired (measured on generated tars, 2026-12-25: two
  entries; a reader is on tag `archive/review-text-alternatives`, +400 B
  of the tar image on the reader not taken, not re-priced on the one
  that was).
- **A zip whose sidecars lie after their files is paired in quadratic
  time**: 4,000 pairs take 11 s on a sanitizer build (measured), with
  progress and Cancel since 2026-12-25. Linear needs an index of names in
  RAM; no such zip from a real writer is here.

## Left by the review of 2026-12-23

**DiskDoubler**: a stored method-10 block's XOR is not compared (no genuine
specimen; DECISIONS.md 2026-12-25, *the review's improvements, each priced first*).
**The helper** on a one-drive Macintosh whose MacExtract is only on the
ejected disk: asked for last by the stub's code, not followed to the
launch.

## uuencode: what is left of the gap

12.0 s on a 7 MHz Mac Plus for `speed-uu-200k.uu` against UUTool 2.3.2's
9.1 s, both timed the same way (FORMATS.md, *Each format's own program*).
5.8 million 68000 instructions (`tools/m68kprof.py`): each line's end
found and its characters checked 2.36 million, the decode 2.07, the zip
end-record search 0.52 (DECISIONS.md 2026-11-20, *the character uuencode
touched five times*; 2026-11-21, *the banner a binary file was searched
for*). Left:
- **The zip end-record search**, on the uuencoded file before the text
  probes run (`src/unc_formats.h`) and on the decoded one when it is
  checked for another layer. A skip search saves 0.13 million, not worth
  its bytes.
- **Not a table:** a 256-byte table of character classes takes 5.80 →
  5.47 million instructions but 11.8 → 12.3 s for +232 B of the text
  image (`refspeed.py --ref ours`, `mv-4M-1x`, byte-exact): an indexed
  load costs a 68000 more than the two compares.
- Parity beyond that is the assembly pass below.

## Load only the decoders an archive needs

**Approved by the maintainer 2026-12-28, not started.** Where memory is short,
MacExtract holds the sniffer and the windows alone, and reads the decoders once
the archive is sniffed. Today it reads the whole bundle again after a dialog has
borrowed from it, and says "Not enough memory for MacExtract" where that does
not fit (DECISIONS.md 2026-12-28, *the bundle lent to the dialogs*). A Macintosh
with room for everything behaves as it does now.

**What it is worth (sums of `tools/budgets.txt`, not a build).** The sniffer,
the destination dialog, a set's setup and the three CRC images the sniffer
calls are 40,878 B of the bundle's 271,272. An archive then wants, without its
ciphers: Compact Pro 9.6 KB, DiskDoubler 20.6, StuffIt 21.1, StuffIt 5 21.5, a
BinHex of a StuffIt 24.5, a deflated zip 27.3.

**The design:**
- **At launch** the whole bundle; if it does not load, those 41 KB alone.
- **A dialog refused an allocation** takes all but those 41 KB, where
  `ovl_grow` gives the images after the setup's. The CRC images are after them
  in id order, so the bundle's order or the cut has to change.
- **After the sniff** the plan (`mac/release_plan.inc.c`) says what is kept, and
  only that is read. The plan itself runs readers: the envelope peek, and a
  listing where the dialog's count did not finish. A layer under an envelope is
  a second read.
- **Below that**, the message that is there now.

**What is not settled:**
- **Reading one image out of the bundle.** `ReadPartialResource` is System 7's.
  Either the 41 KB are a resource of their own and the rest is read from the
  application's resource fork at an offset, or each image is a resource, as
  `mac/ovl_load_lazy.c` has them, which makes the launch some fifty reads.
- **Resident bytes**: the reading code can be in the setup's image, which the
  41 KB hold. The rule is 0 B; the loan cost 224.
- **One floppy drive**: the application's disk is asked for after the archive
  is chosen. Count the swaps with `onedrive.py`.

**How to test it:** `interactive.py --sysheap-extra` on `mv-512Ke` and, for the
sets, `--cutset dd|splitit` on `mv-512Ke-1d`. Sweep the levels: a dialog short of
memory opens at one level and bombs 1 KB above it, so one passing level says
nothing. Look at every screen. A folder of 200 files is a case of its own.

## The bundle on a 512Ke

**9,624 B of growth are left** before the destination dialog has too little
memory on a 512Ke under System 6.0.8 (`tools/check_app_size.py`, which fails
then; DECISIONS.md 2026-12-28, *the 1,224 bytes a 512Ke had left* and *the
switches zlib lost in the bundle*). A format costs 2 to 9 KB. INITs
and drivers come off the same figure, which is a stripped System's. Past it
nothing bombs: the dialog borrows the decoders' memory, and they are read again
(DECISIONS.md 2026-12-28, *the bundle lent to the dialogs*).

**What would close it: the decoders' images packed in the bundle.** Not
started. Sizes are ESTIMATES, a cost model and no packer, for the 221,516 B of
images that are neither the sniffer nor the shell's:

| packed one by one | B |
|---|---|
| deflate | 155,844 |
| an optimal LZ parse, bit-aligned (ZX0's kind) | 160,468 |
| **the same, with the sniffer's image as its dictionary** | **147,325** |

- **The dictionary** is in memory, unpacked, whenever a decoder is wanted. Its
  relocated longs and its `.data` are not what the file holds, and the packer
  may not refer to them: the last row is a little low for that.
- **The unpacker** goes in the sniffer's image: nothing is unpacked once the
  sniffer is released. Resident: only "is this image packed" and the call.
- **At the release** everything kept is unpacked before `ovl_pack` moves
  anything, or the move overwrites the unpacker while it runs.
- **Before the release** the dialog's count and the envelope peek run readers,
  so an image is unpacked on demand there, without leaving a hole under the
  engine's heap, and once: an image keeps its `.data`.
- **First step**: a packer and an unpacker, timed on `mv-4M-1x`. Unmeasured
  so far: the time (a guess, under 1 s for what one archive keeps) and what a
  floppy launch gains by reading some 74 KB less.

Cheaper and smaller: the code two images carry each, Compact Pro's forks in
`ovl_dd` and the sidecars in `ovl_zip`, as shared images, about 5.5 KB
(ESTIMATE). The image header's byte of shared-image bits is full.

## Hand-written 68000 assembly: candidates, held for one VM pass

**Not started, by decision**: the candidates are built, tested and timed
together in one pass; they and their ESTIMATES are FORMATS.md's
(*Hand-written 68000 assembly: the candidates, estimated*; DECISIONS.md
2026-10-09, *what GCC will not do with an index*).

**Prerequisites for the pass:**
- **a `qemu-m68k` lane in `ci.sh`** running `run_crypt.py`,
  `run_privatefile.py`, the differential suite and a
  `UNC_ARS_FORCE_SAMPLED` build: nothing else grades an assembly path. The
  StuffIt 5 part exists (TESTING.md, *Arsenic's divu, under qemu-m68k*).
- **a timing build that can open an encrypted archive** (a compile-time
  password beside `UNC_AT_TIMING`): the tick probe reaches no cipher today.

## Formats classic Mac programs wrote that nothing here opens — leads, not findings

From Macintosh Repository's *Compression & Archiving* category
(`companion/harvest/macrepo-compression.tsv`). **Every row is from a
program's name and description; none has been held against a file.**

| format | programs there | here |
|---|---|---|
| shell archives (`shar`) | unshar | named nowhere |
| backup sets | Retrospect 1.x/2.1, Fastback, HFS Backup, MacBack, Network DiskFit | named nowhere |
| splitters that may add a header | MacHacha, SplitsVille, Split&Concat | plain `.001`, DiskDoubler's, Split & Join's and SplitIt!'s |
| unidentified | GIF Blast, MacSQZ!, The Parer, RadicalSqueeze, BKOS Compress, FileCrypt, Big Hairy Installer, MacToVax | format not known |

Closing a row: a specimen written by the program, then a second reader to
grade against.

## yEnc: what is left

- **No yEnc file from the wild**: every input is written here from the
  draft. Closes with one, decoded by yEnc TZ (tools/vmac/README.md, *yEnc
  TZ 1.13*).

## BinHex before 4.0: what is not graded

- **Davis's BASIC versions between 1.0.0 and 3.0.0, and Lempereur's
  BinHex 1.0**: neither program nor output found. Davis's 3.0.0 is read
  from its listing, not run (`docs/formats/binhex2.md`, *William Davis's
  BinHex 3.0.0*). Closes with a copy of either, or a run of 3.0.0.
