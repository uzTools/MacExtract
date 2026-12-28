# Diamond — the archive, its directory and its packer

Diamond (SOFT Technologies, 1990; versions 5.0 to 6.0 read or run here)
packs a file, a folder or a whole disk into one file of type and creator
`Pack`. All of it is in the data fork; "Include unpacking code" adds the
program itself as a resource fork, types the file `APPL` and leaves the
data fork as it was (measured: the two data forks are the same bytes).
Nothing in the format is a signature, a size or a checksum.

**Read from Diamond 5.6's own code** (`CODE` 1 of the application; offsets
below are into that resource) and graded by files Diamond packed. The
unpacker and packer, `0x1BE0..0x25D4`, are stored with every bit inverted
and turned back when the program starts (`0x1AD4`). 5.2 and 6.0 hold the
same bytes there; 5.0 packs the same folder into the same file.

## The file

| at | what |
|---|---|
| +0 | a flag byte |
| +1 | blocks, to the end of the file: a big-endian signed word *n*, then \|*n*\| bytes. *n* > 0: packed. *n* < 0: stored |

| bit of the flag byte | meaning |
|---|---|
| 0–2 | blocks the directory takes, less one |
| 3 | the file blocks are under a password |
| 4 | one disk of a set |
| 5 | the first disk of it |
| 6 | "Keep finder info" was on |
| 7 | a folder or a volume was packed; clear, a single file |

The directory comes first, then each file's data fork and resource fork in
the directory's order, each cut into blocks of 32,767 bytes and a shorter
last one. A block that would not come out shorter is stored.

## The directory

A folder's archive opens with that folder's own Finder info, if bit 6 is
set, and never its name: whoever unpacks it names it, and Diamond offers
the archive's name without its ` ∫`. Then entries, each a byte of bits:

| bit | meaning |
|---|---|
| 7 | first go up one folder |
| 6 (with 7) | and (bits 0–4) + 1 more; the entry's own byte follows this one |
| 5 | a folder: bits 0–4 are its name's length |
| 4 | dates are kept |
| 3, 2 | there is a data fork, a resource fork |
| 1, 0 | the data fork, the resource fork, is a single block |

- **A folder**: its name; 20 bytes of Finder info if kept: `frFlags`,
  `frView`, `frLocation`, `frRect`, `frScroll`.
- **A file**: its name with a length byte (absent for a single file's
  archive); type and creator; the two dates if kept; `fdFlags` and
  `fdLocation` if kept; then, for a fork of more than one block, the count
  less one: a byte up to 127, else the negated count as a word.

No size is stored: a fork's is known when its last block is unpacked.

## The password

Four characters. Each file block, as it lies in the file, is XORed with
them a long at a time (`0x1148`); the one to three bytes left over are
clear, and so is the directory. Nothing says whether a password is right.
Diamond warns that a wrong one "will unavoidably end up in a system error".

## A packed block

Read from its end (`0x23E4`).

1. **The length.** The last word is *n*. If it is `FFFF`, the word before
   it is *n* − 65,535.
2. **The zeros.** *n* + 1 bytes are made, downwards. The top (*n* >> 3) + 1
   of them are a map of *n* + 1 bits, most significant first, which is
   itself made the same way: the first byte is copied from the block, and
   from then on each set bit, taken downwards from bit *n*, switches between
   copying a byte and making a zero.
3. **The turn.** Under the map lie 6*N* bytes: 3*N* words whose bits were
   turned on their side, the top bit of every word first, then the next bit
   of every word. Small numbers leave long runs of zero bytes, which step 2
   removes.
4. **The tokens.** *N* match lengths less one, *N* literal counts, and *N*
   distances. The distances are sorted by their token's stored length: those
   of 0, of 1, of 2, of 3, then all the longer ones.
5. **The bytes.** What step 2 did not take, at the front of the block, is
   the literals as they were. For each token, copy its literals, then a
   match of *length* bytes from *distance* + *length* back (so a match never
   overlaps itself). The literals left over end the block.

A block refers to nothing outside itself.

## A set across disks

`0x1056`: when a disk fills, the first file's flag byte gains bits 4 and 5,
and the next disk's file opens with a flag byte (bit 5 clear) and a byte
counting from 0, then goes on with the block, or the length word, that did
not fit, so no block is ever cut. Its flag byte is the first disk's
less bit 5. No disk says how many there are, or which set it is of.
