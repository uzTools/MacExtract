# Split & Join and SplitIt! — two splitters' pieces

Two programs that cut a file up for floppies and put it together again, each
with a format of its own. Neither compresses. Numbers are big-endian.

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
