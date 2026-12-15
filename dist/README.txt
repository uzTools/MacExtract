MacExtract v0.48.0
==================

Which file to download, how to get it onto your Mac and what it opens: https://github.com/uzTools/MacExtract#readme. What earlier versions changed: CHANGES.md in the same place.

## New

- Formats: yEnc (one part, or several in any order; a set saved as one file per part is joined, and MacExtract asks for a part that is missing), ShrinkIt / NuFX (.shk, .sdk, .bxy, .bse, with every compression method NufxLib knows, and a Binary II or GS/OS self-extractor around it), William Davis's BinHex 1.0.0 and 3.0.0 .hex files, and the ProDOS file information AppleSingle and AppleDouble files carry (the lock, and a type and creator for a file with none).
- An archive with more than one file or folder at its top comes out in a folder of its own, named after the archive ("Foo.sit.hqx" gives "Foo", numbered "Foo~1" if a "Foo" is already there), as StuffIt Expander's "Create Surrounding Folder" does. An archive with one comes out as before.
- Read: hold Option in the window that asks where to extract, and Extract becomes Read. The archive is listed instead of extracted, every file and folder with its size, in the window that reports renamed and damaged files, which Save as Text keeps. A file wrapped around the archive (a .sit.hqx) is decoded into the chosen folder on the way and deleted afterwards.
- The window that asks where to extract counts the archive while it is open and shows its size and the free space on the chosen disk ("Too big: only 785 K free." when it does not fit).
- A new download, MacExtract.sit: MacExtract, its Read Me and its helpers in a folder with its own icon, as a classic StuffIt archive, for a Mac that already has StuffIt Expander. MacExtract.hqx is gone; take MacExtract.sit or MacExtract.bin instead.
- A 25th double-click helper, PrivFile, for Aladdin Private File's .pf files.
- New icons, drawn in colour: the application, its documents, the helpers, the folder and the floppies.

## Also new

- The report window keeps as many lines as memory allows; it was cut at 64.
- Apple's Tomes now have their per-fork checksum checked, and the network software items of Apple's Installer (A/ROSE and TokenTalk) come out equal to what the Installer itself installs.
- On a Mac with one floppy drive, the System disk is asked for once while the extraction window opens, and the archive's read-ahead is filled before the first file is written: two swaps fewer from floppy to floppy. A System 3 or 6 launch reads about 80 KB less of the System disk.
- The window with the progress bar looks at a click on every write: the longest wait for Cancel on the slow formats is about half what it was (Compact Pro 0.5 seconds, 1.4 before).
- Sidecar files (AppleDouble, "._name") keep a Spotlight comment wherever it sits in them; one that started past the first KB was lost.

## Fixed

- A file inside a file of the same name (the "Tekton Plus" in Apple's "Tekton Plus.bin") came out as "Tekton Plus~1"; it keeps its name now.
- On a Mac with two floppy drives, a disk with a file open on it is no longer ejected when MacExtract asks for a set's part: the System's "Please insert the disk" alert covered the window and the run stopped.

## Checked this time

- StuffIt Deluxe 7.0.3 and StuffIt Expander 7.0.3 write nothing for that installer's method-14 archive either; the files MacExtract extracts equal what the Installer itself installed.
- MacExtract on KanjiTalk 6.0.7: Shift-JIS names from zip, tar and LZH come through. A name cut at the 31-byte limit can leave half a character, and the ellipsis draws as a half-width one.
- Graded by the original programs, not only by unar: ShrinkIt by nulib2, PackIt by PackIt III, BinHex by Davis's own program, DiskDoubler by DiskDoubler 3.7's Expand, ARC by ARC 5.21 and PAK 2.51, zip by Info-ZIP UnZip.

## Current limitations

- On System 6 and 3.0, a program installed after the helpers shows the generic application icon instead of its own; System 7.6.1 keeps its own.
- On a Mac with one floppy drive, extracting from one floppy onto another still swaps the two disks now and then; extract onto a hard disk if you have one.
- With one floppy drive, opening MacExtract and choosing Open asks for fewer disks than double-clicking an archive.
- On a Mac with one floppy drive, when the System disk is the one in the drive, MacExtract sometimes cannot eject it by itself to ask for a set's next part; that is normal.
