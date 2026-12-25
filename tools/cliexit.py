"""cliexit.py — telling a refusal from a crash, for every suite that expects
the CLI to fail.

A suite that wants a damaged input refused and tests `returncode != 0`
passes a sanitizer abort (exit 99 under ci.sh's ASAN_OPTIONS, 1 without
them), a signal and a hang's kill just as well as the refusal it meant.
Here a refusal is exactly what cli/main.c returns for one — 1 for an
archive it refused, 2 for a usage error — with no sanitizer report on
stderr, and, where the caller names one, the message it expected. Anything
else is a failure of the suite, never an expected outcome.

    why = cliexit.refusal(r)                 # None: a clean refusal
    why = cliexit.refusal(r, "checksum")     # ... saying "checksum"
    why = cliexit.crash(r)                   # None: exit 0, 1 or 2, clean

`r` is a subprocess.CompletedProcess (bytes or text), or a (returncode,
stderr) pair. Each returns None when the run is what was asked for, and
otherwise one line saying what it was instead.

What it cannot see: a refusal for the WRONG reason where the caller gives
no message to expect, and a crash in a child that the CLI reports as a
clean exit (the CLI forks nothing).
"""
import re

# cli/main.c: `return 2` after usage(), 1 for every refused archive.
REFUSED = (1, 2)

# What ASan, UBSan and LSan print on the way out, whatever exit code the
# environment asked them for.
SANITIZER = re.compile(r"ERROR: (Address|Leak|Undefined)Sanitizer|"
                       r"runtime error: |Sanitizer:DEADLYSIGNAL|"
                       r"SUMMARY: (Address|Undefined|Leak)Sanitizer")


def _parts(r):
    if isinstance(r, tuple):
        rc, err = r
    else:
        rc, err = r.returncode, r.stderr
    if err is None:
        err = ""
    if isinstance(err, bytes):
        err = err.decode("utf-8", "replace")
    return rc, err


def crash(r):
    """None if the run ended as the CLI ends a run (0, 1 or 2, no
    sanitizer report); otherwise what it was."""
    rc, err = _parts(r)
    m = SANITIZER.search(err)
    if m:
        return "exit %d with a sanitizer report (%s)" % (rc, m.group(0).strip())
    if rc < 0:
        return "killed by signal %d" % -rc
    if rc not in (0,) + REFUSED:
        return "exit %d, which is no exit the CLI gives" % rc
    return None


def refusal(r, want=None):
    """None if the run is a clean refusal (exit 1 or 2, no sanitizer
    report) whose stderr matches `want` (a regular expression, searched
    case-insensitively) when one is given; otherwise what it was."""
    why = crash(r)
    if why:
        return why
    rc, err = _parts(r)
    if rc == 0:
        return "exit 0, not refused"
    if want is not None and not re.search(want, err, re.I):
        return "exit %d without %r in its message: %r" % (
            rc, want, err.strip()[:200])
    return None


def guard(r, who):
    """`r`, unless it was a crash: then the suite ends here, naming the
    command. For a wrapper every call of which runs the CLI, so that its
    callers' "nonzero" can only mean exit 1 or 2."""
    why = crash(r)
    if why:
        args = r.args if isinstance(r.args, (list, tuple)) else [r.args]
        raise SystemExit("%s: %s: %s" % (who, " ".join(map(str, args)), why))
    return r
