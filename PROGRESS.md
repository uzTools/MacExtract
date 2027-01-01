# PROGRESS.md — milestone status

Every milestone is **DONE**, released in v0.48.0 (2026-12-15) but M84 to M94, on main since, and nothing is in flight. One line each: what it delivered,
and where the detail lives. Numbers are in FORMATS.md, reasoning in
DECISIONS.md, how a suite runs in TESTING.md, what is still missing in
OPEN_ITEMS.md. A row is one sentence and a citation.

**The suite is 1,053 fixtures**, byte-exact against `unar` and, where `unar`
fails, `macunpack`; 10,530 robustness variants clean. The Macintosh tiers and
their tallies are BLOCKERS.md's (*Status*); per-tier tables are FORMATS.md's.

| Milestone | Delivered | Detail |
|---|---|---|
| M0 scaffold | Build matrix (ASan/UBSan/alignment, `-m32`, release `-Werror`), the unit, differential and robustness harnesses, corpus and manifest tooling | TESTING.md |
| M1 MacBinary, AppleSingle/Double | Data fork, resource fork, type and creator | FORMATS.md |
| M2 BinHex 4 | Per-fork CRCs enforced, mail-wrapped banners, several documents per file and one document in several parts | DECISIONS.md 2026-08-15 |
| M3 PackIt | Stored and Huffman; encrypted PMa5/PMa6 reported and resynced | DECISIONS.md M3 |
| M4 Compact Pro | RLE, LZH+RLE, nested folders, index-CRC probe | FORMATS.md |
| M5/M6 StuffIt classic | Methods 0/1/2/3/5/6/8/13, per-fork CRC-16 | FORMATS.md |
| M7 StuffIt 5 + Arsenic | BWT+MTF+RLE+arithmetic, with the sampled inverse BWT that fits the 1 MB floor | DECISIONS.md 2026-08-07 |
| M8 zip, gzip, tar, `.Z` | zlib 1.3.1 vendored, inflate only | FORMATS.md |
| M9 CLI polish | Envelope auto-unwrap, budget sweep, 4,000-case fuzz, detect-only probes, `--forks hidden`, no overwriting an existing file | TESTING.md |
| M10 Retro68 Mac app | The application, byte-exact on System 6.0.8, 7.0.1 and Mac OS 9.2, UI driven end to end on System 6 | BLOCKERS.md, `tools/vmac/README.md` |
| M11 Multi-segment | StuffIt and Compact Pro segments, spanned zip, `.NNN` splits, parts inside per-part envelopes | DECISIONS.md 2026-08-09→14 |
| M12 DiskDoubler + Now Compress | DiskDoubler's three containers and methods 0/6/8/9/10; Now Compress's five stream shapes | DECISIONS.md 2026-08-15 |
| M13 ARC + uuencode | ARC methods 1–9 and ArcMac's two forks; uuencode plain, UUTool's two-fork shape, multipart postings | DECISIONS.md M13 |
| M14 Alysis SuperDisk! | Container, block chain, methods 1–9 and 11, read out of its own self-extractors | DECISIONS.md (*SuperDisk!, read out of SuperDisk!*) |
| M15 DiskDoubler 1 + 7 | Methods 1 (Unix compress) and 7 (Stac LZS), graded against DiskDoubler's own forks | DECISIONS.md 2026-08-20 |
| M16 DiskDoubler Pro | The headerless `DDA2` entry and `SPLT` segments; 456 forks graded against a CC0 corpus | DECISIONS.md 2026-08-21 |
| M17 The DiskDoubler corpus in `ci.sh` | 115 fixtures with pinned URLs and manifests | DECISIONS.md 2026-08-21, TESTING.md |
| M18 The Symantec release | DiskDoubler 4.0 and Norton DiskDoubler Pro 1.1 run; the headerless record and both date fields measured | DECISIONS.md 2026-08-21 (the Symantec release) |
| M19 DiskDoubler method 2 | The only method 2 fork found, on Salient's own 3.1.2 floppy | DECISIONS.md 2026-08-21 (the Salient disk) |
| M20 The last three methods | DiskDoubler methods 3, 4 and 5, graded by Salient's own expander | DECISIONS.md 2026-08-21 (methods 3, 4 and 5) |
| M21 The forks nobody could grade | 8 ungraded resource forks adjudicated; XADMaster's DDn off-by-one reduced to a 1,166-byte repro | DECISIONS.md 2026-08-22, `tools/xadmaster-ddn-repro/` |
| M22 SuperDisk!'s other container | The single-file container, from five specimens made with Alysis's 1991 control panel | DECISIONS.md 2026-08-22 (later still) |
| M23 The settings sweep | One input compressed per control-panel setting; found method 6 broken | DECISIONS.md 2026-08-22 (last) |
| M24 StuffIt SpaceSaver | The 84-byte container and methods 0 and 4, from Aladdin's own engine | DECISIONS.md 2026-08-22 (the layout) |
| M25 Decryption | Eight ciphers across six formats as one filter; the Mac application asks for a password | FORMATS.md (*Encryption*), DECISIONS.md 2026-08-23 (decryption) |
| M26 btoa/atob | Both framings, graded against btoa 5.2.1 | FORMATS.md (*btoa*) |
| M27 Compact Pro comments | The archive Note saved, on both hosts | DECISIONS.md 2026-08-23 (Compact Pro comments) |
| M28 LZH / LHA | Every method but PMarc, all four header levels, MacLHA's two forks | FORMATS.md (*LZH / LHA*) |
| M29 The performance pass | Seven optimisations, two killed by measurement; 1,898 s → 1,384 s on a 7 MHz Mac Plus | DECISIONS.md 2026-08-24, FORMATS.md (*Decode cost*) |
| M30 The rest of the performance plan | Five more, three claims killed | DECISIONS.md 2026-08-24 (PLANNED_WORK.md, closed) |
| M31 An icon | The icon family, bound and drawn by a real Finder | DECISIONS.md 2026-08-24 (the icon), `tools/icon/` |
| M32 A second SuperDisk! reader | Disk Expander's `Cmpr` modules under `qemu-m68k`; method 10 implemented on it | DECISIONS.md 2026-08-25, `tools/sdmodule/` |
| M33 ARC 0x0a and 0x0b | PAK's Crushed and Distilled, graded by PAK 2.51 under DOSBox | DECISIONS.md 2026-08-25 (ARC 0x0a and 0x0b) |
| M34 ARC 7.x's Trimmed | The other method 0x0a and the ARC 7 container | DECISIONS.md 2026-08-25 (ARC 7.x Trimmed) |
| M35 SpaceSaver's codecs | The `CMod` compressors under `qemu-m68k`; every method decodes | DECISIONS.md 2026-08-25 (SpaceSaver's codecs), `tools/ssmodule/` |
| M36 base64 and MIME | `multipart/appledouble`, bare base64, sharutils, nested multiparts, quoted-printable | FORMATS.md (*base64 and MIME*) |
| M37 Disk images, named | Volume probes, retired the same day by M38 | DECISIONS.md 2026-08-26 (disk images), `attic/` |
| M38 Named archives | Nine PC-side formats named and never extracted (withdrawn by M71); disk-image probes to `attic/` | DECISIONS.md 2026-10-18 (*the formats it only named*) |
| M39 Selective extraction (CLI) | `--only NAME` on `l`, `x` and `t`, the three walks held against each other | TESTING.md (*Selective extraction*) |
| M40 The yardstick | StuffIt Expander 4.0.2 timed on the same emulated Mac Plus | FORMATS.md (*Timed on the same Mac Plus*), DECISIONS.md 2026-08-29 |
| M41 The end-of-run report | Renamed and failed entries listed, with **Save as Text** | FORMATS.md (*Name limits*), DECISIONS.md 2026-08-29 (the end-of-run report) |
| M42 A cut archive is not a complete one | Every walk tells "the archive ended" from "the bytes ran out" | DECISIONS.md 2026-08-29 (a cut archive), TESTING.md (*A cut archive is NOTICED*) |
| M43 The two MIME gaps | A multipart's uuencoded part no longer hides the rest; `message/partial` joins | FORMATS.md (*Segmented archives*) |
| M44 Level with the yardstick | Six functions at `-O3`: 70.4 s → 52.6 s for +1,024 B | FORMATS.md (*What -O3 is worth, and where*) |
| M45 System 3.0 tier | The same binary on System 3.0 at 4 MB and 1 MB; 512 KB measured | FORMATS.md (*System 3.0 tier*, *512 KB machines*), `tools/vmac/sys30.py` |
| M46 Two constants | The stack priced (5,200 B), 44 KB back to every 1 MB extraction | FORMATS.md (*Stack*, *Budget*), DECISIONS.md 2026-08-31 (two constants) |
| M47 The medium, not the machine | A Macintosh 512K boots System 3.0 off MFS; the application needs HFS | FORMATS.md (*A true Macintosh 512K*) |
| M48 Two byte reads | Starts on a 64K-ROM Macintosh; on `main` since 2026-10-16 as `GrowApplZone` | DECISIONS.md 2026-10-15 (the purge MaxApplZone never did), MANUAL_TESTS.md §3 |
| M49 The machine that is too small | A Macintosh 128K bombs `ID = 03`; `tools/vmac/memtest` names the heap wall | FORMATS.md (*A Macintosh 128K*) |
| M50 A folder is a name too | Folders agreeing for 31 characters become two, the second `~1` | DECISIONS.md 2026-09-03 (a folder is a name too) |
| M51 The field nobody assigned | The Mac OS 9 bomb was an unassigned `UncOptions` field; Mac OS 9.2 21/21 | DECISIONS.md 2026-09-04 (the field nobody assigned) |
| M52 DART | **Removed 2026-09-25**, out of scope (OPEN_ITEMS.md, *Out by the brief*) | DECISIONS.md 2026-09-25 (*the disk images that found another home*) |
| M53 The overlays become the build | Decoders ship as `'OVLY'` images: resident `CODE` 151,588 → 53,332 B | FORMATS.md (*Overlays*), DECISIONS.md 2026-09-25 (two branches that were one file apart) |
| M54 The specimens that were downloadable | 48 SpaceSaver files and two AppleLink packages, found in an index of file magic | DECISIONS.md 2026-09-26 (*the magic in somebody else's index*) |
| M55 StuffIt 5's method 14 | All 258 entries of StuffIt 7.0.3's installer; `tools/synth_sit14.py` encodes | DECISIONS.md 2026-10-03 (method 14) |
| M56 AppleLink `.pkg` | SqueezePlay through the unchanged `src/unc_lzw.c`; run on an emulated Mac Plus | FORMATS.md (*AppleLink packages: SqueezePlay*) |
| M57 The scan already paid for | A zip behind a self-extractor recognised at +0 reads on non-archives | DECISIONS.md 2026-10-05 (*the scan that was already being paid for*) |
| M58 The specimens filed as unobtainable | Four "no specimen" claims re-tested, three withdrawn | DECISIONS.md 2026-10-06, `tools/scan_discmaster.py` |
| M59 The reference that was the payload | PackIt's ciphers graded against Packit III 1.3 under `qemu-m68k` | DECISIONS.md 2026-10-05 (*the reference implementation was the fixture's payload*) |
| M60 The encoder that was the reference | The MU layout cited to UUTool; its default alphabet read | DECISIONS.md 2026-10-06 (*the alphabet nothing here had seen*) |
| M61 The decoder's author's definition | BinHex's second-document scan cited to DeHQX 2.0.1 | DECISIONS.md 2026-10-06 (*the separator that was in the alphabet*) |
| M62 The last rule that was somebody else's | `src/fmt_binhex.c` owes macutils nothing; no behaviour changed | DECISIONS.md 2026-10-07 (*the engine four layers down*) |
| M63 Implode | Zip method 6 and ZipIt's `0x2605`; `tools/synth_implode.py` encodes; +0 shipped | FORMATS.md (*Implode*) |
| M64 PKZIP 1.01's reading | PKZIP 1.01/1.02's Implode entries, decided per archive; +0 shipped | DECISIONS.md 2026-10-08 (*the second attempt that had nowhere to go*) |
| M65 Shrink | Zip method 1, transcribed from deark; +0 shipped | FORMATS.md (*Shrink*) |
| M66 Private File | Graded on three files PF Encrypt wrote under Mini vMac; +368 B resident | FORMATS.md (*Private File*) |
| M67 Reduce comes in | Zip methods 2–5; 2,371 of 2,379 wild entries match, deark fails the other 8; +80 B resident | FORMATS.md (*Reduce*), DECISIONS.md 2026-10-11 (*Reduce comes in*) |
| M68 The BinHex before 4.0 | `.hex` and `.hcx`, graded on files BinHex 2.0 wrote; +352 B resident | DECISIONS.md 2026-10-14 (*the BinHex before 4.0*) |
| M69 The metadata, carried to the disk | Finder info, backup date, lock and comment written to disk; 18/18 on Systems 3.0 and 6.0.8, 17/18 on 7.0.1; +864 B resident | DECISIONS.md 2026-10-17 (*the metadata, carried to the disk*) |
| M70 Every reader's own Finder info | Each reader delivers what its format holds, StuffIt classic and DiskDoubler what their expanders restore; graded by `tools/run_meta.py`; +1,008 B resident | FORMATS.md (*Finder info in the archive*), DECISIONS.md 2026-10-17 (*the archives' own Finder info*) |
| M71 Nothing named that is not extracted | Formats only named become `UNC_FORMAT_UNKNOWN`; `tools/run_foreign.py` holds 26 specimens to it; −2,032 B resident | DECISIONS.md 2026-10-18 (*the formats it only named*) |
| M72 The format before BinHex | SUMacC's `.dl`, byte-exact against hexbin and SUMacC's `fromhex`; +32 B resident | DECISIONS.md 2026-10-24 (*the format before BinHex*) |
| M73 The dialogs | A destination dialog with New Folder, one part dialog that ejects a wrong disk, the Finder's progress window, on every System; +592 B resident | DECISIONS.md 2026-11-02 (*the dialogs that became the application*) |
| M74 MAR | Hampa Hug's archive and its LZW form, graded by its own CRCs and its StuffIt twins; +40 B of every budget | DECISIONS.md 2026-11-03 (*the archive that carries its own CRCs*), FORMATS.md (*MAR*) |
| M75 LZ4 frames | mar 0.2.0's `.mar.lz4`, byte for byte with liblz4 and mar 0.2.0; +48 B of every budget | DECISIONS.md 2026-11-04 (*the frame mar 0.2.0 reads*), FORMATS.md (*LZ4 frames*) |
| M76 A 64K ROM extracts | With the `Hard Disk 20` file's HFS a Macintosh 512K extracts, under emulation, for 0 B; a 400K MFS floppy in `dist/` | DECISIONS.md 2026-11-06 (*the floppy a 64K ROM reads*, *the two calls a 64K ROM lacks*), MANUAL_TESTS.md §3 |
| M77 Apple Backup | A Performa's backup across floppies, disks missing included; 105 disks graded by `unbak.py` and Kaitai's parser; run across three floppies on a one-drive Mac Plus; 64 B off every budget | DECISIONS.md 2026-11-10 (*the backup on floppies*), FORMATS.md (*Apple Backup*) |
| M78 Apple Installer Tomes | The archives Apple's Installer reads, System 7.5 to Mac OS 9, from rusty-backup's write-up; equal to deark and to what the 7.5.5 Installer installed; 32 B off every budget | DECISIONS.md 2026-11-10 (*the archive the Installer reads*), FORMATS.md (*Apple Installer Tomes*) |
| M79 Installer `'part'` resources | An `ircp` file's or a Tome's resource fork read as Tomes, each `iFND` a suitcase; System 7.5.5's nine families equal the installed suitcases but for the FOND's ids; 288 B off every budget | DECISIONS.md 2026-11-11 (*the parts the Installer expands*), FORMATS.md (*Apple Installer Tomes*) |
| M80 The progress window names the set | A split set's progress window reads "Education.cpt" or "Big.zip", by the part dialog's own rule (`SegSetName`), written by the SEGRUN image; +24 B resident CODE, -8/+8 A5, +48 B SEGRUN | measured on Mini vMac, `interactive.py --named zip` |
| M81 The size in the destination dialog | The archive totalled while the dialog is up, as it holds and as it takes on the chosen disk, with that disk's free space; on one drive the System disk asked for once, the read-ahead filled before the first file; +248 B resident | DECISIONS.md 2026-12-12 (*the size the dialog counts*, *the dialog that asked for the System*, *the read-ahead filled before the first file*) |
| M82 yEnc | Usenet's 8-bit encoding, one part or several in any order, in one file or a file a part; graded by its author's own decoder and by yEnc TZ 1.13 on System 7 (a set by Helbing's decoder only); its own image | DECISIONS.md 2026-12-14 (*the encoding Usenet took up*), FORMATS.md (*yEnc*) |
| M83 ShrinkIt / NuFX | The Apple II's archive in every thread format NufxLib knows, a Binary II block and a GS/OS self-extractor in front; graded byte for byte by nulib2 and NufxLib's own rewrites; its own image, the 22nd, 0 B resident | DECISIONS.md 2026-12-15 (*the Apple II's archive*), FORMATS.md (*ShrinkIt / NuFX*) |
| M84 Diamond | SOFT Technologies' archiver (1990), read from its own code, whose packer the program keeps complemented; graded on archives it packed, two of which it cannot unpack itself; its own image, 0 B resident | DECISIONS.md 2026-12-27 (*the archiver that hid its codec*), FORMATS.md (*Diamond*) |
| M85 Split & Join and SplitIt! | Two splitters' pieces, joined to the file that was cut, floppy by floppy on the Mac; read from the programs' own code and graded on pieces they cut; in the sniffer's image, 0 B resident; helpers for both and for Diamond | DECISIONS.md 2026-12-28 (*the two splitters*), FORMATS.md (*Split & Join and SplitIt!*) |
| M86 The Parer | Micro Technologies' packer (1986), version 1.5's files and libraries, read from the program's own code and graded on files it wrote on a Macintosh 512K, the machine it needs; its own image, 0 B resident; a helper | DECISIONS.md 2026-12-29 (*The Parer*), FORMATS.md (*The Parer*) |
| M87 SplitsVille | A third splitter's pieces, opened at any of them; read from the program's own code and graded on pieces it cut, among them a set it cannot join itself; in the sniffer's image, 0 B resident; a helper | DECISIONS.md 2026-12-29 (*the splitter that cannot count*), FORMATS.md (*SplitsVille*) |
| M88 RAR 1.3 to 2.x | The PC's archive, asked back by the maintainer: solid, split, self-extracting, encrypted, and the three ways MacRAR stores a Macintosh file; graded on archives RAR 1.51 and MacRAR 2.5.1 wrote here; its own image, 80 B resident with the fix it led to; a helper | DECISIONS.md 2026-12-30 (*RAR is back*, *RAR read*), FORMATS.md (*RAR*) |
| M89 RAR 3 to 7 | Every later RAR: two methods with PPMd and nine filters, both AES ciphers and encrypted names, sets by their new names, Windows self-extractors; graded on 58 archives RAR 3.93 to 7.11 packed here from known files; five images, 0 B resident | DECISIONS.md 2026-12-30 (*RAR 3 to 7 read*), FORMATS.md (*RAR*) |
| M90 zip, the rest a Macintosh meets | Deflate64 and bzip2 entries, by ShrinkIt's two decoders; and a MacZip archive's resource forks, custom icons and long attribute records, put back on their files; 0 B resident | DECISIONS.md 2026-12-31 (*two zip methods ShrinkIt had already paid for*, *the fork MacZip filed apart*), FORMATS.md (*Deflate64 and bzip2*, *MacZip's two records a file*) |
| M91 zip's strong encryption | PKWARE's, AES with a password, graded by 7-Zip on archives written here; its own image, kept only by a zip that names it, 0 B resident | DECISIONS.md 2026-12-31 (*the encryption 7-Zip could grade*), FORMATS.md (*Encryption*) |
| M92 shell archives | The scripts Unix sources were posted as, read and never run: text, uuencoded and empty files, folders, dates, locks, and a file split over joined parts; graded by running 605 found archives with a real shell in a sandbox; its own image, 16 B resident; a helper | DECISIONS.md 2027-01-01 (*the archive that is a program*), FORMATS.md (*Shell archives*) |
| M93 ship | Mark Adler's mail encoding, both codings, parts in any order, its CRC checked; graded by ship 1.1 itself on 632 streams and the 103 posts of comp.sources.hp48; its own image, 0 B resident; no helper, the Macintosh's `unship` having no creator | DECISIONS.md 2027-01-01 (*unship*), FORMATS.md (*ship*) |
| M94 bzip2 | `.bz2` and `.tar.bz2`, by the decoder zip and ShrinkIt had, which now takes 1 MB where it took 3.6, slower the less it gets; the randomised blocks of 1997 and 1998; graded by libbz2 on 153 found files; 0 B resident; two helpers | DECISIONS.md 2027-01-01 (*bzip2*), FORMATS.md (*bzip2*) |
