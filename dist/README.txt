MacExtract v0.48.0
==================

Which file to download, how to get it onto your Mac and what it opens: https://github.com/uzTools/MacExtract#readme. What earlier versions changed: CHANGES.md in the same place.

## New

- An archive with more than one file or folder at its top comes out in a folder of its own, named after the archive ("Foo.sit.hqx" gives "Foo", numbered "Foo~1" if a "Foo" is already there), as StuffIt Expander's "Create Surrounding Folder" does. An archive with one comes out as before.
- Read: hold Option in the window that asks where to extract, and Extract becomes Read. The archive is listed instead of extracted, every file and folder with its size, in the window that reports renamed and damaged files, which Save as Text keeps. A file wrapped around the archive (a .sit.hqx) is decoded into the chosen folder on the way and deleted afterwards.
- A new download, MacExtract.sit: MacExtract, its Read Me and its helpers in a folder with its own icon, as a classic StuffIt archive, for a Mac that already has StuffIt Expander. MacExtract.hqx is gone; take MacExtract.sit or MacExtract.bin instead.
- Three more double-click helpers, 24 in all: for btoa files (the btoa/atob Translator), for the MacBinary Translator 3.0 and for UUTool 2.3.2.
- A btoa file made by the btoa/atob Translator opens as the file inside it; before, it stopped at a 256-byte MacBinary.

## Also new

- MacExtract has about 6 KB more memory to extract with for most archives (3 to 5 KB for StuffIt, Compact Pro, DiskDoubler and what is wrapped around them); a split set has 4 to 5 KB less: the code that asks for a set's parts, and the code that joins them, no longer sit in memory for the other archives.
- On a Mac Plus, a 280 KB uuencode file comes out in 12 seconds, not 66; a 250 KB Compact Pro archive in 56, not 75; a 190 KB DiskDoubler archive in 10, not 30; a 200 KB base64 mail attachment in 26, not 118; a 300 KB BinHex file with a StuffIt archive inside in under 3 minutes, not 3 and a half. StuffIt's methods 3, 5, 6, 8 and 13 and tar are faster too.
- On a Mac with one floppy drive, extracting from floppy to floppy asks for a swap when the memory that holds the archive runs out, not at every file: at 1 MB, 4 to 6 swaps for the archives we counted, where it was 128 to 222 (counted on the emulator). A split set is held in memory, as much of it as fits, before anything is written, so each of its disks is asked for once: a four-part Compact Pro set on three floppies extracted onto the System disk took 4 swaps after Extract at 1 MB and at 4 MB, where it took 60. A Compact Pro set or a spanned zip asks first for the disk with its last part, which holds its directory.
- A spanned zip is joined up to part .z255, where it stopped at .z99.
- LZH archives carry the creation date OS/2's LHA wrote.
- The command-line version numbers a second file of the same name (NAME~1), as the application does.

## Fixed

- A file inside a file of the same name (the "Tekton Plus" in Apple's "Tekton Plus.bin") came out as "Tekton Plus~1"; it keeps its name now.
- Japanese (Shift-JIS) names in LZH archives were cut into folders where a character's second byte was a backslash; they come out as one name.
- On a Mac with one floppy drive, a split set extracted onto a floppy other than the System disk wrote nothing ("folder could not be created"): the window asking for a part took the destination disk away. It stays now; a 1.2 MB spanned zip on three floppies came out whole onto a fourth at 1 MB.
- The window asking for a split set's part names the set, "Big.zip" or "Education.cpt", not the part that was opened.
- The time left no longer counts the time spent waiting: swapping a split set's disks, or the System asking for one back, was added to the elapsed time, so Education.cpt on three floppies said "17 minutes" and then fell to 30 seconds. It now says "estimating" until the first two seconds of real extraction have gone by.

## Checked this time

- StuffIt Expander 5.5 on Mac OS 9.2 extracted all 32 real StuffIt 5 archives we have, and both forks of every file equal MacExtract's.
- StuffIt Deluxe 7.0.3's own installer, run on Mac OS 9.2, unpacked its 12 MB method-14 archive: every file it installed, both forks, equals MacExtract's.
- That installer's archive, and six of Apple's Installer files, are now test files.

## Current limitations

- On System 6 and 3.0, a program installed after the helpers shows the generic application icon instead of its own; System 7.6.1 keeps its own.
- On a Mac with one floppy drive, extracting from one floppy onto another still swaps the two disks now and then; extract onto a hard disk if you have one.
- With one floppy drive, opening MacExtract and choosing Open asks for fewer disks than double-clicking an archive.
- On a Mac with one floppy drive, when the System disk is the one in the drive, MacExtract sometimes cannot eject it by itself to ask for a set's next part; that is normal.
