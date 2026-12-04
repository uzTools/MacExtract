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
| Compression | not implemented | an extractor |
| Get Info comments on a disk without a Desktop Manager — System 6 and 3.0 volumes, floppies under System 7 | **not written, silently**; under AppleShare's Desktop Mgr on 6.0.8 written where Get Info does not show them (DECISIONS.md 2026-11-13, *the database that lists nothing*) | the maintainer, 2026-10-17: a second write path for some Systems (DECISIONS.md 2026-10-17, *the metadata, carried to the disk*); priced 2026-11-14 at −368 to −528 B of every budget, and nothing can write under MultiFinder or on a System 7 floppy (DECISIONS.md 2026-11-14, *the comment the Finder keeps in its Desktop file*) |
| Extracting onto an MFS disk | **out, 2026-10-15**; what happens is not documented | a second write path (DECISIONS.md 2026-10-15, *the File Manager a 64K ROM has*) |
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
| A MIME part's `Content-MD5` | **not checked**; a wrong `message/partial` anchor comes out wrong with exit 0, as from munpack | +1,446 B of `ovl_text`, declined 2026-10-11 (DECISIONS.md 2026-10-11, *the digest our own oracle could not compute*) |
| Zip64 past 4 GB | **over-4-GB fields refused** (per archive, or per entry) | a format change, not a type change (DECISIONS.md 2026-08-28, *what a width costs*; FORMATS.md, *Size limits*) |
| Archives opened in a quick burst while MacExtract is busy | **dropped silently** (two `SIT!` 2 s apart on 7.0.1, one run; several creators at once not run); one more at a time is queued | the maintainer, 2026-11-02 (DECISIONS.md 2026-11-01, *the Open item MultiFinder looks for*) |
| The report window's 6,539 B of fixed buffers | **kept** | the maintainer, 2026-11-08, until something needs the bytes (DECISIONS.md 2026-11-08, *the report pool that stays*) |
| A read error while the format is still being found | reads **"not a recognized archive"** | the maintainer, 2026-11-08: either way only a good copy helps (DECISIONS.md 2026-11-07, *the read error that read as end of file*) |
| The wait before the first callback — up to 2.8 s (BinHex), 1.0 s (Tar) on a Mac Plus | **accepted**, 2026-11-08 | the scan that finds a zip behind other bytes (DECISIONS.md 2026-11-08, *the scan made twice*; FORMATS.md, *How long a click waits*) |
| MacExtract as Internet Config's post-processor | **out**, 2026-11-09; `companion/icsetup` kept at 9e149a5 | Internet Config cannot say where a download goes; those are the post-processor's preferences, and MacExtract has none (DECISIONS.md 2026-11-09, *the helper Internet Config would call*) |
| A click waiting for the next progress callback — 1–2 s on a Mac Plus at the 1 KB step; a short click on the menu bar lost; a menu held down pauses the extraction | **accepted**, 2026-11-06 | input is queued; Cancel flashes when taken (DECISIONS.md 2026-11-06, *the step a click waits for*) |

Nothing is detect-only: an unextractable file is `UNC_FORMAT_UNKNOWN`
(DECISIONS.md 2026-10-18, *the formats it only named*).

## Limits of the formats themselves

**What would change any of these: nothing in the format.**

- **An encrypted classic StuffIt archive without its resource fork cannot be
  decrypted**: the password verifier is its `'MKey'` (FORMATS.md,
  *Encryption*). With the password, a 2^32 search graded by the entries'
  CRCs recovers the IV (measured 2026-10-13); not implemented.
- **A fat self-extracting StuffIt set's part 1 without its resource fork is
  refused** (*checksum mismatch*); two re-cuts, 128 and 304 B, declined
  (DECISIONS.md 2026-10-24, *the sum each part carries*).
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

## Leaving XADMaster: the original programs as the oracle, and the licence

Reopened by the maintainer 2026-11-06: XADMaster stops being the yardstick
and the source.

### What grades a fork

- **2,020 forks have `unar` as their sole oracle**, Zip's 598 the largest
  block (TESTING.md, *What `unar` alone vouches for, per format*). StuffIt
  5 is done (TESTING.md, *StuffIt 5 against StuffIt Expander 5.5*). No
  writer is missing for any format with committed fixtures.
- **Closes per format:** manifests re-recorded with the writer's own reader
  in `oracle`, one emulator at a time; each disagreement decided on its own
  (DECISIONS.md 2026-11-08, *the reader that disagrees*).

### What still holds the licence

LGPL-2.1-or-later, through the four files in `CODE`
(`tools/check_provenance.py`; **code** below); the other rows are facts,
0BSD already (DECISIONS.md 2026-11-08, *the code we wrote*). **A
re-citation does not close a row**: the code is rewritten from facts this
project established, and the file leaves `CODE` with its SPDX line in the
same commit (NOTICE).

| what | known | what would close it |
|---|---|---|
| `unc_lzdyn.c` — `-lh2-` and `-lh3-`, libxad's, **code** | lhasa implements neither; LHa for UNIX has its own licence (DECISIONS.md, *the 3,504 bytes that stay*) | a description written from what the original DOS LHA emits under DOSBox |
| `src/sit14.c` — StuffIt's method 14, libxad's, **code** | libxad's `SIT_14` is the only implementation | a description from StuffIt 5's own engine; the largest row, not priced |
| `fmt_arc.c` — Crunch 5/6/7, Crush, the method numbers, **code** | no other implementation of 7 or Crush | the DOS originals as encoders, and a description |
| `fmt_dd.c` — the per-method rules and the DDAR 0x20 raw-fork shape, libxad's, facts | methods 2, 5 and 7 left for DiskDoubler 3.1.2's own decoders (DECISIONS.md 2026-11-09, *the decoders DiskDoubler shipped*) | the rules: DiskDoubler's expander on each; the 0x20 test: the maintainer's call (DECISIONS.md 2026-11-22, *the flag DiskDoubler never read*) |
| four tolerances no specification supports: the MacBinary CRC-16/0xA001 fallback and its nonzero-date test, the byte-swapped AppleSingle header, DiskDoubler's stored header CRC of zero | deark is a checked negative for all four; the two MacBinary ones are unexercised; kept, the maintainer, 2026-10-23 (DECISIONS.md 2026-10-23, *the probes next door*; 2026-11-21, *the MacBinary with no dates*) | the writer that made such files, or the tolerance dropped |
| `fmt_hecx.c` (**code**), `fmt_binhex_probe.c` — hexbin's | *BinHex before 4.0*, below | BinHex 2.0's own `CODE` |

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

Names reach HFS as the archive's bytes, so MacJapanese (Shift-JIS) names
should read right on KanjiTalk (hypothesis: no KanjiTalk tier). What breaks
is a byte read alone: second bytes run 0x40–0xFC, so `\` and `a`–`z` fall
inside a character; `/` and `:` cannot.

| what | on a Japanese System | on a Roman System | status |
|---|---|---|---|
| **an LZH name with no dirname header**, a lead-range byte before `\` or `/` | `\` after a lead byte is a character (DECISIONS.md, *the name split at a 5C*) | stays one name, where LHa 1.14 without `MULTIBYTE_CHAR` splits it | hypothesis: no specimen |
| **LZH 0x46** (LHMelt 1.65, UNLHA32 2.67a: 1252 in all six of Lhasa's) | | | hypothesis: the writer's code page; no 932 specimen |
| **a name cut to 31 bytes**, or shortened for `~N` | can end on a lone lead byte | broken once moved to a Japanese Mac | read in the code, not run |
| **UTF-8 names folded to MacRoman** (StuffIt 5; DECISIONS.md 2026-09-22, *a name an HFS volume can hold*) | a kana or kanji name is lost | lost | read in the code; a Unicode-to-JIS table is ~14 KB (ESTIMATE) |
| **the menus' ellipsis** (`0xC9`) | half-width ﾉ | right | hypothesis |
| **a Finder comment cut to the Desktop Manager's length** | can end on a lone lead byte | invisible | hypothesis |
| **two names HFS folds into one** | the second numbered `~1`, nothing overwritten | the same | hypothesis |
| **a set's part names matched with `EqualString`** | a second byte in `a`–`z` folded | — | hypothesis, unlikely to matter |

**Closes** row by row: a fix graded against LHa for UNIX with
`MULTIBYTE_CHAR` (in `tools/sandbox.py`), or a run on a KanjiTalk System.
Safe, read in the code: the `/`↔`:` swaps (both below 0x40); zip, which
never splits on `\`.
The one here boots but its script stays Roman, so it is not a Japanese
tier (tools/vmac/README.md, *A KanjiTalk 7.5 boot volume*).

## Mac OS X's sidecars: what they hold and the engine does not read

Sidecars are put back on their file (DECISIONS.md, *the sidecars Mac OS X
left beside the file*). Left, none with a specimen:

- **A Spotlight comment starting past byte 1,024 of the sidecar**, or in a
  standalone `._name`, is dropped (DECISIONS.md 2026-11-07, *the comment the
  Desktop Manager cut*).
- **A tar sidecar written after its file** comes out as itself; bsdtar never
  writes that order.
- **The sidecar is decoded twice** (`zip_side`); about 8 % of
  `MacburgerHelper.zip`'s instructions (ESTIMATE, `tools/m68kprof.py`,
  2026-11-21); `UncSink.set_info` taking the Finder info late would drop the
  first. On the Mac that zip's time is mostly file work (161 of 295 s),
  which this does not touch. Not done.
- **A pax header between a tar file and its sidecar** is stepped over; no
  specimen (hypothesis: bsdtar writes one for a non-ASCII name).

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

**Not started, by decision (2026-10-09)**: the candidates are built, tested
and timed together in one pass; they and their ESTIMATES are FORMATS.md's
(*Hand-written 68000 assembly: the candidates, estimated*; DECISIONS.md
2026-10-09, *what GCC will not do with an index*).

**Prerequisites for the pass:**
- **a `qemu-m68k` lane in `ci.sh`** running `run_crypt.py`,
  `run_privatefile.py`, the differential suite and a
  `UNC_ARS_FORCE_SAMPLED` build: nothing else grades an assembly path. The
  StuffIt 5 part exists (TESTING.md, *Arsenic's divu, under qemu-m68k*).
- **a timing build that can open an encrypted archive** (a compile-time
  password beside `UNC_AT_TIMING`): the tick probe reaches no cipher today.

**`-lh1-` (StuffIt method 5, LZH, ARC Trimmed), from MacMount's comparison
(2026-11-01)**, both C, so neither waits for the pass; each closes when the
tick probe times it and the images' sizes are re-taken:
- **the bits left-aligned in a register** inside the tree walk: MacMount
  measured ~150 → ~106 cycles a level and 6.1 → 3.9 minutes a disk at 1x
  (macmount VERIFIED.md, *The decoders rewritten*); ours is 230
  instructions an output byte to its 178. The call already left the loop
  (FORMATS.md, *Inlining the shared readers*: method 5 −21 %).
- **the update scan on the `0xFFFF` sentinel** (FORMATS.md, *`-lh1-`'s
  tree-update search*).

Not taken: a separate output ring (+2 KB peak per entry), and 16-bit node
indices (68000 discipline: 32-bit arithmetic in hot paths).

## Where a `.sit.hqx`'s time goes on a Plus: the file work not located

Filed by the maintainer 2026-11-10; measured on `MacburgerHelper.sit` (312
files, `mv-4M-1x`), causes HYPOTHESES. The folder lookups' memo took the
archive 214.7 → 167.2 s (DECISIONS.md 2026-11-22, *the folders looked up
again*). **Left:** the 311 folders' creates (presumably most of the
lookups' 38 s) and the folder dates, set and read again at every folder
switch (19 s). Split by tick probe, 2026-11-20: creates 622 ticks, close
and `FlushVol` 477, open and `SetEOF` 240, `StampCat` 241; the per-fork
`FlushVol` (145) removed, 223.1 → 217.6 s.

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

`HOpen`/`HOpenRF`/`HDelete` cost **+160 B** shipped, so the hand-built
blocks stay; inline glue would still cost +32 to +64 B (DECISIONS.md
2026-11-09, *the glue that was measured inline*). The seven I/O routines
are the shell's own inline code (`mac/fm_inline.h`). Proposing inline glue
upstream gives MacExtract nothing more: **not started**, the maintainer's to
post.

## Apple Installer Tomes: what is not read, and what is not graded

FORMATS.md, *Apple Installer Tomes*. Left:

- **A MacBinary-wrapped `ircp` file's suitcase comes out `Tekton Plus~1`**,
  the CLI's `Tekton Plus` (measured 2026-11-30, six `ircp` fixtures): the
  Tome is written while the envelope's output holds the name
  (DECISIONS.md 2026-11-30, *the intermediate that stayed*). A
  `PBHRename` after the delete is priced at **+88 B CODE, +8 B A5**; not
  built, the maintainer's call.
- **The per-fork checksum (+0x48, +0x58) is unidentified.** Ruled out
  (2026-11-11): byte, word and long sums, XOR, a rotating add, Adler-32,
  zlib's CRC-32 and every CRC-32 over eight polynomials, both bit orders,
  two initial values and two final XORs, over the fork and over its stream
  with and without block headers; the 7.5.5 Installer holds no CRC table
  and no reference to `idcp`. Without it 1,308 of 3,704 single-byte changes
  are noticed (`tests/harness/run_tome.py`). Closes with Apple's Installer
  SDK packer.
- **10 of MacStamp's 16 `ircp` census files were not kept**; the six kept
  are fixtures, and what they expand to was graded once by hand
  (2026-11-11), in no suite.
- **19 forks of `tome-wild-modemscripts` and `tome-wild-websharing` are
  graded by their exact end alone**: deark fails them, and no installed
  copy of their release is here; `mac-os-8.6-hd.tar.gz` has neither
  (tools/vmac/README.md, *Mac OS 8.6 media*).
- **deark widens InstaCompOne's long distance one byte early** (1,644; the
  specification and Apple's files say 1,645). No repro written; the
  maintainer posts upstream reports.

## A floppy that starts the Mac: an open question, nice to have

On one floppy drive and no hard disk, the System disk is asked for again
and again during an extraction (the maintainer's Mac Plus, 2026-11-16). A
MacExtract floppy that also starts the Mac would remove those swaps. Not a
requirement; nothing measured. Open:
- **800K:** System 6.0.8 and a Finder beside MacExtract; the space left,
  the helpers or not, and whether a separate image keeps a System 7 Mac from
  starting from it.
- **400K:** a System a 64K ROM starts, on a disk that is MFS because that
  ROM reads no other; whether it can also give MacExtract HFS, and fits.
- Whether shipping Apple's System files is possible at all.
- Cheaper, with no System on the disk: keeping in memory the System
  resources the Toolbox fetches at launch; which they are is not measured.
- A long shot, for 68000 Macs only (hypothesis, not tried): boot blocks
  naming MacExtract, a System file of our own and the ROM's Toolbox. It
  would lack Standard File, the System's ROM fixes and the 64K ROM's HFS.

## The double-click helpers: what is left

Twenty-five helpers ship in `dist/` and on every disk, twenty-four released
in v0.47.0 (DECISIONS.md 2026-10-11, *the stub that hands it on*;
2026-11-04, *the helpers in dist*). Left:

- **One shared file for the code every helper carries.** The helpers, about
  7 KB each, differ only in creator, bundle and icons; a "Helper Code" file in the
  Helpers folder, with a small loader in each, would save 50–60 KB across
  the set (ESTIMATE, not measured). The helpers then stay in one folder,
  which the maintainer accepts (2026-11-16).
- **A program installed after its helper loses its icon on System 6 and
  3.0**: the Finder keeps the first bundle it meets for a creator; 7.6.1
  is fixed by the helpers' 1984 dates (DECISIONS.md 2026-11-16, *the helper
  dated 1984*). Would close it: a program that rewrites the Desktop file.
- **The stub's reclaim on System 7.x**: on 7.5.5 a helper says it took its
  creator back and does not (DECISIONS.md 2026-11-13, *the registration
  that came last*); on 6.0.8 and 3.0 its alert is measured (error -50),
  and a creator held by StuffIt Expander was not reached. Untried, in one
  7.5.5 session: the reclaim then a
  restart; removing Expander's entry as well; deleting and unzipping the
  Helpers folder again. Whichever works goes in the stub, or in one
  reclaimer app — the maintainer's choice.
- **A helper launches under a bare program name**: System 6's launch
  screen shows "StuffIt" for a `SIT!` archive (the maintainer's Plus,
  2026-11-14); he wants a name that says it is MacExtract's helper. Not
  checked: what else reads the file name (the stub's lookup,
  `check_helpers.py`, MacStamp) and the 31-character limit.
- **An icon per document type, drawn by the maintainer.** Every helper
  points its types (87 between them, `companion/helpers.tsv`) at
  MacExtract's archive icon; a family costs a helper ~2.3 KB in colour or
  ~320 B in black and white, and MacExtract nothing (FORMATS.md, *Icons*).

