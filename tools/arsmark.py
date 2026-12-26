"""arsmark.py — the inputs of a run that entered Arsenic (tools/ars_mark.c)."""
import os
import tempfile


class Marks:
    """Sets $UNC_ARS_MARK for the processes run while it is open."""

    def __enter__(self):
        fd, self.path = tempfile.mkstemp(prefix="arsmark-")
        os.close(fd)
        os.environ["UNC_ARS_MARK"] = self.path
        return self

    def __exit__(self, *exc):
        del os.environ["UNC_ARS_MARK"]
        os.unlink(self.path)

    def args(self):
        """Every argument of every process that entered."""
        with open(self.path, errors="surrogateescape") as f:
            return {a for line in f for a in line.rstrip("\n").split("\x01")}


def write(path, names):
    with open(path, "w") as f:
        f.writelines(n + "\n" for n in sorted(names))


def read(path):
    with open(path) as f:
        names = set(f.read().split("\n")) - {""}
    if not names:
        raise SystemExit("arsmark: %s names nothing: the marked run entered "
                         "Arsenic nowhere, so the marker is broken" % path)
    return names
