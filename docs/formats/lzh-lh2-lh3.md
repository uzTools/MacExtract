# LZH `-lh2-` and `-lh3-`, as LHa for UNIX reads them

What LHa for UNIX's reader does with LHarc's two experimental methods,
read in its source on 2026-12-13: **1.14i-ac**, revision `16619b06`
(`reference/lha-lh2-16619b066b189ef289bb8b07b37d1c38d550da99.tar.gz`,
the copy `tools/build_lha_lh2.sh` builds and `run_lzh.py` grades
against): `dhuf.c`, "Dynamic Hufffman routine … Modified H.Yoshizaki"
(the author of LHarc), `shuf.c`, `maketbl.c`, and `slide.c`'s
`decode()`, whose table sends `-lh2-` to `decode_c_dyn`/`decode_p_dyn`
and `-lh3-` to `decode_c_st0`/`decode_p_st0`. 1.14i
(`reference/lha/src/`) decodes `-lh2-` the same way, declaration for
declaration; for `-lh3-` see the last section. Everything below is
**read in that code** unless it says otherwise. Bits are read most
significant first.

## The window, both methods (`slide.c`, `decode()`)

- **8 KB** (`dicbit` 13), **filled with spaces** before the first byte.
- A code of 255 or less is a byte. Anything above is a **match of
  `code − 253` bytes**, followed by a position `p`: the match starts
  `p + 1` bytes back from the next byte to be written, and is copied a
  byte at a time, so it may overlap what it writes.
- The member ends when the original size has been written.

## `-lh2-`: two adaptive trees (`dhuf.c`)

**The trees.** One array of nodes holds both, the literal/length tree
from index 0 and the position tree from index 628. Within a tree the
**counts never increase with the index**; the root is the tree's first
node. A node is a leaf holding a symbol, or internal with two children
at adjacent indices `k` and `k − 1`: **bit 0 is `k`, bit 1 is `k − 1`.**

**Incrementing a node** (`swap_inc`): find the first node of the tree
whose count equals this one's — its *leader*. If that is another node,
exchange what the two hold (a symbol, or a pair of children, whose
parent links follow). Then add one to the count at the leader's index,
and go on with that index's parent. (`dhuf.c` finds the leader through
three further arrays, `block`, `edge` and `stock`, kept so that it need
not scan; they decide nothing.)

**The literal/length tree** (`start_c_dyn`, `decode_c_dyn`, `update_c`):
- **286 leaves**, each counted 1: symbol `s` at index `570 − s`. The
  internal nodes from 284 down to 0 each take the next two nodes from
  the end, `(570, 569)`, `(568, 567)`, … and count their sum.
- **Decoding** walks from the root to a leaf. Then: if the root's count
  is 0x8000, the tree is **rebuilt** (below); the root's count goes up
  by one; and the leaf is incremented, then each node on the way up, to
  but not including the root.
- **Symbol 285 takes 8 more bits** and adds them: codes 285 to 540,
  matches of 32 to 287 bytes.

**The position tree** (`start_p_dyn`, `decode_p_dyn`, `update_p`,
`make_new_node`):
- It starts as **one leaf, position 0, counted 1**, at index 628, which is
  also its root.
- **It grows with the output.** Before each position is decoded, while
  the bytes written so far exceed a threshold that starts at 64: a leaf
  for `threshold / 64` is added, and the threshold goes up by 64, to
  8,192 and no further. **Adding a leaf**: the tree's last node, which
  is a leaf, becomes internal; its symbol and count move to the index
  after it, and the new leaf, counted 0, to the one after that. If the
  node split was the root, the root's count becomes **0xFFFF and stays
  there**: the root is never incremented again. Then the new leaf is
  incremented, as below.
- **Decoding** walks from the root to a leaf, which is the position's
  top bits; **6 more bits** follow, the low ones. Then: if 0x8000
  positions have been decoded since the last rebuild, the tree is
  **rebuilt**, the count of positions starts again from the root's new
  count, and the root's count is set to 0xFFFF; the leaf is incremented,
  and each node on the way up, to but not including the root.

**Rebuilding a tree** (`reconst`): every leaf, in index order, keeps its
symbol and takes **half its count, rounded up**, and they are packed to
the front. The tree is then filled from its last index back: the two
lowest nodes not yet joined are the next pair; their parent, counting
their sum, goes **after every remaining leaf whose count is greater
than that sum, before those whose count is equal or less**, which move
down past it. The last parent made is the root, at the tree's first
index. The leaves' positions and the parent links are then taken from
the result.

## `-lh3-`: a static code per block (`shuf.c`, `maketbl.c`)

- **A block** starts with **16 bits, the number of codes it holds**,
  then the literal/length lengths, then one bit: 1, the position
  lengths follow; 0, a fixed set is used.
- **Literal/length lengths**: for each of 286 symbols, one bit; 1, then
  4 bits, the length less one; 0, not used. **If the first three are
  each 1, the block is one symbol**: 9 bits name it, and every code of
  the block is that symbol, read in no bits.
- **Position lengths**: 4 bits for each of 128 symbols (an 8 KB window
  in 64-byte steps). The same three-ones rule, the symbol then read in
  7 bits (`LZHUFF3_DICBIT − 6`), every position of the block that one.
- **The fixed position lengths** (`ready_made(1)`): length 2 from
  position 0; one more at each of the positions 1, 1, 3, 6, 13, 31 and
  78 — 2 for position 0, then 4 from 1, 5 from 3, 6 from 6, 7 from 13,
  8 from 31, 9 from 78 to 127.
- **Codes are canonical** (`make_table`): by length, then by symbol.
- Symbol 285 takes 8 more bits, as in `-lh2-`; a position is its symbol's
  6 bits shifted up, plus 6 more bits.

## Two older readings of `-lh3-`, and where `src/unc_lzdyn.c` departs

**LHa for UNIX 1.14i and XADMaster misread two things 1.14i-ac reads
right** (read in `reference/lha/src/shuf.c` and
`reference/XADMaster/XADLZHOldHandles.m`):
- **A single position symbol** is read in `MAX_DICBIT − 7` bits (9 in
  1.14i's default build, `-DSUPPORT_LH7`) or `MAX_DICBIT − 6` (10, in
  XADMaster) and written into the **literal/length** table, leaving the
  position lengths at 1, 1, 1.
- **A position code longer than 8 bits** — under the fixed code, every
  symbol from 78 up — is decoded by comparing a table entry with `np`,
  512 in 1.14i and 1,024 in XADMaster, where the tree has 128 symbols
  and its inner nodes are numbered from 128: an inner node is taken for
  a symbol. **Measured**: a 2,000-byte repeat 7,000 bytes back, sent
  with the fixed code (`run_lzh.py`'s `lzfar.bin`), is read right by
  1.14i-ac and by this engine, and `unar` aborts on it
  (`free(): invalid size`, signal 6).

**This engine departs from 1.14i-ac** only in refusing what that reader
would read on: a block of 0 codes, a literal/length or position symbol
that is not in its tree, and a code that runs past the input. A rebuild
of a position tree that is still one leaf, which no stream can reach
(a leaf is added once 64 bytes are out, long before 0x8000 positions),
is skipped.

Graded by `tests/harness/run_lzh.py` (TESTING.md, *LZH's old methods*):
`-lh2-` archives 1.14i-ac writes once patched to, including both trees'
rebuilds; `-lh3-` ones this project's encoder writes, symbol 285 and
the fixed code near and far among them, each read back by 1.14i-ac and
by this engine.
