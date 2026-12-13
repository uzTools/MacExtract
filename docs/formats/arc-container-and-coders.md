# ARC — the member header, and its coders

ARC (System Enhancement Associates, 1985) is a stream of members, each
a fixed header and then the bytes of one file. PAK and ARC 7 extend it
with methods of their own; the header is the same in all three.

**Where this came from.** Derived on 2026-09-20 from the output of a
real ARC — **5.21q**, Howard Chu's UNIX port of SEA's own program,
fetched by `tools/get_arc.sh` — made to compress inputs chosen here,
with the parameters of each coder searched and scored against the
input it was given. No implementation of the format was read.
`tools/derive_arc.py --grid` re-runs the derivation against that
encoder; without `--grid` it re-reads the corpus fixture with the rules
below and checks every member against `unar`'s sha256. Methods 5, 6, 7
and 10, which no encoder here writes to order, were read on
2026-12-13 in the original programs' own readers: SEA's source for the
first three, PAK's 8086 code for the fourth (their sections below).

## The member header

| offset | size | field |
|---|---|---|
| 0 | 1 | `0x1a`, and `0x00` in the method byte after it ends the archive |
| 1 | 1 | method |
| 2 | 13 | name, NUL-padded |
| 15 | 4 | compressed size, **little-endian** |
| 19 | 2 | date |
| 21 | 2 | time |
| 23 | 2 | CRC-16 |
| 25 | 4 | original size — **method 1 does not have this field** |

So a member's data begins 29 bytes in, or 25 for method 1, whose
compressed size is also its original size. Verified by walking three
archives end to end and landing exactly on each next header: a real
ARC 5, a real PAK, and `derived-ARCDOS.arc` — an **ARC 7** archive,
whose method 20 and 21 informational items `unar` refuses to read at
all (BLOCKERS.md, *`unar` does not read ARC 7.x*).

## The coders

**Methods 1 and 2 — stored.** The data is the file.

**Method 3 — "packed": RLE90 and nothing else.** `0x90` introduces a
run: a following `0x00` means a literal `0x90`, any other value `n`
means the byte before it repeats `n-1` more times. Every coder below
that says "then RLE90" means this filter over what it produced.

**Method 4 — "squeezed": RLE90 under a Huffman tree of node pairs.**
The member begins with a `u16` node count, then that many **pairs of
`s16`**, all little-endian. A negative value is a leaf holding symbol
`-value-1`; symbol 256 ends the stream. A non-negative value is the
index of another pair. Decoding starts at pair 0 and reads **one bit
per step, least-significant first**, the bit choosing which of the two
to follow. The symbols that come out are an RLE90 stream.

**Method 8 — "crunched": a width byte, LZW, then RLE90.** The
member's **first byte is the maximum code width** (12 in what this
encoder writes). After it, LZW read least-significant-bit first: codes
start at **9 bits** and widen as the dictionary fills, **256 clears
the table**, and the first code assigned is **257**. The output is an
RLE90 stream.

**Method 9 — "squashed": LZW to 13 bits, alone.** The same LZW, but
with no width byte in front of it and **no RLE90 behind it** — the
codes produce the file directly. PKARC introduced it and ARC 5.21
writes it for `aq`.

## What the specimens show

From ARC 5.21q itself, over inputs chosen here — one file with a
skewed byte distribution, one with long runs:

| method | what | bytes |
|---|---|---|
| 4 | squeezed | 3,000 |
| 8 | crunched | 1,536 |
| 9 | squashed | 1,536 |

And over `synth-arc-mixed.arc`, one member per method, against
`unar`'s sha256: **methods 1, 2, 3, 4, 8 and 9 all reproduced**.

## Methods 5, 6 and 7 — SEA's own reader, 2026-12-13

ARC 5.21q reads all three and writes none of them; its source is SEA's
(`reference/arc/arclzw.c`, "All that follows is for the sole purpose of
unpacking files which were packed using an older method", and
`arcunp.c`). **Read in that source**:

- **Twelve-bit codes, most significant bit first**, two to three bytes:
  the first of a pair is a byte and the top four bits of the next, the
  second the low four bits of that byte and the byte after (`GOCODE`).
- **A table of 4,096 slots, addressed by hash.** A string is
  `(prefix, last byte)`; its slot is the hash of `prefix + byte` taken
  to 16 bits, and the code that names it is that slot. Method 5 and 6
  hash by `oldh`: OR in `0x0800`, square, keep bits 6–17. Method 7
  hashes by `newh`: multiply by 15,073, keep the low 12 bits ("tried
  because it makes ARC about 23% faster … inadvertent release of a
  developmental copy forces us to leave this in").
- **A taken slot** (`hash`): follow its chain of duplicates (`next`) to
  the last, then look from 101 slots past that one, one slot at a
  time and round from 4,095 to 0, for a free slot; the last duplicate's
  `next` becomes it. `next` of 0 is no duplicate, so a chain that
  reaches slot 0 ends there.
- **The table starts** with the 256 single bytes, each added as
  `(NO_PRED, byte)` in byte order, so where each lands is the hash's
  doing; then 3,840 more strings fit, and after that none are added
  and the table is never cleared.
- **The first code** is a single byte and is output. **Each code
  after it** is looked up: a slot nothing is in means the string the
  previous code named plus its own first byte; otherwise the string in
  the slot, walked back to its first byte. While there is room,
  `(previous code, first byte of this string)` is added.
- **Method 5's output is the file; 6 and 7 run into RLE90** (`arcunp.c`,
  `putb_unp` against `putb_ncr`).

deark (`fmtutil-lzw.c`, `DE_LZWFMT_ARC5`) reads 5 and 6 the same way,
term for term (2026-09-22), and does not implement 7. **Graded**:
`tests/harness/run_arc.py` hands every generated archive, a method 5, 6
and 7 member included, to ARC 5.21q's own `x` as well as to `unar`.

## Method 10, Crushed — PAK's own reader, 2026-12-13

PAK 2.51 (NoGate Consulting; `PAK.EXE` from `PAK251.EXE`, SHA-1
`63d5a0bfcf768654f66b2925fde34cb00c0ecab7`, `tools/pak.py`) carries its
self-extractor inside itself: a second `MZ` executable, 6,867 bytes,
at file offset 0x17d02. Its member loop calls one decoder for method 10
(stub offset 0x6c7) and its decoder is compiled C, 1.3 KB of 8086 code
at stub segment 0xa8, offset 0x0b3, resumable between input buffers.
**Read in that code**:

- **Codes are LSB-first.** A string is numbered 1 to 7,935 (0x1eff); a
  byte `b` is the code `~b`, negative; **0 ends the member**.
- **The width starts at 1 bit** and the next bump at 2.
- **The window**: a ring of the last 500 codes, each marked string or
  not. While fewer than 375 of them were strings, every code has a
  **flag bit** first: 0, then a byte in 8 bits; 1, then a string number
  in the current width. From 375 strings up, there is no flag: the
  code is the width's bits, less 0x100, so a byte arrives as `0xff - b`
  and a string as its number plus 0x100. Each time the framing changes,
  the bump becomes `2^width`, less 0x100 in the unflagged framing.
- **A code is decoded first**: its string walked back through the
  parent links, each string on the way marked used with 4, ending at
  the byte the chain's root names. That first byte, and the string,
  come out through RLE90 (the same filter as method 3, inline).
- **The very first code** only becomes the previous one: no window
  step, no table entry. **Every later code** moves the window on, then
  makes a table entry `(previous code, this string's first byte)`,
  used 2:
  - with room, the next number; when that number reaches the bump,
    the width goes up by one and the bump is recomputed;
  - with 7,935 taken, **the table is not cleared**: from the slot after
    the last one replaced, round from 7,935 to 1, each count is looked
    at and then decremented as a byte (0 goes to 255), until one
    reaches 0 or the scan is back where it began; the least count seen,
    the first of equals, is the slot the entry goes in.
- **Its state** is 40,214 bytes: four tables of 0x1f00 (parents as
  16-bit codes, last bytes, counts, one string's bytes) and the ring.

**Measured** (`tools/pak_crush.py`, a model of the above, over every
Crushed member here: eight PAK 2.51 wrote under DOSBox, `tools/pak.py`'s
three Crushed archives, and the three of `arc2pak1.pak`): all eleven
decode to their stored CRC and length (two, the same 300 KB file in two
archives, fill the table and replace 49,751 entries each);
**no code names a string past the last one numbered**, and **no entry
replaced lies on the current code's own chain**. Those are the two
places PAK's reader and XADMaster's differ — PAK's writes a 0xFF where
XADMaster reads the classic "next string not yet in the table", and
XADMaster replaces before it decodes — so on every stream here that
PAK wrote, the two give the same bytes. `src/fmt_arc.c` follows PAK's and refuses
a code past the table.

**RLE90 after `0x90 0x00`.** Both PAK's reader and ARC 5.21's
(`arcunp.c`, `putb_ncr`) leave the byte a run repeats as it was when an
escaped 0x90 is written; the filter here (`unc_internal.h`) makes it
0x90. No stream here has a run there: ARC 5.21's encoder forgets its last
byte after an escape (`arcpack.c`, `ncr_buf`), and PAK's streams above
hold 357 escaped 0x90s and no run after any (measured, the same tool).
Left as it is.

## The garble — 2026-11-09

ARC's `g<password>` XORs the password over each member's **compressed**
bytes, by position, from its first character again at every member, and
leaves the header alone; the password is **upper-cased** first.

- **ARC 5.21q's own source** (`reference/arc/`, Debian's
  `arc_5.21q.orig.tar.gz`, via `tools/fetch_references.sh`): `arccode.c`
  `codebuf()` is the XOR, wrapping at the password's NUL; `setcode()`
  resets it, called once per member (`arcpack.c` lines 78 and 112,
  `arcunp.c` line 62); it is applied to the packed buffer on the way out
  (`arcpack.c` `putb_pak`, line 294) and in (`arcunp.c` line 248); and
  `arc.c` line 242, `upper(arg[1])`, upper-cases the option string the
  `G` switch takes the password from (lines 299-300).
- **Its behaviour, measured:** `tools/derive_arc.py --garble` archives
  four inputs twice with that ARC, once plain and once with `gk3yWord`.
  The headers are identical, and every member's bytes XOR the
  upper-cased password from position 0 are the plain archive's bytes for
  that member — methods 2, 3, 4 and 8, so the compressed stream and not
  the file. The password as typed, and a key that runs on from one member
  into the next, must both fail; flipping either expectation fails the
  check (exit 1). No decoder is in the loop.

## What this note does NOT establish

- **Method 10 as ARC 7's Trimmed** is read on deark's (MIT) authority,
  not in ARC 7's own code. Until 2026-12-13 this section also held
  methods 5, 6, 7 and PAK's Crushed, read on XADMaster's authority alone:
  a grid of 288 LZW shapes had read no byte of a Crushed member, which
  the reader above explains — a width that starts at one bit, the flag
  bit, and bytes as negative codes.
- **Which case the password was typed in.** ARC upper-cases it, so an
  archive garbled by a reader that does not cannot be told apart by
  anything in the file; `src/fmt_arc.c` tries both.
