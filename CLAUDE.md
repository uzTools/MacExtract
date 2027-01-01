# CLAUDE.md — standing instructions for **MacExtract**

An open-source universal unarchiver for Classic Mac OS: **`libmacextract`**, a
portable, dependency-free C99 engine for classic Macintosh archive and
encoding formats, with a Linux CLI (`macextract`); and **a Retro68 Toolbox
application** wrapping it — floor **System 3.0, 68000, 1 MB** (a Mac Plus),
also 512 KB (heaviest archives refused per entry), the same binary through
Mac OS 9, decoders shipped as `'OVLY'` images (FORMATS.md, *Overlays*). The
engine is the product; the Mac app is a thin shell.

## Where things stand

State lives in the status files, never here. **Do not re-plan or re-run
completed milestones.**

| file | holds | read it |
|---|---|---|
| `PROGRESS.md` | status, then one line per milestone | its opening paragraph for the status; grep the table for a milestone |
| `OPEN_ITEMS.md` | Part 1 out of scope, Part 2 still missing and what closes each | for "what's next", its headings (`grep '^##'`); then the item in hand |
| `BLOCKERS.md` | *Status* (tier results); *What is true* (load-bearing facts, upstream reports); then every **withdrawn claim** and its cost | *Status* before a sweep or a release; the rest when re-testing a claim or touching the shell's glue |
| `FORMATS.md` | format × status × peak RAM, every per-fixture table | for a number |
| `DECISIONS.md` | why anything is the way it is, with a Contents index | via the index, one entry |
| `TESTING.md` | how each suite works and what it cannot see | before changing a suite |
| `tools/vmac/README.md` | emulator harnesses and probes | before booting anything |
| `MANUAL_TESTS.md` | what needs hardware, software or an account this machine lacks | when something needs one |
| `RELEASING.md` | the release procedure | only when asked to release |

**Read what the task needs, and narrowly.** A session holds some 50k tokens
before it opens a file, and nothing here is read just for starting one.
`grep -n` for the place, then that range; one DECISIONS entry, not its
neighbours; no output over ~150 lines, long lines through `cut -c1-200`; a
suite's log by its verdict and its failures.

Read whole, those three are **~6.6k tokens** (PROGRESS 0.1k,
OPEN_ITEMS 4.9k, BLOCKERS' *Status* 1.6k); BLOCKERS'
withdrawn-claims archive is another **~44k**, reference only. ESTIMATES at 4 characters per token,
held by `check_docs.py` at 25 % drift: re-measure when you touch these files.

**Scope is OPEN_ITEMS.md's**; read both parts before working on a format.
Status files that disagree are a bug to fix, not a fact to choose from.
**Open the source for any claim you rely on, contradict or re-test**, and
re-test "this machine cannot get one" before filing it.

## The habit that produced everything valuable here

**Re-test the claims this repository already makes.** Nearly every gain came
from that, not from new features ("no oracle for this method" was a fact
about one tool; "no second implementation exists" while a fixture carried
one in its resource fork). `BLOCKERS.md` keeps every withdrawn claim with
its cost and names the fifty-two smells that keep finding the next one —
cheapest, a **cross-file contradiction**; another, a constant in the
peak-RAM matrix (a data-driven allocation that never varies is usually an
unquestioned ceiling).

- **Ask what evidence a tolerance rests on.** "Our own output" cannot fail.
- **The same fix does not always work twice.** Measure the second problem.

## Traps this environment sets

- **A passing test may test nothing.** Show it can fail first.
- **Kill and wait on a captured pid, never a pattern** (`pgrep -f`/`pkill -f`
  match the watching shell; `pkill -x minivmac` hits other sessions'
  emulators). Wait with `kill -0 <pid>`.
- **Sentinel inside the redirect**: `{ ./ci.sh; echo "CI exit $?"; } > ci.log 2>&1`.
- **Run `ci.sh` with no wrapper**: `stdbuf`'s `LD_PRELOAD` makes ASan refuse
  and a green tree reads `FAILED: unit tests (sanitizers)`.
- **Backgrounded processes lose network** and stall in `poll()`; network
  work runs in the foreground, in chunks within the timeout.
- **Never edit a shell script while it runs** (`sh` reads by offset).
- **Mac OS 9 pointer: stepped only**, ≤40 px, closed loop, never
  `usb-tablet` (`tools/vmac/os9mouse.py`); menus by Command keys. System 7's
  Translate submenu items cannot be selected; elsewhere a submenu is worth
  one attempt.
- An emulator run is minutes: do not poll it every few seconds, and **a
  timeout is not a measurement**.
- **Harness temp files go in `.tmp/` via `tools/guard.py`**, never `/tmp`;
  every emulator and Xvfb starts through `guard.spawn()`. No retry loops
  around a harness; no full disk-image copy per run (qcow2 overlay or
  `snapshot=on` for QEMU, a sparse copy for Mini vMac).

## Rules

- **Never invent format details.** Magic numbers, layouts and parameters come from a reference implementation or spec, with a `/* Source: ... */` comment. `reference/` is read-only; `tools/fetch_references.sh` repopulates it.
- **A root cause never reduced to a minimal repro is a hypothesis.** Label it so, and build the repro before acting on or reporting it.
- **Never file upstream bug reports**; the maintainer posts them (MANUAL_TESTS.md, *A bug report, written and not posted*).
- **Never weaken a test to make it pass.** A CRC mismatch is a per-entry error, not a skip.
- **A new harness says what it CANNOT see.** An aggregate check cannot fail on a property it never aggregates.
- **68000 discipline** (non-negotiable): byte-wise big-endian reads, zero unaligned dereferences; no recursion, call depth ≤ 4 KB, **measured** (FORMATS.md, *Stack*); 32-bit arithmetic in hot paths; no libc in the engine — I/O, allocation and progress via caller callbacks; no global mutable state; allocation failure is per-entry, never per-archive; progress at every input-buffer refill (`UNC_IOBUF`, 4 KB, handed out `UNC_PROGRESS_STEP`, 512 B, at a time; a stored fork's copy `UNC_COPY_BUF`, 8 KB) with clean abort.
- **Commit and push to `main` whenever appropriate — do not ask.** Small, focused commits; the maintainer reads the docs on GitHub. A release is the exception.
- **`./ci.sh` green before every commit**, except: docs only — `tools/check_docs.py`; `tools/fuzz/` and docs — that, `sh tools/fuzz/build.sh build/fuzz-ci` and `python3 tools/fuzz/make_seeds.py --check`; `companion/` and docs — that and `tools/check_helpers.py`; `tools/vmac/` and docs — that, `python3 tools/vmac/walkprobe.py --check` and the changed script run on its emulator, but not where anything outside `tools/vmac/` runs or imports the changed file (`grep` for it: `run.py`, `arcmac.py`, `hfscat.py`, `sitmeta.py`, `mkmfs.py`...); a file type added to or removed from a bundle with no code — the short gate in DECISIONS.md 2026-11-14, *the DiskDoubler working file that is an archive*. Code, comments and docs in English.
- **A newly supported format gets a double-click helper in the same commit** (a row of `companion/helpers.tsv`; the maintainer, 2026-12-30), unless it is a special case (no creator of its own, or one that already has a helper): say so in its DECISIONS entry.
- **A newly supported format restores everything of the file's that its archive keeps and a Macintosh can use** (the maintainer, 2027-01-01): both forks, type and creator, every Finder flag (custom icon, invisible, alias, label), icon position, lock, creation, modification and backup dates, comments; for folders, their dates, flags, window size, position and view, and the `Icon\r` file. Where the archive's own program keeps one outside the stream (a resource, a sidecar), that is read too. The reader always states an icon's position; the shell uses it only for what lands in a folder out of the archive, and a file that comes out alone goes where the Finder puts it. Each is graded against a file the program itself packed, and FORMATS.md's table says, field by field, restored, not stored, or why not.
- **`dist/` is a committed binary and goes stale silently.** Rebuild it with `tools/make_dist.sh` in the SAME commit as any change to `mac/`, `src/` or `companion/`, and re-read `dist/README.txt`.
- **Licences:** 0BSD for everything we wrote; LGPL-2.1-or-later only for code transcribed from XADMaster, libxad or macutils — the files in `tools/check_provenance.py`'s `CODE` (none since 2026-12-13; a new one brings back `LICENSE-LGPL-2.1` and is named in `LICENSE`). Rewritten transcribed code leaves `CODE` for 0BSD in the same commit; keep `NOTICE` accurate.
- **Never commit** fixture archives (only `fixtures/SOURCES.md` and manifests), the Mac ROM or System images.
- Work autonomously through a task list; non-obvious decisions go in `DECISIONS.md`; what cannot pass after genuine effort goes in `BLOCKERS.md`, and move on.

## Cutting a release

**Never tag one unasked**: a `v*` tag publishes a GitHub release under the
maintainer's name. The maintainer reads `README.md` and `dist/README.txt` as
they will ship and gives the go; a request to release is not that go. The
procedure is `RELEASING.md`.

## Writing things down

- **Status first**: every status file opens with the current state; history below.
- **One home per finding**, per the table above; cross-reference, do not repeat.
- **A finding is claim, evidence, consequence**, in three lines; a table row is claim, number, citation.
- **WHY belongs in DECISIONS.md only**; elsewhere cite the entry. Paraphrased re-narration is how these docs grow.
- **Correct figures in place**, noting it once; never add a section superseding an earlier one.
- **Withdrawn claims are collected, not interleaved**, each with what it COST.
- **Label every claim: measured, hypothesis, or withdrawn** (unlabelled reads as measured).
- **Closing an item means moving it**: the method to where that kind of thing lives, the item DELETED from where it was open.
- **No plans in status docs**; they go in the conversation or a commit message.
- **Never cite `FILE.md:NN`**; cite the section or row by name.

### `README.md` has its own rules

For **somebody with a `.sit` file and an old Macintosh**: in thirty seconds,
what this is, whether it runs on their machine, how long they will wait.
A screen or two, human; no budgets, tables, milestones, methodology, history
or withdrawn claims — link to the other files at the end. Real frames from
`tools/vmac/interactive.py` in `docs/screens/`, re-taken when the UI
changes, **each looked at before committing** (the harness clicks fixed
coordinates). **Run every command in it before it ships.** Round numbers
("16 minutes", not "966 s"). Keep the limitations, drop the hedging.
