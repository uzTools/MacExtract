MacExtract v0.49.0
==================

Which file to download, how to get it onto your Mac and what it opens: https://github.com/uzTools/MacExtract#readme. What earlier versions changed: CHANGES.md in the same place.

## New formats

- RAR, every version from 1.3 to 7: solid, split and password-protected archives, PC self-extracting .exe files, and both forks of what MacRAR stored.
- bzip2 (.bz2, .tar.bz2).
- Shell archives (.shar). They are read, never run.
- Diamond, by SOFT Technologies, sets across floppies included.
- The Parer 1.5, by Micro Technologies: its files and its libraries.
- ship, Mark Adler's mail encoding, with its parts in any order.
- Files cut into pieces by Split & Join, SplitIt! and SplitsVille are joined, floppy by floppy if need be.
- In zips: Deflate64, bzip2, and PKWARE's strong encryption (AES, with a password).

## More of each file comes back

- Names with accents come out right from zips and tars made on Linux, on Windows or DOS, and on Mac OS X. They came out as "caf√©" before. On a Japanese Macintosh the names a Japanese PC wrote are still right.
- A zip made by MacZip gives back resource forks and custom icons, and an application packed by MacCompress into a .Z keeps its resource fork.
- Files locked before StuffIt 5 packed them are locked again.
- Easy-BZ and Easy-GZ keep a file's type and creator in the packed file's comment, and they are given back.
- SpaceSaver files get their dates, label, lock and comment back; ShrinkIt and RAR files their comments.
- Loose items keep their arrangement in the folder made around them.
- A comment that cannot be saved on the disk is named in the report at the end.

## On a small Macintosh

- The decoders are packed, and only the ones an archive needs are kept in memory. A Macintosh 512Ke has much more room, and large archives ask for less.
- gzip, .Z or LZ4 around another archive extracts on a 512 KB Macintosh, where .Z and LZ4 had always been refused.
- A window that finds too little memory says so instead of bombing.
- An extraction starts up to a second later on a Mac Plus, for unpacking the decoders, and the application is 34 KB larger on the disk.

## Also new

- Nine more double-click helpers, 34 in all: Diamond, Split & Join, SplitIt!, The Parer, SplitsVille, MacRAR, unshar, Easy-BZ and MacBzip2.
- The progress bar moves where it could not: on split sets, and inside StuffIt 5's large blocks. A click on Cancel is answered sooner on the slow formats.
- A folder made for an archive's files takes the archive's whole name less its ending: "foo.tgz" gives "foo", where it gave "foo~1".
- StuffIt sets of more than 64 parts are joined.

## Fixed

- An archive inside a yEnc set failed on the Macintosh.
- On a 512 KB Macintosh, MacExtract bombed when it asked for a StuffIt set's next disk.
- The window that asks where to extract could call a disk with room "Too big".
- A file whose name begins with a period, such as ".Sony", stopped the extraction there on System 6.
- A small DiskDoubler file inside a BinHex or MacBinary file was refused with "Memory is too broken up".
- A Cancel clicked just before a window came up was lost.
- A StuffIt or Compact Pro archive with 32 folders inside one another or more stopped at the 32nd.
- Damaged archives: several that crashed MacExtract, or kept it busy for ever, are now refused or reported (Now Compress, ARC, ShrinkIt), and more damage in StuffIt and DiskDoubler files is noticed.

## Checked this time

- Graded by the original programs: RAR by RAR and MacRAR, Diamond, The Parer, Split & Join, SplitIt!, SplitsVille and ship by themselves, bzip2 by libbz2, zip's encryption by 7-Zip.
- What StuffIt 5, Easy-BZ and Easy-GZ keep of a file was read off files they packed on Mac OS 9.2.

## Current limitations

- On System 6 and 3.0, a program installed after the helpers shows the generic application icon instead of its own; System 7.6.1 keeps its own.
- bzip2 files of any size need about 1 MB free, and RAR 5 archives can need up to 32 MB and more.
- Names in Japanese, or in any letters a Western Macintosh does not have, come out as "_" from archives that keep them in Unicode, and the report says so.
- On a Mac with one floppy drive, extracting from one floppy onto another still swaps the two disks now and then; extract onto a hard disk if you have one.
- With one floppy drive, opening MacExtract and choosing Open asks for fewer disks than double-clicking an archive.
- On a Mac with one floppy drive, when the System disk is the one in the drive, MacExtract sometimes cannot eject it by itself to ask for a set's next part; that is normal.
