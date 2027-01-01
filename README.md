# MacExtract

**Open old Macintosh archives on the Macintosh they came from.**

A `.sit` from 1995 is easy to open on a modern computer and hard to open on
the Mac it was made for. MacExtract is one application that runs on
everything from a 1986 Mac Plus to Mac OS 9: no extensions, no installer.
A Linux command-line version is built from the same engine.

Many thanks to [slomacuser](https://68kmla.org/bb/members/slomacuser.270/)
over at 68kmla.org for their redesigned icons!

<table>
<tr>
<td width="50%"><img src="docs/screens/0-icon.png" width="400" alt="MacExtract's icon on a floppy"></td>
<td width="50%"><img src="docs/screens/2-extracting.png" width="400" alt="Progress window with a time estimate"></td>
</tr>
<tr>
<td><img src="docs/screens/4b-report.png" width="400" alt="Report of renamed and failed entries"></td>
<td><img src="docs/screens/5-locate-part.png" width="400" alt="Dialog asking for a missing part"></td>
</tr>
</table>

## Download

**[Latest release](https://github.com/uzTools/MacExtract/releases/latest)**,
currently **v0.48.0**, or from the tree, which holds later work not yet released:

| | |
|---|---|
| [`dist/MacExtract.bin`](dist/MacExtract.bin) | MacBinary, for any MacBinary-aware transfer |
| [`dist/MacExtract-800K.img`](dist/MacExtract-800K.img), [`.dsk`](dist/MacExtract-800K.dsk) | an 800K floppy, for a real floppy or an emulator |
| [`dist/MacExtract-1440K.img`](dist/MacExtract-1440K.img), [`.dsk`](dist/MacExtract-1440K.dsk) | the same at 1.44 MB, for a USB floppy drive and a SuperDrive Mac |
| [`dist/MacExtract-400K.img`](dist/MacExtract-400K.img), [`.dsk`](dist/MacExtract-400K.dsk) | a 400K MFS floppy, for a Macintosh 512K with a Hard Disk 20 |
| [`dist/MacExtract-Helpers.zip`](dist/MacExtract-Helpers.zip) | the double-click helpers in one file, for MacExtract to open; also on the 800K and 1.44 MB disks (the 400K one carries them as a `.tar.gz`) |
| [`dist/MacExtract.sit`](dist/MacExtract.sit) | what the floppies hold, in a "MacExtract" folder with its own icon, for a Mac that already has StuffIt Expander or MacExtract |

Each floppy is a raw `.img` and a Disk Copy 4.2 `.dsk`, and holds a short "Read Me". All but the `.sit` open without an unarchiver.

- **`.img`** is the raw disk: write it with `dd` or a raw image writer, or mount it in an emulator.
- **`.dsk`** is for Apple's Disk Copy or MacMount; Disk Copy opens it once its type is `dImg` and its creator `dCpy`.
- **A USB floppy drive** writes only the 1.44 MB disk, and a Mac Plus, 512Ke or original SE reads only 400K/800K ones.
  Write the image itself; `MacExtract.bin` copied onto a PC-formatted disk arrives still wrapped.
- **No hard disk?** Open MacExtract from its floppy, choose Open, click Eject, put in the floppy with your archive and choose it; the Mac asks for each disk in turn.

## What it opens

StuffIt (classic and 5.x), Compact Pro, BinHex (and the older `.hex`/`.hcx` and `.dl`),
MacBinary, RAR (`.rar`, every version, and PC self-extracting `.exe`), PackIt, Diamond, The Parer, AppleLink packages, DiskDoubler and MacCompress, Now Compress, StuffIt
SpaceSaver, Alysis SuperDisk!, Private File, ARC, LZH/LHA, uuencode, btoa, yEnc, shell archives (`.shar`), ship, ShrinkIt (`.shk`, `.bxy`),
base64 and MIME attachments, AppleSingle/AppleDouble, MAR (`.mar`, `.mac`, `.mar.lz4`),
Apple Backup's floppies (a Performa's backup, even with disks missing),
the Tomes on Apple's install disks (System 7.5 to Mac OS 9) and the fonts and
network software its Installer keeps compressed, zip, gzip, bzip2, tar
and `.Z`.

- **Everything comes back as it was:** both forks, type and creator, dates,
  icon positions, folder windows, Get Info comments, the Locked box and
  custom icons, so an extracted application simply runs.
- **Double-click an archive** and it opens in MacExtract: the "MacExtract
  Helpers" folder on the disks stands in for StuffIt, Compact Pro,
  DiskDoubler, BinHex and twenty other programs, on every System. Copy it to your
  disk with MacExtract and open both folders once.
- **No StuffIt on the machine?** On Mac OS 9, double-clicking an archive
  whose program is missing asks which to use, and MacExtract is on the list.
- **Nested files** (`.sit.hqx`, `.tar.Z`) are unwrapped by looking inside,
  not by trusting the name. **Self-extracting archives** open as archives.
- **Several items at an archive's top** come out in a folder named after
  the archive, so they do not scatter among your own.
- **See what is inside first:** hold Option and Extract becomes Read. Each
  file and folder is listed with its size, nothing is extracted, and Save as
  Text keeps the list. A `.sit.hqx` is decoded on the way and the `.sit`
  deleted afterwards, so the disk needs room for it.
- **Passwords:** StuffIt, StuffIt 5, Compact Pro, PackIt, Private File, zip
  (including AES), RAR and ARC. An encrypted StuffIt keeps half its key in the
  resource fork, so a copy that lost the fork cannot be opened by anything.
- **Split archives:** StuffIt, Compact Pro, DiskDoubler, Diamond, RAR, spanned zip,
  `.001` splits, multi-part mail, and files cut by Split & Join, SplitIt!
  or SplitsVille. Open the first part; you are asked for any that are
  elsewhere. Extract to a different disk from the parts.
- **From a modern Mac, compress first** (the Finder's Compress, or StuffIt).
  Copied straight onto a USB stick or card, each file splits into `NAME`
  and `._NAME`, and the two are not put back together. A Finder zip comes
  out whole.
- **RAR files from 2002 on** can need a lot of memory: as much as the files in
  them, up to 4 MB for RAR 3 and 4, and up to 32 MB and more for RAR 5. Small ones
  open on a Mac Plus. For a big one, give MacExtract more in Get Info. A password
  on one takes eight or nine minutes to check on a Mac Plus.
- **bzip2 files** (`.bz2`, `.tar.bz2`) of any size need about 1 MB free, and go
  faster with more, up to 4 MB. Small ones open in less.
- **Not opened:** StuffIt X, 7-Zip, xz and other PC or modern
  formats, and files made by The Parer before version 1.5. The Mac says
  *"Unknown format."*

## Compared with what Aladdin sold

**Expander 4.0.2** (1996) is the free StuffIt for System 6. **Deluxe 5.5.1**
(1999) is the last for 68k Macs and reads the most Mac formats of any
StuffIt. **Deluxe 7.0.3 Classic** (2003) is the last for Mac OS 9, and
PowerPC only.

| | Expander 4.0.2 (free, System 6) | Deluxe 5.5.1 (paid, last for 68k) | Deluxe 7.0.3 Classic (paid, last for Mac OS 9) | MacExtract |
|---|---|---|---|---|
| Oldest Mac it runs on | System 6.0.5 | System 7.1.1 (7.5.3 recommended), probably a 68020 | Mac OS 8.6, PowerPC, 32 MB | System 3.0, 68000, 512 KB |
| StuffIt, Compact Pro, BinHex, MacBinary | ✅ | ✅ | ✅ | ✅ |
| StuffIt 5 archives | 🔴 | ✅ | ✅ | ✅ |
| StuffIt X (`.sitx`) | 🔴 | 🔴 | ✅ | 🔴 |
| zip, gzip, tar, `.Z`, `.arc`, `.uu` | 🔴 | ✅ | ✅ | ✅ |
| zip's rare Reduce method, which no Mac program wrote | 🔴 | ✅ | 🔴 wrong bytes | ✅ |
| Type and creator in a zip made by MacZip | 🔴 * | 🔴 * | 🔴 * | ✅ |
| StuffIt SpaceSaver | 🔴 | ✅ | 🔴 | ✅ |
| PackIt (`.pit`) | 🔴 | ✅ | 🔴 | ✅ |
| AppleLink packages (`.pkg`) | 🔴 | ✅ | 🔴 | ✅ |
| `.lzh` / `.lha` | 🔴 | ✅ | ✅ | ✅ |
| DiskDoubler (`.dd`) | 🔴 | ✅ | 🔴 | ✅ |
| Now Compress and Alysis SuperDisk! | 🔴 | 🔴 | 🔴 | ✅ |
| RAR | 🔴 | 🔴 | ✅ | ✅ |
| bzip2 (`.bz2`, `.tar.bz2`) | 🔴 | ✅ | ✅ | ✅ |
| ARJ | 🔴 | 🔴 | ✅ | 🔴 |
| Private File (`.pf`) | 🔴 | ✅ | ✅ | ✅ |
| Diamond | 🔴 | 🔴 | 🔴 | ✅ |
| Self-mounting disk images | 🔴 | ✅ | ✅ | 🔴 |
| A Mac file mailed as a MIME attachment | 🔴 | ✅ | ✅ | ✅ |
| AppleSingle / AppleDouble (`.as`) | 🔴 | 🔴 ships a translator, writes nothing | ✅ AppleSingle only, whatever it is typed or named; lock and icon position lost | ✅ |
| StuffIt sets split across floppies | 🔴 | ✅ | ✅ | ✅ |
| Compact Pro, Diamond, zip or `.001` sets split across floppies | 🔴 | 🔴 | 🔴 | ✅ |
| An archive that arrived as several mail messages | BinHex postings only, not MIME | BinHex postings only, not MIME | 🔴 | ✅ |
| Encrypted StuffIt archives | ✅ | ✅ | ✅ | ✅ |
| Anything StuffIt Deluxe 2.0 itself wrote — its five Optimizers, all five of its ciphers | 🔴 one of the ten ** | 🔴 two of the ten | 🔴 none | ✅** |
| Encrypted Compact Pro archives | 🔴 | 🔴 | 🔴 | ✅ |
| The note somebody typed into an archive | ✅ | ✅ | ✅ | ✅ |
| Icon positions, folder windows, Get Info comments, the Locked box | ✅ for StuffIt | partial: windows ✅, some icons one folder down misplaced | partial: comments and custom icons ✅, icon positions and StuffIt windows lost | ✅ |
| A zip made by the Mac OS X Finder (`__MACOSX`) | 🔴 | 🔴 refused | 🔴 forks, types and creators lost, `__MACOSX` left behind | ✅ |
| What you install | an application and an extension | an installer, seven applications, the StuffIt Engine, Magic Menu and seventeen translators | an installer, twelve applications, CarbonLib and twenty-three format plug-ins | one application |
| Source | free, closed | paid, closed | paid, closed | free, open (0BSD) |

\* StuffIt discards the type and creator a MacZip archive stores, and guesses
from the name instead (seen with Expander 3.5.2; the three 🔴 are from
reading the programs' code).

\*\* Ten things StuffIt Deluxe 2.0 itself wrote: five Optimizers and five
ciphers, each checked against an archive 2.0.1 made.

**Speed**, against StuffIt Expander and each format's usual Macintosh
program, on the same 7 MHz Mac Plus, same archive, same disk. Fastest in
bold:

| Archive | MacExtract | StuffIt Expander 4.0.2 | Its own program |
|---|---|---|---|
| 270 KB StuffIt, LZW | **53 s** | 58 s | |
| 220 KB StuffIt, LZ+Huffman | **23 s** | 24 s | |
| StuffIt's four rarer methods, 14–210 KB | 4–80 s | 3–86 s | |
| 300 KB BinHex with a StuffIt archive inside | **2¾ min** | 7 min | |
| 300 KB MacBinary | 2 s | 2 s | |
| 250 KB Compact Pro | 56 s | 155 s | **46 s**, Compact Pro 1.51 |
| 60 KB PackIt | **4 s** | can't open | 27 s, PackIt III |
| 170 KB LHA | **51 s** | can't open | 7 min, MacLHa 2.00 |
| 190 KB DiskDoubler | 10 s | can't open | 10 s, DD Expand 3.7.7 |
| 170 KB zip (the old PKZIP 1 methods) | **56 s** | can't open | 86 s, UnZip 1.01 |
| 290 KB tar | 7 s | can't open | 7 s, tar 4.0b |
| 280 KB uuencode | 12 s | can't open | **9 s**, UUTool 2.3.2 |

Not timed: StuffIt 5, today's zip and gzip, whose programs need System 7
or would not run here. The Deluxes do not run on a Mac Plus. Every figure
in [FORMATS.md](FORMATS.md).

## What you need

- **Minimum:** System 3.0, 68000, 512 KB: a Macintosh 512Ke, or a Plus with
  its 1986 system. A true Macintosh 512K (64K ROM) starts it, but extracting
  needs HFS, which that machine has only with a Hard Disk 20. With one it
  extracts on an emulator; nobody has tried a real one yet. If you have
  one, the 400K floppy above is the test: start up from the Hard Disk 20,
  put the floppy in, double-click `MacExtract-Helpers.tar.gz` and choose the
  Hard Disk 20, then [tell us](https://github.com/uzTools/MacExtract/issues)
  what happened: a "MacExtract Helpers" folder, or the ID number if it
  bombs. A Macintosh 128K is too small.
- **For everything:** 1 MB. In 512 KB some large StuffIt 5 archives, and a
  few other big ones, skip the entries that do not fit and extract the rest.
- **Runs on** System 6, System 7, Mac OS 8 and 9, PowerPC included.
- **Disk:** HFS, a floppy or a hard disk. MFS disks (most 400K floppies) are
  not supported.
- **Memory under System 7:** about 800 KB in Get Info is enough for every
  archive tested.

## Current limitations

- **Helper icons on System 6 and 3.0:** a program installed after the
  MacExtract Helpers shows the generic application icon instead of its own.
  System 7.6.1 keeps its own.
- **Archives still opening in StuffIt Expander:** the Finder gives each kind
  of archive to one program. On Mac OS 9, opening the helper by itself takes
  its archives back. On System 7.5 it says so but cannot: put StuffIt
  Expander in the Trash and empty it.
- **One floppy drive:** extracting from one floppy onto another still swaps
  the two disks now and then. Extract onto a hard disk if you have one. Opening
  MacExtract and choosing Open asks for fewer disks than double-clicking an
  archive. When the System disk is the one in the drive, MacExtract
  sometimes cannot eject it by itself to ask for a set's next part; that is
  normal.

## Linux

```sh
make
build/macextract l archive.sit           # list
build/macextract x archive.sit -o out    # extract
build/macextract x archive.sit -o out --only "Folder/Read Me"   # just that one, named as l prints it
build/macextract sniff mystery.bin       # what is this?
build/macextract x secret.sit.hqx -p hunter2 # password-protected
```

## Support

MacExtract is free. If it rescued some files for you, you can buy me a
coffee at [ko-fi.com/khaz1](https://ko-fi.com/khaz1).

## Where things are written down

[FORMATS.md](FORMATS.md) (formats, memory, speed) ·
[TESTING.md](TESTING.md) (how it is verified) ·
[DECISIONS.md](DECISIONS.md) (why) ·
[OPEN_ITEMS.md](OPEN_ITEMS.md) (what is missing) ·
[BLOCKERS.md](BLOCKERS.md) (status) ·
[MANUAL_TESTS.md](MANUAL_TESTS.md) (what needs a real Mac) ·
[CHANGES.md](CHANGES.md) (what each version changed)

## License

0BSD: everything this project wrote itself. zlib's inflate keeps the zlib
licence; `NOTICE` lists it and the other exceptions.

One exception, marked as one in `NOTICE`: `src/ss_dict.h` holds about 9.7 KB
that are **copyright Aladdin Systems, Inc.** — the tables SpaceSaver primes its
compression with, which its files cannot be decoded without. Carried for
interoperability, and not covered by either licence.
