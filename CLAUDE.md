# CLAUDE.md — standing instructions for **MacExtract**

*An open-source universal unarchiver for Classic Mac OS (System 6 → Mac OS 9).*

## Mission

1. **`libmacextract`** — a portable, dependency-free C99 extraction engine for classic Macintosh archive and encoding formats, plus a Linux CLI (`macextract`).
2. **A Retro68 Toolbox application** wrapping it. Floor: **System 3.0, 68000, 1 MB** (a 1986 Mac Plus); it also runs in 512 KB, refusing the heaviest archives per entry, and the same binary runs through Mac OS 9. Its decoders ship as `'OVLY'` images, released once the archive's format is known (FORMATS.md, *Overlays*).

The engine is the product. The Mac app is a thin shell.

## Where things stand

The state is not written here, so it cannot go stale here. **Do not
re-plan or re-run completed milestones.** The authoritative status is:

| file | holds | read it |
|---|---|---|
| `PROGRESS.md` | what each milestone delivered, one line each | at session start |
| `OPEN_ITEMS.md` | **what is out of scope** (part 1), then what is still missing and what would close each (part 2) | at session start |
| `BLOCKERS.md` | the tier results and what is load-bearing (its first two sections), then **every claim this project has withdrawn**, with what it cost | first two sections at session start; the archive when re-testing a claim |
| `FORMATS.md` | format × status × peak RAM, and every per-fixture table | for a number |
| `DECISIONS.md` | why anything is the way it is, oldest first, with a Contents index | via the index, for one entry |
| `TESTING.md` | how each suite works and what it cannot see | before changing a suite |
| `tools/vmac/README.md` | how to run the emulator harnesses and probes | before booting anything |
| `MANUAL_TESTS.md` | what only somebody outside this machine can do — hardware, a copy of the software, an account to post from | when something needs one of those |

That session-start reading is **~11.7k tokens** (PROGRESS 3.6k,
OPEN_ITEMS 6.0k, BLOCKERS' first two sections 2.1k); BLOCKERS'
withdrawn-claims archive is another **~43.2k**, reference only. ESTIMATES
(characters ÷ 3.93, 2026-12-12); `check_docs.py` fails only at 25 % drift,
so **re-measure them whenever you touch these files.**

**Scope is OPEN_ITEMS.md's**, Part 1 (out) and Part 2 (missing); read both
before starting work on a format. **"This machine cannot get one" is a claim to re-test before it is
filed.** Where status files disagree with each other, treat it as a bug to
fix, not a fact to choose from. **A claim you are about to rely on,
contradict or re-test is always worth opening the source for.**

## The habit that produced everything valuable here

**Re-test the claims this repository already makes.** Nearly every real gain
came from that rather than from new features: "there is no oracle for this
method" was a fact about one tool, with the second oracle already sitting in
`reference/`; "no second implementation exists" was written while a
self-extracting fixture carried one in its own resource fork.

`BLOCKERS.md` keeps every withdrawn claim with **what each one cost**, and
names the fifty-two smells that keep finding the next one. The cheapest is a
**cross-file contradiction**. Another is a constant in the peak-RAM matrix:
data-driven allocations vary with their input, so one that does not is
usually a declared ceiling nobody questioned.

- **Ask what evidence a tolerance rests on. If the answer is "our own output",
  it cannot fail.**
- **The same fix does not always work twice.** Measure the second problem
  rather than porting the first one's answer.

## Traps this environment sets

- **A test that passes may not be testing anything.** Establish that a test can
  fail before believing that it passed.
- **Kill and wait on a captured pid, never a pattern.** `pgrep -f`/`pkill -f`
  match the watching shell itself (and can kill the run before it starts);
  `pkill -x minivmac` can hit another session's emulator on this shared
  machine. Use `kill -0 <pid>` to wait.
- **Put a sentinel inside the redirect**: `{ ./ci.sh; echo "CI exit $?"; } >
  ci.log 2>&1`, or let a backgrounded command notify on exit.
- **Run `ci.sh` with no wrapper.** `stdbuf` sets `LD_PRELOAD` for every child,
  ASan refuses to start, and `ci.sh` reports a green tree as `FAILED: unit
  tests (sanitizers)`.
- **Backgrounded processes lose network access here** and stall in `poll()`
  with no error; run network work in the foreground, in chunks that fit the
  timeout.
- **Do not edit a shell script while it is running** — `sh` reads it by offset.
- **The Mac OS 9 pointer works only stepped**: ≤40 px at a time, closed loop,
  never through `usb-tablet` (`tools/vmac/os9mouse.py`); drive menus with
  Command keys. On System 7's Translate menu, submenu items cannot be
  selected (`tools/vmac/README.md`), but **a submenu is worth one attempt**
  elsewhere — a System 6 one worked.
- An emulator run is minutes; do not poll it every few seconds, and **do not
  read a timeout as a measurement of anything**.
- **Harness temp files go in `.tmp/` via `tools/guard.py`, never `/tmp`**;
  every emulator and Xvfb starts through `guard.spawn()`. Never wrap a
  harness in a retry loop, and never copy a full disk image per run (a qcow2
  overlay or `snapshot=on` for QEMU; a sparse copy for Mini vMac).

## Rules

- **Never invent format details.** Magic numbers, header layouts and algorithm parameters come from a reference implementation or spec, with a `/* Source: ... */` comment. Never guess from memory. `reference/` is read-only and never modified; `tools/fetch_references.sh` repopulates it.
- **A root cause that has never been reduced to a minimal reproduction is a hypothesis, not a finding.** Label it as such, and build the repro before acting on it or reporting it upstream (BLOCKERS.md, the withdrawn `HOpen` attribution).
- **Never file the upstream bug reports.** The maintainer posts them from his own account (MANUAL_TESTS.md, *A bug report, written and not posted*). Improve a repro if you have reason to — do not submit one.
- **Never weaken a test to make it pass.** CRC mismatches are per-entry errors, not skips.
- **When adding a harness, write down what it CANNOT see.** An aggregate check cannot fail on a property it never aggregates — a wrong gzip/.Z fallback NAME survived for weeks under the file-count-and-CRC grid.
- **68000 discipline** (non-negotiable): byte-wise big-endian reads only, zero unaligned dereferences; no recursion, call depth ≤ 4 KB — **measure it, do not assume it** (it was exceeded by 66 % for months; FORMATS.md, *Stack*, has the method); 32-bit arithmetic in hot paths; no libc in the engine — all I/O, allocation and progress via caller callbacks; no global mutable state; allocation failure is a per-entry error, never per-archive; progress callback every 1 KB of input (`UNC_PROGRESS_STEP`; a stored fork's copy every `UNC_COPY_BUF`, 8 KB) with clean abort.
- **Commit and push whenever it is appropriate — do not ask.** Small, focused commits, pushed to `main` as they are made: the maintainer reads the docs on GitHub, and a wrong commit is revertible. **A release is the exception** — see *Cutting a release*.
- **`./ci.sh` green before every commit**, except: docs only — `tools/check_docs.py`; `companion/` and docs only — that and `tools/check_helpers.py`; a file type added to or removed from a bundle with no code — the short gate in DECISIONS.md 2026-11-14, *the DiskDoubler working file that is an archive*. Code, comments and docs in English.
- **`dist/` is a committed binary, the only download, and goes stale silently.** Rebuild it with `tools/make_dist.sh` in the SAME commit as any change to `mac/`, `src/` or the helpers it carries (`companion/`), and re-read `dist/README.txt`.
- **0BSD for everything we wrote, facts read elsewhere included; LGPL-2.1-or-later only for code transcribed from XADMaster, libxad or macutils** — the files in `tools/check_provenance.py`'s `CODE`, which enforces their SPDX lines. **None since 2026-12-13**, and `LICENSE-LGPL-2.1` was removed with the last: a newly transcribed file brings it back and is named in `LICENSE`. A file whose transcribed code is rewritten leaves `CODE` and goes to `0BSD` in the same commit; keep `NOTICE` accurate.
- Fixture archives are copyrighted and never committed — only `fixtures/SOURCES.md` and the manifests. Same rule for the Mac ROM and System image under `tools/vmac/`.
- Work autonomously through a task list; log non-obvious decisions in `DECISIONS.md`; if something cannot be made to pass after genuine effort, write it up in `BLOCKERS.md` and move on rather than stalling.

## Cutting a release

**Never tag one unasked** — pushing a `v*` tag publishes a GitHub release
under the maintainer's name, the application attached
(`.github/workflows/release.yml`, the runner's own token; a deploy-key
push may add workflow files — do not re-derive either).

```sh
# bump UNC_VERSION in include/macextract.h FIRST
sh tools/make_dist.sh                    # rebuild dist/ from current source
# commit dist/ + docs, ./ci.sh green, push main FIRST
git tag -a v0.12 -m "..."                # annotated; the message is the tag's
git push origin v0.12
```

- **`UNC_VERSION` is the source of truth**; `check_docs.py` and
  `check_helpers.py` fail on anything that missed the bump.
- **Push `main` before tagging** (Actions reads the workflow from the pushed
  ref), with `dist/` current: the workflow publishes what is committed.
- **The release notes are `dist/README.txt`, verbatim**, this version's
  changes only; the previous notes move to the top of `CHANGES.md`. The
  floppies' "Read Me" is `docs/floppy-read-me.txt`.
- **`PROGRESS.md` names the release** in its opening line ("released in
  vX.Y.Z (date)"): update it, and any milestone row since the last tag, in
  the commit that bumps `UNC_VERSION`.
- **The maintainer reads `README.md` and `dist/README.txt` before every
  release.** Hand him both as they will ship and wait for his go; a request
  to release is not that go.
- **Report a release published only once the API lists its assets**:
  `git ls-remote --tags origin`, then
  `curl -sS https://api.github.com/repos/uzTools/MacExtract/releases/tags/vX.Y.Z`
  (about a minute after the push).
- **If it does not show the new version, re-push the same tag**:
  `git push origin :refs/tags/vX.Y.Z && git push origin vX.Y.Z` (DECISIONS.md
  2026-08-26, *the tag that did not fire*).

## Writing things down

- **Status first.** Every status file opens with the current state, readable in a minute; history goes below.
- **One home per finding**, per the table above; cross-reference, do not repeat.
- **A finding is claim, evidence, consequence**, in three lines. A table row is the claim, the number and the citation.
- **If you are writing a paragraph that explains WHY in any file other than DECISIONS.md, stop.** Cite the entry. Re-narration by paraphrase is how these docs grow; no duplicate scan catches it.
- **Correct figures in place**, noting the correction once. Never add a section that supersedes an earlier one.
- **Withdrawn claims are collected, not interleaved**, each with what it COST.
- **Label every claim: measured, hypothesis, or withdrawn.** An unlabelled claim is read as measured.
- **Closing an item means moving it, not annotating it.** The method goes where that kind of thing lives; the item is DELETED from the file that tracked it as open.
- **No plans in status docs.** Plans belong in the conversation or a commit message.
- **Never cite `FILE.md:NN`.** Cite the section or table row by name.

### `README.md` is the exception, and has its own rules

It is for **somebody with a `.sit` file and an old Macintosh**: in thirty
seconds, what this is, whether it runs on their machine, and how long they
will wait.

- **Concise, and human.** A screen or two. No budgets, tables, milestones, methodology, history or withdrawn claims; link to the other files at the end.
- **Show the application.** Real frames from `tools/vmac/interactive.py` in `docs/screens/`, re-taken when the UI changes; **look at each one before committing it** — the harness clicks fixed coordinates and will photograph the wrong window.
- **Every command in it must be run before it ships.**
- **Round the numbers.** "16 minutes", not "966 s".
- **Keep the honesty, drop the hedging.** a limitation stays; the hypotheses behind an unexplained 40 seconds do not.
