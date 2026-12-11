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

## The metadata the archives hold and the readers drop

Every reader delivers what its format holds and the shell writes all of it
(DECISIONS.md 2026-10-17, *the metadata, carried to the disk*, *the archives'
own Finder info*), except what this table names. **Each needs its own source
or measurement before it is read.**

| format | stored, not read | oracle |
|---|---|---|
| LZH | 0x46, the writer's Windows code page as a DWORD (1252 and 932 measured); 0xff, the "new attribute" header of level 3: permission DWORD (from the Windows attributes, 0644/0444/0755 measured), GID and UID always 0, then the MODIFICATION time where the spec says creation, then the access time (XADMaster reads the two as creation and modification). 0x44 and 0x45, the UTF-16 name and path, are under *Two-byte scripts* | UNLHA32 3.30's `HEADER.TXT` (Shift-JIS) defines them; UNLHA32 under Wine wrote all of them, 2026-12-05 (`~/.cache/macextract/specimens/lzh-unlha32/`). **Reading them changes nothing measurable** (2026-12-11, every LZH here: fixtures, lhasa's test archives, the cache): 0xff is in one file, UNLHA32's level-3 specimen, where its permission repeats the DOS attribute the engine already reads as the lock, its first time repeats 0x41's modification time, and its access time, GID and UID have no HFS field; 0x46 (17 entries, all level 2 or 3, UNLHA32 and lhmelt) has no Finder field, only the name use under *Two-byte scripts*. Closes with a writer that stores 0xff without 0x40 and 0x41 |
| LZH | 0x71 (a comment, as XADMaster reads it), 0xcc (`lha_os9_211c`: 12 bytes; lhasa reads only a u16 of permissions at +7, `ext_header.c:356-372`, "not clear what it's all for"), a level 0/1 name's bytes after a NUL | no writer known for 0x71 or the NUL name; not in UNLHA32's list; none in 155 LZH/LHA files (2026-11-27); OS-9 LHa 2.11c's source not found (2026-12-05: osk-freeware has its manual and an LHarc 1.x port only) |
| AppleSingle entry 11, in a MIME `multipart/appledouble` part or a Mac OS X sidecar | ProDOS file info (read in an AppleSingle or AppleDouble file since 2026-12-11; DECISIONS.md, *the ProDOS file info*). Not read here because the record reader they share is resident and costs every extraction's budget | no writer known: Mac OS X's `copyfile` writes entries 9 and 2 only; no `applefile` part with 11 seen |

Closing a row: the reader delivers the field with a `Source:` and a grade,
and `tools/run_meta.py` holds it.

## Two-byte scripts: Japanese names on either System

Names reach HFS as the archive's bytes, so MacJapanese (Shift-JIS) names
read right on KanjiTalk (MEASURED 2026-12-06, KanjiTalk 6.0.7 on Mini vMac's Plus: zip, tar and UNLHA32's code-page-932 LZH, ソフト.txt and 表示.txt, whose second bytes are `\`, byte for byte and drawn right; frames `.tmp/jp1-shots/`). What breaks
is a byte read alone: second bytes run 0x40–0xFC, so `\` and `a`–`z` fall
inside a character; `/` and `:` cannot.

| what | on a Japanese System | on a Roman System | status |
|---|---|---|---|
| **an LZH name with no dirname header**, a lead-range byte before `\` or `/` | `\` after a lead byte is a character (DECISIONS.md, *the name split at a 5C*) | stays one name, where LHa 1.14 without `MULTIBYTE_CHAR` splits it | hypothesis: no specimen |
| **LZH 0x46** | 932 says the names are Shift-JIS | 1252 says no byte is a lead byte | the writer's code page, measured 2026-12-05 (UNLHA32 3.30: 1252, and 932 under a Japanese locale); not read. **Its use would be the row above:** the engine treats a lead-range byte before `\` as one character whatever the code page, so 0x46 could keep that to 932 and split a 1252 name such as `é` (0x8E in MacRoman, 0xE9 in 1252, both lead range) before a `\`. Idea only: the `\` split applies to a name with no dirname header, and all 17 entries here with 0x46 (levels 2 and 3, 2026-12-11) have one |
| **a name cut to 31 bytes**, or shortened for `~N` | ends on a lone lead byte, drawn as a box (MEASURED: a 33-byte zip name cut to 30 × `a` + `95`) | broken once moved to a Japanese Mac | the 31-byte cut confirmed; `~N` not run; a fix is on tag `archive/sjis-name-cut` (+120 B resident, its test fails on today's code), parked by the maintainer 2026-12-06 until a user reports it |
| **UTF-8 names folded to MacRoman** (StuffIt 5; DECISIONS.md 2026-09-22, *a name an HFS volume can hold*) | a kana or kanji name is lost | lost | read in the code; a Unicode-to-JIS table is ~14 KB (ESTIMATE), which could be an overlay image released on a Roman System, nothing held while extracting (hypothesis, not priced); on a PowerPC Mac the System's own Text Encoding Converter does it: a 68K probe reached it through `GetSharedLibrary`/`FindSymbol` and hand-built `0xAAFE` routine descriptors (Retro68 has no TEC headers) and turned UTF-8 テスト.txt into Shift-JIS `83 65 83 58 83 67 2e 74 78 74`, every OSErr 0 (MEASURED 2026-12-06, English Mac OS 9.2 under QEMU; `~/.cache/macextract/specimens/tec-probe/`); none on a 68K Mac |
| **LZH 0x44/0x45, the UTF-16 name and path** (UNLHA32 under a Western code page stores テスト.txt as `___.txt` and the real name only there) | the name is recoverable only from 0x44 | folds to the same `___` | measured 2026-12-05; a reader is on tag `archive/lzh-utf16-names` (the LZH image +680 B, resident 0), to land with a Unicode-to-JIS conversion |
| **the menus' ellipsis** (`0xC9`) | half-width ﾉ (MEASURED: the report window's *Save as Text…*); the Open and destination dialogs are the System's and draw right | right | confirmed; kept by the maintainer 2026-12-06 until a user reports it (three periods everywhere, or a switch by script, were the alternatives) |
| **a Finder comment cut to the Desktop Manager's length** | can end on a lone lead byte | invisible | hypothesis |
| **two names HFS folds into one** | the second numbered `~1`, nothing overwritten | the same | hypothesis |
| **a set's part names matched with `EqualString`** | a second byte in `a`–`z` folded | — | hypothesis, unlikely to matter |

**Closes** row by row: a fix graded against LHa for UNIX with
`MULTIBYTE_CHAR` (in `tools/sandbox.py`), or a run on a KanjiTalk System.
Safe, read in the code: the `/`↔`:` swaps (both below 0x40); zip, which
never splits on `\`.
KanjiTalk 6.0.7 boots Japanese on Mini vMac's Plus and draws Shift-JIS
names (tools/vmac/README.md, *A KanjiTalk 6.0.7 boot floppy*). Not run
there: the LZH `\` split (no Japanese-named LZH among lhasa's 117), StuffIt
5's UTF-8 names, comments, folded names, part names.

## Mac OS X's sidecars: what they hold and the engine does not read

Sidecars are put back on their file (DECISIONS.md, *the sidecars Mac OS X
left beside the file*). Left, none with a specimen:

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

## The files' total size in the destination dialog: built, parked

Asked by the maintainer 2026-12-01: the total to be extracted beside the
chosen disk's free space, a warning when it will not fit. Built on tag
`archive/dest-size-2` (2026-12-04, on 4e69dde0; the first prototype is
`archive/dest-size`): a listing before `AskDest` under the watch cursor,
cut off at 180 ticks, each fork rounded up to the chosen volume's
allocation block and re-totalled when Drive or Eject changes it. **Parked
by the maintainer 2026-12-05.**

| what | finding |
|---|---|
| cost | resident CODE +648 B default, +716 B eager and lazy; A5 +40/+4 B; `IMAGE_DESTDLG` +710 B (MEASURED, `retake_budgets.py --dry-run`; the first prototype, without rounding or cut-off, +372 B CODE) |
| listing time, Mac Plus (`mv-4M-1x`, no cut-off) | zip, MacBinary under 0.1 s; tar 0.85 s; a 258-entry StuffIt 5 (12 MB) 2.5 s; a 311-entry classic StuffIt 6.0 s; BinHex 1.65 s for 24 KB, 20.4 s for 306 KB (MEASURED 2026-12-04, `TickCount` in the dialog) |
| BinHex | its total is known only by decoding the whole file, about 4 s per 100 KB: past ~35 KB a `.sit.hqx` waits the full cut-off and then shows the free space alone |
| unknown total | gzip, `.Z`, LZ4, btoa, split sets; an envelope gives a lower bound ("Needs over") |
| seen, System 6.0.8 and 7.0.1 | `Needs 328 K, 15.5 MB free.` / `Too big: needs 30.1 MB, 10.2 MB free.` / `15.5 MB free.` / `Needs over 16 K, 15.5 MB free.`; a forced out-of-memory listing on `mv-512Ke` shows the free space alone; the watch cursor not seen |
| not done | the need is shown rounded down, so a case one block short can read as fitting; the 30.1 MB total not held against the CLI's sum |

**What would close it:** the maintainer taking it up again; the cheapest
known change is not counting BinHex, uuencode and MIME at all, which
leaves the most common download, `.sit.hqx`, without a total.

## A surrounding folder when an archive holds more than one item at its root, and the intermediate's name

Wanted by the maintainer 2026-12-03, after StuffIt Expander 5.0.1's
*Create Surrounding Folder: When the archive contains multiple items*
(its Compression Extension, `DITL` 3006). Today every entry goes straight
into the folder chosen in the destination dialog. **Prototyped, not
landed** (tag `archive/surround-folder`, 6f443edb; held by the maintainer
2026-12-04):

| what | finding |
|---|---|
| design | the folder made when a second root arrives, the first root moved in (`PBCatMoveSync`); named after the archive (layer 0) or the set, archive suffixes stripped, a taken name numbered `~1`; nothing read ahead |
| run | System 6.0.8, `interactive.py --surround`: several roots, one root (unchanged), a taken name (`archive~1`) and a `.sit.hqx`, each byte-exact against the CLI (MEASURED 2026-12-04); a set, a cancel, a failed first entry and the Comments file not run |
| cost | resident CODE +728 B, A5 +84/+88 B, stack +48 B (MEASURED, `retake_budgets.py --dry-run`, `stack_depth.py --shell`); an overlay cannot carry it, since the folder is made mid-extraction (hypothesis, not built) |
| suffixes | no list of archive extensions exists in the engine or the CLI; the prototype's table is the 18 extensions of `fixtures/` |

**The intermediate's name, decided with it.** An envelope's output keeps
its name while the next layer extracts, so an output of the same name is
numbered: a MacBinary-wrapped `ircp` file's suitcase comes out `Tekton
Plus~1`, the CLI's `Tekton Plus` (measured 2026-11-30, six `ircp`
fixtures; DECISIONS.md 2026-11-30, *the intermediate that stayed*), and
`Foo.bin`'s surrounding folder would be `Foo~1`. Priced 2026-12-04
(`retake_budgets.py --dry-run`; built, not run):

| fix | on `main` | on the folder prototype |
|---|---|---|
| the intermediate under a temporary name while the next layer runs (tag `archive/intermediate-temp-name`) | CODE +224 to +268 B, A5 +80/+84 B | CODE +272 to +284 B, A5 +64/+68 B |
| the `~1` renamed back after the delete, report line held back (tag `archive/intermediate-rename-back`) | CODE +640 to +652 B, A5 +144/+164 B | not priced |
| the `~1` renamed back, nothing else | CODE +88 B, A5 +8 B (2026-11-30) | CODE +108 to +112 B; the report still says `~1`, and a `~1` numbered for another file would be renamed too |

**What would close it:** a cost the maintainer accepts for the folder and
for the collision fix that goes with it. Untried cuts: a rule instead of
the suffix table, and leaving the Comments file where it was written.

## Formats classic Mac programs wrote that nothing here opens — leads, not findings

From Macintosh Repository's *Compression & Archiving* category, read
2026-10-12 (`companion/harvest/macrepo-compression.tsv`). **Every row is from
a program's name and description; none has been held against a file.**

| format | programs there | here |
|---|---|---|
| ShrinkIt / NuFX (`.shk`, `.bxy`), Apple II | ShrinkIt | named nowhere. On an HFS disk (AppleShare, CiderPress II) a NuFX file is ProDOS $E0/$8002, `p` E0 8002/`pdos`, and Binary II $E0/$8000, `p` E0 8000/`pdos` (CiderPress II 1.2.0, `AppCommon/FileTypes.cs` and `FileAttribs.cs`, ProDOSToHFS). **If a reader lands, a `pdos` helper could claim those two pairs alone**: its `FREF`s name only them, and `AllOpenable` (`companion/stub/stub.c`) hands every other `pdos` file to the creator's owner, which no Macintosh application is, so it would answer with its no-owner alert, as the Finder does today |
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

## Apple Installer Tomes: what is not read, and what is not graded

FORMATS.md, *Apple Installer Tomes*. Left:

- **The six `ircp` fixtures' expansion was graded once by hand**
  (2026-11-11), in no suite; their forks carry no record checksum, so
  Apple's per-fork checksum does not reach them (2026-12-05).
- **deark widens InstaCompOne's long distance one byte early** (1,644; the
  specification and Apple's files say 1,645). No repro written; the
  maintainer posts upstream reports.

## The double-click helpers: what is left

Twenty-five helpers ship in `dist/` and on every disk, twenty-four released
in v0.47.0 (DECISIONS.md 2026-10-11, *the stub that hands it on*;
2026-11-04, *the helpers in dist*). Left:

- **One shared file for the code every helper carries.** The helpers, about
  7 KB each, differ only in creator, bundle and icons; a "Helper Code" file in the
  Helpers folder, with a small loader in each, would save 50–60 KB across
  the set (ESTIMATE, not measured). The helpers then stay in one folder,
  which the maintainer accepts (2026-11-16).

