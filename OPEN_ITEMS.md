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
| One shared file for the code every helper carries (a "Helper Code" file and a loader in each; 50–60 KB across the set, ESTIMATE) | **not built**; each helper carries its own, about 7 KB | the maintainer, 2026-12-12 |
| A click waiting for the next progress callback or write — up to 0.9 s on a Mac Plus (Zip; FORMATS.md, *How long a click waits*); a short click on the menu bar lost; a menu held down pauses the extraction | **accepted**, 2026-11-06; corrected 2026-12-11 | input is queued; Cancel flashes when taken (DECISIONS.md 2026-11-06, *the step a click waits for*; 2026-12-11, *the click a write answers*) |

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

LGPL-2.1-or-later, through the one file in `CODE`
(`tools/check_provenance.py`; **code** below); the other rows are facts,
0BSD already (DECISIONS.md 2026-11-08, *the code we wrote*). **A
re-citation does not close a row**: the code is rewritten from facts this
project established, and the file leaves `CODE` with its SPDX line in the
same commit (NOTICE).

| what | known | what would close it |
|---|---|---|
| `src/sit14.c` — StuffIt's method 14, libxad's, **code** | libxad's `SIT_14` is the only implementation. The Installer reads its own payload (FORMATS.md, *StuffIt's method 14*); in `Aladdin Expander™ 5.5 Installer` (method 14 throughout, `exp55` in the cache) no `CODE` segment holds method 14's constants, and its engine is `IPac` 15000, 42,217 B of `ADCR`, which none of StuffIt methods 2, 3, 5, 8, 13 or 14 decodes into 68000 code (measured 2026-12-13). `ADCR` (`CODE` 1–5 and 101 more resources are packed with it) is read in `CODE` 14, which is not: a header of `ADCR`, a method byte (3) and a 24-bit unpacked length; the unpacker at 0x0f5c with a read callback, two work areas of 36,684 and 202 B, and a preset dictionary that is the loader's own code from 0x0fc, 6,510 B (read, not run). Run alone under `qemu-m68k`, it reproduces the first ~45 bytes of every resource and then diverges (cause not found). **The unpacked decoder is in hand**: a RAM image of Mac OS 9.2 (QEMU, `pmemsave`) taken with the Installer still running after it had installed holds it at 0x1248dc00..0x1248e930, about 3.3 KB of 68000 code that reads a 16-bit block count, each block's two 32-bit lengths, a 308- and a 75-symbol tree and a 0x40000 window (`~/.cache/macextract/specimens/sit14-installer-ram/`, 2026-12-13) | a description read in that code, and `sit14.c` rewritten from it |
| `fmt_dd.c` — the per-method rules and the DDAR 0x20 raw-fork shape, libxad's, facts | methods 2, 5 and 7 left for DiskDoubler 3.1.2's own decoders (DECISIONS.md 2026-11-09, *the decoders DiskDoubler shipped*) | the rules: DiskDoubler's expander on each; the 0x20 test: the maintainer's call (DECISIONS.md 2026-11-22, *the flag DiskDoubler never read*) |
| four tolerances no specification supports: the MacBinary CRC-16/0xA001 fallback and its nonzero-date test, the byte-swapped AppleSingle header, DiskDoubler's stored header CRC of zero | deark is a checked negative for all four; the two MacBinary ones are unexercised; kept, the maintainer, 2026-10-23 (DECISIONS.md 2026-10-23, *the probes next door*; 2026-11-21, *the MacBinary with no dates*) | the writer that made such files, or the tolerance dropped |

## The metadata the archives hold and the readers drop

Every reader delivers what its format holds and the shell writes all of it
(DECISIONS.md 2026-10-17, *the metadata, carried to the disk*, *the archives'
own Finder info*), except what this table names. **Each needs its own source
or measurement before it is read.**

| format | stored, not read | oracle |
|---|---|---|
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

12.0 s on a 7 MHz Mac Plus for `speed-uu-200k.uu` against UUTool 2.3.2's
9.1 s, both timed the same way (FORMATS.md, *Each format's own program*;
until 2026-12-12 this said 15.7 s, a tick-probe figure). 5.8 million
68000 instructions (`tools/m68kprof.py`, 2026-12-12): each line's end
found and its characters checked 2.36 million, the decode 2.07, the zip
end-record search 0.52 (DECISIONS.md 2026-11-20, *the character uuencode
touched five times*; 2026-11-21, *the banner a binary file was searched
for*). Left:
- **The zip end-record search**, on the uuencoded file before the text
  probes run (`src/unc_formats.h`) and on the decoded one when it is
  checked for another layer. A skip search saved 0.13 million, not worth
  its bytes (2026-11-20).
- **Not a table:** four flag bits a character from a 256-byte table, OR-ed
  in place of the line's lowest and highest byte, took 5.80 → 5.47 million
  instructions but 11.8 → 12.3 s (`refspeed.py --ref ours`, `mv-4M-1x`,
  one run each, byte-exact) for +232 B of the text image: an indexed load
  costs a 68000 more than the two compares (2026-12-12).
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

## Apple Installer Tomes: what is not read, and what is not graded

FORMATS.md, *Apple Installer Tomes*. Left:

- **Two of the six `ircp` fixtures are in no suite**: network items,
  graded once by hand against the 7.5.0 disk (2026-11-11), and
  `Actualización Tomo 1`; their forks carry no record checksum, so Apple's
  per-fork checksum does not reach them (2026-12-05). The four GX fonts are
  `run_tome.py`'s (TESTING.md).
