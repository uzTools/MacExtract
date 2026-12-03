# OPEN_ITEMS.md — what is missing, and what is deliberately not

1. **Part 1, out of scope** — decided or impossible, recorded so nobody
   re-litigates it. Read it before starting work on a format.
2. **Part 2, open items** — what is not done or not verified, each with
   what would close it. A closed item moves out (lesson to DECISIONS.md,
   withdrawn claim to BLOCKERS.md, numbers to FORMATS.md).

Nothing here stops the engine or the CLI, which are byte-exact against the
oracle across 1,001 fixtures in `./ci.sh`.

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
| Compression | not implemented | this is an extractor |
| Get Info comments on a disk without a Desktop Manager — System 6 and 3.0 volumes, floppies under System 7 | **not written; nothing says so**. Under AppleShare's Desktop Mgr INIT on 6.0.8, written into a database that Finder's Get Info does not show (measured, DECISIONS.md 2026-11-13, *the database that lists nothing*) | the maintainer, 2026-10-17: a second write path on some Systems only (DECISIONS.md 2026-10-17, *the metadata, carried to the disk*). **Priced 2026-11-14**: −368 to −528 B of every budget resident, or −256 B and −660 B for formats with comments as an image; buys System 3.0 and System 6 under the Finder alone — under MultiFinder and on a System 7 floppy the Finder holds the `Desktop` file open and nothing can be written (DECISIONS.md 2026-11-14, *the comment the Finder keeps in its Desktop file*) |
| Extracting onto an MFS disk | **out of scope, decided 2026-10-15; what happens is not documented** | a second write path (DECISIONS.md 2026-10-15, *the File Manager a 64K ROM has*) |
| Invisible folders in the Open dialogs (`Move&Rename`, `TheVolumeSettingsFolder`) | **listed; invisible files are not** since v0.45.0 | Standard File's Open does not pass folders to the file filter (measured on Mac OS 9.2); only System 7's CustomGetFile does, and one dialog serves every System (DECISIONS.md 2026-11-02, *the dialogs that became the application*) |
| A split or spanned-zip part renamed on a floppy | **ejected with the wrong disks** since v0.45.0 | the maintainer's call, one drive in mind: found once copied off the floppy (DECISIONS.md 2026-10-31, *the disk Standard File took first*) |
| Choosing which entries come out, in the Macintosh application | **not implemented; the CLI's `--only` ships** | decided 2026-09-26; branch `selective-extract` kept (DECISIONS.md 2026-09-26, *the feature that was parked, and is now out*) |
| Hardware decoding — FPU, coprocessor, NuBus card | **not implemented** | every codec is integer work; Arsenic's divides are 0.72 % of a run (DECISIONS.md 2026-09-23, *hardware decoding*) |
| The Macintosh 512K — 64 KB of ROM — without a Hard Disk 20 | **runs, cannot extract** | no HFS to write to (DECISIONS.md 2026-10-15); with the `Hard Disk 20` file it extracts under emulation, and a real one is MANUAL_TESTS.md, *A Macintosh 512K with a Hard Disk 20* (FORMATS.md, *A true Macintosh 512K*). A **128K** is out on the heap total (FORMATS.md, *A Macintosh 128K*) |
| StuffIt X (`.sitx`) | **not recognised** since 2026-10-18 | DECISIONS.md 2026-10-18, *the formats it only named* |
| PKWARE "strong encryption" (zip flag 0x40) | **named, refused per entry** | key material in a record nothing here parses; XADMaster refuses it too (FORMATS.md, *Encryption*) |
| Disk images (`.image`, `.img`, `.iso`, `.cdr`, `.toast`, `.dmg`, `.smi`), Disk Copy 4.2, DART | **not recognised** | a filesystem, not a codec; probes in `attic/`; DART left for MacMount 2026-09-25 (DECISIONS.md 2026-09-25, *the disk images that found another home*) |
| PMarc (`-pm0-`, `-pm1-`, `-pm2-`) and `-lhx-` | **not recognised** | another family behind an LZH-shaped header; neither reached a Macintosh |
| Self-extracting LZH | **not recognised** | nothing says where the first header is, unlike a zip (DECISIONS.md 2026-10-05, *the scan that was already being paid for*) |
| RAR, 7z, bzip2, xz, Cabinet, Zoo, ar/`.deb`, cpio, ARJ, Zstandard, lzip, lrzip, WIM, Apple Archive | **not recognised** since 2026-10-18 | not Macintosh formats (DECISIONS.md 2026-10-18, *the formats it only named*); held by `tools/run_foreign.py` (TESTING.md, *Archives this engine does not have*) |
| SuperDisk! method 13 | **not implemented, no specimen wanted** | its module refuses to decompress, so nothing could grade a decoder (FORMATS.md, *Module 13*) |
| A MIME part's `Content-MD5` | **not checked**; a `message/partial` anchor that is not a part comes out wrong with exit 0, as from munpack | priced at **+1,446 B** of `ovl_text`, declined 2026-10-11 (DECISIONS.md 2026-10-11, *the digest our own oracle could not compute*) |
| Zip64 past 4 GB | **counts and the per-entry escape read; over-4-GB fields refused** (`UNC_ERR_UNSUPPORTED` per archive, `UNC_ERR_TOOLARGE` per entry) | a format change, not a type change (DECISIONS.md 2026-08-28, *what a width costs*; FORMATS.md, *Size limits*) |
| More archives opened in a quick burst while MacExtract is busy — a second double-click during a helper's stay, archives of several creators at once | **dropped silently** (two `SIT!` archives 2 s apart: both lost, 7.0.1, one run; several creators: not run) | the maintainer, 2026-11-02: a limitation of the application. One more archive at a time is queued: File > Open... on every System, a double-click under MultiFinder and System 7 (DECISIONS.md 2026-11-01, *the Open item MultiFinder looks for*) |
| The report window's 6,539 B of fixed buffers (`gRepBuf` and the row arrays) | **kept** | the maintainer, 2026-11-08: until something needs the bytes; neither 512 KB refusal is within them (DECISIONS.md 2026-11-08, *the report pool that stays*) |
| A read error while the format is still being found | **"not a recognized archive"**, not "read error" (`mac_sink_test --ioerr` on `derived-MUSFMT10.ZIP`) | the maintainer, 2026-11-08: a bad sector is a corrupt archive, and either way only a good copy helps (DECISIONS.md 2026-11-07, *the read error that read as end of file*) |
| The wait before the first callback — up to 2.8 s (BinHex) and 1.0 s (Tar) on a Mac Plus, 1.0 s or less elsewhere | **accepted** since 2026-11-08 | the maintainer: initial loading time is fine where the scan is needed. It is: the zip pair's walk of a file's last 64 KB is what finds a zip behind other bytes, and the text and tar probes sit after it so they cannot take one (DECISIONS.md 2026-11-08, *the scan made twice*; FORMATS.md, *How long a click waits*) |
| MacExtract as Internet Config's post-processor, so a download is extracted without a double-click | **out of scope** since 2026-11-09; `companion/icsetup`, which set it up on Mac OS 9.2, is kept at 9e149a5 | the maintainer: Internet Config says only whether and by whom a download is post-processed, not where it goes or whether the archive is deleted, which are the post-processor's own preferences, and MacExtract has none (DECISIONS.md 2026-11-09, *the helper Internet Config would call*). A download reaching MacExtract through the `SITx` helper where Expander is absent would be welcome, not pursued (not measured) |
| A click during an extraction waiting for the next progress callback — 1–2 s on a Mac Plus for most formats at the 1 KB step; a short click on the menu bar lost; a menu held down pausing the extraction | **accepted** | the maintainer, 2026-11-06: input is queued and Cancel flashes when it is taken; the window's lack of responsiveness is known and the user is warned (DECISIONS.md 2026-11-06, *the step a click waits for*); the wait before the first callback is the row above |

Nothing is detect-only since 2026-10-18: an unextractable file is
`UNC_FORMAT_UNKNOWN` (DECISIONS.md 2026-10-18, *the formats it only named*).

## Limits of the formats themselves

**What would change any of these: nothing in the format.**

- **An encrypted classic StuffIt archive without its resource fork cannot be
  decrypted by anything**: the password verifier is its `'MKey'` resource
  (FORMATS.md, *Encryption*). With the password, the archive IV is
  recoverable by a 2^32 search graded by the entries' CRCs (measured
  2026-10-13); not implemented.
- **A fat self-extracting StuffIt set's part 1 without its resource fork is
  refused** with *checksum mismatch*: its segment ends at the fork's `'endD'`
  (DECISIONS.md 2026-10-24, *the sum each part carries*). Two re-cuts, 128 B
  and 304 B resident, declined 2026-10-24 (DECISIONS.md, *the fork that was
  never downloaded*).
- **A fork compressed by a third-party StuffIt compressor module (method
  nibble 7) is not decodable**; none has surfaced. The engine names the
  module id and refuses the entry (FORMATS.md, *What an Optimizer did to the
  fork*).
- **A raw brotli stream cannot be identified**: RFC 7932 §9.1 has no magic.
- **A cut tar cannot be noticed**: no directory or length, and trailing zero
  blocks are not reliable (`derived-popper-1.7.tar` has none). Every other
  format notices a cut (`tools/run_truncation.py`).
- **One 46-byte window of a DiskDoubler DDA2 archive is ambiguous**: a cut
  there is a valid ending (DECISIONS.md 2026-08-29, *a cut archive*).
- **A uuencoded set missing a middle part decodes short, silently**; a
  missing last part is caught. `tests/harness/run_uu.py` asserts this.
- **An mpack AppleSingle/AppleDouble's dates land shifted by the Mac's zone
  offset**: mpack stores the wall clock in entry 8, which RFC 1740 makes GMT,
  and nothing in the file names its writer. The RFC is followed, decided
  2026-11-08 (DECISIONS.md 2026-10-17, *dates in the Macintosh's own zone*).

---

# Part 2 — Open items

## Leaving XADMaster: the original programs as the oracle, and the licence

**Reopened by the maintainer 2026-11-06**, after *the licence cannot
move* had been settled on 2026-09-19: XADMaster stops being the yardstick
and the source. Two items. The first changes what grades a fork and does
not move the licence; only the second does.

### What grades a fork

`unar` 1.10.8 grades most of the 1,001 fixtures' manifests; `macunpack` and
deark grade the forks it fails (TESTING.md, *The oracle*). The writers' own
readers already grade StuffIt Deluxe 2.0.1's output, SuperDisk!'s modules,
DiskDoubler's methods 3–5, Now Compress, Private File, AppleLink packages
and the Finder metadata each expander puts back; StuffIt Expander 4.0.2, both
forks of classic StuffIt and Compact Pro, and Expander 5.5, both forks of
StuffIt 5 (TESTING.md; FORMATS.md).

- **Counted** 2026-11-08, StuffIt 5 re-graded 2026-11-28 (TESTING.md, *What
  `unar` alone vouches for, per format*): now 2,020 forks have `unar` as
  their sole oracle (arithmetic, not a recount), the largest block Zip's
  598. StuffIt 5 is done: Expander 5.5 corroborates 32 of 34 archives (818
  forks); `synth-sit14.sit` (Expander 5.5 and 7.0.3 write nothing from it) is
  undecided; `sit14-wild-sitdlx703.sit` is graded by its own Installer (136
  forks) (TESTING.md, *StuffIt 5 against StuffIt Expander 5.5*). No
  writer is missing for any format with committed fixtures.
- **Then per format:** its manifests re-recorded with the writer's own
  reader in `oracle`, one emulator at a time, each run under two hours; a
  writer this machine has no copy of goes to MANUAL_TESTS.md. Where that
  reader disagrees with the stored CRC or another reader, each case is
  decided on its own (DECISIONS.md 2026-11-08, *the reader that disagrees*).

### What still holds the licence

LGPL-2.1-or-later, through the four files that hold transcribed code
(`CODE` in `tools/check_provenance.py`, **code** below). The other rows are
facts read in somebody else's code, 0BSD already, and stay listed because
leaving XADMaster is about where the knowledge came from (DECISIONS.md
2026-11-08, *the code we wrote*). Of the 10 `CARRIES` files, 5 owe
XADMaster, 3 owe libxad, the Amiga library XADMaster carries them from
(`unc_lzdyn.c`, `sit14.c`, `fmt_dd.c`; same licence), and
`fmt_hecx.c` and `fmt_binhex_probe.c` owe macutils' hexbin, whose README
puts "some parts" under the GNU licence (NOTICE). **A re-citation does not
close a row**: the code has to be our own, written from facts this project
established — a published description, the original program's behaviour on
chosen input, or its own code read as BinHex 2.0's and Packit III's were
(NOTICE) — and the file moves to `HISTORICAL`, and out of `CODE` with its
SPDX line, in the same commit.

| what | known | what would close it |
|---|---|---|
| `unc_lzdyn.c` — `-lh2-` and `-lh3-`, libxad's, **code** | lhasa implements neither; LHa for UNIX has its own licence (DECISIONS.md, *the 3,504 bytes that stay*) | a description written from what the original DOS LHA emits under DOSBox |
| `src/sit14.c` — StuffIt's method 14, libxad's, **code** | libxad's `SIT_14` is the only implementation (FORMATS.md, *StuffIt's method 14*) | a description written from StuffIt 5's own engine; the largest row, not priced |
| `fmt_arc.c` — Crunch 5/6/7, Crush, the method numbers, **code** | no other implementation of 7 or Crush; not taken 2026-09-22 | the DOS originals as encoders, and a description |
| `fmt_dd.c` — the per-method rules, and the DDAR 0x20 raw-fork shape, libxad's, facts | methods 2, 5 and 7's codecs left 2026-11-09 for DiskDoubler 3.1.2's own decoders (`docs/formats/diskdoubler-splay-stac.md`; DECISIONS.md 2026-11-09, *the decoders DiskDoubler shipped*) | the per-method rules: DiskDoubler's own expander on each; the 0x20 test: the maintainer's call, since DD Expand 3.7.7 ignores the flag on a DDAP record (DECISIONS.md 2026-11-22, *the flag DiskDoubler never read*) and no record here sets it |
| four tolerances no specification supports — the MacBinary CRC-16/0xA001 fallback and its nonzero-date test (zero dates accepted since 2026-11-21 where the file's length fits the forks: the btoa/atob Translator writes them; DECISIONS.md 2026-11-21, *the MacBinary with no dates*), the byte-swapped AppleSingle header, DiskDoubler's stored header CRC of zero | deark is a checked negative for all four; the two MacBinary ones are unexercised; kept, the maintainer's decision 2026-10-23 (DECISIONS.md 2026-10-23, *the probes next door*) | the writer that made such files, or the tolerance dropped |
| `fmt_hecx.c` (**code**), `fmt_binhex_probe.c` — hexbin's | *BinHex before 4.0*, below | BinHex 2.0's own `CODE`, as that item says |

## A later archive's destination dialog opens where Standard File last was

After File > Open... or a part dialog answered on a floppy, the next archive
the Finder handed over extracts onto that floppy unless the user moves the
dialog (measured, System 3.0 and 6.0.8; DECISIONS.md 2026-11-05, *the dialog where Standard File last was*).
**What would close it:** pointing the dialog at the archive's folder in a way
that keeps System 3.0's first dialog where it is with a second disk
mounted; the two versions measured cost 32 and 80 B and failed that, or
fixed only half. `relaunch.py --queue` and `--first-set` show it.

## The metadata the archives hold and the readers drop

Every reader delivers what its format holds and the shell writes all of it
(DECISIONS.md 2026-10-17, *the metadata, carried to the disk*, *the archives'
own Finder info*), except what this table names. **Each needs its own source
or measurement before it is read.**

| format | stored, not read | oracle |
|---|---|---|
| LZH | 0xff (mode, owner, creation and modification dates) and 0x71 (a comment), as XADMaster reads them; a level 0/1 name's bytes after a NUL; 0x46 (Lhasa's `lhmelt_16536` and `unlha32` sets) and 0xcc (`lha_os9_211c`), which nothing here reads or identifies | `lsar` for 0xff and 0x71; no specimen here of either, nor of the NUL name (measured: 155 LZH/LHA files, 2026-11-27) |
| AppleSingle entry 11 | ProDOS's access word | none; RFC 1740 gives its size, not its bits |

Closing a row: the reader delivers the field with a `Source:` and a grade,
and `tools/run_meta.py` holds it.

## Two-byte scripts: Japanese names on either System

Names reach HFS as the archive's bytes, so a Japanese Mac's MacJapanese
(Shift-JIS) names should read right on KanjiTalk and as MacRoman on a
Roman System, recoverable on a Japanese Mac (hypothesis: no KanjiTalk
tier). What breaks is wherever a byte is read alone: Shift-JIS second
bytes run 0x40–0xFC, so `\` (0x5C) and `a`–`z` fall inside a character;
`/` and `:` cannot. Every Mini vMac and QEMU tier boots an English System.

| what | on a Japanese System | on a Roman System | status |
|---|---|---|---|
| **an LZH name with no dirname header** (level 0/1, or level 2 without 0x02), where a lead-range byte (0x80–0x9F, 0xE0–0xFC; MacRoman é is 0x8E) sits right before `\` or `/` | a lead byte takes its second byte, so `\` after one is a character (fixed 2026-11-27, DECISIONS.md, *the name split at a 5C*) | such a name stays one name, where LHa 1.14 without `MULTIBYTE_CHAR` splits it | hypothesis: no specimen has one; not exercised |
| **LZH 0x46** (LHMelt 1.65, UNLHA32 2.67a: 1252 in all six of Lhasa's) | | | hypothesis: the writer's code page; a 932 would name Shift-JIS. Level 2 only; no 932 specimen, UNLHA32's header list not read |
| **a name cut to 31 bytes**, and the stem shortened for `~N` (`ComponentToStr63`, the numbering in `mac/macextract_mac.c`) | can end on a lone lead byte | invisible, but broken once moved to a Japanese Mac | read in the code, not run |
| **UTF-8 names folded to MacRoman** (StuffIt 5; DECISIONS.md 2026-09-22, *a name an HFS volume can hold*) | a kana or kanji name has no MacRoman form: lost | lost, not recoverable | read in the code; what the name becomes not measured. Writing such a name as MacJapanese would be decided by the name, not the System (one behaviour everywhere: DECISIONS.md 2026-10-12, *the application nobody could leave*); a Unicode-to-JIS X 0208 table is ~14 KB, an image of its own (ESTIMATE, not built) |
| **the menus' ellipsis** (`0xC9` in `mac/macextract_strings.h`: Open…, Find…, About…) | `0xC9` alone is the half-width katakana ﾉ | right | hypothesis |
| **a Finder comment cut to the Desktop Manager's length** | can end on a lone lead byte | invisible | hypothesis |
| **two names HFS folds into one** (its case-insensitive Roman compare, on every System) | names differing only in a folded byte (0x41/0x61) collide; the shell numbers the second `~1`, nothing overwritten | the same | hypothesis, not built |
| **a set's part names matched with `EqualString`** | a second byte in `a`–`z` folded | — | hypothesis, unlikely to matter |

Safe, read in the code: the `/`↔`:` swaps (both below 0x40); zip, which
never splits on `\`. **Closes** row by row: a fix graded against a second
reader (LHa for UNIX with `MULTIBYTE_CHAR`, in `tools/sandbox.py`), or a
run on a KanjiTalk System. One exists (measured 2026-11-27, its listing):
an installed KanjiTalk 7.5 System Folder, a trial build (試用版), on
MACLIFE 77's CD (January 1995, HFS; archive.org `maclife-kanjitalk-75`,
`MACLIFE-KT75.ISO.7z`, 216,497,349 B, SHA-1 `14b301b59a574cf7769e761b7f7570713a20657f`); downloaded and verified. **Measured 2026-11-27:** it boots under Basilisk II
(Quadra 650 ROM, 68040, 8 MB) to the Finder, but only with the host clock set
back: dated 2026 it shows the Japanese expiry dialog (有効期限が終了しました)
and shuts the machine down on OK; at 1995-01-10 it boots. The system script
stays Roman, not Japanese: the menu bar and Standard File read as MacRoman
mojibake (its Japanese strings, shown in a Roman font), so it is not yet a
Japanese tier, cause not located; MacExtract's File menu there reads
`Open…` with a real ellipsis, which says nothing about the `0xC9` row (still
hypothesis). **Measured 2026-11-28:** still Roman with all 271 files
copied (the 30 nested ones included) and with fresh PRAM (no xpram file), so
neither was the cause. The System's `itlc` resource names script 1
(Japanese) and `itl0/1/2` 16384 exist, so the file asks for Japanese; why
the Quadra 650 ROM comes up Roman is unexplained (hypothesis: the trial
wants a Japanese ROM; untested). The CD's Read Me says nothing about
non-Japanese Macs. Not a Japanese tier. tools/vmac/README.md, *A KanjiTalk 7.5 boot volume*.

## Mac OS X's sidecars: what they hold and the engine does not read

`__MACOSX/…/._name` and tar `._name` sidecars are put back on their file
(DECISIONS.md, *the sidecars Mac OS X left beside the file*). Left, none with
a specimen:

- **A Spotlight comment whose property list or string header starts past
  byte 1,024 of the sidecar**, or in a standalone `._name`, is dropped; one
  that starts inside and runs past is cut and reported (DECISIONS.md
  2026-11-07, *the comment the Desktop Manager cut*).
- **A tar sidecar written after its file** comes out as itself; bsdtar never
  writes that order. A pax header between the two is stepped over, no
  specimen (hypothesis: bsdtar writes one for a non-ASCII name).
- **The sidecar is decoded twice** (`zip_side`): once ahead of its file
  for the Finder info and the resource fork's size, once after its data
  for the fork. `UncSink.set_info` could take the Finder info late and
  drop the first; about 8 % of `MacburgerHelper.zip`'s instructions, the
  312-file zip of `macburger-helper.hqx`'s contents with a sidecar each
  (ESTIMATE from `tools/m68kprof.py`, 2026-11-21) — and on the Mac that
  zip's time was mostly file work (161 of 295 s), which this does not
  touch. Not done.

## uuencode: what is left of the gap

15.7 s on a 7 MHz Mac Plus for `speed-uu-200k.uu` against UUTool 2.3.2's
9.1 s; 8.1 million 68000 instructions, one pass (DECISIONS.md
2026-11-20, *the character uuencode touched five times*; 2026-11-21, *the
banner a binary file was searched for*). Each an ESTIMATE from the
profile, not built:
- **The zip end-record search, 0.8 million:** on the uuencoded file
  before the text probes run (`src/unc_formats.h`), and again on the
  decoded file when it is checked for another layer. A skip search was
  built and saved 0.13 million.
- **A 256-byte table** classing a character: measured 4.0 s for 416 B
  before the one pass; kept out by the maintainer until it comes
  cheaper.
- Parity beyond that is the assembly pass below.

## Hand-written 68000 assembly: candidates, held for one VM pass

**Not started, by decision (2026-10-09)**: collect the candidates, then
build, test and time them together in one pass. Every figure is an ESTIMATE
from the MC68000 timing table (DECISIONS.md 2026-10-09, *what GCC will not do
with an index*). The candidates are FORMATS.md's (*Hand-written 68000
assembly: the candidates, estimated*).

**Prerequisites for the pass:**

| what | why |
|---|---|
| **a `qemu-m68k` lane in `ci.sh`** running `run_crypt.py`, `run_privatefile.py`, the differential suite and a `UNC_ARS_FORCE_SAMPLED` build (build line: TESTING.md, *The 68000 profile*) | `ci.sh` runs x86, so nothing else would grade an assembly path. **The StuffIt 5 part exists since 2026-11-10** (TESTING.md, *Arsenic's divu, under qemu-m68k*), with the one instruction asked for outside the pass, Arsenic's `divu.w` (DECISIONS.md 2026-11-10, *the division libgcc was asked to do*) |
| **a timing build that can open an encrypted archive**: the autotest app with a compile-time password beside `UNC_AT_TIMING` | the tick probe cannot reach any cipher today |

**`-lh1-` (StuffIt method 5, LZH, ARC Trimmed), from MacMount's comparison
(2026-11-01).** Both are C, so neither waits for the VM pass. Each closes
when the tick probe times it on a method-5 or `-lh1-` fixture and the
overlay images' sizes are re-taken.

| what | evidence |
|---|---|
| **the tree walk with the bit reader inside it, no call in the loop**: bits left-aligned in a register, each a test of bit 7 and a shift by one | MEASURED by MacMount on the same tree: ~150 → ~106 cycles a level read off its listing, and 6.1 → 3.9 minutes for a disk at Mini vMac 1x (macmount VERIFIED.md, *The decoders rewritten*). Ours: 230 instructions an output byte against its 178 (its harness, not our flags). The CALL left the loop on 2026-11-09, `unc_bitin_bit` forced inline: method 5 −21 % of Plus engine ticks (FORMATS.md, *Inlining the shared readers*); what is left is the left-aligned register form |
| **the update scan on the `0xFFFF` sentinel** | FORMATS.md's row *`-lh1-`'s tree-update search* |

**Not taken from it:** a separate output ring (+2 KB peak per entry), and
16-bit node indices (CLAUDE.md, 68000 discipline: 32-bit arithmetic in hot
paths).

## Where a `.sit.hqx`'s time goes on a Plus: the file work not located

**Filed by the maintainer 2026-11-10.** MEASURED on one archive only,
`macburger-helper.hqx` (312 entries) on `mv-4M-1x`; the causes are
HYPOTHESES.

| what | evidence | what would close it |
|---|---|---|
| **create, `SetEOF`, close, `FlushVol` and catalog: 80 s** | split with the tick probe on `MacburgerHelper.sit` (the archive inside, 312 files, `mv-4M-1x`, 2026-11-20): `EnsureDir`'s folder lookups 2,289 ticks (38 s), `DirHold`'s folder dates 1,134 (19 s), the creates 622, close and `FlushVol` 477 (the per-fork `FlushVol` alone 145: removed, 223.1 → 217.6 s), open and `SetEOF` 240, `StampCat` 241 | the folder lookups: a memo of the previous entries' folders, built again 2026-11-22 and kept, with the per-fork `FlushVol` gone and a new file's record built instead of read (DECISIONS.md 2026-11-22, *the folders looked up again*): the whole archive 214.7 → 167.2 s; what is left of the 38 s is presumably the 311 folders' creates; the folder dates: set and read again at every folder switch |

## Resident bytes that could leave before extraction

Sizes MEASURED 2026-11-13 (`nm -S` of
`build/mac/MacExtract.code.bin.gdb`, one row per address); every saving is a
HYPOTHESIS until read off the builds and `tools/run_tiers.py` (FORMATS.md,
*What the application costs the engine*).

| what | resident | what would close it |
|---|---|---|
| the zip end-record scan, in both `ovl_exo` and `ovl_sniff` | 284 B of code (MEASURED 2026-11-27, after the joiner left); it stays resident because the exo and sniff images reach it through the host vector | one copy in each image would cost a bundle-keeping layer about 200 B (hypothesis, not built) |

## The files' total size in the destination dialog: priced, not built

Asked by the maintainer 2026-12-01: show the total to be extracted beside
the chosen disk's free space, with a warning when it will not fit.
Prototype: the CLI's listing (`opt.list_only`) run before `AskDest`, every
decoder still loaded; commit 6fef0791 on tag `archive/dest-size` (on
v0.47.0's tree; not run on an emulator, the dialog never seen).

| what | finding |
|---|---|
| total known from the directory or headers | StuffIt, StuffIt 5, Compact Pro, zip, LZH, ARC, PackIt, DiskDoubler, MAR, Tomes, Apple Backup, SuperDisk!, Now, AppleSingle/Double, MacBinary, BinHex, tar (MEASURED: `macextract l` over the corpus) |
| known only after reading the whole file | uuencode, MIME/base64 |
| unknown | gzip, `.Z`, LZ4, btoa, split sets (parts not open before the dialog); an envelope gives a lower bound only (hypothesis) |
| cost | resident CODE +372 B, A5 -4 B, `IMAGE_DESTDLG` +580 B (MEASURED, `retake_budgets.py --dry-run`) |
| time on a Plus | ESTIMATE: 0.1-0.4 s StuffIt (small), Compact Pro, zip; ~1 s tar; 1-3 s BinHex; **5-9 s for a 300-entry classic StuffIt**, which has no directory: a header read and a seek per entry |
| draft text | `Needs 3.2 MB, 40 MB free.` / `Too big: needs 3.2 MB, 1.4 MB free.` / `40 MB free.` / `Needs over 3.2 MB, 40 MB free.`; awaiting the maintainer |

**What would close it:** the maintainer's approval of the text; sizes
rounded up to the chosen disk's allocation blocks (bytes alone can be
megabytes off on a large volume); a cut-off or the read-ahead cache for a
long classic StuffIt; the time measured on the emulator; the 512 KB
fallback (listing out of memory shows the free space alone) seen.

## The progress window names a set's part, not the set

Seen by the maintainer 2026-12-02, wanted for the next release: extracting
a split set, the progress window's first line reads "Education.cpt.#1", the
part that was opened; since v0.47.0 the window asking for a part names the
set ("Education.cpt"). Closing it: the progress window shows the set's
name the same way. Cost not measured.

## A surrounding folder when an archive holds more than one item at its root

Wanted by the maintainer 2026-12-03, after StuffIt Expander 5.0.1's
*Create Surrounding Folder: When the archive contains multiple items*
(its Compression Extension, `DITL` 3006). Today every entry goes straight
into the folder chosen in the destination dialog. Not designed, not
priced. The engine hands entries over as it reads them, so the count at
the root is known beforehand only where a listing knows it (*The files'
total size in the destination dialog*, above). **What would close it:**
the folder's name and what happens when that name is taken; for an
envelope chain, which layer is counted; the cost measured on every axis.

## Formats classic Mac programs wrote that nothing here opens — leads, not findings

From Macintosh Repository's *Compression & Archiving* category, read
2026-10-12 (`companion/harvest/macrepo-compression.tsv`). **Every row is from
a program's name and description; none has been held against a file.**

| format | programs there | here |
|---|---|---|
| ShrinkIt / NuFX (`.shk`, `.bxy`), Apple II | ShrinkIt | named nowhere |
| shell archives (`shar`) | unshar | named nowhere |
| yEnc | yEnc TZ | named nowhere |
| backup sets | Retrospect 1.x/2.1, Fastback, HFS Backup, MacBack, Network DiskFit, Diamond | named nowhere |
| splitters that may add a header | MacHacha, SplitIt!, SplitsVille, Split & Join, Split&Concat | plain `.001` and DiskDoubler `SPLT` only |
| unidentified | GIF Blast, MacSQZ!, The Parer, RadicalSqueeze, BKOS Compress, FileCrypt, Big Hairy Installer, MacToVax | format not known |

Closing a row: a specimen written by the program, then a second reader to
grade against.

## BinHex before 4.0: what is not graded

- **No `.hex` from any writer but BinHex 2.0.** BinHex 1.0 and the BASIC
  BinHexes wrote it too (`reference/notes/BinHex.md`); closes with a specimen.
- **`src/fmt_hecx.c` is hexbin's.** BinHex 2.0's own `CODE` (5.6 KB) is the
  writer, and reading the layout out of it is the route Packit III 1.3 gave
  PackIt's ciphers (NOTICE).

## ZipIt archives: where the engine and ZipIt part

Measured on ZipIt 1.4 and 2.2.2 (DECISIONS.md 2026-11-06, *what ZipIt does
with a Macintosh file*). Line endings are not among them: extraction is
byte-exact by decision (DECISIONS.md 2026-11-07, *bytes as stored, never
converted*).

| what | status | what would close it |
|---|---|---|
| a segmented archive whose segments the user named freely (ZipIt asks "Save segment #%d as:") | not joined: parts are placed by `.zNN`/`.zip` (FORMATS.md, *Segments*); renamed, the set extracts byte for byte | an order read off the segments themselves, or the user's |

## The shell's own File Manager blocks, until multiversal's glue is inline

Switching to `HOpen`/`HOpenRF`/`HDelete` costs **+160 B** shipped today
(CODE +160, A5 0; +224 on 2026-10-19), so the hand-built blocks stay.
Inline glue alone does not make it free: the three inline cost **+32 to
+64 B** (measured with a local header, at 049d687; DECISIONS.md
2026-11-09, *the glue that was measured inline*). The seven I/O routines
are the shell's own inline code since 2026-11-11 (`mac/fm_inline.h`;
*the glue the shell expands*), so multiversal's generating them inline
would give MacExtract nothing more. Proposed upstream after MacExtract's
first public release (the maintainer, 2026-10-19), which v0.44.0 was
(2026-10-25): **not started**; posted by the maintainer.

## Apple Installer Tomes: what is not read, and what is not graded

The Tome reader is in, and the 'part' resources of an `ircp` file's or a
Tome's resource fork (FORMATS.md, *Apple Installer Tomes*). Left:

- **A MacBinary-wrapped `ircp` file's suitcase is `Tekton Plus~1`, the CLI's
  `Tekton Plus`** (measured 2026-11-30, `interactive.py --dest`, six `ircp`
  fixtures): the Tome is written while the envelope's output still holds the
  package's name, so it is numbered, and the delete that follows frees a name
  nobody takes. The intermediate itself is deleted (the earlier reading that it
  stayed was the harness killing the emulator with the floppy's last catalog
  block unwritten; DECISIONS.md 2026-11-30, *the intermediate that stayed*).
  **Would close it:** a `PBHRename` onto the freed name after the delete, priced
  by `retake_budgets.py --dry-run` at **+88 B CODE, +8 B A5** (the shipped
  figures are untouched); not built, the maintainer's call.
- **The per-fork checksum is unidentified** (+0x48, +0x58). Ruled out
  (measured 2026-11-11): byte, word and long sums, XOR, a rotating add,
  Adler-32, zlib's CRC-32, and every CRC-32 over eight polynomials, both bit
  orders, two initial values and two final XORs, over the decoded fork and
  over its stream with and without block headers; and in the 7.5.5
  Installer, decompressed whole, no CRC table, no reference to `idcp`, and
  no file atom of its script carrying any of 504 forks' values. So the
  Installer may never check it. Without it 1,308 of 3,704 single-byte
  changes are noticed (`tests/harness/run_tome.py`). Closes with the routine that
  writes it: Apple's Installer SDK packer, not on this machine.
- **10 of MacStamp's 16 `ircp` census files were not kept** (measured: not on El Mac 7); the six that are, are fixtures (`ircp-wild-*`): `run_diff.py` grades their MacBinary forks; the fonts and drivers they expand to were graded once by hand (2026-11-11), in no suite.
- **19 forks graded by their exact end alone**, of `tome-wild-modemscripts`
  and `tome-wild-websharing` (81 until Mac OS 9's installed copies were
  read, 2026-11-11): deark fails them with its own errors — "Bad distance
  code" where it reads the text codec as InstaCompOne, "TODO code11" for a
  long copy it does not implement — and no installed copy of their release
  is here. Closes with a Mac OS 8.6 installed with Web Sharing and the
  modem scripts; the one found, archive.org's `mac-os-8.6-hd.tar.gz`, has
  neither (measured 2026-11-23, `tools/vmac/README.md`, *Mac OS 8.6 media*).
- **deark widens InstaCompOne's long distance one output byte early** (at
  1,644; the specification and Apple's installed files say 1,645). Not
  reported upstream, and no minimal repro is written; the maintainer posts
  upstream reports.

## A floppy that starts the Mac: an open question, nice to have

On a Mac with one floppy drive and no hard disk, the System disk is asked
for again and again during an extraction (the maintainer's Mac Plus,
2026-11-16). A MacExtract floppy that is also a startup disk would remove
those swaps. Not a requirement; nothing is measured. Open:
- **800K:** a minimal System 6.0.8 and Finder beside MacExtract, for the
  Macs that ship without a hard disk (Plus, 512Ke, SE, early Mac II); the
  space it leaves, the helpers or not, and whether it should be a separate
  image so a System 7 Mac is never started from it by accident.
- **400K:** a System a Macintosh 512K (64K ROM) starts, on a disk that is
  MFS today because that ROM reads no other floppy; whether such a disk can
  also give MacExtract the HFS it needs to extract, and whether it fits.
- Whether shipping Apple's System files is possible at all.
- A cheaper part of the same gain, without a System on the disk: loading the
  System resources the Toolbox fetches once at launch and keeping them in
  memory; which ones they are is not measured.
- A long shot: a startup floppy with no Apple file on it, for the 68000
  Macs only (later ROMs need their own System). Hypothesis, not tried: boot
  blocks that name MacExtract as the startup application, a System file of
  our own, and the ROM's Toolbox for the rest. Missing without Apple's
  System: Standard File (MacExtract would need its own disk and file
  chooser), the System's ROM fixes, and the 64K ROM's HFS.

## The double-click helpers: what is left

`companion/` works (DECISIONS.md 2026-10-11, *the stub that hands it on*);
its helpers are in `dist/` and on both disk images since
2026-11-04 (twenty-five since 2026-12-03: Apple Backup's and the Installer Tome's since 2026-11-10, BinHex 4.0's and 5.0's since 2026-11-15, MacTar's since 2026-11-16, the btoa/atob Translator's, the MacBinary Translator's and UUTool's since 2026-11-21, Private File's since 2026-12-03; twenty-one were released in v0.46.0, twenty-four in v0.47.0) (DECISIONS.md 2026-11-04, *the helpers in
dist*). Left:

- **Each helper carries the same code: one shared file would hold it.**
  Twenty-four helpers of 6,912 B differ only in creator and bundle (and,
  later, icons). Proposed: a "Helper Code" file in the MacExtract Helpers
  folder holds the common code; each helper keeps its bundle, its icons and
  a small loader that opens that file from its own folder and jumps to the
  code. The helpers must then stay together in one folder, which the
  maintainer accepts (2026-11-16; finding MacExtract stays
  location-independent). Not measured: the code/resource split of a helper,
  the loader's size, the saving (estimated 50-60 KB across the set).

- **A program installed after its helper loses its icon on System 6 and
  3.0.** The Finder keeps the first bundle it meets for a creator, so the
  real program draws the generic application icon; on System 7.6.1 the
  helpers' 1984 dates fix it (measured, DECISIONS.md 2026-11-16, *the
  helper dated 1984*). Would close it: a program that rewrites the Desktop
  file, not built.

- **The stub's reclaim on System 7.x.** On 7.5.5 a helper opened by
  itself says it took its creator back and does not: the archive still
  opens in StuffIt Expander (DECISIONS.md 2026-11-13, *the registration
  that came last*). What the 7.5.5 Finder acts on is the rebuild's order,
  not either date; what would make a helper win there, short of a
  rebuild, is not found. On 6.0.8 and 3.0 the helper's alert is measured
  (error -50), and a creator held by StuffIt Expander was not reached.
  Untried, one 7.5.5 session for all of them (hypotheses, none run): the
  reclaim followed by a restart (the Finder may keep the creator's owner
  in memory); removing StuffIt Expander's entry as well as re-adding the
  helper's, then whether a desktop rebuild or Expander's next launch
  takes it back; deleting the Helpers folder and unzipping it again.
  Whichever works goes in the stub, or in one reclaimer app that walks
  all twenty-five creators in a launch (in the helpers zip, no byte of
  MacExtract's) — the maintainer's choice, later.
- **A helper launches under a bare program name.** On System 6 the
  Finder's launch screen shows the launching file's name alone in the
  menu bar, and a helper's file name is its row's short name
  (`companion/helpers.tsv`): double-clicking a `SegM`/`SIT!` archive
  shows "StuffIt", as if StuffIt itself were starting (measured: the
  maintainer's Mac Plus, 6.0.8, v0.46.0 staged, 2026-11-14). The
  maintainer wants a name that says it is MacExtract's helper. Not
  checked: what else reads a helper's file name (the stub's own lookup,
  `check_helpers.py`, MacStamp's records) and the 31-character limit.
- **An icon per document type, drawn by the maintainer.** Every helper's
  bundle points all its types at one family, MacExtract's archive icon
  (`companion/make_stub.py`); the twenty-five helpers claim 87 types between
  them (`DDAP` 44, `SIT!` 8, `SITx` 5, `MARc` 4, the rest 1 or 2;
  `companion/helpers.tsv`). The Finder draws a file's icon from the
  application that owns its creator, so these show on archives that keep
  their original creators, and cost MacExtract nothing: a helper's
  resource map is in the helper's heap. MacExtract's own bundle keeps the
  one archive icon, since a family there costs 72 B of its resource map
  (FORMATS.md, *Icons*). A colour family is about 2.3 KB of the helper
  and a black-and-white one (`ICN#`, `ics#`) about 320 B; the helpers zip
  is 74,882 B (corrected 2026-11-16; it said 64,657) and rides on the 400K floppy.
