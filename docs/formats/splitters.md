# Split & Join, SplitIt! and SplitsVille — three splitters' pieces

Three programs that cut a file up for floppies and put it together again, each
with a format of its own. None compresses. Numbers are big-endian.

## Split & Join 1.2.1 (ASDG, 1992)

Read from the program's code (`CODE` 10 writes a piece, 11 reads and joins,
22 holds the sum and the dates); "File format by Joe Porkka", says its About
box. Type and creator `SPLt`, name `NAME.001`. A piece is an IFF file:

| at | what |
|---|---|
| 0 | `FORM`, the file's length less 12, `SPLT` |
| 12 | `INFO`, 28: data fork length of the original; 0; where in it this piece starts; piece number from 0; modification date; 0; 0 |
| 48 | `EOF `, 4: 1 in the last piece, else 0 |
| 60 | `CHKS`, 4: sum of this piece's data fork bytes |
| 72 | `TYPE`, 30: type; creator; Finder flags (2); creation date; resource fork length; where in it this piece starts; sum of this piece's resource fork bytes; when the file was cut |
| 110 | `NAME`: the original's name |
| | `BODY`: this piece's data fork bytes |
| | `RSRC`: this piece's resource fork bytes |

- The length `FORM` gives is four less than IFF's rule: `SPLT` is not in it.
- A name of odd length is followed by a byte that its length does not count.
- **A `BODY` of odd length is not**, against IFF's rule: the program counts
  the byte (`CODE` 10 `+0x432`) and does not write it, so `RSRC` follows at
  once and the file ends in a byte too many. Its own reader steps over one
  there (`CODE` 11 `+0x3be`) and misses `RSRC`. Joining such a set, 1.2.1
  takes every piece and ends with no file and no message, where it joins a
  set of even length beside it (measured, System 6.0.8, 2026-12-28). Padding bytes hold whatever was in memory or on the disk.
- The program asks for a name and a size, in K, before every piece, so the
  pieces of a set can be of different lengths.
- Both forks' chunks are in every piece, one of them empty except in the
  piece where the data fork ends.
- Dates are seconds from 1970, six hours behind the Macintosh's clock
  (`0x7C255C20` between the two), and 0 for one earlier than that.
- The sums are plain sums of bytes: two bytes changing places is not seen.
- One set's pieces share both dates and the time of cutting.

## SplitIt! 2.0 (Kirk Hedden, 1998)

Read from the program's code (`CODE` 1, `+0xa6b6` cuts, `+0x995c` joins).
Type `FRAG`, creator `SPLT`.

| at | what |
|---|---|
| 0 | the piece's number, from 1, a word |
| 2 | piece 1 only: data fork length, resource fork length, creator, type |
| 2 or 18 | the original's bytes, data fork first, running on into the resource fork |

No signature, sum, name, date, Finder flags or count. What follows from the
rest:

- Every piece but the last has one length, its header in it, so piece 1 and
  the two lengths give the number of pieces and each one's length.
- The program stops at the end of the file, which it meets in the read after
  the last byte: a file that fills its last piece exactly is followed by one
  more piece, of a number and nothing else.
- A piece is `NAME.N`. Where that is over 31 characters the name loses as
  many of its last (two at least) as `….N` needs, so one set's pieces may
  have the name whole up to `.9` and cut from `.10` on.

## SplitsVille 1.0.1 (Keith Turner, ShadeTree Programming, 2000)

Read from the program's code (`CODE` 1, `+0x825a` fills the header, `+0x8e6c`
cuts, `+0x7c6e` joins) and from its SV_Reassembler_1.0.1 (`CODE` 1 `+0x30f0`).
Every piece begins with the same 76 bytes but for its number:

| at | what |
|---|---|
| 0 | 1, 0, 1: the version, by the look of it; the program does not check it |
| 3 | the original's name, 31 bytes, zeros after it |
| 34 | how many pieces, a word: **wrong for some files** |
| 36 | this piece's number, from 1, a word; then a word of 0 |
| 40 | the size asked for a piece, header included |
| 44 | data fork length, resource fork length |
| 52 | modification date, creation date, as the Macintosh keeps them |
| 60 | the original's file attributes, a byte; three of 0 |
| 64 | creator, type |
| 72 | 76, a byte; three of 0 |
| 76 | the original's bytes, data fork first, running on into the resource fork |

- Pieces are `NAME@N`, the name cut to 26 characters, type `CHOP`, creator
  `KDT2`.
- The first is as a rule an application, `APPL`/`KDT3`: SV_Reassembler's
  resource fork (34,834 bytes) beside the piece's data fork, which is shorter
  by as much. "Attach reassembler" cannot be unticked in the 68k program:
  nothing in the dialog answers the click. Only the preferences file turns it
  off (tag 7).
- The size asked for is 64,000 at least.
- The count is (bytes, reassembler included) / size + 1, and one more where
  the remainder is **less** than 76 times that: it should be where it is more
  than the size less that. So it is one too many when little is left over, and
  one too few when the last piece would be nearly full.
- With one too few, the program's joiner comes to the end of the last piece it
  counts, opens no other, and reads that end for ever.
- As with SplitIt!, bytes that fill the last piece exactly are followed by one
  more piece, of a header and nothing else, which the count leaves out.
