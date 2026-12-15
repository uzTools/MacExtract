# BinHex 2.0's `.hex` and `.hcx`, as its own code reads and writes them; William Davis's BinHex 1.0.0 and 3.0.0; SUMacC's `.dl`

What Yves Lempereur's BinHex 2.0 (1984; `binhex_2.0.bin`, Macintosh
Repository id 1799, SHA-1 `8c074b758d9daad345a9531598c4dcb409a0b435`,
`tools/vmac/binhex2.py`) does, read out of its one code segment
(2026-12-13). Everything below is **measured** in that code unless it says
otherwise. Offsets are into the data of `CODE` 1 (3,732 bytes); its
strings are Pascal strings in the same segment (@0x0c55 the banner,
@0x0c83 `***`, @0x0c87 `***COMPRESSED`, @0x0c95 `***RESOURCE FORK`,
@0x0ca6 `***DATA FORK`, @0x0cb3 `***END OF DATA`, @0x0cc2 `***CRC:`,
@0x0cca `***CHECKSUM:`).

## The writer (@0x0236..0x03e2)

```
(This file must be converted with BinHex.Hex)      @0x04a0
#TYPECREA$FFFF
***COMPRESSED                                      .hcx only
***RESOURCE FORK                                   if its length is not 0
<lines>
***END OF DATA
***DATA FORK                                       if its length is not 0
<lines>
***END OF DATA
***CRC:hhhh            .hcx                        @0x0384
***CHECKSUM:hh         .hex                        @0x0372
```

- **Every line ends in CR**, and in CR LF when the *line feeds* option is on
  (@0x047a..0x048c).
- **The header line** (@0x04a6..0x04ca): `#`, the type's four bytes and the
  creator's as they are, `$`, and the Finder flags AND 0xF000 (@0x0296) as
  four hex digits. Hex digits are upper case: a nibble OR 0x30, plus 7 past
  `9` (@0x0928).
- **A `.hex` line** is two hex digits a byte, high nibble first (@0x04e4).
- **A `.hcx` line** is the count of bytes it holds, then the bytes, taken as
  a stream of bits, most significant first, six at a time, each written as
  0x20 plus its value (@0x0430..0x0454); a line's last character is
  filled out with zero bits (@0x0456). Its byte count comes from a read of
  up to 32 bytes a line (@0x050c), so a line holds at most 32.
- **The sums run over both forks' bytes, in the order written**, the count
  bytes not included (@0x03fc..0x041a), and both are kept whichever
  encoding is written:
  - the **checksum**, an 8-bit sum of every byte;
  - the **CRC**, 16 bits: add the byte, zero-extended, then rotate left
    three (@0x0404..0x040c).

## The reader (@0x0534..0x084a)

- **A line is one `_Read` in newline mode**, CR its end, at most 255 bytes,
  the CR counted (@0x0b5c..0x0b9a: `ioReqCount` 255, `ioPosMode` 0x0D80). A
  longer line is read as two. The end of the file ends the walk.
- **Line feeds at a line's start are skipped** (@0x093a), so CR LF lines
  read as CR ones.
- **Every marker test is a prefix test** (@0x0950): the line must be at
  least as long as the marker and start with it.
- **The header** (@0x05d2..0x0618): lines are read until one holds `#`
  anywhere in it. No banner is needed. If eight or more characters follow
  the `#`, the CR counted, they are the type and the creator, as they are;
  then, if five or more follow and the next is `$`, four hex digits are the
  flags, and are
  ORed into the new file's Finder flags. With fewer, the file is `TEXT` and
  four spaces (@0x05b6). A hex digit is `0`..`9` or `A`..`F`, upper case
  only (@0x08ec).
- **`***COMPRESSED`** is looked for on the line after the header and no
  other (@0x064e..0x0662).
- **A fork** (@0x0666..0x06c6): `***RESOURCE FORK` opens the resource fork
  and `***DATA FORK` the data fork, each followed by its lines; any other
  line opens the data fork and is its first line. Each fork is written at
  its end (`_SetFPos` from the logical end, @0x0b0a), so a fork named twice
  is added to.
- **A fork's lines run to a line that starts `***`** (@0x06e2); if that
  line is `***END OF DATA`, the next line is read (@0x06f2). A line naming
  either fork then opens it (@0x0714..0x0728); any other ends the file.
- **A `.hex` line** (@0x07fc): while two or more characters are left, two
  hex digits are a byte. A character that is not a hex digit ends the
  line, silently; the CR, counted, is one.
- **A `.hcx` line** (@0x0820..0x0872): characters are taken six bits at a
  time, value = character − 0x20, most significant bit first; the first
  byte is the count, and that many bytes follow. A character whose value
  is 64 or more — any character below 0x20, the CR included, or above 0x5F
  — ends the line, silently. **A line shorter than its count is not
  restored**: the bytes up to its CR are kept, the rest lost.
- **Both sums are kept for both encodings** (@0x080a..0x0816, @0x0832).
- **The trailer** (@0x0756..0x07ba): `***CHECKSUM:` and its next two
  characters, or `***CRC:` and its next four, are put in an alert beside
  the sum computed; with neither, "No checksum present in file". **It never
  refuses a file**: the user compares the two.

## William Davis's BinHex 1.0.0 (1984)

Source: `reference/notes/binhex_davis_1984.txt`, the MS-BASIC listing of
"Version 1.0.0 - 16-April-1984" as Joel M. Heller posted it to INFO-MAC
in June 1984; Mac-Source July 1994's `Basic/source/BINHEX.BAS` is the same
program, upper-cased (compared line by line, 2026-12-14). **Run** under
Microsoft BASIC 1.0, the interpreter of 24 January 1984, on Mini vMac's
1 MB Plus (`tools/vmac/davis_basic.py`, 2026-12-14): what it wrote for 313
and 248 bytes is byte for byte what the writer below says, and its reader
decoded such a file to its bytes, type and creator.

```
#TYPECREA
<lines>
```

- **The writer** (lines 3140-3260): `#`, then the type and the creator as
  the Toolbox gives them, and nothing else on the line. Then the data fork,
  31 bytes a line, each as `HEX$` writes it, upper case, a `0` put before a
  single digit. Every line is ended by `PRINT`, CR on the Mac. Line 3260
  ends the last line, so a fork whose length is a multiple of 31 ends with
  an empty line. **No resource fork** ("MS-BASIC will NOT read the
  Resource fork of a file"), **no marker, no length, no sum.**
- **The reader** (lines 2090-2290): lines are read until one starts `#`;
  its next eight characters are the type and the creator. Every line after
  it, to the end of the file, is the data fork, two digits a byte, except
  an empty line or one starting `.`.
- **BinHex 2.0 reads it** (its reader above): the line after the `#` line
  is not `***COMPRESSED`, so it opens the data fork; the end of the file
  ends it, and with no trailer the alert says "No checksum present in
  file".
- **The versions between it and 3.0.0**, and Yves Lempereur's BinHex 1.0,
  are not found. Lempereur wrote that his BinHex 1.0 was BinHex 3.0
  rewritten in assembly language, and that 2.0 "retained backward
  compatibility with the previous format"
  (`reference/notes/binhex_lempereur_1997.txt`).

## William Davis's BinHex 3.0.0 (December 1984)

Source: `reference/notes/binhex_davis_3.0.0_1984.txt`, the MS-BASIC
listing "BinHex version 3.0.0 - By William B. Davis, Jr" with
modifications by Bob VanBurkleo, as Thomas Newton posted it to
comp.sources.unix on 10 December 1984 ("BinHex3.Bas"; the BASIC line
numbers below are the listing's own). **Read from the listing; not run:**
its menu is a mouse hit test that Mini vMac's clicks did not trigger
(`~/.cache/macextract/vmac/specimens/davis3-binhex/README.txt`).

```
#TYPECREA
***DATA FORK                  or ***RESOURCE FORK: one only
<lines of 32 bytes>
***END OF DATA
***CHECKSUM:hh
```

- **The writer** (lines 3275-3400, 18000-18140, 22010): `#`, the type and
  the creator and **nothing else**, nine characters where BinHex 2.0's
  header has `$` and four digits of flags; then `***DATA FORK` (3280) or
  `***RESOURCE FORK` (22010). **One fork**: with a data length of 0 the
  resource fork is written, otherwise only the data fork (3275). Lines of
  32 bytes, each as `HEX$` writes it, upper case, a `0` before a single
  digit (3310); `***END OF DATA`; `***CHECKSUM:` and the 8-bit byte sum as
  two digits (3320, 3390-3400), as BinHex 2.0's `.hex`. Line ends are CR.
- **A data fork whose length is a multiple of 32 is followed by an empty
  line** (3370: `COUNT<32` holds whenever `COUNT` is 0); a short last line
  is ended by the same `PRINT`. The resource fork's dump ends a line only
  if one is open (18140), so it has none.
- **Two quirks of the writer, not of the format.** Lengths are read from
  the low 16 bits (4135-4136), and the resource dump drops its last byte
  when the length is 1 mod 256 (18020). A file made that way has a sum
  that agrees with the bytes it holds.
- **BinHex 2.0's reader takes it** (*The reader*, above): with eight or
  more characters after the `#` they are the type and creator, and flags
  are read only if a `$` follows, so the header gives flags 0; the fork
  markers and the trailer are the ones it knows. What is known now is
  that the layout is 2.0's but for the header's missing flags and the one
  fork.

## SUMacC's `.dl`

Source: `reference/sumacc/cmd/tohex.c` (the writer) and `cmd/fromhex.c`
(the reader), SUMacC's own, 4.3BSD (DECISIONS.md 2026-10-25, *the writer
that was in 4.3BSD*).

- **The writer**: each byte as two characters, high nibble first, from
  `@ABCDEFGHIJKLMNO`, a line feed after every 33 bytes; then `|` and eight
  characters, the same way, of the 32-bit sum of the byte count and every
  byte, most significant first.
- **The reader**: every character is masked to seven bits; `|` ends the
  data; any character outside `@`..`O` is skipped; each in it gives its low
  four bits, and every second one ends a byte. The eight characters after
  `|` are read as they come, low four bits each, and compared with the
  count plus the sum, all 32 bits.
- No name, type or creator is written: the reader writes one fork.

## Where `src/fmt_hecx.c` departs from these readers

Each is a file the program's own reader loses, or a check it leaves to
the user; measured, and graded by `tests/harness/run_hecx.py`.

- **A `.hcx` line shorter than its count is filled out with spaces**,
  value 0, where BinHex 2.0 keeps only what is there: a mailer stripping
  trailing spaces otherwise costs the file (DECISIONS.md 2026-10-14, *the
  BinHex before 4.0*: seven lines of BinHex 2.0's own `.hcx` are such once
  stripped). A line cut to one character takes its count's last two bits
  as 0.
- **The sum is checked** against the trailer, and a difference fails the
  entry; a character that is not part of the encoding fails it too, where
  BinHex 2.0 ends the line and leaves the difference to its alert.
- **A fork named twice is refused** rather than added to.
- **Lines that name no fork are passed over** between forks and before the
  first, rather than opening the data fork or ending the file.
- **A line of 1,023 characters or more is refused**; no writer makes one.
- **Davis's `.hex` is taken only when the line after its `#` line is upper-
  case hex**, 62 digits, or fewer and even on the file's last line, where
  both readers take any `#` line: the sniffer needs the evidence, and a C
  file's `#define X` is nine characters too. **A line of an odd count of
  digits is refused**, where Davis's reader makes a byte of the last digit
  and BinHex 2.0 drops it: with no sum, it is the one sign of damage. A
  character that is not a digit is refused, as in a `.hex` above.
- **Davis's 3.0.0 `.hex` is taken only when its `#` line of nine
  characters is followed, after any empty lines, by `***DATA FORK` or
  `***RESOURCE FORK`**, as a document of 2.0's shape with flags 0, read
  as the sections above: any other `***` line after a nine-character `#`
  line is not enough evidence (a C file's `#define X` is one). **A
  missing sum line is refused** (the file is truncated), as for every
  2.0-shaped document here, where BinHex 2.0's reader only alerts "No
  checksum present". `#define X` followed by `***DATA FORK` is taken: it
  is what the writer makes of type `defi` and creator `ne X`.
- **`.dl` starts at its first line of 32 characters or more, all
  `@`..`O`, opening `@@`**, where SUMacC's readers start at the file's
  first byte: they were run on a file their user knew was a `.dl`, and the
  sniffer here needs the evidence. That line is the resource fork's
  16-byte header, which `tohex` writes whole on its 66-character first
  line; a file rewrapped narrower than 32 is not taken for a `.dl`,
  though `fromhex` reads it. The eight sum characters are taken as they
  come, as `fromhex.c` takes them, so a line break among them fails the
  sum. The type and creator given are `APPL` and `????`.
