# StuffIt's method 14, as Aladdin's Installer reads it

What the decoder in **Aladdin Expander™ 5.5 Installer** (1999; method 14
throughout its payload, `~/.cache/macextract/exp55/`) does, read in its own
68000 code on 2026-12-13. That code is stored `ADCR`-packed in the
installer's resources and exists unpacked only in memory, so it was read
out of a RAM image: Mac OS 9.2 under QEMU, the installer launched and
the guest paused mid-extraction, `pmemsave` of guest memory
(`~/.cache/macextract/specimens/sit14-installer-ram/`, with how each
image was taken). Addresses below are that image's, rebased to the first
dump (the second boot put the code 0x11dd0 lower). Everything is **read
in that code** unless it says otherwise.

| address | what |
|---|---|
| 0x1248e38a | the fork: blocks, trees, symbols, the window |
| 0x1248e0cc | one code-length table (a tree), header byte and all |
| 0x1248df2e | canonical codes from lengths |
| 0x1248ddf2 | the sort it uses |
| 0x1248e01e | the decode table from codes |
| 0x1248e7c8 | the length and distance ladders, built once |

## The fork

- **A 16-bit block count**, little-endian.
- **Each block**: a 32-bit packed size and a 32-bit unpacked length, both
  little-endian. The packed size counts from the block's first byte, these
  eight included: the next block starts that many bytes later, whatever
  the block's codes used (measured: every fork of both payloads, 234 forks
  and 877 blocks, adds up to its stored length exactly).
- Then the block's two trees, the literal/length one (308 symbols) and
  the distance one (75), each starting on a byte, then its codes, read
  **least significant bit first** from a fresh bit buffer.
- **The block must end exactly at its unpacked length**: a match that
  runs past it is an error (-95), not a shorter match.
- **The window is 256 KB** of history (0x40000); output is staged after it
  and written out, and the window slid down, every 64 KB.

## A symbol

The decode table is an array of 16-bit entries. Start at index 0; for
each bit, add it to the index and take the entry there as the next index;
an entry of `2n` or more (n the alphabet size: 616 for literals and
lengths, 150 for distances) is the symbol `entry − 2n`.

- **0..255**: the byte.
- **256..307**: a match. Length code `c = symbol − 256`: extra bits
  `0` for `c < 4`, else `(c − 4) >> 2`; base `Σ 2^extra` over the codes
  before it, from 0. Then a distance symbol `d`: extra bits `0` for
  `d < 3`, else `(d − 3) >> 2`; base the same sum, **from 1**. The extra
  bits of each follow its symbol. The match copies **4 + base + extra**
  bytes from **base + extra** back, a byte at a time.
- The two ladders are built once (0x1248e7c8), with two more tables the
  decoder never reads: 16,384 and 1,024 entries mapping lengths and
  distances back to codes, a compressor's.

## A tree (0x1248e0cc)

Its first byte, `h`:

| bits | meaning |
|---|---|
| 0 | 1: the value `2^w − 2` means length 0 (unused); 0: no such value |
| 1–2 | `w − 2`: each length is a `w`-bit field |
| 3–5 | `o − 1`: added to every length |
| 6 | 1: the fields are themselves coded, in a tree of `2^w` symbols |
| 7 | not read |

- **The fields** follow from the next byte, least significant bit first;
  with bit 6, a whole tree of `2^w` symbols comes first (the same routine,
  called on itself, with its own arrays), starting on the byte after `h`,
  and each field is a symbol of it.
- **A field** is `2^w − 1`: the next field plus 3 is a count, and the
  previous length repeats that many times; `2^w − 2` with bit 0 set:
  length 0; anything else: the field plus `o`.
- The routine returns how many bytes it used, rounded up: the next tree
  starts on a byte.

## Codes from lengths (0x1248df2e, 0x1248ddf2)

- The lengths are copied and sorted ascending with the symbols carried
  along, by a **quicksort that is not stable**, so the order of equal
  lengths is the sort's: partition `[lo, hi)` on `key[lo]` — from the
  left, step past keys below it; from the right, step past keys above it;
  swap while the two have not met; if the right one stopped at `lo`, move
  `lo` on by one, else swap `lo` with it and recurse on the smaller side,
  loop on the larger. This order decides every code.
- Skipping the unused symbols, a counter starts at 0; at each symbol after
  the first it is shifted left by the rise in length, the symbol's code is
  the counter's low `length` bits **reversed**, and the counter goes up by
  one.
- **The table** (0x1248e01e): cleared; each symbol's code walked from
  its least significant bit, an inner index allocated in pairs from 2 the
  first time a slot is passed through, the last bit's slot set to
  `2n + symbol`.

## Where `src/sit14.c` departs from this reader

- **No recursion**: the sort keeps its pending ranges in a fixed stack,
  deferring the larger side (the ranges are disjoint, so the result is
  the same array), and a coded tree's own tree is read in line. **A
  coded tree whose own tree is coded again is refused**: the Installer
  would read it, by calling itself once more; no fork here has one
  (797 coded trees in the two payloads, every one a single level).
- **What the Installer would read on and this refuses**: a repeat before
  any length, or one that runs past the alphabet (it writes past its
  array); a code longer than 32 bits; a table that runs out of slots or
  reaches a symbol before its last bit; a distance before the fork's
  first byte; a block whose codes run past its packed size.
- **The window is the fork's size** rounded up to a power of two, at most
  256 KB, where the Installer always takes 256 KB: no distance reaches
  further back than the fork has bytes.
