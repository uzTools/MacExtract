# RAR — the containers, the methods, the ciphers

Eugene Roshal's archiver, from 1993. RAR 3 (2002) kept the 1.5 container and
brought a method of its own; RAR 5 (2013) changed both, and RAR 7 writes 5's.

**Where each fact was read.** The 1.5 container: RAR 2.02's own `TECHNOTE`
(`reference/libxad/support/formats/RAR202.txt`). The 1.3 container: deark's
`modules/rar.c`, which cites RAR 1.40's. The methods and the ciphers are
published nowhere: read in XADMaster (`XADRAR15Handle.m`, `XADRAR20Handle.m`,
`RARAudioDecoder.c`, `XADRAR13/15/20CryptHandle.m`) as facts, set down here,
and written from here. MacRAR's block and its ways with forks: measured.

For RAR 3 and later: RAR 3.93's own `technote.txt`; RARLAB's *RAR 5.0 archive
format* (https://www.rarlab.com/technote.htm). Neither describes a method or a
key: those were read, as facts, in XADMaster (`XADRAR30Handle.m`,
`XADRAR50Handle.m`, `XADRARFilters.m`, `XADRARVirtualMachine.m`,
`XADRARAESHandle.m`, `RARBug.c`, `XADRAR5Parser.m`, `PPMd/VariantH.c`). Two of
the six filters are not there: their programs were taken out of archives RAR
3.93 made and disassembled. That an empty member can carry the next one's codes,
and where a Windows self-extractor's archive lies: measured.

**What grades them.** Archives MacRAR 2.5.1 and RAR 1.51 wrote from files at
hand (`tests/harness/run_rar.py`), and 463 members of archives found, each
against the checksum its header holds (DECISIONS.md 2026-12-30, *RAR is back*).
RAR 3 to 7: archives RAR 3.93, 5.40, 6.24 and 7.11 wrote from known files
(`tools/rar_subjects.py`), a switch for each part of the format.

All numbers are low byte first. Bits are taken from a byte's top.

## The containers

**1.5 and later.** `52 61 72 21 1A 07 00`, then blocks. In a program that
extracts itself the marker lies behind the code: 5,291 to 28,898 bytes in, in
nine DOS and OS/2 ones, 71,000 in MacRAR's Windows one. A block:

| at | size | what |
|---|---|---|
| 0 | 2 | the low half of a CRC-32 of the rest of the header, a comment in it left out |
| 2 | 1 | type: `73` the archive's, first; `74` a member; `75` to `79` comments, extras, recovery; `77` a subblock |
| 3 | 2 | flags; `8000`: a long at 7 says how much follows the header |
| 5 | 2 | the header's length |

The archive's flags: 1 a part of a set, 8 solid, `80` encrypted headers (RAR 3
on). A member's header goes on:

| at | size | what |
|---|---|---|
| 7 | 4 | packed length, in this part |
| 11 | 4 | length |
| 15 | 1 | host: 0 DOS, 1 OS/2, 2 Windows, 3 Unix, 4 Macintosh |
| 16 | 4 | CRC-32 |
| 20 | 4 | DOS time and date |
| 24 | 1 | the version that can unpack it: 15, 20, or 26 for a file past 2 GB; 29 is RAR 3's method; 36 the same with a cipher mended |
| 25 | 1 | `30` stored, `31` to `35` packed, all one method |
| 26 | 2 | the name's length |
| 28 | 4 | attributes |
| 32 | | the name, `\` between folders |

A member's flags: 1 goes on from the part before, 2 goes on in the next, 4
encrypted, 8 has a comment, 10 (2.0) needs the members before it; bits 5 to 7
(2.0) the dictionary, 64 KB shifted left by them, 7 a folder. RAR 3's: 100 four
more bytes of each length, before the name; 200 a Unicode name; 400 eight bytes
of salt behind the name; 1000 finer times behind that.

**Since RAR 3** the archive's comment is a `7A` block named `CMT`, laid out as a
member, before the first one; `7B` ends the archive. With encrypted headers each
header after the archive's is eight bytes of salt and the header under the
cipher, filled to sixteen.

**1.3 and 1.4.** `52 45 7E 5E`, the header's length (2), flags (1) as above.
Members follow with no block structure:

| at | size | what |
|---|---|---|
| 0 | 4 | packed length |
| 4 | 4 | length |
| 8 | 2 | checksum: each byte added, the sum then turned left one bit |
| 10 | 2 | the header's length |
| 12 | 4 | DOS time and date |
| 16 | 1 | DOS attributes; `10` is a folder |
| 17 | 1 | flags, the low byte of 1.5's |
| 18 | 1 | 2 for 1.3's method |
| 19 | 1 | the name's length |
| 20 | 1 | 0 stored, 1 to 5 packed |
| 21 | | the name |

**Solid** before 2.0 is the archive's flag alone: every member packed after the
first leans on those before it.

**The 5.0 container.** `52 61 72 21 1A 07 01 00`, then blocks. Lengths, types and
flags are numbers of seven bits a byte, low first, the top bit set on all but
the last. A block: a CRC-32 of what follows of the header; its length from the
type on; type; flags; with flag 1 the length of the extra records at its end;
with flag 2 the length of the data behind it. Flag 8, the data go on from the
part before; 10, in the next.

- **1, the archive's**: flags: 1 a part, 2 its number follows, 4 solid.
- **2, a file, and 3, a service**: flags (1 folder, 2 a time, 4 a CRC-32, 8 the
  length is not known), length, attributes, the time (Unix, four bytes), the
  CRC-32, how it is packed, host (0 Windows, 1 Unix), the name's length and the
  name, UTF-8, `/` between folders. How it is packed: six bits a version (0; 1 is
  7.0's for dictionaries past 4 GB, or with bit 100000 version 0 after all), 40
  solid, three bits the method (0 stored), then the dictionary, 128 KB shifted
  left. Extra records: 1 encryption, 2 a hash (0: BLAKE2sp, 32 bytes, in the
  place of a CRC-32), 5 a link. The service `CMT` is the comment.
- **4, encryption**: every header after it is sixteen bytes of vector and the
  header under the cipher, filled to sixteen. The archive's own comes after it,
  so nothing in clear says whether this is a part of a set.
- **5, the end.**

**Behind a program.** RAR 3's self-extractor for Windows and later ones are
longer than the older: the marker lay at 91,648 to 504,832 in seven of RARLAB's
own, each time exactly where the program's last section ends.

**A set since RAR 3** is NAME.part1.rar, NAME.part2.rar and on, as many digits as
it needs, or as before.

**A set.** NAME.rar, or NAME.exe where the first part extracts itself, then
NAME.r00 to NAME.r99 (RAR.DOC). Nothing in a part names the set or the part.
Each opens with the marker and an archive header, and a member that goes on has
its header again, with the length of the piece in that part. Each piece's
checksum is its own packed bytes' but the last's, which is the member's. The
packed bytes are one stream across the parts, and so is a cipher over them.

**MacRAR** (host 4). As installed it stores the data fork alone. It can store a
file as MacBinary III, named NAME.bin, or a resource fork as a second member
whose path has a folder `Resource.FRK` before the last name. Behind each file's
member comes a `77` block: at 11 the word `0102`, at 14 the type and at 18 the
creator, each low byte first. Its data, where it has any, are 19 bytes: at 2 the
Finder flags, at 4 the icon's place, high byte first, at 8 a folder's view, at 12
the date it was made and at 16 the first three bytes of the one it was changed. It
is behind the last member of a file only. **A folder's block** has its window where
a file has type and creator: top and left, then bottom and right, each pair as one
long, low byte first. Measured on a volume whose every catalog field was set by
hand; the locked bit, comments, a backup date and the scroll position are in no
byte of it.

## Comments

**The archive's.** Before 1.4 bare text behind the archive header's flags (2),
after its length (2). RAR 1.4 packs it (flag 10): the length, two more than what
follows; the length unpacked; a member of 1.3's method under 1.3's cipher, with a
state of 0, 7, 77 where a password would make one; no checksum. The state was
measured, not read: RAR 1.40.2 packed one text as a member and as a comment, and
2,355 bytes of the difference step by it. In 1.5 to 2.x a `75` block inside the
header (flag 2): its length with the 7 of a block, then the length unpacked (2),
version, method, and 16 bits of a CRC-32. Since RAR 3 the `CMT` member; bit 1 of
its attributes says 16-bit characters. 5.0's is UTF-8.

**A file's** (`cf`, to RAR 4). Flag 8 of the member. In 1.4 bare text, its length
(2) first, behind the name (its TECHNOTE.DOC puts it before). In 1.5 to 2.x the
`75` block there. Since RAR 3 a `CMT` member behind the file's, which leans on
nothing before it though the archive is solid, and is encrypted only where the
headers are. In a set it is behind the first piece, in the first part: RAR adds
one there and says "Cannot modify volume" of a later part (3.93).

## Links

A record of type 5 in 5.0's file header: the kind, flags (1 a folder), the length
of a name, the name. 1 to 3 are links by name (Unix, Windows, a junction); 4 a hard
link and 5 a file kept once (`-oi`), whose name is that of a file before it, whole,
`/` between folders. The header has the length and a checksum of 0, no data, and
method 0.

## Passwords

RAR 3 and 4 hash 16-bit characters, low byte first; 5.0 UTF-8; what came before
the bytes it was given, which for the DOS programs are the code page's (measured:
1.40.2, 1.51 and 2.04 under a password with 82 and 94 in it).

## Times

MS-DOS's in the header to RAR 4, a wall clock's. RAR 3 adds, behind the name and
the salt (flag 1000), a word of four bits each for changed, made, read and
archived: 8 it is there, 4 a second more, and how many bytes of fraction follow;
all but the first have the MS-DOS time before them. In 5.0 a Unix time in the
header (flag 2) or a record of type 3, which is where RAR 7 puts it: flags (1
Unix's four bytes, else Windows' eight; 2 changed, 4 made, 8 read), then those.
All of 5.0's are UTC. What a Unix RAR calls made is when the inode changed.

## Method 1.5

An LZ over 64 KB with no codes in the stream: seven fixed ones, chosen by
running averages. `far` starts at 2001 (hex, as the averages below); each count
is for symbols in order, by code length.

| code | lengths and how many |
|---|---|
| A | 2: 2, 3: 1, 4: 2, 5: 2, 6: 4, 7: 5, 8: 4, 9: 4, 10: 8, 12: 224 |
| B | 3: 5, 4: 2, 5: 2, 6: 4, 7: 5, 8: 4, 9: 4, 10: 8, 11: 2, 12: 220 |
| 0 | 4: 8, 5: 8, 6: 8, 7: 9, 12: 224 |
| 1 | 5: 4, 6: 40, 7: 16, 8: 16, 9: 4, 11: 47, 12: 130 |
| 2 | 5: 2, 6: 5, 7: 46, 8: 64, 9: 116, 10: 24 |
| 3 | 6: 2, 7: 14, 8: 202, 9: 33, 10: 6 |
| 4 | 8: 255, 9: 2 |

**Three self-ordering tables** of 256 (flags, literals, far distances): an
entry is a value and the count of its uses. Used at place *p*, it changes places
with the entry at the first place its count has not filled yet, and counts one
more. At a count past the limit (FF; literals A1) the table is recounted: the
first 32 places 7, the next 32 6, down to 0. Flags start as 0, FF, FE...; the
other two as 0, 1, 2..., the distances recounted at once.

**A flag byte** is code 2 through the flag table; its bits are taken from the
top. Two weights start at 80. A 1 bit is what the heavier weight says (a long
match if the match weight is greater, else a literal); 0 then 1 the other; 0
then 0 a short match. Each use adds 10 to its weight; past FF it becomes 90 and
the other is halved.

- **A literal**: code 0, 1, 2, 3 or 4 as the average (start 3500) is under E00,
  3600, 5E00, 7600 or not; through the literal table. The average takes in the
  place and loses its 256th. After sixteen literals with no match between, if
  the flag byte is used up, *plain* literals follow with no flags: their symbols
  are one more, and 0 is followed by a bit, 1 to end this, 0 a match of 3 (4 if
  the next bit is set) at (code 2, five bits).
- **A long match**: a length by code B, code A, or a count of zero bits up to
  eight (then eight bits), as the length average is 122 up, 64 up, or less; a
  distance by code 0, 1 or 2 as its average is under 700, 2900 or not, through
  the distance table, and seven bits. The length is 3 more; one more again from
  `far` on, eight more up to 256. `far` becomes 7F00 when the near average is
  past B0, or the literal average 2A00 up with the length average under 40, else
  2001. The averages lose a 32nd (length) and a 256th (distance, near); near goes
  up for a length of 0 not past the old `far`, down for any but 1 and 4.
- **A short match**: one of fifteen symbols, by one of two sets of prefixes as
  their average is under 37 or not (`src/fmt_rar_lz.c`, `r15_short`). 0 to 8: a
  length 2 more, at a place of a move-to-front table of 256 near distances by
  code 2, moving up one. 9: the last match again; after two in a row a bit asks
  for a third. 10 to 13: one of the last four distances, its length by code A, 2
  more, one more past 256 and one from `far`; 10 with the length 101 changes the
  sets' prefixes instead. 14: code B and 5, at 8000 and fifteen bits.

A member starts with its flag byte and *plain* cleared, whatever the chain.

## Method 2.0

An LZ over up to 1 MB, its codes in the stream, each of at most 15 bits,
assigned in order of length and symbol, zeros first.

**A table block**: a bit, sound or not; a bit, keep the lengths of the last; for
sound two bits, the channels less one. Nineteen lengths of four bits make a code
for the lengths themselves, each added to the last block's, modulo 16: 0 to 15 a
length, 16 the one before 3 to 6 times (two bits), 17 zeros 3 to 10 (three), 18
zeros 11 to 138 (seven). They are for 298 symbols, 48 distances and 28 lengths;
or 257 a channel.

| symbol | |
|---|---|
| 0–255 | a literal |
| 256 | the last match again |
| 257–260 | one of the last four distances, newest first, and a length symbol: 2 more, one more from 101, 2000, 40000 (hex) each |
| 261–268 | two bytes from 1 to 256 back: bases 0 4 8 16 32 64 128 192, bits 2 2 3 4 5 6 6 6 |
| 269 | a table block |
| 270–297 | a length symbol, 3 more, and a distance; one more from 2000 and from 40000 |

Length symbols: 0 to 7 themselves, then four of each number of extra bits. A
distance symbol: 0 to 3 themselves, two of each number of bits up to 34, then
one for each 64 KB, sixteen bits; and one more. Every match is one of the last
four.

**Sound.** One code a channel, the channels in turn; 256 is a table block. The
sample is a forecast less the symbol: eight times the last sample, and five
weights by the channel's last change, that change's change, and theirs, and the
last change of whichever channel came before; an eighth of it. Eleven sums of
errors, with no weight changed and with each one up or down, say every 32
samples which weight moves by one, between -17 and 16.

## Names

A 1.5 container's name with flag 200 is the plain name, a zero, and what makes
the Unicode one of it: a byte that is the high half of what follows, then
groups of two bits from the top of a byte read as they run out. 0: a byte, a
character; 1: a byte, with that high half; 2: two bytes, low first; 3: a count,
2 more, of characters taken from the same place in the plain name, and if its
top bit is set, a byte to add to each, with the high half. With no zero, the name is
UTF-8. RAR 3.93 for Unix writes UTF-8 and sets no flag.

## Method 3.0

An LZ over up to 4 MB or PPMd, block by block. A block starts at a byte: a bit,
1 for PPMd.

**An LZ block**: a bit, keep the lengths of the last. Twenty lengths of four bits
(15 is followed by four more: 0 a length of 15, else that many and 2 zeros) for
the code of the lengths: 0 to 15 added to the last block's, modulo 16; 16 and 17
the one before 3 to 10 or 11 to 138 times (three bits, seven); 18 and 19 the
same of zeros. They are for 299 symbols, 60 distances, 17 low distances, 28
lengths.

| symbol | |
|---|---|
| 0–255 | a literal |
| 256 | the block's end: a bit, 1 another block; else the member's end, and a bit, 1 if the next member of the chain begins with a block |
| 257 | a filter |
| 258 | the last match again |
| 259–262 | one of the last four distances, which moves to the front, and a length symbol, 2 more |
| 263–270 | two bytes from close by, as 2.0's |
| 271–298 | a length symbol, 3 more, and a distance; one more from 2000 and from 40000 |

A distance symbol: as 2.0's to 35, then one for each 64 KB, sixteen bits, to 47,
then one for each 256 KB, eighteen. From 10 on the low four bits are a symbol of
their own code: 0 to 15, or 16, the last one now and fifteen times more.

**A PPMd block**: seven bits of flags. 20: a new model, a byte its memory in MB
less one, the low five bits its order less one, past 16 three for one. 40: a
byte, the escape, else what it was (2 at first). Then the coder. A byte that is
the escape is followed by another: 0 a new block, 2 the member's end, 3 a
filter, 4 a match (three bytes a distance, high first, 2 more; a byte the length,
32 more), 5 the last byte again (a byte, 4 more); anything else was the escape
itself.

## PPMd

Variant H of Dmitry Shkarin's PPMd (2001), over a range coder of 32 bits with no
carry (low, range; renewed a byte at a time while the top byte is settled, or the
range under 8000 is cut to the next such boundary).

**The arena** is the memory the block names: an eighth for text, the rest units
of twelve bytes. Contexts come from its top down, states from its bottom up, in
38 sizes from 1 to 128 units with a list of free ones each. When neither is
to be had, free neighbours are joined, once in 255 times, and a larger one cut; then
the text's room is taken; then the model starts afresh. **So the size decides
when that is, and an arena smaller than named decodes the same up to there.**

**A context** is up to 256 states, each a byte, a frequency and where it leads: a
longer context, or a place in the text for one not made yet. A single state is
kept in the context itself and coded by a table of 128 by 64 probabilities; the
escape out of several by 25 by 16 adaptive ones. `src/fmt_rar_ppm.c` has the
rest in the order it happens; every constant in it is XADMaster's, which has
Shkarin's.

## Method 5.0

An LZ over the dictionary the archive names. A block starts at a byte: flags (the
low three bits, less one, how many bits of its last byte count; the next two,
less one, how many bytes its length is; 40 the member's last; 80 it has codes),
a check byte (5A and all the others, exclusive or), its length. The codes as
3.0's, but not added to the last: 306 symbols, 64 distances, 16 low distances, 44
lengths.

| symbol | |
|---|---|
| 0–255 | a literal |
| 256 | a filter: where, from here, and how long (two bits, the bytes less one, low first); three bits its kind; for delta five bits, the channels less one |
| 257 | the last match again |
| 258–261 | one of the last four distances and a length symbol |
| 262–305 | a length symbol and a distance; one more past 100, 2000, 40000 each |

Length symbols: 2 more than themselves to 7, then four of each number of extra
bits. Distance symbols: 0 to 3 themselves, then two of each number of bits; from
four bits on the low four are the low code's.

**In a solid archive a member may be empty and still hold a block**, whose codes
the next one goes on with.

## Filters

They change a stretch of the output and never the window.

- **Delta** (kind 0): a byte of each channel in turn, stored channel after
  channel, each less than the one before it by what is stored.
- **x86** (1 with E8; 2 with E8 and E9): the four bytes behind one were made a
  place in 16 MB, and become a distance again; 5.0 counts the place modulo 16 MB.
- **ARM** (3, 5.0's): of every four bytes whose last is EB, the other three less
  their place in fours.

In 3.0 a filter is a program for a virtual machine of RAR's with 256 KB of
memory: a number for the program, new ones with their code; where; how long;
registers; bytes of its own. RAR wrote six, told by length and CRC-32: x86 (53,
AD576887), x86 with E9 (57, 3CD7E57E), delta (29, 0E06077D), and

- **Sound** (216, BC85E701): 2.0's forecast with three weights, each channel by
  itself.
- **Pictures** (149, 1C2C5DC8): three colours one after another, each byte less
  the nearest of its left, upper and upper left neighbours to left and upper less
  upper left; then green taken from red and blue. Register 0 is a row and three
  bytes, register 1 where red is.
- **Itanium** (120, 3769893F): in each sixteen bytes whose low five bits, less 10
  (hex), name in a table which of three instructions of 41 bits may be a branch,
  one with a 5 in its top four bits has twenty bits at 13 less its place in
  sixteens.

## The ciphers

Each member starts afresh from the password. The key bytes are the password's
as typed. Nothing says whether it is right but the member's checksum.

- **1.3**: three bytes *a*, *b*, *c*: *a* the sum of the password's, *b* their
  exclusive or, *c* their sum turned left a bit after each. For each byte *b*
  takes in *c*, *a* takes in *b*, and *a* is subtracted.
- **1.5**: four words from the password's CRC-32 (not inverted at the end) and
  two sums over it of CRC-32 table entries; each byte steps them and is changed
  by the top half of the first (`src/fmt_rar_crypt.c`).
- **2.0**: blocks of sixteen, 32 rounds over two pairs of longs through a table
  of 256 stirred by the password; the key takes in each block's ciphertext. The
  packed length is padded to sixteen.

- **3.0**: AES-128, chained. SHA-1 over the password as 16-bit characters, the
  salt and a count of three bytes, 262,144 times in a row; the last byte of the
  hash so far at every 16,384th is the vector, the hash the key, each four bytes
  turned round. **From 29 characters on RAR hashed its own scratch**: a block taken
  whole out of the password and salt comes back as the last sixteen words of
  SHA-1's schedule, low byte first, and is hashed so the next time.
- **5.0**: AES-256, chained, the vector in the header. The key is PBKDF2 with
  HMAC-SHA256, two to a power the header names (15, so 32,768) rounds; sixteen
  more key the checksums, and sixteen more, folded to eight bytes, are in the
  header to check the password by. With flag 2 a checksum is an HMAC of itself,
  a CRC-32's folded to four bytes.

RAR gives one salt to all the files of an archive, so the key is made once. RAR 3
gives its encrypted headers another: two keys. RAR 5 gives both the same.

## Not known

What a password past ASCII becomes: its bytes are taken as characters.

Whether RAR 1.3 packs as 1.4 does (no 1.3 archive was found). What the `78` and
`79` blocks hold beyond their length. Whether a set's part can end at a member's
end with another part to follow: nothing in it would say so, and the set is read
as ending there.
