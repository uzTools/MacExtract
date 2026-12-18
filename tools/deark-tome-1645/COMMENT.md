# A comment for deark issue 71, posted 2026-12-13

Posted as https://github.com/jsummers/deark/issues/71#issuecomment-7667131028,
identical to the body below.

Where: https://github.com/jsummers/deark/issues/71 (*Classic Mac OS Tome
File support*, open; deark's author asked there for failing files with
their expected output). Measured 2026-12-13 with deark 1.7.3 from
`reference/` and the same file on deark's master (identical); the Tomes
are the System 7.5.5 disk's and the Mac OS 8.6 CD's (tools/vmac/README.md
names both), run through `tests/harness/run_tome.py --extra` with the
stock and the patched build.

## Body

The long-field special case in `ic1_read_distance` starts one position early. With `bd>=1645` instead of `bd>=1644`:

```diff
--- a/src/fmtutil-lzh.c
+++ b/src/fmtutil-lzh.c
@@ -2612,7 +2612,7 @@
 			if(code11_param) {
 				UI n_extra_bits3;
 
-				if(bd>=1644 && bd<=1664) {
+				if(bd>=1645 && bd<=1664) {
 					// FIXME: This hack shouldn't be here, and this range may be wrong.
 					// 1642 needs to NOT be included
 					// 1643 unknown
```

On 41 Tomes from the System 7.5.5 install disks and the Mac OS 8.6 CD (2,283 forks), 18 more forks decode and pass the checksum, and every fork that decoded before still does. For example, in System 7.5.5's "Installation Tome 7", the data forks of "Color SW 2200" and "Shortcuts" stop failing with "Bad distance code" and equal the files the Installer installed; on the 8.6 CD, "AB Baghdad"'s resource fork stops failing its checksum. I don't have the file the code comment says needed 1644, so that one is untested.

Separately: in the 8.6 CD's "Seoul", the resource fork's 92nd 64 KB block (output from 6,029,312) has codec byte 0, which is decoded as InstaCompOne; the checksum catches it.

## Follow-up, posted 2026-12-17

deark's author answered (issuecomment-7777026022) that he could not find
"Seoul" on an 8.6 CD from archive.org (`apple-mac-os-8.6-iso.-7z`, an
image other than ours, whose `LKU Tome` is byte-identical to ours, MD5
b0ecd6ef8162b8b7c2e19c749ebddaee). Posted as
https://github.com/jsummers/deark/issues/71#issuecomment-7819837313:

Yea sorry some information was missing. In the CD you found, "Seoul" is a file inside `CD Extras:Language Kit Update:LKU Tome`. The text-codec block is block 92 counting from 0, the one whose output starts at 6,029,312, not the 92nd.
