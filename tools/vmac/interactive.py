#!/usr/bin/env python3
"""interactive.py — drive the INTERACTIVE Mac application under Mini vMac.

`run.py` replays fixtures through the `-DUNC_MAC_AUTOTEST` build, which has no
user interface at all: no SFGetFile, no progress dialog, no alerts. That build
proves the engine and the sink. It says nothing about the application a person
actually uses, and the whole of that surface went unverified when the sink was
rewritten to stream its writes.

This drives the real application the way a person would — clicking Open in
SFGetFile, watching the progress dialog, pressing Cmd-. — and captures a
screenshot at each step. **The screenshots are most of the result**: there is
no bit grid to decode here, so a human (or a model that can see) looks at them
and decides. Every phase but `--e2e` does end on ONE thing that can fail by
itself, read off the volume the Mac wrote to, because a screenshot of the wrong
dialog looks exactly like a screenshot of the right one — this phase once
reported an extraction "settled after ~134s" having spent all of it in a
"Replace existing" alert. (`--e2e` has no such line: what it is for is a
photograph, an extracted application drawing its own splash screen.) The checks
that still need a real machine are in MANUAL_TESTS.md.

    tools/vmac/interactive.py fixtures/derived-EmpireBuilderDemo.sit -o vmac-shots

**Run one phase at a time.** The waits between clicks are seconds, and a Mac
sharing its core with a second emulator drops below 1x and desynchronises the
whole choreography without anything failing.

Five phases, because they need different machines: the default, `--e2e`,
`--wd`, `--dest` and `--segments`. `--help` describes the last three, and
`--drop`, which photographs what the FINDER does with an archive dragged onto
the application's icon.

The default one installs the application as the boot shell (as every other
harness here does) and concentrates on cancelling:

    1-launched.png    application is up, SFGetFile listing the archive
    1b-destination.png where should the files go? (SFPutFile, opened in the
                      archive's own folder, so Return means "beside it")
    2-extracting.png  progress dialog, part way through
    3-cancelled.png   the alert after the Cancel button
    4-back.png        back at SFGetFile, ready for another file
    6-cmd-period.png  the same cancel reached by Cmd-. instead
    5-complete.png    a second run allowed to finish: back at Standard File, as
                      a run with nothing to report says nothing since v0.45.0

`--e2e` keeps the FINDER instead, and follows the user's whole story — which
needs a Finder at both ends, to launch the application and then to launch what
the application extracted:

    e2e-1-desktop.png               booted to the Finder
    e2e-2-volume.png                boot volume open, showing the application
    e2e-3-sfgetfile.png             launched by double-click
    e2e-4-other-volume.png          Drive switched to the second volume
    e2e-5-back-to-boot.png          Drive switched back
    e2e-5b-destination.png          the destination dialog
    e2e-6-complete.png              "Extraction complete."
    e2e-7-back-in-finder.png        quit; the extracted files are in the window
    e2e-8-extracted-app-running.png the extracted APPL, double-clicked

Mini vMac maps the host Alt key to the Mac Command key; see command_key() for
why the chord is sent as an explicit hold rather than an xdotool chord.
"""
import argparse, glob, os, re, shutil, signal, subprocess, sys, tempfile, time
import unicodedata

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import run as R                                              # noqa: E402
from mkboot import LISTING_DATE                              # noqa: E402
import checkdisk as CD                                       # noqa: E402
sys.path.insert(0, os.path.join(os.path.dirname(HERE)))
import vmac_check as VC                                      # noqa: E402
import guard                                                 # noqa: E402
from mkboot import FINDER_OWN                                # noqa: E402

# `hdir`'s name column on a BYTES listing — a text listing cannot carry the
# carriage return inside `Icon\r`.
LISTING_DATE_B = re.compile(LISTING_DATE.pattern.encode("ascii"))


def build_interactive_app(defines=()):
    """Build the normal (non-autotest) application, returning its MacBinary.

    `defines` are probe switches (`-D UNC_AT_RESERVE`), each turned into a -D
    by mac/CMakeLists.txt. The environment is otherwise stripped of UNC_MAC_*
    and UNC_AT_* so that a stray export cannot silently change what is being
    driven; each combination gets its own build directory, because CMake reads
    these at CONFIGURE time and reusing one would keep the first for ever."""
    R.check_defines(defines)
    tag = "-".join(["interactive"] + sorted(d.lower() for d in defines))
    bdir = os.path.join(R.REPO, "build", "mac-" + tag)
    toolchain = os.environ.get("RETRO68", "/opt/Retro68-build/toolchain")
    cmakefile = os.path.join(toolchain, "m68k-apple-macos", "cmake",
                             "retro68.toolchain.cmake")
    if not os.path.exists(cmakefile):
        raise SystemExit(f"interactive: no Retro68 toolchain at {toolchain}")
    env = {k: v for k, v in os.environ.items()
           if not k.startswith(("UNC_MAC_", "UNC_AT_"))}   # plain build
    for d in defines:
        env[d] = "1"
    subprocess.run(["cmake", "-B", bdir, "-S", os.path.join(R.REPO, "mac"),
                    f"-DCMAKE_TOOLCHAIN_FILE={cmakefile}",
                    "-DCMAKE_BUILD_TYPE=Release"],
                   check=True, capture_output=True, env=env)
    subprocess.run(["cmake", "--build", bdir, "--", "-j", str(os.cpu_count())],
                   check=True, capture_output=True, env=env)
    return os.path.join(bdir, "MacExtract.bin")


class Mac:
    """A booted Mini vMac with keyboard and mouse."""

    # Hard seconds for one boot, emulator and X server alike (tools/guard.py).
    # main() sets it from --boot-timeout and --complete-timeout. The default
    # is for every other harness that boots a Mac through this class, whose
    # longest sessions are a few settles of up to 900 s each: an hour.
    limit = 3600

    def __init__(self, bootimg, emudir, workdir, extra=(), rom=None):
        # The colour emulators are a Mac II's and refuse the Plus's ROM.
        rom = rom or ("MacII.ROM" if "II" in emudir else "vMac.ROM")
        emu = os.path.join(R.VMAC_HOME, emudir, "minivmac")
        rom = os.path.join(R.VMAC_HOME, rom)
        if not os.path.exists(emu):
            raise SystemExit(f"interactive: no emulator at {emu} — run setup.sh")
        boot = os.path.join(workdir, "boot.hfv")
        # Mini vMac cannot open qcow2, so the private copy is a sparse one,
        # in the run's work directory, which main() deletes.
        R.sh("cp", "--sparse=always", bootimg, boot)
        self.proc = None
        self.dpy = R.Display(limit=self.limit + 30)
        try:
            self.proc = guard.spawn([emu, "-r", rom, boot, *extra],
                                    limit=self.limit,
                                    env=dict(os.environ, DISPLAY=self.dpy.name),
                                    stdout=subprocess.DEVNULL,
                                    stderr=subprocess.DEVNULL)
        except BaseException:
            self.dpy.close()
            raise
        self.env = dict(os.environ, DISPLAY=self.dpy.name)
        self._origin = None

    def _xdo(self, *args):
        subprocess.run(["xdotool", *args], env=self.env, capture_output=True)

    def origin(self, cached=True):
        """Top-left of the Mac screen within the X root, so Mac coordinates can
        be clicked directly. With no window manager the emulator lands wherever
        it likes, and hard-coding an offset silently clicks the desktop.

        **Re-query it when a run depends on the answer.** The window is
        512x342 at (144, 129) once the emulator has placed it, and 0 before
        that; a cached (0, 0) puts every later Mac coordinate 144 px left
        and 129 px up, which lands on something plausible rather than on
        nothing. Measured 2026-08-25: a menu click asking for x=425 opened
        the menu whose icon is at x=283, and the run photographed the wrong
        menu while reporting a successful pick."""
        if self._origin is None or not cached:
            win = self.dpy.window()
            if not win:
                raise SystemExit("interactive: emulator window never appeared")
            out = subprocess.run(["xdotool", "getwindowgeometry", "--shell", win],
                                 env=self.env, capture_output=True,
                                 text=True).stdout
            g = dict(l.split("=", 1) for l in out.strip().splitlines())
            self._origin = (int(g["X"]), int(g["Y"]))
            # There is no window manager on this display, so nothing ever
            # assigns keyboard focus and key events go to the root window
            # instead of the emulator. Mouse events are delivered by position
            # and work regardless, which makes the failure look like "the Mac
            # ignores this particular key" rather than "it receives no keys".
            self._xdo("windowfocus", "--sync", win)
        return self._origin

    def click(self, x, y, double=False):
        """Click at Mac-screen coordinates."""
        ox, oy = self.origin()
        self._xdo("mousemove", str(ox + x), str(oy + y))
        time.sleep(0.4)
        self._xdo("click", "--repeat", "2" if double else "1",
                  "--delay", "80", "1")
        time.sleep(0.4)

    def drag(self, x0, y0, x1, y1, steps=12):
        """Drag from one Mac-screen point to another, with the button held.

        Stepped rather than one jump: the emulated Mac samples its mouse once
        a tick, so a press and a release at two different places with nothing
        in between is read as a click at the second one — which for a Finder
        icon is "selected", not "dragged", and the two are told apart only by
        a screenshot nobody would question. The same ±63 px ADB limit that
        bites the Mac OS 9 harness does not apply here (Mini vMac sets the
        position directly), but the tick sampling does."""
        ox, oy = self.origin()
        self._xdo("mousemove", str(ox + x0), str(oy + y0))
        time.sleep(0.5)
        self._xdo("mousedown", "1")
        time.sleep(0.5)
        for i in range(1, steps + 1):
            self._xdo("mousemove", str(ox + x0 + (x1 - x0) * i // steps),
                      str(oy + y0 + (y1 - y0) * i // steps))
            time.sleep(0.12)
        time.sleep(0.5)
        self._xdo("mouseup", "1")
        time.sleep(1.0)

    def key(self, keys):
        self._xdo("key", "--delay", "60", keys)
        time.sleep(0.4)

    def command_key(self, ch):
        """Hold the Mac's Command key and tap <ch>.

        Sent as explicit keydown/keyup with a hold in between rather than as
        an `xdotool key alt+x` chord: the chord form presses and releases
        inside a couple of milliseconds, and the emulated Mac — which only
        scans its keyboard once a tick — can sample the modifier and the key
        in different scans and see a bare keypress. A plain Return goes
        through the chord form fine, which is exactly why this was worth
        pinning down: the failure looked like "Cmd-. does not work" rather
        than "the chord was never delivered".

        Mini vMac maps host Alt to Mac Command (XK_Alt_L -> MKC_formac_Command
        in its X11 glue)."""
        self._xdo("keydown", "alt")
        time.sleep(0.3)
        self._xdo("key", ch)
        time.sleep(0.3)
        self._xdo("keyup", "alt")
        time.sleep(0.5)

    def accent(self, ch):
        """Type a character as a US keyboard does: Option and a dead key, then
        the letter; the euro sign is Option-Shift-2 (a general currency sign
        before Mac OS 8.5, the same byte)."""
        dead = {"\u00e9": ("e", "e"), "\u00f6": ("u", "o"), "\u00f1": ("n", "n"),
                "\u20ac": ("2", None)}
        if ch not in dead:
            self.key({" ": "space"}.get(ch, ch))
            return
        with_option, then = dead[ch]
        held = ["super"] + ([] if then else ["shift"])
        for k in held:
            self._xdo("keydown", k)
            time.sleep(0.3)
        self._xdo("key", "--delay", "60", with_option)
        time.sleep(0.3)
        for k in reversed(held):
            self._xdo("keyup", k)
            time.sleep(0.3)
        if then:
            self.key(then)

    def park(self):
        """Move the pointer off the Mac screen entirely, so the arrow cursor
        does not sit on top of whatever is being photographed."""
        self._xdo("mousemove", "790", "590")
        time.sleep(0.3)

    def shot(self, path, scale=None):
        self.park()
        for _ in range(40):
            if self.dpy.screenshot(path):
                if scale:
                    subprocess.run(["convert", path, "-scale", scale, path],
                                   check=True, capture_output=True)
                return
            time.sleep(0.5)
        raise SystemExit("interactive: could not screenshot the emulator")

    def close(self):
        # SIGKILL first, as before guard.py: what Mini vMac has not flushed
        # by now is lost, and phases wait FLUSH_WAIT for that reason. Then
        # guard.reap() collects the group, timeout(1) included.
        if self.proc is not None and self.proc.poll() is None:
            try:
                os.killpg(self.proc.pid, signal.SIGKILL)
            except (ProcessLookupError, PermissionError):
                pass
        guard.reap(self.proc)
        self.dpy.close()

    def settle(self, path, interval=10.0, timeout=900.0, stable=2, quiet=None):
        """Screenshot until the screen stops changing; return seconds waited.

        Used instead of a fixed sleep both for "has it finished booting" and
        for "has the extraction finished". At 1x the answer is minutes and
        varies with the archive, so a fixed wait is either wrong or wasteful.
        While work is in progress the progress dialog repaints its percentage,
        so consecutive shots differ; when the alert goes up the screen is
        static. Returns the elapsed time, which is a real Mac Plus figure.

        **"Static" is only ever "unchanged since the last poll", and that is
        not the same question.** The progress dialog repaints when the engine
        calls back, which is every 1–8 KB of INPUT — so on a slow decode the
        gap between repaints is tens of seconds, two polls land inside one
        gap, and a running extraction reads as a finished one. Pass `quiet`
        (SECONDS the screen must be unchanged) for any settle that means "has
        the extraction finished": it must exceed the worst repaint gap, not
        the poll interval. `stable` alone is fine for "has it booted", where
        what precedes the static screen is continuous repainting.

        Found on 2026-08-09: --dest reported the output on the wrong volume
        because this returned at 33%, and the phase then read a half-written
        disk. Nothing about that failure named the harness.
        """
        need = stable - 1 if quiet is None else max(1, round(quiet / interval))
        started = time.time()
        prev, same = None, 0
        while time.time() - started < timeout:
            time.sleep(interval)
            self.shot(path)
            cur = open(path, "rb").read()
            same = same + 1 if cur == prev else 0
            prev = cur
            if same >= need:
                return time.time() - started
        return None


# Buttons are pressed with Return, not with the mouse.
#
# The first version of this clicked SFGetFile's Open button at a measured
# coordinate and hit *Drive* instead, one row up — which switched to an empty
# volume and made every screenshot after the first meaningless while still
# "succeeding". Return activates the default button (Open in Standard File, OK
# in a note alert) and cannot be off by a row.
#
# The file list is a different matter: it has no keyboard default, so the row
# is clicked. Standard File pre-selects the first item and mkboot strips the
# volume to one archive, so the first row IS the archive.
SF_FIRST_ROW = (150, 137)
SF_ROW_HEIGHT = 16      # one Standard File row, at the system font size

# ...and the row is not in the same place on both systems. System 7 replaces
# the Standard File dialog with its own — a directory pop-up menu above the
# list, a Desktop button beside it — and its first row sits ten points higher.
# A System 6 coordinate lands on the SECOND item there, which is how a System 7
# run came to report UNC_ERR_FORMAT about a file that is not an archive
# (DECISIONS.md 2026-08-24, the low-memory message). Measured off this
# harness's own frames, one per system.
SF_ROWS = {"System6.hfv": (150, 137), "Sys7.img": (150, 127),
           # System 3.0 puts it where System 6 does: the application places
           # this dialog itself, at SFGetFile's `where`. What differs is the
           # LISTING — 3.0 shows the invisible `DeskTop` file, so the second
           # row is not what it is on 6. The first row is still the archive.
           "Sys30.img": (150, 137)}

# System 7's Desktop button, which System 6's dialog does not have. Measured
# off the same frame.
SF7_DESKTOP = (374, 160)


def calibrate(system):
    """Point the Standard File coordinates at the system about to be booted.

    Rebinds rather than threading `system` through twenty call sites: one run
    boots one system, and a phase that silently used the other system's
    geometry is exactly the failure this exists to stop.
    """
    global SF_FIRST_ROW, SF_SUBFOLDER_ROW, SF_SECOND_ROW
    global FINDER_VOLUME_ICON, FINDER_APP_ICON, FINDER_EXTRACTED_APPL
    row = SF_ROWS.get(system)
    if row is None:
        raise SystemExit(f"interactive: no Standard File geometry for {system} "
                         f"— boot it once, look at the first frame, and add "
                         f"its first row to SF_ROWS")
    SF_FIRST_ROW = SF_SUBFOLDER_ROW = row
    SF_SECOND_ROW = (row[0], row[1] + SF_ROW_HEIGHT)
    # The Finder coordinates only matter to --e2e, which is the only phase
    # that keeps the Finder; leave them alone rather than failing a phase
    # that never clicks one. phase_e2e refuses on its own if they are absent.
    icons = FINDER_ICONS.get(system)
    if icons:
        FINDER_VOLUME_ICON = icons["volume"]
        FINDER_APP_ICON = icons["app"]
        # `extracted` is --e2e's alone; --drop never clicks it, and a system
        # whose geometry was measured for one phase should not fail the other.
        FINDER_EXTRACTED_APPL = icons.get("extracted", FINDER_EXTRACTED_APPL)


def sf_to_volume_root(mac, system):
    """Bring Standard File to the BOOT VOLUME's root, wherever it opened.

    System 6 opens there already. System 7's Process Manager gives every
    application a default directory — its own — so under the boot-shell
    arrangement the dialog opens inside the System Folder, listing `Finder`,
    `System` and the application. Desktop, then the volume, is a two-click
    route to the root that needs no menu tracking.

    The volume is taken to be the first row of the desktop listing, which
    holds only mounted volumes: true with one volume mounted, and the phases
    that mount a second one navigate with Drive instead.
    """
    if system == "System6.hfv":
        return
    mac.click(*SF7_DESKTOP)
    time.sleep(2.0)
    mac.click(*SF_FIRST_ROW, double=True)
    time.sleep(3.0)

# How long the screen must hold still before an extraction is called
# finished, in seconds. Not a poll interval: see Mac.settle, where the
# reason it has to be this long is that the progress dialog repaints once
# per engine callback and those are 1–8 KB of input apart. Every settle
# that waits for an extraction passes this; the ones that wait for a boot
# do not need it.
EXTRACT_QUIET = 120.0

# The same question after a Cancel, where the wait is shorter because
# something is expected to happen rather than to stop happening.
CANCEL_QUIET = 15.0


def wait_for_alert(mac, scratch, timeout=240.0):
    """Wait for the screen to stop moving after a Cancel or a Cmd-period.

    Not a fixed sleep. The cancel is noticed in the engine's progress
    callback, which fires every 1–8 KB of INPUT, so how long the alert
    takes to come up is a property of the archive and the machine. Three
    seconds was enough until 2026-08-09 and then was not — and nothing
    failed when it stopped being enough: the phase photographed the
    progress dialog as "3-cancelled", the alert as "4-back", and every
    frame after that was one step behind the name it was saved under.
    """
    return mac.settle(scratch, interval=2.0, quiet=CANCEL_QUIET,
                      timeout=timeout)

# The progress dialog's Cancel button, measured off 2-extracting.png. Cancel
# by button and Cancel by Cmd-. are separate checklist items reaching the same
# code by different routes (Dialog Manager hit-testing vs. the keyDown check
# in ProgressPump), so both are exercised.
#
# THIS MOVES WHENEVER THE DIALOG DOES, and nothing here will say so: a click on
# the wrong spot lands on inert dialog background, the extraction runs happily
# to completion, and the run still produces a 3-cancelled.png — of the progress
# dialog, not the alert. It was (342, 138) until 2026-08-07, when the DLOG grew
# from 80 to 110 points tall to make room for the progress bar and the button
# moved down with it. Derive it from the resources rather than guessing:
# DLOG 128 is at (top 80, left 80) and the Cancel item's DITL rect is
# {78, 220, 98, 300}, so the centre is (80+260, 80+88).
# Since v0.45.0 the window is DLOG 146 at (top 80, left 80), the Finder's
# Copy layout, and Cancel's DITL rect is {51, 211, 71, 270}: the centre is
# (80+240, 80+61) (mac/macextract_colorbar.r).
PROGRESS_CANCEL = (320, 141)

# Standard File's Drive button, one row above Open — the row that a mis-aimed
# click once landed on by accident (see above). With two volumes mounted it
# cycles between them, which is the volume-navigation checklist item.
# Measured off e2e-3-sfgetfile.png; the dialog is placed by the application at
# SFGetFile's `where` (82, 90), so this moves if that does.
SF_DRIVE = (377, 192)

# The part dialog's Drive (v0.45.0): its items 1-10 are Apple's own Open
# dialog, placed where SFGetFile's are, so the button is SFGetFile's.
PART_DRIVE = SF_DRIVE
# Its Cancel, measured off named-split-3-complete.png (System 6.0.8), where
# it answers "No part 4? Click Cancel." — the end of an open-ended split.
PART_CANCEL = (385, 261)

# The Finder, in --e2e mode. Coordinates measured off the numbered screenshots
# that mode writes; they are stable because the boot image is rebuilt
# identically each run, and re-measuring them from the shots is the fix if the
# volume's contents ever change.
# One row per system, for the same reason WD_ICONS is a table: each system
# remembers its own window placement and each leaves a different number of
# items in the volume, so a constant is silently wrong on the other one.
# `volume` is the boot disk on the desktop, `app` is MacExtract in the open
# volume window, `extracted` is the application the run itself extracts.
#
# System 6 opens a window of FOUR items — System Folder, archive.sit, an empty
# folder mkboot.py cannot delete, the application — and `extracted` is the
# sixth and last once the two entries of derived-ScrollbarPattern.sit are
# there. System 3.0 has no leftover folder, so the same window holds THREE and
# every icon after the first sits one place to the left. Measured off each
# system's own e2e-2-volume.png and e2e-7-back-in-finder.png; a different
# fixture moves `extracted`.
FINDER_ICONS = {
    "System6.hfv": {"volume": (480, 40), "app": (240, 110),
                    "archive": (111, 103), "extracted": (367, 104)},
    "Sys30.img":   {"volume": (472, 45), "app": (237, 97),
                    "archive": (175, 92), "extracted": (170, 168)},
    # System 7.0.1 opens its volume window near the BOTTOM of the screen,
    # so these are nothing like the other two and the control drag has to
    # move up rather than down (see phase_drop).
    "Sys7.img":    {"volume": (480, 40), "app": (221, 310),
                    "archive": (157, 310)},
}

FINDER_VOLUME_ICON = FINDER_ICONS["System6.hfv"]["volume"]
FINDER_APP_ICON = FINDER_ICONS["System6.hfv"]["app"]
FINDER_EXTRACTED_APPL = FINDER_ICONS["System6.hfv"]["extracted"]


# The working-directory phase's own coordinates. SF_SUBFOLDER_ROW is the row
# the folder occupies in SFGetFile's list; FINDER_FOLDER_ICON is that folder on
# the Finder desktop afterwards. Both measured off this phase's screenshots.
# calibrate() re-points this at the booted system's own first row.
SF_SUBFOLDER_ROW = (150, 137)

# Finder icon positions differ between the two system images, because each
# remembers its own window placement: System 6.0.8 opens the volume window at
# the top left, System 7.0.1 near the bottom of the screen. Measured off
# wd-2-volume.png for each. They are a table rather than constants because
# this is a look-and-adjust loop by nature — the first System 7 attempt
# clicked bare desktop with System 6 coordinates and launched nothing.
#
# `folder` was 66 until 2026-08-09 and opened the SYSTEM FOLDER: four icons at
# the Finder's default spacing overlap their neighbours' labels on a 512-point
# screen, so being one icon out looks like a normal window. wd-7 is only
# illustration now — the phase decides on the volume's own directory — but
# re-measure it off wd-2-volume.png whenever the volume's contents change.
WD_ICONS = {
    "System6.hfv": {"app": (240, 110), "folder": (106, 106)},
    "Sys7.img":    {"app": (222, 313), "folder": (157, 313)},
}

# The folder --wd puts the archive in, so that the archive's folder and the
# volume root are different directories. Named once: the harness builds the
# volume with it and then looks for the output inside it.
ARCHIVE_FOLDER = "Archives"


def accept_destination(mac, pause=3.0):
    """Press Return on the destination dialog.

    Since 2026-08-09 the application asks where the files should go, with
    SFPutFile. Standard File keeps ONE current folder across SFGetFile and
    SFPutFile, so the dialog opens in the folder the archive was chosen
    from and Return means "beside the archive" — the behaviour every phase
    here was written against. A phase that needs output SOMEWHERE ELSE
    navigates before calling this.
    """
    time.sleep(pause)
    mac.key("Return")
    time.sleep(1.5)


# The destination dialog's Drive button. Its layout is NOT SFGetFile's (the
# buttons sit lower), so it is not SF_DRIVE. From 2026-08-09 the
# application opened it 30 points down and right of the open dialog; since
# 2026-12-12 at the open dialog's own `where` (`mac/macextract_mac.c`,
# gDestWhere), and every coordinate here moved 30 up and left with it.
# Since v0.45.0 the destination dialog is the application's own (DLOG 140
# and 141, mac/macextract_destdlg.r), laid out as System 7.0.1's Save dialog
# on every System: Drive, which System 7 relabels Desktop, measured off the
# PoC's frames on 3.0, 6.0.8 and 7.0.1 alike.
SF_EJECT = (378, 166)     # Eject in the Open dialog (dest-5)
SFPUT_DRIVE = (374, 160)
# Extract, which reads Read while Option is down (read-2-read.png, 6.0.8 and
# 7.0.1 alike).
SFPUT_EXTRACT = (374, 261)


# System 7's SFPutFile, as this application places it: the Desktop button
# and the list's second row. Measured off --diskeject's eject-2 frame.
SFPUT7_DESKTOP = (374, 160)
SFPUT7_SECOND_ROW = (170, 143)

def volume_names(img, dirs=False):
    """Every file on an HFS image, as checkdisk.py's component tuples.

    With `dirs`, the folders as well — see `checkdisk.walk`.

    Not `hls -1` split on whitespace: a Mac filename contains spaces
    ("Demo Manual V1.6" is three fields, one name), may begin with a dot,
    and may sit in a folder. checkdisk.walk already handles all three,
    including the '/'-in-a-name case, so it is used rather than restated.
    """
    home = tempfile.mkdtemp(prefix="hfs-")
    env = dict(os.environ, HOME=home)
    try:
        if CD.hfs(env, "hmount", img).returncode != 0:
            raise SystemExit(f"interactive: {img} will not mount")
        names = set(CD.walk(env, dirs=dirs))
        CD.hfs(env, "humount")
        return names
    finally:
        shutil.rmtree(home, ignore_errors=True)


def set_parts(args):
    """`--read-parts DIR` with --dest: every file of DIR, a set's parts."""
    if not args.read_parts:
        return None
    return [os.path.join(args.read_parts, n)
            for n in sorted(os.listdir(args.read_parts))]


def stage_as_seen(fixture, parts, into):
    """Copy the archive as the Mac saw it into `into`; return the opened
    file's path. One file: `archive.sit`. A set (`parts`): every part under
    its own name beside the others, so the CLI joins them as the app does,
    and the opened one is `fixture`'s own name. What this CANNOT see: a
    set's parts are all present and untouched, so a missing-part prompt
    (disk swap) is not exercised."""
    os.makedirs(into, exist_ok=True)
    if not parts:
        dst = os.path.join(into, "archive.sit")
        shutil.copyfile(fixture, dst)
        return dst
    for f in parts:
        shutil.copyfile(f, os.path.join(into, os.path.basename(f)))
    return os.path.join(into, os.path.basename(fixture))


def expected_names(fixture, workdir, parts=None):
    """The names the Mac should have written, as component tuples.

    The same mapping checkdisk.py makes, less one difference that matters:
    extract with the CLI, drop the "._" sidecars (a resource fork is part
    of the file on a Mac), map the CLI's `<archive>.comment.txt` to the
    `Comments` document the Mac shell writes instead, undo the engine's
    reversible '/'->':' swap and cap each component at 31 characters as
    ComponentToStr63 does. The fixture is copied to `archive.sit` first
    because that is the name the Mac saw, and gzip/.Z derive an output
    name from the archive's.

    **The difference: no `-nr` here.** checkdisk.py grades the AUTOTEST
    build, which calls RunExtract once; these phases drive the shipped
    application, which has unwrapped envelope chains since 2026-08-14. A
    single-level reference says a chained fixture should leave
    `boogers152.sit` on the volume, where the application leaves the two
    files inside it — so every phase using this would have failed on any
    chained fixture, in the direction that looks like an application bug
    (DECISIONS.md 2026-08-27).

    What this CANNOT see: it compares NAMES only. A file of the right name
    and the wrong bytes passes here — run.py and checkdisk.py are what
    compare forks. This phase asks one question, "which volume did the
    output land on", and a name is enough to answer it.
    """
    if not os.path.exists(CD.CLI):
        print(f"interactive: no CLI at {CD.CLI} — run `make BUILD=build/rel`")
        return set()
    asmac = stage_as_seen(fixture, parts,
                          os.path.join(workdir, "as-the-mac-saw-it"))
    ref = os.path.join(workdir, "linux-out")
    subprocess.run([CD.CLI, "x", "--forks", "hidden", asmac, "-o", ref],
                   capture_output=True)
    comment_file = os.path.basename(asmac) + ".comment.txt"
    utf8 = CD.names_are_utf8(fixture, CD.CLI)
    want = set()
    for root, _dirs, files in os.walk(ref):
        for f in files:
            if f.startswith("._"):
                continue
            rel = os.path.relpath(os.path.join(root, f), ref)
            raw = rel.split(os.sep)
            if [unicodedata.normalize("NFC", c) for c in raw] == [comment_file]:
                want.add(("Comments",))
                continue
            want.add(tuple(unicodedata.normalize("NFC", CD.mac_component(c, utf8))
                           for c in raw))
    if not want:
        print(f"interactive: the CLI extracted nothing from {fixture} — "
              f"there is no output to look for")
    return want


# The end-of-run report box, measured off its own resource
# (mac/macextract.r, DLOG 133 at {30,26,330,486} with the items inside it).
# Re-measure all three if that resource moves.
REPORT_OK   = (437, 304)     # the OK button
REPORT_SAVE = (322, 304)     # "Save as Text..."
REPORT_DOWN = (462, 268)     # the scroll bar's down arrow


def report_archive(path):
    """A DiskDoubler archive built to make the report say everything it
    can say, and nothing that needs a big file: names too long for HFS,
    one that fits only once its extension goes, a duplicate that has to
    be numbered, two folders that shorten to the same name, and one
    entry whose checksum is broken so a per-entry FAILURE is listed
    beside the renames. Enough entries to overflow the box, so the
    scroll bar is live and can be photographed doing something.

    Generated rather than taken from the corpus: the longest name in 932
    fixtures is 120 bytes but none of them collides, and nothing in the
    corpus is damaged (TESTING.md).
    """
    sys.path.insert(0, os.path.join(R.REPO, "tools"))
    import synth_dd                                          # noqa: E402
    tree = [synth_dd.file("MyQuarterlyReportForTheBoard.rtf", data=b"rtf\n"),
            synth_dd.file("Chapter One Draft Revised Final Version.txt",
                          data=b"draft\n"),
            synth_dd.file("Notes.txt", data=b"first\n"),
            synth_dd.file("Notes.txt", data=b"second\n"),
            synth_dd.folder("Correspondence With The Publisher A",
                            [synth_dd.file("letter.txt", data=b"A\n")]),
            synth_dd.folder("Correspondence With The Publisher B",
                            [synth_dd.file("letter.txt", data=b"B\n")]),
            synth_dd.file("BrokenBecauseItsChecksumIsWrong.txt",
                          data=b"DAMAGEDDAMAGED\n", stored=True)]
    for i in range(18):
        tree.append(synth_dd.file("Photograph Of The Summer Of 1994 no%d.pict"
                                  % i, data=b"pict\n"))
    tmp = tempfile.mkdtemp(prefix="report-")
    built, _ = synth_dd.write_one(tmp, "report", tree)
    raw = bytearray(open(built, "rb").read())
    at = raw.find(b"DAMAGEDDAMAGED")
    assert at > 0, "the payload to damage is not in the archive"
    raw[at] ^= 0x01                    # one bit: its checksum, nothing else
    open(path, "wb").write(bytes(raw))
    shutil.rmtree(tmp, ignore_errors=True)


def volume_text(img, name, raw=False):
    """One TEXT file's contents, read off an HFS image as lines. `raw`:
    the bytes as they are, MacRoman, split at returns, where `hcopy -t`
    would translate them."""
    home = tempfile.mkdtemp(prefix="hfs-")
    env = dict(os.environ, HOME=home)
    dst = os.path.join(home, "out.txt")
    try:
        if CD.hfs(env, "hmount", img).returncode != 0:
            return None
        got = CD.hfs(env, "hcopy", "-r" if raw else "-t", name, dst)
        CD.hfs(env, "humount")
        if got.returncode != 0 or not os.path.exists(dst):
            return None
        with open(dst, "rb") as f:
            text = f.read().decode("mac_roman")
        return text.split("\r")[:-1] if raw else text.splitlines()
    finally:
        shutil.rmtree(home, ignore_errors=True)


def report_reached_image(img, second=False):
    """Where the report actually is, when the host cannot read it.

    The control for the floppy workaround `phase_report_utf8` carries.
    That workaround rested on a HYPOTHESIS — that 300 KB across a
    seven-deep tree grows the catalog and what is written after that
    does not reach the image — and a hypothesis nothing can read is not
    one this repository keeps (CLAUDE.md, the reproduction rule).

    **Measured 2026-09-22, and it replaces the hypothesis.** Run with
    `--utf8-to-boot`, the report is unreadable off the boot volume by
    any HFS tool, and its bytes are in the image all the same: the three
    `_` lines and `Extraction complete.` are there, in order, complete.
    The extraction's own output — 300 KB written to the same volume
    minutes earlier — is both in the image AND in the catalog, five
    entries deep, `Icon\r` included. So what is lost is **the catalog
    update for the last file written**, not the file, and not "what the
    guest wrote after a point": the File Manager lays a data fork's
    blocks down before it records the entry, and the run ends between
    the two.

    That is why no flush helped: four remedies were tried against a
    write that had already happened. It also says what the workaround
    is worth — sending the report to another volume gets a catalog
    entry written on a volume whose catalog is not in that state, which
    is a sidestep and is still the right one.

    Two readings, printed whatever they say:

      - the CATALOG, which is what every harness here reads — `hls -a`
        at the volume root, so an invisible file counts as present;
      - the BLOCKS, a raw search for a string only the saved document
        can contain. Not its NAME: `Extraction Report` is the default
        `SFPutFile` offers, so it is in the application's own resources
        on the same volume, and searching for it answers YES either way.
        That is the shape of the error this reading is built to avoid.

    **`second=True` is the discriminator**, and it is the one level below
    this that was left open: whether the lost catalog update is sitting in
    Mini vMac's buffered stdio or in the guest's own volume cache. With
    `--utf8-second` the report is saved TWICE, the second time under
    `Second`, so one more file and one more catalog update follow the
    first. The three outcomes read differently:

      - `Second` in the catalog and the report NOT: the first entry was
        overwritten or reordered, not merely unflushed — a property of
        the ORDER the File Manager records in;
      - NEITHER in it: whatever holds the tail holds both, which is a
        buffer with more than one update in it;
      - the report in it and `Second` NOT: the tail simply MOVED, which
        is the buffer reading with the blame on whichever write is last.
    """
    # The three-`_` line as the DOCUMENT spells it. The application's
    # resources hold the template without the name, so this matches the
    # saved file and nothing else — verified at one hit.
    SAVED = "_______: unknown characters".encode("mac_roman")
    raw = open(img, "rb").read()
    home = tempfile.mkdtemp(prefix="hfs-")
    env = dict(os.environ, HOME=home)
    try:
        listed = []
        if CD.hfs(env, "hmount", img).returncode == 0:
            out = CD.hfs(env, "hls", "-a", "-1").stdout
            listed = [x.decode("mac_roman") for x in out.split(b"\n") if x]
            CD.hfs(env, "humount")
    finally:
        shutil.rmtree(home, ignore_errors=True)
    print("interactive: the volume's CATALOG holds: "
          + (", ".join(repr(x) for x in listed) or "<nothing; it did not mount>"))
    print("interactive: the report is in the catalog       : %s"
          % ("YES" if REPORT_FILE in listed else "NO"))
    print("interactive: the extraction's output is in it   : %s"
          % ("YES" if any(x.startswith("800-SAY-WHAT") for x in listed) else "NO"))
    print("interactive: the report's TEXT is in the image  : %s"
          % ("YES" if SAVED in raw else "NO"))
    if SAVED in raw and REPORT_FILE not in listed:
        print("interactive: so the bytes landed and the catalog entry did "
              "not — the reproduction, not the hypothesis")
    if second:
        got1 = REPORT_FILE in listed
        got2 = UTF8_SECOND_FILE in listed
        print("interactive: the SECOND report is in the catalog: %s"
              % ("YES" if got2 else "NO"))
        if got2 and not got1:
            verdict = ("the later entry landed and the earlier did not — "
                       "ORDERING, not an unflushed tail")
        elif not got2 and not got1:
            verdict = ("neither entry landed — whatever holds the tail "
                       "holds more than one update")
        elif got1 and not got2:
            verdict = ("the tail simply MOVED to the last write — the "
                       "buffer reading")
        else:
            verdict = ("both landed, so a second write is enough to place "
                       "the first — the first was unflushed, not lost")
        print("interactive: discriminator says: " + verdict)


def phase_report(args, appbin, workdir, shot):
    """The end-of-run report: what was renamed, what failed, and the
    outcome last. It replaces the "Extraction complete." alert on any
    run that has something per-entry to say.

    Five things are photographed and one is asserted. The photographs
    are the box, the box scrolled six lines, Standard File over it after
    "Save as Text", the box redrawn once that is dismissed — which is
    what proves the list and the default ring come back — and SFGetFile
    afterwards. A screen with no scrollback is the whole reason that
    button exists. The assertion
    is the SAVED DOCUMENT, read back off the volume the Mac wrote it to:
    it must hold the rename lines for the names this archive was built
    to bend, and the line for the entry that failed. A photograph of a
    box full of text cannot fail; a missing line in that file can.

    Ignores the fixture argument — the archive is generated.
    """
    stock = os.path.join(R.VMAC_HOME, args.system)
    bootimg = os.path.join(workdir, "boot-report.hfv")
    arch = os.path.join(workdir, "report.dd")
    report_archive(arch)
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock, appbin, bootimg,
         "--data", f"{arch}:archive.sit")

    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(bootimg, args.emu, workdir)
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        sf_to_volume_root(mac, args.system)
        mac.click(*SF_FIRST_ROW)
        mac.key("Return")
        accept_destination(mac)
        mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                   timeout=args.complete_timeout)
        shot(mac, "report-1-box.png")          # the list, the outcome last

        for _ in range(6):                     # the scroll bar's down arrow
            mac.click(*REPORT_DOWN)
            time.sleep(0.4)
        time.sleep(1.5)
        shot(mac, "report-2-scrolled.png")

        mac.click(*REPORT_SAVE)                # "Save as Text..."
        time.sleep(4.0)
        shot(mac, "report-3-save.png")         # Standard File, over the box
        mac.key("Return")                      # Save, under the offered name
        time.sleep(5.0)
        shot(mac, "report-4-saved.png")        # the box again, ring and all

        mac.click(*REPORT_OK)
        time.sleep(3.0)
        shot(mac, "report-5-back.png")         # back at SFGetFile
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    written = os.path.join(workdir, "boot.hfv")     # Mac()'s private copy
    names = {CD.mac_path(n) for n in volume_names(written)}
    lines = volume_text(written, "Extraction Report")
    print("interactive: the volume holds " + ", ".join(sorted(names)))
    if lines is None:
        print("interactive: NO saved report on the volume")
        return False
    for l in lines:
        print("interactive: report | " + l)

    want_lines = [
        # the stem is cut and the extension kept
        "MyQuarterlyReportForTheBoard.rtf renamed to "
        "MyQuarterlyReportForTheBoar.rtf",
        # a duplicate is numbered BEFORE the extension
        "Notes.txt renamed to Notes~1.txt",
        # the damaged entry, named as the ARCHIVE names it — the file
        # this shell would have written was deleted when it failed
        "BrokenBecauseItsChecksumIsWrong.txt: checksum mismatch",
        # and the line only a WHOLE name can carry: eighteen photographs
        # whose names differ at character 34, each said in full, so which
        # one became ~11 is answerable
        "Photograph Of The Summer Of 1994 no11.pict renamed to "
        "Photograph Of The Summe~11.pict",
        # two folders that shorten alike are TWO folders, the second
        # numbered the way a file is (2026-09-03) — and both are named
        "Folder Correspondence With The Publisher A renamed to "
        "Correspondence With The Publish",
        "Folder Correspondence With The Publisher B renamed to "
        "Correspondence With The Publi~1",
    ]
    missing = [w for w in want_lines if w not in lines]
    # "finished", not "complete": entries failed, and not "some entries
    # could not be extracted" either — they are named above, one line each.
    if not lines or "Extraction finished." not in lines[-1]:
        missing.append("<the outcome, on the last line of the document>")
    for m in missing:
        print("interactive: NOT in the saved report: " + m)
    # And the names the report claims: they have to be what is on disk.
    # `names` are checkdisk paths (":Name" at the volume root).
    for n in ("MyQuarterlyReportForTheBoar.rtf", "Notes~1.txt",
              # the eighteenth photograph proves the numbering goes past ~9,
              # and keeps its suffix while doing it
              "Photograph Of The Summe~17.pict",
              # and the two folders are TWO folders, each holding its own
              # letter.txt — a merge would have put one letter~1.txt in
              # the first of them (2026-09-03)
              "Correspondence With The Publish:letter.txt",
              "Correspondence With The Publi~1:letter.txt"):
        if ":" + n not in names:
            missing.append(n)
            print(f"interactive: the report names {n}, the volume does not")
    ok = not missing
    print("interactive: report " + ("COMPLETE" if ok else "WRONG"))
    return ok


def read_size(n):
    """A size as the application writes one in a Read's line: whole K,
    rounded up, under 1 MB; then MB with a tenth, truncated, under 100
    (mac/macextract_mac.c, LstSize)."""
    k = (n >> 10) + (1 if n & 1023 else 0)
    if k < 1024:
        return f"{k} K"
    mb, rem = k >> 10, k & 1023
    return f"{mb}.{(rem * 10) >> 10} MB" if mb < 100 else f"{mb} MB"


def read_expected(fixture, workdir):
    """The lines a Read of `fixture` should give, and its outcome, from the
    CLI: its `l` of the archive, or of the one file an envelope holds when
    that file is itself an archive. Each line as LstAdd writes it."""
    def listing(path):
        # The engine's own bytes (`--raw-names`), which are what the shell
        # lists: MacRoman for a Mac format, and a zip's as they are stored
        # (an Info-ZIP `Appé` is the bytes C3 A9, listed "App√©" as the
        # shell names the file). A name the format states in UTF-8 —
        # StuffIt 5's — the shell folds, and so does this.
        r = subprocess.run([CD.CLI, "l", "--raw-names", path],
                           capture_output=True)
        head = r.stderr.decode("utf-8", "replace")   # "<file>: <format>"
        utf8 = "StuffIt 5" in head
        # Split at newlines only: a name may hold a return ("Icon\r").
        out = [(l.decode("utf-8", "replace") if utf8 else
                l.decode("mac_roman")) for l in r.stdout.split(b"\n")]
        if utf8:
            out = [l[:34] + VC.fold_macroman(l[34:]) for l in out]
        # Fixed columns (cli/main.c, the list branch): "f %10s %10s
        # %4s/%-4s name", a folder's third field "%-9s"; a type or a
        # creator may hold spaces, so the fields are cut, not split.
        rows = [(l[0], l[2:12].strip(), l[13:23].strip(), l[34:])
                for l in out if l[:2] in ("f ", "d ")]
        return head, rows
    head, rows = listing(fixture)
    if len(rows) == 1 and rows[0][0] == "f" and \
            re.search(r": (BinHex|MacBinary|AppleSingle|gzip|uuencode)", head):
        inner = os.path.join(workdir, "read-inner")
        os.makedirs(inner, exist_ok=True)
        subprocess.run([CD.CLI, "x", "-nr", "-o", inner, fixture],
                       capture_output=True)
        got = [os.path.join(inner, n) for n in os.listdir(inner)
               if not n.startswith("._")]
        if len(got) == 1:
            h2, r2 = listing(got[0])
            if r2:
                rows = r2
    lines, files, dirs, total = [], 0, 0, 0
    for kind, d, r, name in rows:
        # A control character is left out of the line (TextLine).
        path = "".join(c for c in name if c >= " ").translate(
            str.maketrans({"/": ":", ":": "/"}))
        if kind == "d":
            dirs += 1
            lines.append(path + ":")
            continue
        files += 1
        tail = ""
        dn = None if d == "?" else int(d)
        rn = None if r == "?" else int(r)
        if dn is not None and (dn or not rn):
            tail = ": " + read_size(dn)
            total += dn
        if rn:
            tail += (" + " if tail else ": ") + read_size(rn) + " resource"
            total += rn
        lines.append(path + tail)
    if not files and not dirs:
        outcome = "No files."
    else:
        outcome = f"{files} file" + ("" if files == 1 else "s")
        if dirs:
            outcome += f", {dirs} folder" + ("" if dirs == 1 else "s")
        outcome += ", " + read_size(min(total, 0xFFFFFFFF)) + "."
    return lines, outcome


def read_compare(lines, want, outcome, tag="interactive"):
    """A saved Read listing against the CLI's (read_expected): every line,
    an "…and N more" for what memory could not hold, and the outcome.
    Prints each difference; True when there is none. Shared with
    os9.py --read."""
    ok = True
    for l in lines:
        print(f"{tag}: read | " + l)
    got = lines[:-2] if len(lines) >= 2 and lines[-2] == "" else lines
    # A listing memory could not hold ends "…and N more": what is listed
    # must then be the start of the CLI's, and N the rest.
    # hcopy -t writes MacRoman's ellipsis as three periods.
    more = re.match(r"^(?:\u2026|\.\.\.)and (\d+) more$", got[-1]) \
        if got else None
    if more:
        got = got[:-1]
        n = int(more.group(1))
        print(f"{tag}: {len(got)} lines listed, {n} more counted")
        if len(got) + n != len(want):
            ok = False
            print(f"{tag}: {len(got)} + {n} is not the CLI's "
                  f"{len(want)} entries")
        want = want[:len(got)]
    if got != want:
        ok = False
        for i in range(max(len(got), len(want))):
            g = got[i] if i < len(got) else "<none>"
            w = want[i] if i < len(want) else "<none>"
            if g != w:
                print(f"{tag}: line {i + 1}: got {g!r}, want {w!r}")
    if not lines or lines[-1] != outcome:
        ok = False
        print(f"{tag}: outcome {lines[-1] if lines else None!r}, "
              f"want {outcome!r}")
    return ok


def phase_read(args, appbin, workdir, shot):
    """Read: Option held in the destination dialog turns Extract into Read,
    and Option-Return lists the archive in the report window instead of
    extracting it (the maintainer, 2026-12-13).

    Photographed: the dialog with Option down (the button must say Read),
    the window, Standard File over it after Save as Text. Asserted, off
    the volume the Mac wrote to: the saved document is the CLI's listing
    of the same archive, line for line, sizes and outcome included — of
    the archive INSIDE when the fixture is an envelope — and the volume
    holds nothing new but that document: nothing was extracted, and an
    envelope's decoded file was deleted. The photograph of the button
    cannot fail; the document and the volume can.
    """
    stock = os.path.join(R.VMAC_HOME, args.system)
    bootimg = os.path.join(workdir, "boot-read.hfv")
    name = os.path.basename(args.fixture)[:31]
    # --read-parts: every file of a set beside the one opened, as the CLI
    # finds them beside its input; the fixture is the part opened, which
    # must sort first on the volume (Standard File's first row).
    files = ([os.path.join(args.read_parts, n)
              for n in sorted(os.listdir(args.read_parts))]
             if args.read_parts else [args.fixture])
    data = []
    for f in files:
        data += ["--data", f"{f}:{os.path.basename(f)[:31]}"]
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock, appbin,
         bootimg, *data)
    before = {CD.mac_path(n) for n in volume_names(bootimg)}
    want, outcome = read_expected(args.fixture, workdir)

    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(bootimg, args.emu, workdir)
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        sf_to_volume_root(mac, args.system)
        mac.click(*SF_FIRST_ROW)
        mac.key("Return")
        time.sleep(4.0)
        shot(mac, "read-1-extract.png")         # no Option: Extract
        mac._xdo("keydown", "super")            # Mini vMac: Super is Option
        time.sleep(1.5)
        shot(mac, "read-2-read.png")            # Option down: Read
        if args.read_click:
            mac.click(*SFPUT_EXTRACT)           # Option-click
        else:
            mac.key("Return")                   # Option-Return
        time.sleep(0.5)
        mac._xdo("keyup", "super")
        mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                   timeout=args.complete_timeout)
        shot(mac, "read-3-box.png")             # the listing, the outcome last
        # The scroll box dragged to the bottom (a Mac Plus keyboard has no
        # End key): the last rows, "and N more" if there is one.
        mac.drag(REPORT_DOWN[0], 66, REPORT_DOWN[0], REPORT_DOWN[1] - 12,
                 steps=24)
        time.sleep(2.0)
        shot(mac, "read-4-end.png")
        mac.click(*REPORT_SAVE)
        time.sleep(4.0)
        mac.key("Return")
        time.sleep(5.0)
        mac.click(*REPORT_OK)
        time.sleep(FLUSH_WAIT)
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    written = os.path.join(workdir, "boot.hfv")
    after = {CD.mac_path(n) for n in volume_names(written)}
    # Raw, not `hcopy -t`, which spells a MacRoman π "[pi]" and an
    # ellipsis "...": the document's own bytes, lines ending in returns.
    lines = volume_text(written, REPORT_FILE, raw=True)
    ok = True
    if lines is None:
        print("interactive: NO saved report on the volume")
        return False
    ok = read_compare(lines, want, outcome)
    extra = sorted(after - before - {":" + REPORT_FILE})
    if extra:
        ok = False
        print("interactive: written by a Read: " + ", ".join(extra))
    print("interactive: read " + ("COMPLETE" if ok else "WRONG"))
    return ok


# The one archive in the corpus whose names a Macintosh cannot write, and
# the lines it must put in the report. `derived-800saywhat301j.sit` is a
# StuffIt 5 archive from a Japanese publisher: three of its entries are
# named in kana and kanji, MacRoman has a byte for none of those, and the
# shell writes one '_' per code point (FORMATS.md, *A name in the wrong
# encoding is not a name*).
#
# The counts are the whole point of the assertion and they are NOT the
# character counts a reader would guess: `ユーザーライセンスの購入` is
# thirteen code points and not twelve, because the archive stores `ザ`
# DECOMPOSED — `サ` plus U+3099 — and the fold replaces each of them.
# The oracle manifests hold the composed spelling, which is why nothing
# noticed until this ran on a Macintosh.
# How long to let Mini vMac flush before Mac.close() SIGKILLs it. See
# phase_report_utf8 for what it is for and what it cost to find.
FLUSH_WAIT = 30.0

# What Save as Text offers as the document's name, and what the volume is
# therefore searched for. It is ALSO in the application's own resources,
# which is why report_reached_image() searches the blocks for the
# document's CONTENT and the catalog for this.
REPORT_FILE = "Extraction Report"
# The second report, saved under a name of its own by `--utf8-second`.
# Its only job is to be the NEXT catalog update after the first one's.
UTF8_SECOND_FILE = "Second"

UTF8_REPORT_FIXTURE = "derived-800saywhat301j.sit"
UTF8_REPORT_LINES = [
    "_______: unknown characters replaced",
    "_______.rtf: unknown characters replaced",
    "_____________.rtf: unknown characters replaced",
]
# The names those lines are ABOUT — `800-SAY-WHAT 3.0.1J:_______` and the
# two `.rtf`s — are not checked here, and deliberately: `run.py
# --keep-disks` then `checkdisk.py` already compares them off the Out
# volume for this very fixture, with both forks, as part of a 71-fixture
# sweep. This phase would be a second, weaker copy of that check, and it
# cannot even make it — hfsutils will not list the ROOT of a volume the
# interactive build leaves behind ("Current HFS directory 'Dest::' no
# longer exists"), though `hcopy` still fetches a file from it by name,
# which is why the document below can be read and a listing cannot.


def phase_report_utf8(args, appbin, workdir, shot):
    """The report line no generated archive can make it say.

    `--report` builds its own DiskDoubler archive, and no DiskDoubler
    archive can reach this line: the fold runs only where the ENGINE says
    the names are UTF-8, which `fmt_sit5.c` alone does. So this phase
    ignores the fixture argument the other way round — it uses one real
    corpus archive, named above.

    Four frames and one assertion. The frames are the box, Standard File
    over it after **Save as Text**, the box redrawn once that is
    dismissed, and SFGetFile afterwards; there is no scrolled frame
    because four lines do not fill the box, and `--report` is where the
    live scroll bar is photographed. The assertion is the saved DOCUMENT,
    for the reason `--report` asserts one: a photograph of a box full of
    '_' cannot fail, and a missing line in that file can.

    **The output goes to a floppy and not beside the archive**, which is
    the one way this phase differs from `--report` and it is not
    cosmetic. Extracting this archive onto the BOOT volume leaves the
    saved report unreadable on the host: the Macintosh has the file —
    frame 4 photographs it in Standard File's own listing — and `hcopy`
    off the image cannot find it. Four things did not help: a 30 s flush
    wait, Mini vMac's Control-Q, SIGTERM instead of SIGKILL, and the
    shell's own `FlushVol`, already called at `macextract_mac.c`'s
    Save-as-Text.

    **What it is, measured rather than guessed, is `--utf8-to-boot`'s
    doing**: the report's BYTES are on the image — the three `_` lines
    and `Extraction complete.`, in order, complete — and its **catalog
    entry is not**, while the 300 KB the extraction wrote to the same
    volume minutes earlier is in both. So nothing is lost after a point;
    what is lost is the directory record for the last file written, and
    no flush could have helped because the write had already happened.
    `report_reached_image` reads both, and DECISIONS.md 2026-09-22, *the
    file that was on the disk and not in the catalog*, has the rest.
    Sending the report to another volume gets its entry written on a
    volume whose catalog is not in that state: a sidestep, and the right
    one.

    **`--utf8-second` is the level below that, and it is settled too.**
    Saving the report a second time under its own name puts one more
    catalog update after the lost one, and BOTH entries then land — so
    the first was unflushed rather than lost, and a fixed tail of Mini
    vMac's buffered stdio is ruled out, since both entries live in the
    same catalog leaf (DECISIONS.md 2026-09-22, *the entry a second
    write placed*).
    """
    fixture = os.path.join(R.REPO, "fixtures", UTF8_REPORT_FIXTURE)
    if not os.path.exists(fixture):
        print(f"interactive: no {UTF8_REPORT_FIXTURE} in fixtures/ — this "
              f"phase has no subject (fixtures/SOURCES.md)")
        return False
    stock = os.path.join(R.VMAC_HOME, args.system)
    bootimg = os.path.join(workdir, "boot-utf8.hfv")
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock, appbin,
         bootimg, "--data", f"{fixture}:archive.sit")
    destdsk = os.path.join(workdir, "dest.dsk")
    R.make_floppy(destdsk, "Dest", size_kb=1440)

    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(bootimg, args.emu, workdir, extra=(destdsk,))
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        # Standard File opens on the last-inserted volume, the empty
        # floppy; drive back to the boot volume for the archive.
        mac.click(*SF_DRIVE)
        time.sleep(2.0)
        mac.click(*SF_FIRST_ROW)
        mac.key("Return")
        time.sleep(3.0)
        if not getattr(args, "utf8_to_boot", False):
            mac.click(*SFPUT_DRIVE)            # ...and away to the floppy
            time.sleep(1.5)
        accept_destination(mac, pause=1.0)
        mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                   timeout=args.complete_timeout)
        shot(mac, "utf8-1-box.png")            # the three lines, outcome last
        mac.click(*REPORT_SAVE)
        time.sleep(4.0)
        shot(mac, "utf8-2-save.png")
        mac.key("Return")
        time.sleep(5.0)
        shot(mac, "utf8-3-saved.png")
        if getattr(args, "utf8_second", False):
            # The DISCRIMINATOR. Save the report a SECOND time, under a
            # name of its own, so one more small file and one more catalog
            # update land on this volume after the first report's. Which
            # of the two entries survives is the whole reading; see
            # `report_reached_image`.
            mac.click(*REPORT_SAVE)
            time.sleep(4.0)
            mac._xdo("type", "--delay", "120", UTF8_SECOND_FILE)
            time.sleep(1.0)
            shot(mac, "utf8-3b-second-named.png")
            mac.key("Return")
            time.sleep(5.0)
            shot(mac, "utf8-3c-second-saved.png")
        mac.click(*REPORT_OK)
        time.sleep(3.0)
        shot(mac, "utf8-4-back.png")
        time.sleep(FLUSH_WAIT)
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    written = os.path.join(workdir, "boot.hfv")     # Mac()'s private copy
    if getattr(args, "utf8_to_boot", False):
        keep = os.path.join(args.outdir, "utf8-boot.hfv")
        R.sh("cp", "--sparse=always", written, keep)
        print("interactive: the boot volume this run wrote is kept at "
              + keep)
        report_reached_image(keep, second=getattr(args, "utf8_second", False))
    lines = (volume_text(destdsk, "Extraction Report")
             or volume_text(written, "Extraction Report"))
    if lines is None:
        print("interactive: NO saved report on either volume")
        return False
    for l in lines:
        print("interactive: report | " + l)
    missing = [w for w in UTF8_REPORT_LINES if w not in lines]
    # Nothing FAILED here — every entry came out, under a name the disk
    # can hold — so the outcome is the clean one even though the box is
    # up. That is the difference between this phase and --report.
    if not lines or "Extraction complete." not in lines[-1]:
        missing.append("<'Extraction complete.', on the last line>")
    for m in missing:
        print("interactive: NOT in the saved report: " + m)
    ok = not missing
    print("interactive: utf8 report " + ("COMPLETE" if ok else "WRONG"))
    return ok


def _walk_forks(ref, utf8):
    """{component tuple: (data, rsrc)} read off an extraction directory:
    every file that is not the `.rsrc` sidecar of one beside it."""
    out = {}
    for root, _dirs, files in os.walk(ref):
        names = set(files)
        for fn in files:
            if fn.endswith(".rsrc") and fn[:-5] in names:
                continue
            rel = os.path.relpath(os.path.join(root, fn), ref)
            d = open(os.path.join(ref, rel), "rb").read()
            rp = os.path.join(ref, rel + ".rsrc")
            r = open(rp, "rb").read() if os.path.exists(rp) else b""
            key = tuple(unicodedata.normalize("NFC", CD.mac_component(c, utf8))
                        for c in rel.split(os.sep))
            out[key] = (d, r)
    return out


def cli_forks(fixture, workdir, parts=None):
    """{component tuple: (data, rsrc)} of the Linux CLI's extraction of
    `fixture`, named as the Mac shell names them (`expected_names`'s
    mapping). Type and creator are not read: `phase_dest` compares forks.
    """
    asmac = stage_as_seen(fixture, parts,
                          os.path.join(workdir, "forks-as-the-mac-saw-it"))
    ref = os.path.join(workdir, "forks-ref")
    subprocess.run([CD.CLI, "x", "-o", ref, asmac], capture_output=True)
    lst = subprocess.run([CD.CLI, "l", asmac], capture_output=True
                         ).stdout.decode("utf-8", "replace")
    utf8 = CD.names_are_utf8(fixture, CD.CLI)
    out = {}
    # split on "\n" alone: splitlines() cuts the legal name `Icon\r` in two
    # (2026-11-30, the methods round: the CLI "listed" a file that does not
    # exist and open() died).
    for line in lst.split("\n"):
        # "f  <data> <rsrc> TYPE/CREA <name>": TYPE/CREA is nine characters
        # and may hold a space (`LIB /KAHL`), so it is cut by width, not
        # split (2026-11-30, dd37-IACUtilities-A4.lib.dd).
        f = line.split(None, 3)
        if len(f) == 4 and f[0] == "f" and f[3][9:10] == " ":
            rel = f[3][10:]
            if not os.path.exists(os.path.join(ref, rel)):
                # `l` lists the OUTER layer and `x` unwraps every layer
                # (a .dd.hqx lists the .dd and extracts what is in it):
                # the extraction is then the reference, walked
                # (2026-11-30, ddtf-ddpro411dd3.dd.hqx).
                return _walk_forks(ref, utf8)
            d = open(os.path.join(ref, rel), "rb").read()
            rp = os.path.join(ref, rel + ".rsrc")
            r = open(rp, "rb").read() if os.path.exists(rp) else b""
            key = tuple(unicodedata.normalize("NFC", CD.mac_component(c, utf8))
                        for c in rel.split("/"))
            out[key] = (d, r)
    # An envelope whose layer lists no file (.mar.lz4) lists nothing at all.
    return out or _walk_forks(ref, utf8)


def root_lists(image):
    """Whether hfsutils can list the ROOT of an HFS image. A volume whose
    catalog node holding the root folder's record is zeros mounts, and
    `hcopy` still fetches a file from it by name, but `hls` fails
    (2026-11-30, DECISIONS.md *the root folder record that stayed zeros*)."""
    home = tempfile.mkdtemp(prefix="hfs-")
    env = dict(os.environ, HOME=home)
    try:
        if CD.hfs(env, "hmount", image).returncode != 0:
            return False
        ok = CD.hfs(env, "hls", "-a", "-1").returncode == 0
        CD.hfs(env, "humount")
        return ok
    finally:
        shutil.rmtree(home, ignore_errors=True)


def phase_dest(args, appbin, workdir, shot):
    """Does choosing a different folder actually send the files there?

    The destination dialog defaulting to the archive's folder is what
    --wd checks. This checks the other half, which is the whole reason
    the dialog exists: a set of floppies cannot write its output onto
    the disk it is about to ask you to eject.

    The archive is on the boot volume and an empty floppy is mounted
    beside it. The walk switches the DESTINATION dialog to that floppy
    and extracts. Afterwards the host reads both volumes: the files must
    be on the floppy and must NOT be on the boot volume. That is an
    assertion, not a screenshot — "Extraction complete." looks the same
    wherever the bytes went.

    Give it a SMALL fixture with a folder in it — `derived-Downer.sit` is
    what this was written against. Small because the phase waits out
    EXTRACT_QUIET after the last repaint and nothing here is measuring
    speed; with a folder because "which volume" and "did the folder come
    with it" are the same read of the same volume.
    """
    stock = os.path.join(R.VMAC_HOME, args.system)
    bootimg = os.path.join(workdir, "boot-dest.hfv")
    # --read-parts DIR: a set; the fixture is the part opened, under its own
    # name, and must sort first on the volume (Standard File's first row).
    parts = set_parts(args)
    if parts:
        args.stage_name = os.path.basename(args.fixture)[:31]
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock, appbin, bootimg,
         *(sum((["--data", f"{f}:{os.path.basename(f)[:31]}"] for f in parts),
               []) if parts else ["--data",
                                  f"{args.fixture}:{args.stage_name}"]))
    destdsk = os.path.join(workdir, "dest.dsk")
    # The surrounding folder's name: the archive's, less its suffixes, each
    # 1 to 3 characters after the last '.' not starting with a digit
    # (mac/macextract_mac.c, SurMake).
    folder = args.stage_name
    while True:
        i = folder.rfind(".")
        ext = folder[i + 1:]
        if i < 1 or not 1 <= len(ext) <= 3 or ext[0].isdigit():
            break
        folder = folder[:i]
    if args.dest_from:
        # A destination that is not blank — one already full, to drive the
        # disk-full outcome (`--dest-from`). Copied sparse.
        R.sh("cp", "--sparse=always", args.dest_from, destdsk)
    else:
        R.make_floppy(destdsk, "Dest")
    if args.taken:
        home = tempfile.mkdtemp(prefix="hfs-")
        env = dict(os.environ, HOME=home)
        try:
            CD.hfs(env, "hmount", destdsk)
            if CD.hfs(env, "hmkdir", "Dest:" + folder).returncode:
                raise SystemExit("interactive: could not make the taken folder")
            CD.hfs(env, "humount")
        finally:
            shutil.rmtree(home, ignore_errors=True)

    scratch = os.path.join(args.outdir, ".settle.png")
    elapsed = None
    mac = Mac(bootimg, args.emu, workdir, extra=(destdsk,))
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        # Standard File opens on the last-inserted volume, which is the
        # empty floppy. Drive over to the boot volume to find the archive.
        mac.click(*SF_DRIVE)
        time.sleep(2.0)
        shot(mac, "dest-1-sfgetfile.png")

        mac.click(*SF_FIRST_ROW)
        mac.key("Return")                    # Open -> destination dialog
        time.sleep(3.0)
        shot(mac, "dest-2-destination.png")  # opens on the archive's volume

        mac.click(*SFPUT_DRIVE)              # ...and away to the floppy
        time.sleep(2.0)
        shot(mac, "dest-3-other-volume.png")

        mac.key("Return")                    # Save -> extraction
        elapsed = mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                             timeout=args.complete_timeout)
        shot(mac, "dest-4-complete.png")
        # SIGKILL loses the File Manager's last dirty catalog block on the
        # floppy (a delete or a rename done at the end of the run was read
        # back as not done). Return on the report brings back the Open
        # dialog, listing Dest; its Eject button ejects Dest, and Mini vMac
        # writes a volume out when it is ejected (DECISIONS.md, 2026-09-22).
        mac.key("Return")
        time.sleep(3.0)
        mac.click(*SF_EJECT)
        time.sleep(10.0)
        shot(mac, "dest-5-ejected.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    written = os.path.join(workdir, "boot.hfv")     # Mac()'s private copy
    want = expected_names(args.fixture, workdir, parts)
    if not want:
        return False
    # More than one item at the archive's root: the Mac leaves all of it in
    # the folder each layer is written to (numbered past one already
    # there); one item is moved out of it. The archive's comment,
    # `Comments`, is written before the first entry, so beside the folder,
    # and is no root item. What this CANNOT see: the root count is the
    # CLI's listing of FILES, so a root that is an empty folder is not
    # counted.
    multi = len({n[0] for n in want if n != ("Comments",)}) > 1
    if args.surround and not multi:
        print("interactive: --surround needs an archive with more than one "
              "item at its root; this one has one")
        return False
    pre = ()
    if multi:
        pre = (folder + ("~1" if args.taken else ""),)
        want = {n if n == ("Comments",) else pre + n for n in want}
        print(f"interactive: expecting everything inside {pre[0]!r}")
    if args.keep_dest:
        # The volume as the Mac left it, for reading back by hand
        # (hfsutils): the work directory goes when the phase ends.
        R.sh("cp", "--sparse=always", destdsk,
             os.path.join(args.outdir, "dest.dsk"))
    on_dest = volume_names(destdsk)
    on_boot = volume_names(written)

    missing = sorted(n for n in want if n not in on_dest)
    leaked = sorted(n for n in want if n in on_boot)
    print(f"interactive: chosen volume holds "
          f"{sorted(CD.mac_path(n) for n in on_dest)}")
    print(f"interactive: archive's volume holds "
          f"{sorted(CD.mac_path(n) for n in on_boot)}")
    if missing:
        print("interactive: NOT on the chosen volume: "
              + ", ".join(CD.mac_path(n) for n in missing))
    if leaked:
        print("interactive: leaked onto the archive's volume: "
              + ", ".join(CD.mac_path(n) for n in leaked))
    if elapsed is None:
        print("interactive: the extraction never settled")
    # The volume must LIST, and every file's forks must equal the CLI's.
    # Names alone passed a Dest whose root record was zeros on disk
    # (2026-11-30): hls then failed and the name check had nothing to see
    # but the same empty set it would read from a run that wrote nothing.
    lists = root_lists(destdsk)
    if not lists:
        print("interactive: hfsutils CANNOT LIST the chosen volume's root")
    want_f = cli_forks(args.fixture, workdir, parts)
    # `cli_forks` reads the OUTER layer's listing, which names one file of
    # an `ircp` package's several; everything the CLI wrote is the reference
    # here, so that what the Mac left over is told from what it should hold.
    for comps, v in _walk_forks(os.path.join(workdir, "forks-ref"),
                                CD.names_are_utf8(args.fixture, CD.CLI)
                                ).items():
        want_f.setdefault(comps, v[:2])
    # The CLI writes the archive's comment as `archive.sit.comment.txt`, the
    # Mac as `Comments` (as expected_names maps it). What this CANNOT see:
    # whether the two texts' line endings are meant to differ; they are
    # compared as written, byte for byte.
    cname = (args.stage_name if parts else "archive.sit") + ".comment.txt"
    want_f = {(("Comments",) if k == (cname,) else k): v
              for k, v in want_f.items()}
    want_f = {(k if k == ("Comments",) else pre + k): v
              for k, v in want_f.items()}
    got_f = mac_forks(destdsk, workdir) if lists else {}
    taken_ok = True
    if args.taken:
        # The folder that was already there is not touched: empty still.
        if any(c[0] == folder for c in got_f):
            print(f"interactive: something went into the old {folder!r}")
            taken_ok = False
        if (folder,) not in volume_names(destdsk, dirs=True):
            print(f"interactive: the old {folder!r} folder is gone")
            taken_ok = False
    differ = []
    sys.path.insert(0, os.path.join(R.REPO, "tools"))
    from vmac_check import mask_reserved                   # noqa: E402
    for comps, (wd, wr) in sorted(want_f.items()):
        g = got_f.get(comps)
        if g is None:
            differ.append(CD.mac_path(comps) + " (absent)")
            continue
        if g[0] != wd or mask_reserved(g[1]) != mask_reserved(wr):
            differ.append(CD.mac_path(comps))
    # Nothing may be left that the CLI did not write: an envelope's output
    # the shell should have deleted is a file on Dest the comparison above
    # never looks for.
    extra = sorted(CD.mac_path(c) for c in got_f if c not in want_f)
    if extra:
        print("interactive: left on the chosen volume: " + ", ".join(extra))
    if not want_f:
        print("interactive: the CLI listed no files — nothing to compare")
    if differ:
        print("interactive: forks differ from the CLI's: "
              + ", ".join(differ))
    ok = (not missing and not leaked and lists and bool(want_f)
          and not differ and not extra and taken_ok)
    print("interactive: destination " + ("HONOURED" if ok else "WRONG"))
    return ok


def phase_wd(args, appbin, workdir, shot):
    """Does the extraction land beside the archive, or at the volume root?

    Standard File hands back `SFReply.vRefNum`, and the application passes it
    to the File Manager with `dirID` 0. On System 7 and later that refNum is a
    WORKING DIRECTORY reference rather than a plain volume refNum, which
    OPEN_ITEMS.md has listed as untested code since M10 — and it could not
    have been tested before now, because every previous run put the archive at
    the volume ROOT, where the working directory and the root are the same
    directory and a mistake has nowhere to show.

    So: archive inside a folder, navigate into the folder in SFGetFile, and
    look at where the output actually landed.
    """
    stock = os.path.join(R.VMAC_HOME, args.system)
    bootimg = os.path.join(workdir, "boot-wd.hfv")
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock, appbin, bootimg,
         "--finder", "--data",
         f"{args.fixture}:{ARCHIVE_FOLDER}:archive.sit")

    icons = WD_ICONS.get(args.system)
    if icons is None:
        raise SystemExit(f"interactive: no Finder icon positions known for "
                         f"{args.system} — run once, look at wd-2-volume.png, "
                         f"and add them to WD_ICONS")
    mac = Mac(bootimg, args.emu, workdir)
    try:
        if mac.settle(os.path.join(args.outdir, ".settle.png"),
                      interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never reached the Finder")
        shot(mac, "wd-1-desktop.png")

        mac.click(*FINDER_VOLUME_ICON, double=True)       # open the boot volume
        time.sleep(4.0)
        shot(mac, "wd-2-volume.png")                      # Archives + macextract

        mac.click(*icons["app"], double=True)             # launch macextract
        time.sleep(args.launch_wait)
        shot(mac, "wd-3-sfgetfile.png")                   # at the volume root

        mac.click(*SF_SUBFOLDER_ROW, double=True)         # descend into Archives
        time.sleep(3.0)
        shot(mac, "wd-4-in-folder.png")                   # now inside it

        mac.click(*SF_FIRST_ROW)                          # the archive
        mac.key("Return")
        shot(mac, "wd-4b-destination.png")   # opens INSIDE Archives, not at /
        accept_destination(mac)
        mac.settle(os.path.join(args.outdir, ".settle.png"),
                   interval=5.0, quiet=EXTRACT_QUIET,
                   timeout=args.complete_timeout)
        shot(mac, "wd-5-complete.png")
        mac.key("Return")                                 # dismiss the alert
        time.sleep(2.0)
        mac.command_key("period")                         # quit to the Finder
        time.sleep(args.launch_wait)
        shot(mac, "wd-6-root-after.png")   # the ROOT: must NOT hold the output

        mac.click(*icons["folder"], double=True)          # open Archives
        time.sleep(5.0)
        shot(mac, "wd-7-folder-after.png") # the FOLDER: must hold the output
    finally:
        mac.close()

    # The verdict comes off the volume, not off wd-6 and wd-7. Those two
    # frames are aimed at Finder icons by coordinate, and on 2026-08-09
    # wd-7 photographed the System Folder — the volume's icons overlap at
    # the Finder's default spacing, so "the output is not in this window"
    # was true of a window nobody meant to open.
    want = expected_names(args.fixture, workdir)
    got = volume_names(os.path.join(workdir, "boot.hfv"))
    missing = sorted(n for n in want if (ARCHIVE_FOLDER,) + n not in got)
    at_root = sorted(n for n in want if n in got)
    print("interactive: the volume holds "
          + ", ".join(sorted(CD.mac_path(n) for n in got)))
    if missing:
        print(f"interactive: NOT inside {ARCHIVE_FOLDER}: "
              + ", ".join(CD.mac_path(n) for n in missing))
    if at_root:
        print("interactive: at the volume ROOT, where a working-directory "
              "mistake puts it: " + ", ".join(CD.mac_path(n) for n in at_root))
    ok = bool(want) and not missing and not at_root
    print("interactive: working directory " + ("HONOURED" if ok else "WRONG"))
    print("interactive: wd-6 is the volume root and wd-7 the archive's folder; "
          "the print above is what decides.")
    return ok


def phase_e2e(args, appbin, workdir, shot):
    """The user's whole story, in one boot, with the FINDER left in place.

    Everything else here runs the application as the boot shell, which is not
    how anyone uses it and which cannot answer two of the checklist items at
    all: the Finder has to exist for the application to be double-clicked, and
    it has to exist afterwards for an EXTRACTED application to be
    double-clicked. Standard File's Drive button needs a second volume, so one
    is mounted.

        launch from the Finder -> SFGetFile -> Drive (volume navigation) ->
        open -> progress dialog -> "Extraction complete." -> quit ->
        double-click the extracted application
    """
    if args.system not in FINDER_ICONS:
        raise SystemExit(f"interactive: no Finder icon geometry for "
                         f"{args.system} — boot it once with --e2e on a "
                         f"system that has some, look at e2e-2-volume.png, "
                         f"and add its icons to FINDER_ICONS")
    stock = os.path.join(R.VMAC_HOME, args.system)
    bootimg = os.path.join(workdir, "boot-e2e.hfv")
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock, appbin, bootimg,
         "--finder", "--data", f"{args.fixture}:archive.sit")
    # A second volume, so Drive has somewhere to go. Its contents do not
    # matter; that SFGetFile switches to it and back is the point.
    second = os.path.join(workdir, "second.dsk")
    R.make_floppy(second, "Second")

    mac = Mac(bootimg, args.emu, workdir, extra=(second,))
    try:
        if mac.settle(os.path.join(args.outdir, ".settle.png"),
                      interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never reached the Finder")
        shot(mac, "e2e-1-desktop.png")

        mac.click(*FINDER_VOLUME_ICON, double=True)      # open the boot volume
        time.sleep(4.0)
        shot(mac, "e2e-2-volume.png")

        mac.click(*FINDER_APP_ICON, double=True)         # launch macextract
        time.sleep(args.launch_wait)
        shot(mac, "e2e-3-sfgetfile.png")

        mac.click(*SF_DRIVE)                             # -> the other volume
        time.sleep(2.0)
        shot(mac, "e2e-4-other-volume.png")
        mac.click(*SF_DRIVE)                             # -> back again
        time.sleep(2.0)
        shot(mac, "e2e-5-back-to-boot.png")

        mac.click(*SF_FIRST_ROW)
        mac.key("Return")                                # Open
        shot(mac, "e2e-5b-destination.png")              # where do they go?
        accept_destination(mac)                          # beside the archive
        elapsed = mac.settle(os.path.join(args.outdir, ".settle.png"),
                             interval=5.0, quiet=EXTRACT_QUIET,
                             timeout=args.complete_timeout)
        shot(mac, "e2e-6-complete.png")
        mac.key("Return")                                # dismiss the alert
        time.sleep(2.0)

        # Cmd-. is Standard File's Cancel; the application's SFGetFile loop
        # ends on !reply.good, so this is how it quits back to the Finder.
        mac.command_key("period")
        time.sleep(args.launch_wait)
        shot(mac, "e2e-7-back-in-finder.png")

        mac.click(*FINDER_EXTRACTED_APPL, double=True)   # launch what we made
        time.sleep(args.launch_wait)
        shot(mac, "e2e-8-extracted-app-running.png")
    finally:
        mac.close()
    print(f"interactive: e2e extraction settled after "
          f"~{elapsed if elapsed is None else round(elapsed)}s of emulated "
          f"Mac Plus time")


# The "locate part N" alert (ALRT 131). Its default button is item 1,
# Find…, so that one is reached with Return and never needs a coordinate.
# Skip and Cancel do: DLOG-style arithmetic off mac/macextract.r, where the
# ALRT is at (top 90, left 80) and the DITL rects are {92,196,112,266} and
# {92,110,112,180}, giving the centres below. THEY MOVE IF THE ALERT DOES.
SEG_SKIP = (311, 192)
SEG_CANCEL = (225, 192)

# Rows in Standard File's list are 16 points apart; the first is SF_FIRST_ROW.
# calibrate() recomputes this for the booted system.
SF_SECOND_ROW = (SF_FIRST_ROW[0], SF_FIRST_ROW[1] + SF_ROW_HEIGHT)


def cut_into_parts(fixture, workdir, n=3, yenc=False, mimeseg=False):
    """Cut an archive into `n` StuffIt segment parts. Returns (bytes, name,
    [paths]) — the same split --segments uses, so both phases agree on what
    a part is.

    With `yenc`, `n` parts of a yEnc post instead, one a file, written by
    tests/harness/run_yenc.py's own writer (`parts`) and named for the
    fixture, as a newsreader saves a post a part (FORMATS.md, *yEnc*).

    With `mimeseg`, `n` message/partial files instead: the fixture as one
    base64 part of a message, cut by tests/harness/run_mime.py's own
    `partial_set` (what mpack -m writes), so the set's part search, its
    header check and the joined message's base64 walk all run (DECISIONS.md
    2026-12-23, *message/partial keeping what it needs*)."""
    if mimeseg:
        sys.path.insert(0, os.path.join(R.REPO, "tests", "harness"))
        import run_mime                                     # noqa: E402
        original = open(fixture, "rb").read()
        name = os.path.basename(fixture).encode("mac_roman")[:31]
        msg = run_mime.message(
            [(b'Content-Type: application/octet-stream; name="%s"\r\n' % name
              + b"Content-Transfer-Encoding: base64\r\n",
              run_mime.b64(original))])
        parts = []
        for i, blob in enumerate(run_mime.partial_set(msg, b"diskeject@example",
                                                      n)):
            p = os.path.join(workdir, "part%d.eml" % (i + 1))
            with open(p, "wb") as f:
                f.write(blob)
            parts.append(p)
        return original, name, parts
    if yenc:
        sys.path.insert(0, os.path.join(R.REPO, "tests", "harness"))
        import run_yenc                                     # noqa: E402
        original = open(fixture, "rb").read()
        name = os.path.basename(fixture).encode("mac_roman")[:31]
        parts = []
        for i, blob in enumerate(run_yenc.parts(original, n, name=name)):
            p = os.path.join(workdir, "part%d.yenc" % (i + 1))
            with open(p, "wb") as f:
                f.write(blob)
            parts.append(p)
        return original, name, parts
    sys.path.insert(0, os.path.join(R.REPO, "tools"))
    from synth_sitsplit import header, crc16_arc                 # noqa: E402

    original = open(fixture, "rb").read()
    name = os.path.basename(fixture).encode("mac_roman")[:31] or b"Joined"
    cuts = [len(original) * i // n for i in range(n)] + [len(original)]
    parts = []
    for i in range(n):
        p = os.path.join(workdir, "part%d" % (i + 1))
        with open(p, "wb") as f:
            f.write(header(i + 1, name, 0, len(original),
                           running=crc16_arc(original[:cuts[i + 1]])))
            f.write(original[cuts[i]:cuts[i + 1]])
        parts.append(p)
    return original, name, parts


def set_names(args, parts, workdir):
    """What the swap phases look for: the fixture's contents, or with
    --yenc or --mimeseg what the CLI writes from the same parts, joined as the
    application joins them (the decoded file, unwrapped if it is an
    envelope; `stage_as_seen`)."""
    if args.yenc or args.mimeseg:
        return expected_names(parts[0], workdir, parts=parts)
    return expected_names(args.fixture, workdir)


def drop_disk(mac, image):
    """Insert a disk image into the RUNNING emulator.

    Mini vMac's X11 build takes a disk at runtime through exactly one
    door — XDND — and there is no window manager or file manager on this
    display to drag from, so tools/vmac/xdnd_insert.c is the missing drag
    source. Built on demand into the emulator's own directory.
    """
    exe = os.path.join(R.VMAC_HOME, "xdnd_insert")
    src = os.path.join(HERE, "xdnd_insert.c")
    if not os.path.exists(exe) or os.path.getmtime(src) > os.path.getmtime(exe):
        subprocess.run(["cc", "-O2", "-o", exe, src, "-lX11"], check=True)
    r = subprocess.run([exe, image], env=dict(os.environ, DISPLAY=mac.dpy.name),
                       capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit(f"interactive: the drop failed: {r.stderr.strip()}")


def phase_diskswap(args, appbin, workdir, shot):
    """Does putting the disk in answer the question, without a click?

    The application asks for part 2. The part is on a floppy that is not
    in the machine. A person's answer is to put the disk in — and until
    now that did nothing: they still had to work through an alert about a
    disk already sitting in the drive.

    The walk inserts TWO disks. The first is a decoy holding no part of
    this set, and the alert must still be there afterwards; that is the
    negative control, and without it the phase could not tell "the
    application reacted to the right disk" from "the alert went away".
    Since v0.45.0 the question is Standard File's prompt line, compared
    alone (PART_PROMPT).
    The second holds parts 2 and 3, and nothing is clicked after it goes
    in. The phase ends on the joined archive's contents read back off the
    boot volume by name (`expected_names`), because "Extraction
    complete." is not evidence; names, not bytes, as phase_segments.
    """
    original, name, parts = cut_into_parts(args.fixture, workdir,
                                           yenc=args.yenc,
                                           mimeseg=args.mimeseg)

    bootimg = os.path.join(workdir, "boot-swap.hfv")
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"),
         os.path.join(R.VMAC_HOME, args.system), appbin, bootimg,
         "--data", f"{parts[0]}:archive.sit")
    decoy = os.path.join(workdir, "decoy.dsk")
    R.make_floppy(decoy, "Decoy", extras=[(parts[0], "not-the-one")])
    later = os.path.join(workdir, "later.dsk")
    R.make_floppy(later, "Later",
                  extras=[(parts[1], "part-two"), (parts[2], "zzz")])

    scratch = os.path.join(args.outdir, ".settle.png")
    elapsed, still_asking = None, None
    mac = Mac(bootimg, args.emu, workdir)      # neither floppy at boot
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        shot(mac, "swap-1-launched.png")

        mac.click(*SF_FIRST_ROW)               # archive.sit = part 1
        mac.key("Return")
        accept_destination(mac)                # onto the boot volume
        wait_for_alert(mac, scratch)
        shot(mac, "swap-2-locate.png")         # "Part 2 has not been found"
        # The prompt line, not the whole screen: since v0.45.0 the part is
        # asked for in Standard File, which shows any disk put in, so the
        # frame changes while the question stays (2026-11-17).
        asking = region_bytes(scratch, PART_PROMPT)
        if frame_mean(scratch, PART_PROMPT) > 0.97:
            raise SystemExit("interactive: no prompt where the part dialog "
                             "puts it; see swap-2-locate.png")

        # The decoy: a disk of this set's part 1, which is not what was
        # asked for. The alert must survive it.
        drop_disk(mac, decoy)
        time.sleep(8.0)
        mac.shot(scratch)
        still_asking = region_bytes(scratch, PART_PROMPT) == asking
        shot(mac, "swap-3-after-decoy.png")

        # The real one. Nothing is clicked from here on.
        drop_disk(mac, later)
        elapsed = mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                             timeout=args.complete_timeout)
        shot(mac, "swap-4-complete.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    # The joined archive's CONTENTS, as phase_segments reads them: the
    # application unwraps the joined file and deletes it, so looking for
    # it failed every run while the Mac was right (2026-11-17).
    want = set_names(args, parts, workdir)
    on_boot = volume_names(os.path.join(workdir, "boot.hfv"))
    missing = sorted(n for n in want if n not in on_boot)
    ok = bool(want) and not missing
    print(f"interactive: the decoy disk "
          + ("left the question up" if still_asking else "DISMISSED THE QUESTION"))
    print("interactive: the joined archive's contents on the boot volume: "
          + ("COMPLETE" if ok else
             "MISSING " + ", ".join(CD.mac_path(n) for n in missing)))
    if elapsed is not None:
        print(f"interactive: settled ~{elapsed:.0f}s after the disk went in")
    ok = ok and bool(still_asking)
    print("interactive: disk insertion " + ("HANDLED" if ok else "NOT HANDLED"))
    return ok


def image_open(mac, image):
    """Whether the emulator still holds `image` open. Mini vMac fcloses a
    disk's file when the Mac ejects it (vSonyEject0, OSGLUXWN.c), so this
    is the eject seen from outside the machine rather than inferred from
    a screenshot.

    The EMULATOR's files, not `mac.proc`'s: guard.spawn() runs it under
    timeout(1), whose own descriptors hold no image. Read off that pid
    from 2026-10-14 to 2026-12-19, every image read as closed, so
    --diskeject failed every run on "the application's disk: EJECTED" and
    could not fail on floppy A, and --abk's decoy always read ejected."""
    import macclock                                     # noqa: E402
    want = os.path.realpath(image)
    fd = "/proc/%d/fd" % macclock.emulator_pid(mac.proc)
    for n in os.listdir(fd):
        try:
            if os.path.realpath(os.readlink(os.path.join(fd, n))) == want:
                return True
        except OSError:
            pass
    return False


# The THIRD disk icon down the right edge of System 7's desktop, below the
# boot volume and Floppy B: where a dimmed Floppy A sits if it was ejected
# but left mounted. Measured off --diskeject's eject-5 frames, 2026-10-14:
# 0 pixels off the desktop's period-2 pattern with the unmount, 636 without.
DESK7_THIRD_DISK = (450, 126, 505, 172)


def off_pattern(png, rect):
    """Pixels in `rect` that break the desktop's period-2 pattern: 0 means
    nothing is drawn there."""
    px = subprocess.run(["convert", png, "-scale", "512x342!", "-depth", "8",
                         "gray:-"], capture_output=True, check=True).stdout
    x0, y0, x1, y1 = rect
    return sum(1 for y in range(y0, y1) for x in range(x0, x1)
               if px[y * 512 + x] != px[y * 512 + x + 2]
               or px[y * 512 + x] != px[(y + 2) * 512 + x])

def phase_diskeject(args, appbin, workdir, shot):
    """Is the disk the last part came from ejected before the alert asks?

    --diskswap keeps part 1 on the boot volume, which holds the
    application and so must never be ejected. Here part 1 is on a floppy
    of its own, as on a one-drive Mac: after it is read and part 2 is not
    beside it, the application should eject that floppy and say so, and
    the next disk going in should be the whole answer, with nothing
    clicked. The output goes to the boot volume.

    Three things are checked from outside: the boot image stays open
    (the application's disk is not ejected), floppy A's image is CLOSED
    while the alert is up (Mini vMac closes it on eject — a build without
    the eject leaves it open, which is the control), and the set's
    contents are on the boot volume afterwards.
    """
    original, name, parts = cut_into_parts(args.fixture, workdir,
                                           yenc=args.yenc,
                                           mimeseg=args.mimeseg)

    bootimg = os.path.join(workdir, "boot-eject.hfv")
    # System 3.0 reads no shell name (sys30.py), so there the application
    # is double-clicked out of the Finder, as --e2e does it.
    # The filler file puts the volume window in --e2e's layout (System
    # Folder, a file, the application), which FINDER_APP_ICON is measured
    # against: with two items the application sits one place to the left.
    # And on System 7 too, for the reverse reason: its Finder keeps running
    # beside the application, and what it shows at the end is the last
    # check — no dimmed "Floppy A" (eject-5-finder.png). System 6's Finder
    # shows no dimmed icon for an offline volume either way (measured
    # 2026-10-14, both builds), so that frame says nothing there.
    finder = args.system in ("Sys30.img", "Sys7.img")
    filler = os.path.join(workdir, "filler")
    with open(filler, "wb") as f:
        f.write(b"not part of any set\r")
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"),
         os.path.join(R.VMAC_HOME, args.system), appbin, bootimg,
         *(["--finder", "--data", f"{filler}:archive.sit"] if finder else []))
    flopa = os.path.join(workdir, "floppy-a.dsk")
    # "A ...": System 3.0 lists the invisible DeskTop file, and this must
    # sort above it to be the first row.
    part_one = "A part one"   # also the folder a several-root archive goes in
    R.make_floppy(flopa, "Floppy A", extras=[(parts[0], part_one)])
    flopb = os.path.join(workdir, "floppy-b.dsk")
    R.make_floppy(flopb, "Floppy B",
                  extras=[(parts[1], "Part two"), (parts[2], "Part three")])

    scratch = os.path.join(args.outdir, ".settle.png")
    elapsed, a_open, boot_open, ghost = None, None, None, None
    mac = Mac(bootimg, args.emu, workdir, extra=(flopa,))
    boot = os.path.join(workdir, "boot.hfv")       # Mac()'s private copy
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        if finder:
            mac.click(*FINDER_VOLUME_ICON, double=True)
            time.sleep(4.0)
            shot(mac, "eject-0-volume.png")
            mac.click(*FINDER_APP_ICON, double=True)
            time.sleep(args.launch_wait)
        # Launched by the Finder, Standard File opens on the application's
        # volume rather than on the floppy inserted last (eject-1).
        if finder and args.system == "Sys7.img":
            mac.click(*SF7_DESKTOP)             # no Drive button there
            time.sleep(2.0)
            mac.click(*SF_FIRST_ROW, double=True)   # "Floppy A"
            time.sleep(2.0)
        elif finder:
            mac.click(*SF_DRIVE)
            time.sleep(2.0)
        shot(mac, "eject-1-launched.png")       # Floppy A's listing

        mac.click(*SF_FIRST_ROW)                # "A part one"
        mac.key("Return")
        time.sleep(3.0)
        # Destination: the boot disk. System 7's SFPutFile has no Drive
        # button — the click lands on nothing, the output goes onto Floppy
        # A, and the eject then makes the Mac ask for it back (measured
        # 2026-10-13). There it is Desktop, then the volume's row, which
        # lists after "Floppy A". Both points off this phase's own
        # eject-2 frame.
        if args.system == "Sys7.img":
            mac.click(*SFPUT7_DESKTOP)
            time.sleep(2.0)
            mac.click(*SFPUT7_SECOND_ROW, double=True)
        else:
            mac.click(*SFPUT_DRIVE)
        time.sleep(2.0)
        shot(mac, "eject-2-destination.png")
        accept_destination(mac, pause=0.5)
        wait_for_alert(mac, scratch)
        time.sleep(3.0)
        shot(mac, "eject-3-alert.png")          # "Please insert the disk containing..."
        a_open = image_open(mac, flopa)
        boot_open = image_open(mac, boot)

        drop_disk(mac, flopb)                   # nothing clicked after this
        elapsed = mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                             timeout=args.complete_timeout)
        shot(mac, "eject-4-complete.png")
        if finder:
            mac.key("Return")                   # OK: the application quits
            time.sleep(15.0)
            shot(mac, "eject-5-finder.png")     # Floppy B, and no Floppy A
            if args.system == "Sys7.img":
                mac.shot(scratch)
                ghost = off_pattern(scratch, DESK7_THIRD_DISK)
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    want = set_names(args, parts, workdir)
    on_boot = volume_names(boot)
    # Since 2026-12-13 an archive with several root items is written into a
    # folder named after it, here part one's file (DECISIONS.md 2026-12-13,
    # *the folder around the root*): look there as well as at the root.
    missing = sorted(n for n in want if n not in on_boot
                     and (part_one,) + tuple(n) not in on_boot) \
        if want else ["?"]
    print("interactive: floppy A while the alert is up: "
          + ("STILL IN THE DRIVE" if a_open else "ejected"))
    print("interactive: the application's disk: "
          + ("still in" if boot_open else "EJECTED"))
    if missing:
        print("interactive: MISSING after the swap: "
              + ", ".join(CD.mac_path(n) for n in missing))
    if elapsed is not None:
        print(f"interactive: settled ~{elapsed:.0f}s after Floppy B went in")
    if ghost is not None:
        print("interactive: the Finder afterwards: "
              + ("a DIMMED FLOPPY A is left on the desktop (%d px)" % ghost
                 if ghost else "no Floppy A"))
    ok = (a_open is False) and bool(boot_open) and not missing and not ghost
    print("interactive: eject before asking " + ("WORKS" if ok else "FAILS"))
    return ok


def mac_forks(image, workdir):
    """{component tuple: (data, rsrc, type, creator)} of every file on an
    HFS image, each read through `hcopy -m` (MacBinary) and parsed here."""
    home = tempfile.mkdtemp(prefix="hfs-")
    env = dict(os.environ, HOME=home)
    got = {}
    try:
        if CD.hfs(env, "hmount", image).returncode != 0:
            raise SystemExit(f"interactive: {image} will not mount")
        for comps in CD.walk(env):
            mb = os.path.join(home, "f.bin")
            path = b":" + b":".join(c.encode("mac_roman") for c in comps)
            if CD.hfs(env, "hcopy", "-m", path, mb.encode()).returncode:
                continue
            b = open(mb, "rb").read()
            dl = int.from_bytes(b[83:87], "big")
            rl = int.from_bytes(b[87:91], "big")
            r0 = 128 + ((dl + 127) & ~127)
            got[comps] = (b[128:128 + dl], b[r0:r0 + rl], b[65:69], b[69:73])
        CD.hfs(env, "humount")
        return got
    finally:
        shutil.rmtree(home, ignore_errors=True)


# The part dialog's prompt, "Insert the disk with Part <N> of ...", as it
# sits under the list on System 6 (abk-3 and abk-4 frames, 2026-11-10).
PROMPT_LINE = (100, 284, 420, 302)


def set_type(image, name, kind, creator):
    """Give a file on an HFS image its type and creator."""
    home = tempfile.mkdtemp(prefix="hfs-")
    env = dict(os.environ, HOME=home)
    try:
        for a in (("hmount", image),
                  ("hattrib", "-t", kind, "-c", creator, ":" + name),
                  ("humount",)):
            if CD.hfs(env, *a).returncode:
                raise SystemExit(f"interactive: {' '.join(a)} failed")
    finally:
        shutil.rmtree(home, ignore_errors=True)


def whole_file(image, name, macbin):
    """Put a MacBinary's two forks, type and creator in the place of `name`."""
    with tempfile.TemporaryDirectory(prefix="whole-") as home:
        env = dict(os.environ, HOME=home)
        for a in (["hmount", image], ["hdel", ":" + name],
                  ["hcopy", "-m", macbin, ":" + name], ["humount"]):
            subprocess.run(a, env=env, check=True, capture_output=True)


def prompt_line(png):
    """The prompt line's pixels, 8-bit gray, at 512x342."""
    px = subprocess.run(["convert", png, "-scale", "512x342!", "-depth", "8",
                         "gray:-"], capture_output=True, check=True).stdout
    x0, y0, x1, y1 = PROMPT_LINE
    return b"".join(px[y * 512 + x0:y * 512 + x1] for y in range(y0, y1))


def diamond_set(args, setdir):
    """A Diamond set's disks as files of `setdir` -> their paths.
    `--diaset cut`: three disks, a folder Diamond 5.6 packed, cut up here as
    it cuts (tools/synth_diamond.py). `--diaset real`: the two it wrote."""
    import synth_diamond as S                              # noqa: E402
    fx = os.path.join(R.REPO, "fixtures")
    os.makedirs(setdir)
    if args.diaset == "real":
        disks = [open(os.path.join(fx, f"made-diamond-disk{i}.dia"),
                      "rb").read() for i in (1, 2)]
    else:
        disks = S.cut(open(os.path.join(fx, "made-diamond-stored.dia"),
                           "rb").read(), 70000)
        if len(disks) != 3:
            raise SystemExit(f"interactive: the set has {len(disks)} disks")
    out = []
    for i, b in enumerate(disks, 1):
        out.append(os.path.join(setdir, f"Packed.{i}"))
        open(out[-1], "wb").write(b)
    return out


# What a splitter's program types a piece as, the pieces it cut (fixtures/, of
# "Both forks" but for DiskDoubler's) and how many, and piece 2 of another file.
CUTSETS = {
    "asdg": ("SPLt", "SPLt", "made-asdg-both.%03d", 5, "made-asdg-long.002"),
    "splitit": ("FRAG", "SPLT", "made-splitit-both.%d", 5,
                "made-splitit-long.2"),
    "dd": ("DDSP", "DDAP", "ddtf-dd377ad.dd.%d", 2, "ddtf-ddpro411ad1.dd.2"),
    # In MacBinary, as SplitsVille left them: piece 1 is an application whose
    # resource fork is the program that joins the set.
    "splitsville": ("CHOP", "KDT2", os.path.expanduser(
        "~/.cache/macextract/specimens/splitsville/pieces/Both_forks@%d.bin"),
        3, "made-splitsville-long@2"),
}


def cut_set(args, setdir):
    """The pieces of one file the real program cut, as files of `setdir`
    called "Both forks" and the number it gave them -> their paths."""
    fx, count = CUTSETS[args.cutset][2:4]
    os.makedirs(setdir)
    out = []
    for i in range(1, count + 1):
        if args.cutset == "splitsville":
            b = open(fx % i, "rb").read()
            out.append(os.path.join(setdir, f"Both forks@{i}"))
            with open(out[-1], "wb") as f:
                f.write(b[128:128 + int.from_bytes(b[83:87], "big")])
            continue
        num = (fx % i).rpartition(".")[2]
        out.append(os.path.join(setdir, "Both forks." + num))
        shutil.copyfile(os.path.join(R.REPO, "fixtures", fx % i), out[-1])
    return out


def phase_abk(args, appbin, workdir, shot):
    """An Apple Backup set read across three floppies, one at a time.

    Each disk of a three-disk set (tests/harness/run_abk.py's synth_set: one file's
    resource fork runs across all three, so disk 2 holds nothing else) is
    on a 1.44 MB floppy of its own, every one holding a file called "Apple
    Backup Data", as the program wrote them. The set is opened on floppy A
    with the output on the boot disk; at the first "Insert the disk", a
    DECOY goes in — a real disk of another backup, the same name and type
    — and the alert must still be up after it (the control: without it,
    the phase could not tell "the right disk answered" from "any disk
    did"); then disk 2, then disk 3, nothing clicked after either. Every
    file is read back off the boot disk, both forks, type and creator,
    against the Linux CLI's extraction of the same set.

    With --diaset, a Diamond set instead, every disk's file called "Packed"
    and of Diamond's type. Its decoy is the set's own LAST disk, put in when
    disk 2 is wanted (cut), or a file of Diamond's type that is no disk of a
    set (real). What it cannot see: a wrong disk with the right two bytes,
    which nothing can (src/fmt_diamond_set.c).

    With --cutset, the pieces Split & Join, SplitIt!, SplitsVille or
    DiskDoubler cut a file into, one a floppy, each under its own name and type. The decoy is piece 2 of
    another file, of the same type and under the name asked for.
    """
    sys.path.insert(0, os.path.join(R.REPO, "tools"))
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tests", "harness"))
    import run_abk                                         # noqa: E402
    setdir = os.path.join(workdir, "abkset")
    if args.diaset:
        disks = diamond_set(args, setdir)
        names, code = ["Packed"] * len(disks), ("Pack", "Pack")
    elif args.cutset:
        disks = cut_set(args, setdir)
        names = [os.path.basename(d) for d in disks]
        code = CUTSETS[args.cutset][:2]
    else:
        run_abk.synth_set(setdir)
        disks = [os.path.join(setdir, f"Apple Backup Data {i}")
                 for i in (1, 2, 3)]
        names, code = ["Apple Backup Data"] * len(disks), None
    ref = os.path.join(workdir, "abk-ref")
    cli = os.path.join(R.REPO, "build", "rel", "macextract")
    subprocess.run([cli, "x", "-o", ref, disks[0]], check=True,
                   capture_output=True)
    listed = disks[0]
    if args.cutset == "dd":      # an archive was cut: what is in it comes out
        joined = os.path.join(workdir, "abk-joined")
        subprocess.run([cli, "x", "-nr", "-o", joined, disks[0]], check=True,
                       capture_output=True)
        listed = os.path.join(joined, "Both forks")
    lst = subprocess.run([cli, "l", listed], capture_output=True,
                         check=True).stdout.decode("utf-8")
    want = {}
    for line in lst.splitlines():
        f = line.split(None, 4)
        if len(f) == 5 and f[0] == "f":
            tc = f[3].encode("mac_roman")
            rel = f[4]
            d = open(os.path.join(ref, rel), "rb").read()
            rp = os.path.join(ref, rel + ".rsrc")
            r = open(rp, "rb").read() if os.path.exists(rp) else b""
            want[tuple(rel.split("/"))] = (d, r, tc[:4], tc[5:9])
    decoy_src = os.path.join(R.REPO, "fixtures", "abk-perfA-disk5.data")
    if args.diaset:
        decoy_src = disks[-1] if args.diaset == "cut" else \
            os.path.join(R.REPO, "fixtures", "made-diamond-lone.dia")
    elif args.cutset:
        decoy_src = os.path.join(R.REPO, "fixtures", CUTSETS[args.cutset][4])

    bootimg = os.path.join(workdir, "boot-abk.hfv")
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"),
         os.path.join(R.VMAC_HOME, args.system), appbin, bootimg)
    flops = []
    for i, d in enumerate(disks, 1):
        fp = os.path.join(workdir, f"backup-{i}.dsk")
        R.make_floppy(fp, f"Backup Disk {i}", extras=[(d, names[i - 1])],
                      size_kb=1440)
        if args.cutset == "splitsville":
            whole_file(fp, names[i - 1], CUTSETS[args.cutset][2] % i)
        elif code:
            set_type(fp, names[i - 1], *code)
        flops.append(fp)
    decoy = os.path.join(workdir, "decoy.dsk")
    R.make_floppy(decoy, "Other Backup", extras=[(decoy_src, names[1])],
                  size_kb=1440)
    if code:
        set_type(decoy, names[1], *code)

    scratch = os.path.join(args.outdir, ".settle.png")
    elapsed, still_asking, decoy_out = None, None, None
    mac = Mac(bootimg, args.emu, workdir, extra=(flops[0],))
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        shot(mac, "abk-1-launched.png")            # Backup Disk 1's listing
        mac.click(*SF_FIRST_ROW)                   # "Apple Backup Data"
        mac.key("Return")
        time.sleep(3.0)
        mac.click(*SFPUT_DRIVE)                    # to the boot disk
        time.sleep(2.0)
        shot(mac, "abk-2-destination.png")
        accept_destination(mac, pause=0.5)
        wait_for_alert(mac, scratch, timeout=args.complete_timeout)
        time.sleep(3.0)
        shot(mac, "abk-3-insert-2.png")            # "Insert the disk with Part 2"
        asking_png = os.path.join(workdir, "asking.png")
        shutil.copy(scratch, asking_png)

        drop_disk(mac, decoy)
        time.sleep(20.0)
        mac.shot(scratch)
        # The prompt line, not the frame: the dialog lists the decoy's
        # volume while it ejects it, so a whole frame changes whether or
        # not the question did (DECISIONS.md 2026-11-09, *the set's
        # identity that left*, the same dialog on the 512Ke).
        still_asking = (prompt_line(scratch) == prompt_line(asking_png)
                        and bool(prompt_line(asking_png).strip(b"\xff")))
        decoy_out = not image_open(mac, decoy)
        shot(mac, "abk-4-after-decoy.png")

        for i, fp in enumerate(flops[1:], 2):      # nothing clicked from here
            drop_disk(mac, fp)
            if i == len(flops):
                break
            wait_for_alert(mac, scratch, timeout=args.complete_timeout)
            time.sleep(3.0)
            shot(mac, f"abk-5-insert-{i + 1}.png")
        elapsed = mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                             timeout=args.complete_timeout)
        shot(mac, "abk-6-complete.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    got = mac_forks(os.path.join(workdir, "boot.hfv"), workdir)
    # Bytes 16..127 of a resource fork are what the Resource Manager stamps
    # per session (the file's name, measured here on the first run), masked
    # by every emulator check: tools/vmac_check.py, mask_reserved, which
    # leaves a fork alone unless its own header makes the range padding.
    sys.path.insert(0, os.path.join(R.REPO, "tools"))
    from vmac_check import mask_reserved                   # noqa: E402
    masked = sum(1 for w in want.values()
                 if len(w[1]) > 16 and mask_reserved(w[1]) != w[1])
    want = {k: (w[0], mask_reserved(w[1]), w[2], w[3])
            for k, w in want.items()}
    got = {k: (g[0], mask_reserved(g[1]), g[2], g[3])
           for k, g in got.items()}
    ok = True
    for comps, w in sorted(want.items()):
        hits = [g for c, g in got.items() if c[-len(comps):] == comps]
        if len(hits) != 1:
            print(f"interactive: {'/'.join(comps)}: {len(hits)} on the disk")
            ok = False
        elif hits[0] != w:
            g = hits[0]
            print(f"interactive: {'/'.join(comps)}: data {len(g[0])}/"
                  f"{len(w[0])} rsrc {len(g[1])}/{len(w[1])} "
                  f"type {g[2]!r}/{w[2]!r} creator {g[3]!r}/{w[3]!r}")
            for k, fork in ((0, "data"), (1, "rsrc")):
                a, b = g[k], w[k]
                if a != b:
                    i = next((i for i in range(min(len(a), len(b)))
                              if a[i] != b[i]), min(len(a), len(b)))
                    n = sum(1 for x, y in zip(a, b) if x != y)
                    print(f"interactive:   {fork} first differs at {i} "
                          f"(0x{i:x}), {n} bytes differ; got "
                          f"{a[i:i + 8].hex()} want {b[i:i + 8].hex()}")
                    with open(os.path.join(args.outdir, "abk-got-" + fork),
                              "wb") as f:
                        f.write(a)
            ok = False
    print("interactive: the decoy "
          + ("left the alert up" if still_asking else "DISMISSED THE ALERT")
          + (", and was ejected" if decoy_out else ", and is STILL IN"))
    print(f"interactive: {len(want)} files, both forks, type and creator "
          + ("BYTE-EXACT" if ok else "WRONG")
          + f" ({masked} resource fork(s) with bytes 16..127 masked)")
    if elapsed is not None:
        print(f"interactive: settled ~{elapsed:.0f}s after the last disk went in")
    return ok and bool(still_asking)


def read_joined(image, name, workdir):
    """The joined archive off an HFS image, or None. MacRoman throughout:
    the volume holds names like `StuffIt Expander™`, and a `text=True`
    decode of a listing raises on those — on the path that only runs when
    the run has already failed."""
    out = os.path.join(workdir, "joined-read.bin")
    home = tempfile.mkdtemp(prefix="hfs-")
    env = dict(os.environ, HOME=home)
    try:
        if CD.hfs(env, "hmount", image).returncode != 0:
            return None
        got = CD.hfs(env, "hcopy", "-r", b":" + name, out.encode())
        if got.returncode != 0:
            # `-a`: this line runs only when the file was NOT found, so a
            # listing that hides an invisible file is misleading exactly
            # when it is read (2026-09-23).
            listing = CD.hfs(env, "hls", "-a", "-l").stdout.decode("mac_roman")
            print("interactive: not on the volume, which holds:\n" + listing)
        CD.hfs(env, "humount")
        return open(out, "rb").read() if got.returncode == 0 else None
    finally:
        shutil.rmtree(home, ignore_errors=True)


def build_named_set(kind, workdir, fixture):
    """A set whose parts are placed by NAME, and the one file it must
    produce. Both schemes are given ONE payload on purpose: the check at
    the end is a byte comparison, and one file can be compared without
    walking a tree off an HFS volume.

    **`zip` needs a fixture larger than 64 KB.** `zip -s 64k` marks the
    archive as split whatever its size, so a smaller payload produces one
    `Aset.zip` and no `Aset.z01` at all — a one-part set the application
    correctly refuses with *"Parts missing."* That photographs as an application bug and is an
    invocation error; it cost a run on 2026-09-23.
    `fixtures/derived-xmasbeeps.sit` (286 KB) is what this is driven with.
    `split` has no such floor: it cuts any payload into three.
    """
    d = os.path.join(workdir, "namedset")
    os.makedirs(d, exist_ok=True)
    blob = open(fixture, "rb").read()
    # The stem begins with "A" so that the first part is the FIRST ROW of
    # Standard File whatever else is on the volume. The boot volume's root
    # holds an invisible `Desktop` file, and a set called Set.z01 sorts
    # AFTER it: the first version of this clicked row one, opened Desktop,
    # and the application said the file could not be extracted — which it
    # cannot, entirely correctly. A harness bug that photographs as an
    # application bug, which is the shape this directory keeps meeting.
    if kind == "zip":
        shutil.copyfile(fixture, os.path.join(d, "payload.bin"))
        R.sh("zip", "-q", "-0", "-s", "64k", os.path.join(d, "Aset.zip"),
             "payload.bin", cwd=d)
        os.remove(os.path.join(d, "payload.bin"))
        parts = sorted(glob.glob(os.path.join(d, "Aset.z*")))
        return parts, b"payload.bin", blob
    if kind == "rar":
        # RAR 1.51's own set of four, the first part a DOS program, whatever
        # `fixture` is.
        fx = os.path.join(R.REPO, "fixtures", "made-rar151-sfxvol.")
        parts = []
        for ext in ("exe", "r00", "r01", "r02"):
            parts.append(os.path.join(d, "Aset." + ext))
            shutil.copyfile(fx + ext, parts[-1])
        return parts, None, None
    if kind in ("rar3", "rar5"):
        # RAR 3.93's and 6.24's sets of three, by the name they gave them.
        parts = []
        for n in (1, 2, 3):
            parts.append(os.path.join(d, "Aset.part%d.rar" % n))
            shutil.copyfile(os.path.join(R.REPO, "fixtures", "made-r%s-vol.part%d.rar"
                                         % (kind[3], n)), parts[-1])
        return parts, None, None
    cut = (len(blob) + 2) // 3
    parts = []
    for i in range(3):
        p = os.path.join(d, "Ablob.%03d" % (i + 1))
        with open(p, "wb") as f:
            f.write(blob[i * cut:(i + 1) * cut])
        parts.append(p)
    return parts, b"Ablob", blob


def volume_entries(image, ignore=()):
    """Every NAME at the root of <image>, minus the Finder's own and
    <ignore>. The entry set three phases compare against what the
    application should have written.

    Extracted 2026-09-23 from `phase_wrapped`, `phase_chain` and
    `phase_named`, which held three copies of it. Two things follow from
    having one:

    - **`walkprobe.py` can grade it.** The copies could not be graded by
      anything: each was inline in a phase that drives an emulator, so
      "these select by a name they chose themselves, so `-a` is
      harmless" was a reading of the code rather than a measurement.
      Three of the nine ungraded listers become one graded walk.
    - **the `Icon\r` bug is fixed once.** All three called
      `splitlines()`, which splits on a carriage return as well — and a
      CR is a legal HFS filename character, the last one of `Icon\r`.
      `hdir` prints it verbatim, so a custom folder icon arrived as a
      name cut in half. The same defect the two Compact Pro walks had,
      in a different spelling.
    """
    home = tempfile.mkdtemp(prefix="hfs-")
    env = dict(os.environ, HOME=home)
    try:
        if CD.hfs(env, "hmount", image).returncode != 0:
            return set()
        listing = CD.hfs(env, "hdir", "-a", ":").stdout
        CD.hfs(env, "humount")
    finally:
        shutil.rmtree(home, ignore_errors=True)
    drop = set(ignore) | FINDER_OWN
    got = set()
    # split on b"\n" alone: splitlines() would cut `Icon\r` in two.
    for raw in listing.split(b"\n"):
        m = LISTING_DATE_B.search(raw)
        if not m:
            continue
        nm = m.group(1).decode("mac_roman", "replace")
        if nm not in drop:
            got.add(nm)
    return got


def phase_wrapped(args, appbin, workdir, shot):
    """A set whose parts are each in their own envelope — Archive.sit.1.hqx,
    which is how one was actually downloaded.

    Every part is BinHex- or MacBinary-wrapped, under names that say
    nothing, and the one the user opens is part 1. The application has to
    take the envelope off THAT, notice the result is a segment, go back to
    the folder the user's file came from, look inside the other envelopes
    for the missing parts, decode them next to the output, join, and tidy
    up after itself. The check is the archive's own contents, against the
    Linux CLI on the same set.
    """
    sys.path.insert(0, os.path.join(R.REPO, "tools"))
    import synth_wrapped as W                                # noqa: E402
    from synth_sitsplit import header, crc16_arc             # noqa: E402

    original = open(args.fixture, "rb").read()
    inner = os.path.basename(args.fixture).encode("mac_roman")[:31]
    d = os.path.join(workdir, "wrapped")
    os.makedirs(d, exist_ok=True)
    cuts = [0, len(original) // 3, 2 * len(original) // 3, len(original)]
    raw = []
    for i in range(3):
        p = os.path.join(d, "raw%d" % (i + 1))
        with open(p, "wb") as f:
            f.write(header(i + 1, inner, 0, len(original),
                           running=crc16_arc(original[:cuts[i + 1]])))
            f.write(original[cuts[i]:cuts[i + 1]])
        raw.append(p)
    # Part 1 in BinHex and named to sort first; the others in different
    # envelopes under names that resemble nothing.
    W.wrap_file(raw[0], d, "hqx", dest_name="Apart.sit.1")
    W.wrap_file(raw[1], d, "bin", dest_name="zzz-download")
    W.wrap_file(raw[2], d, "hqx", dest_name="Other.9")
    onvol = ["Apart.sit.1.hqx", "zzz-download.bin", "Other.9.hqx"]

    data = []
    for n in onvol:
        data += ["--data", f"{os.path.join(d, n)}:{n}"]
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"),
         os.path.join(R.VMAC_HOME, args.system), appbin,
         os.path.join(workdir, "boot-wrapped.hfv"), *data)

    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(os.path.join(workdir, "boot-wrapped.hfv"), args.emu, workdir)
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        shot(mac, "wrapped-1-sfgetfile.png")
        mac.click(*SF_FIRST_ROW)                 # Apart.sit.1.hqx
        mac.key("Return")
        accept_destination(mac)
        mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                   timeout=args.complete_timeout)
        shot(mac, "wrapped-2-complete.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    got = {n for n in volume_entries(os.path.join(workdir, "boot.hfv"),
                                     ignore={"System Folder", "MacExtract"}
                                     | set(onvol))
           if not n.startswith("StuffIt Expander")}

    # The reference CLI, same binary and same guard as phase_chain: this
    # named `build/dev` until 2026-09-03, which nothing builds and which
    # `make clean` (rm -rf build) removes, so the phase died on a
    # traceback for anyone who had run `./ci.sh` and nothing else.
    if not os.path.exists(CD.CLI):
        print(f"interactive: no CLI at {CD.CLI} — run `make BUILD=build/rel`")
        return False
    ref = os.path.join(workdir, "_cli")
    os.makedirs(ref, exist_ok=True)
    R.sh(CD.CLI, "x", "-o", ref, os.path.join(d, "Apart.sit.1.hqx"))
    want = set(os.listdir(ref))
    left = [g for g in got if g.startswith("MacExtract part")]
    ok = got == want and not left
    print(f"interactive: the volume holds {sorted(got)}")
    print(f"interactive: the Linux CLI gives {sorted(want)}")
    print("interactive: " + ("MATCH" if got == want else "MISMATCH")
          + ("; decoded parts left behind: %s" % left if left
             else "; nothing of ours left behind"))
    return ok


def phase_wrapped_set(args, appbin, workdir, shot):
    """A Compact Pro set or a spanned zip whose FIRST part is in an envelope
    (`--wrapped-set cpt|zip`), the other parts plain files beside it.

    The envelope's peek names the layer under it (src/unc_peek.c) and the
    release keeps what that layer needs; a set's own shell code is one of
    those (mac/release_plan.inc.c). Until 2026-12-23 it was not for these
    two: the layer sniffed as a set, the code was not in the bundle, and the
    file ended in "Memory is too broken up" with the decoded part left on
    the volume. The check is the archive's contents against the Linux CLI
    on the unwrapped set. CANNOT SEE: parts that are themselves wrapped
    (phase_wrapped's StuffIt case, which the peek does not name), or a set
    whose later parts are on another disk.
    """
    sys.path.insert(0, os.path.join(R.REPO, "tools"))
    import synth_wrapped as W                                # noqa: E402
    kind = args.wrapped_set
    d = os.path.join(workdir, "wset")
    raw = os.path.join(workdir, "raw")
    os.makedirs(d)
    os.makedirs(raw)
    if kind == "zip":
        import synth_zipsplit as Z                           # noqa: E402
        _src, parts, _whole = Z.case_stored(raw)
        for p in parts[1:]:
            shutil.copy(p, os.path.join(d, os.path.basename(p)))
        W.wrap_file(parts[0], d, "hqx")
        cli_arg = parts[-1]
    elif kind == "rar":
        # RAR 1.51's set of four, its first part a DOS program.
        parts = build_named_set("rar", workdir, args.fixture)[0]
        for p in parts[1:]:
            shutil.copy(p, os.path.join(d, os.path.basename(p)))
        W.wrap_file(parts[0], d, "hqx")
        cli_arg = parts[0]
    else:
        import synth_cptsplit as C                           # noqa: E402
        parts = C.write_set(args.fixture, raw, 24576, base="Set.cpt")
        for p, n in zip(parts[1:], ("middle-bit", "third-piece", "LAST.BIT")):
            shutil.copy(p, os.path.join(d, n))
        W.wrap_file(parts[0], d, "hqx", dest_name="Apart.cpt.1")
        cli_arg = parts[0]
    onvol = sorted(os.listdir(d))
    data = []
    for n in onvol:
        data += ["--data", f"{os.path.join(d, n)}:{n}"]
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"),
         os.path.join(R.VMAC_HOME, args.system), appbin,
         os.path.join(workdir, "boot-wset.hfv"), *data)

    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(os.path.join(workdir, "boot-wset.hfv"), args.emu, workdir)
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        shot(mac, "wset-1-sfgetfile.png")
        mac.click(*SF_FIRST_ROW)      # the enveloped part sorts first
        mac.key("Return")
        accept_destination(mac)
        mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                   timeout=args.complete_timeout)
        shot(mac, "wset-2-complete.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    got = {n for n in volume_entries(os.path.join(workdir, "boot.hfv"),
                                     ignore={"System Folder", "MacExtract"}
                                     | set(onvol))
           if not n.startswith("StuffIt Expander")}
    if not os.path.exists(CD.CLI):
        print(f"interactive: no CLI at {CD.CLI} — run `make BUILD=build/rel`")
        return False
    ref = os.path.join(workdir, "_cli")
    os.makedirs(ref)
    cli = subprocess.run([CD.CLI, "x", "-o", ref, cli_arg],
                         capture_output=True)
    want = set(os.listdir(ref))
    if kind == "rar":
        # Several files: in a folder of the set's name, their bytes compared.
        got = {n for n in want
               if (read_forks(os.path.join(workdir, "boot.hfv"),
                              b"Aset:" + n.encode(), workdir) or (None,))[0]
               == open(os.path.join(ref, n), "rb").read()}
    print(f"interactive: the volume holds {sorted(got)}")
    print(f"interactive: the Linux CLI gives {sorted(want)}")
    ok = got == want and bool(want) and cli.returncode == 0
    print("interactive: " + ("MATCH" if ok else "MISMATCH"))
    return ok


def phase_chain(args, appbin, workdir, shot):
    """Does the application take ALL the envelope layers off?

    A real download is chained — Archive.sit.hqx — and until 2026-08-14
    this application took one layer off and stopped, leaving the user to
    open the result again. README.md promised otherwise the whole time.
    So this drives the chain through the real UI and compares the NAMES
    on the volume against what the Linux CLI produces from the same file,
    which has always recursed. The intermediate must be gone too: a
    passing name set with `boogers152.sit` still sitting there would mean
    the layers came off and the litter did not.
    """
    onmac = "Achain" + os.path.splitext(args.fixture)[1]
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"),
         os.path.join(R.VMAC_HOME, args.system), appbin,
         os.path.join(workdir, "boot-chain.hfv"),
         "--data", f"{args.fixture}:{onmac}")
    bootimg = os.path.join(workdir, "boot-chain.hfv")

    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(bootimg, args.emu, workdir)
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        shot(mac, "chain-1-sfgetfile.png")
        mac.click(*SF_FIRST_ROW)
        mac.key("Return")
        accept_destination(mac)
        mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                   timeout=args.complete_timeout)
        shot(mac, "chain-2-complete.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    # What the Mac ended up with, at the root of the volume it wrote to.
    # `Desktop` was in this ignore set by hand until 2026-09-23;
    # `volume_entries` drops the whole of FINDER_OWN, which also covers
    # the `Desktop DB`/`Desktop DF` a later System writes instead.
    got = {n for n in volume_entries(
               os.path.join(workdir, "boot.hfv"),
               ignore={"System Folder", "StuffIt Expander\u2122 4.0.1 Folder",
                       "MacExtract", onmac})
           if not n.startswith("StuffIt Expander")}

    # What the Linux CLI makes of the same file, recursion and all. The
    # same binary every other reference in this file uses: this named
    # `build/dev` until 2026-08-27, which nothing here builds, so the
    # phase died on a traceback for anyone who had run `./ci.sh` and
    # nothing else.
    if not os.path.exists(CD.CLI):
        print(f"interactive: no CLI at {CD.CLI} — run `make BUILD=build/rel`")
        return False
    ref = os.path.join(workdir, "_cli")
    os.makedirs(ref, exist_ok=True)
    # A resource fork is part of the file on the Mac and a NAME.rsrc beside
    # it from the CLI by default, so every chain ending in a file with one
    # read MISMATCH until 2026-11-03. Hidden forks are `._NAME`, left out.
    # Not R.sh: a CLI that exits 1 raised there, and the Mac's volume was
    # never listed (2026-11-07, a folder named like the layer above it,
    # which the CLI also fails on). Its exit is printed instead.
    cli = subprocess.run([CD.CLI, "x", "--forks", "hidden", "-o", ref,
                          args.fixture], capture_output=True)
    if cli.returncode:
        print(f"interactive: the Linux CLI exited {cli.returncode}")
    want = {n for n in os.listdir(ref) if not n.startswith("._")}

    # A reference that failed is no reference: on 2026-11-07 a CLI that
    # left only the intermediate and a Mac that did the same read MATCH.
    ok = got == want and cli.returncode == 0
    print(f"interactive: after the chain, the volume holds {sorted(got)}")
    print(f"interactive: the Linux CLI produces           {sorted(want)}")
    # And the BYTES, every file under those names (2026-11-11): a name
    # set cannot see a layer that came off empty or short. Data forks
    # only; a file the CLI gives a `._` fork is counted and not compared.
    onvol = mac_forks(os.path.join(workdir, "boot.hfv"), workdir)
    seen, bad, nrsrc = set(), [], 0
    for top, dirs, files in os.walk(ref):
        for f in files:
            if f.startswith("._"):
                nrsrc += 1
                continue
            rel = os.path.relpath(os.path.join(top, f), ref)
            comps = tuple(rel.split(os.sep))
            seen.add(comps)
            mine = onvol.get(comps)
            if mine is None or mine[0] != open(os.path.join(top, f),
                                                "rb").read():
                bad.append(rel + (" missing" if mine is None else
                                  f" {len(mine[0])} B, want "
                                  f"{os.path.getsize(os.path.join(top, f))}"))
    extra = [":".join(c) for c in onvol if c[0] in want and c not in seen]
    print(f"interactive: {len(seen) - len(bad)}/{len(seen)} data forks "
          f"byte-exact" + (f", {nrsrc} resource forks not compared"
                           if nrsrc else "")
          + (f"; extra on the Mac: {extra[:5]}" if extra else ""))
    for b in bad[:10]:
        print(f"interactive:   DIFFERS {b}")
    ok = ok and not bad and not extra
    left = sorted(got - want)
    print("interactive: " + ("MATCH" if ok else "MISMATCH")
          + (" — and the intermediate is gone" if not left
             else f" — left on the volume and not by the CLI: {left}"))
    return ok


def phase_named(args, appbin, workdir, shot):
    """The two schemes that are placed by FILENAME, on the Mac.

    Compact Pro and StuffIt sets are found by header, so run.py can drive
    them under any names at all. These two cannot be: a spanned zip part
    proves nothing about itself unless it is the first or last, and a
    .NNN split part proves nothing anywhere. The names ARE the scheme, so
    the parts have to reach the Mac under their real ones — which the
    autotest cannot do, since it opens a file called `archive.sit`. Hence
    Standard File, where the name comes from the user.

    Ends on a byte comparison, not a screenshot: the one file the set
    must produce is read back off the volume the Mac wrote to.

    With `--named-floppy` the parts the join reaches LAST go on a second
    floppy instead, so the folder scan misses them and the part dialog is
    switched to that floppy, where they are found by NAME (SegScanFamily
    from the dialog). A zip keeps `.z01` and `.zip` on the boot volume —
    the count is read from the `.zip` before the join, and nothing asks
    for it — and moves `.z02` on; a split keeps `.001` and `.002` and moves
    `.003`, asked for because `.002` is as long as `.001`. What it cannot
    see: a part asked for by the dialog that the scan of the folder
    BESIDE the archive would have found, since every part either is
    there or is on the floppy.
    """
    parts, outname, expect = build_named_set(args.named, workdir, args.fixture)
    if args.named_floppy:
        later = (parts[1:-1] if args.named == "zip" else parts[2:])
    else:
        later = []
    for_each = []
    for p in parts:
        if p not in later:
            for_each += ["--data", f"{p}:{os.path.basename(p)}"]
    bootimg = os.path.join(workdir, "boot-named.hfv")
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"),
         os.path.join(R.VMAC_HOME, args.system), appbin, bootimg, *for_each)
    extra = ()
    if later:
        if args.system == "Sys7.img":
            raise SystemExit("interactive: --named-floppy walks Drive, which "
                             "System 7 relabels Desktop; run it on System 3.0 "
                             "or 6.0.8")
        partsdsk = os.path.join(workdir, "parts.dsk")
        R.make_floppy(partsdsk, "Parts",
                      extras=[(p, os.path.basename(p)) for p in later])
        extra = (partsdsk,)
        print("interactive: on the Parts floppy: "
              + ", ".join(os.path.basename(p) for p in later))

    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(bootimg, args.emu, workdir, extra=extra)
    elapsed = None
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        shot(mac, f"named-{args.named}-1-sfgetfile.png")
        if later:
            # Standard File opens on the last-inserted volume, the floppy
            # (phase_segments says what assuming otherwise cost).
            mac.click(*SF_DRIVE)
            time.sleep(2.0)
            shot(mac, f"named-{args.named}-1b-boot-volume.png")
        # Sorted case-insensitively, the first row is the FIRST part —
        # Set.z01 or Blob.001 — which is deliberately not the one that
        # carries the count in either scheme.
        mac.click(*SF_FIRST_ROW)
        mac.key("Return")
        shot(mac, f"named-{args.named}-2-destination.png")
        accept_destination(mac)
        if args.named.startswith("rar"):
            # A set in one folder: a percentage. One whose last part is on the
            # floppy: "Part <N>   <N>K extracted" and a barber pole, whose
            # stripes have to have moved.
            # Only the -1x emulators take a Macintosh's time over it.
            time.sleep(12.0 if args.emu.endswith("-1x") else 0.0)
            seen = []
            for i in range(24):
                name = f"named-{args.named}-2a-reading{i:02d}.png"
                shot(mac, name)
                bar = subprocess.run(
                    ["convert", os.path.join(args.outdir, name), "-crop",
                     "190x14+89+134", "rgb:-"], check=True,
                    capture_output=True).stdout
                seen.append(bar)
                time.sleep(0.1)
            runs = [i for i in range(24) if i and seen[i] != seen[i - 1]]
            print(f"interactive: the bar over 24 frames: {len(set(seen))} "
                  f"drawings, changed at frames {runs}")
            # The pole has four. A set in one folder may be small enough to be
            # done by now, so its count is only printed.
            if later and len(set(seen)) < 3:
                raise SystemExit("interactive: the barber pole stands still")
        # RAR's last part is found on the floppy unasked: it is mounted.
        if later and not args.named.startswith("rar"):
            time.sleep(10.0)
            shot(mac, f"named-{args.named}-2b-asked.png")
            mac.click(*PART_DRIVE)           # over to the Parts floppy
        if (args.named == "split" and os.path.getsize(parts[-1])
                == os.path.getsize(parts[-2])):
            # A last part as long as the one before it may not be the last
            # (derived-xmasbeeps.sit cuts into 3 x 95,408, derived-Downer.sit
            # into 3 x 1,408), so part 4 is asked for (seg_need), on the
            # floppy or beside the others; Cancel says it ends. Asked only
            # after --later until 2026-11-23, and segcheck's split-named
            # failed on the question it did not answer.
            mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                       timeout=args.complete_timeout)
            shot(mac, f"named-{args.named}-2c-next-part.png")
            mac.click(*PART_CANCEL)
        elapsed = mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                             timeout=args.complete_timeout)
        shot(mac, f"named-{args.named}-3-complete.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    # What the joined set produced, compared against the Linux CLI on the
    # same parts. NOT "is the joined file on the volume": since 2026-08-14
    # the application unwraps what it joins, so a set whose payload is an
    # archive — which both of these are — leaves that archive's CONTENTS
    # behind and deletes the archive. This phase checked for the file and
    # failed the day the loop landed; the application was right and the
    # expectation was a day old.
    onvol = {os.path.basename(p) for p in parts}
    got = {n for n in volume_entries(os.path.join(workdir, "boot.hfv"),
                                     ignore={"System Folder", "MacExtract"}
                                     | set(onvol))
           if not n.startswith("StuffIt Expander")}

    # The reference CLI, same binary and same guard as phase_chain — see
    # phase_wrapped for what the old `build/dev` path cost.
    if not os.path.exists(CD.CLI):
        print(f"interactive: no CLI at {CD.CLI} — run `make BUILD=build/rel`")
        return False
    ref = os.path.join(workdir, "_cli")
    os.makedirs(ref, exist_ok=True)
    # Hidden forks, as phase_chain: a visible `.rsrc` sidecar is a name the
    # Mac never writes, so a payload with a resource fork read MISMATCH
    # (first seen 2026-11-08, the split of derived-xmasbeeps.sit).
    R.sh(CD.CLI, "x", "--forks", "hidden", "-o", ref, parts[0])
    want = {n for n in os.listdir(ref) if not n.startswith("._")}
    if args.named.startswith("rar"):
        # Several files: in a folder of the set's name, their bytes compared.
        want = {n for n in want if os.path.isfile(os.path.join(ref, n))}
        top = b"Aset:" if args.named == "rar" else b"Aset.part1:"
        got = {n for n in want
               if (read_forks(os.path.join(workdir, "boot.hfv"),
                              top + n.encode(), workdir) or (None,))[0]
               == open(os.path.join(ref, n), "rb").read()}
    ok = got == want
    print(f"interactive: the volume holds {sorted(got)}")
    print(f"interactive: the Linux CLI gives {sorted(want)}")
    print("interactive: " + ("MATCH" if ok else "MISMATCH")
          + f" for the {args.named} set")
    if elapsed is not None:
        print(f"interactive: settled ~{elapsed:.0f}s after opening part 1")
    return ok


def phase_segments(args, appbin, workdir, shot):
    """The segmented-archive dialog: can a person actually find part 2?

    run.py proves the JOIN, but only through the autotest build, which has
    no user and does not compile SegAskUser at all — every part in those
    runs was found by the folder scan. This is the other half: part 1 sits
    alone on the boot volume and the rest are on a second floppy, so the
    scan must fail and the alert must come up.

    Since v0.45.0 the walk is the one a person takes: the part dialog
    (Standard File's Open with a prompt) is switched to the floppy, which
    it scans, and finds both missing parts there by content.

    Unlike the other phases this one does not end at a screenshot: the
    boot volume is read back afterwards and the joined file compared,
    byte for byte, against the archive the parts were cut from. A
    screenshot of "Extraction complete." is not evidence that the bytes
    are right.
    """
    import struct
    sys.path.insert(0, os.path.join(R.REPO, "tools"))
    from synth_sitsplit import header, HEAD, crc16_arc       # noqa: E402

    original = open(args.fixture, "rb").read()
    name = os.path.basename(args.fixture).encode("mac_roman")[:31] or b"Joined"
    cuts = [0, len(original) // 3, 2 * len(original) // 3, len(original)]
    parts = []
    for i in range(3):
        p = os.path.join(workdir, "part%d" % (i + 1))
        with open(p, "wb") as f:
            f.write(header(i + 1, name, 0, len(original),
                           running=crc16_arc(original[:cuts[i + 1]])))
            f.write(original[cuts[i]:cuts[i + 1]])
        parts.append(p)

    # Part 1 alone on the boot volume; parts 2 and 3 on a floppy, under
    # names that resemble neither the archive nor each other. Sorted by
    # the Finder they read "part-two", then "zzz", so the WRONG one (part
    # 3) is the second row and the right one is the first.
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"),
         os.path.join(R.VMAC_HOME, args.system), appbin,
         os.path.join(workdir, "boot-interactive.hfv"),
         "--data", f"{parts[0]}:archive.sit")
    bootimg = os.path.join(workdir, "boot-interactive.hfv")
    partsdsk = os.path.join(workdir, "parts.dsk")
    R.make_floppy(partsdsk, "Parts",
                  extras=[(parts[1], "part-two"), (parts[2], "zzz")])

    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(bootimg, args.emu, workdir, extra=(partsdsk,))
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        shot(mac, "seg-1-launched.png")

        # Standard File opens on the LAST-INSERTED volume, which is the
        # Parts floppy, not the boot disk. The first version of this phase
        # assumed otherwise and opened "part-two" — so the app asked for
        # part 1, entirely correctly, and the screenshot looked like a bug
        # in the application. Drive first, and photograph the result before
        # clicking a row.
        mac.click(*SF_DRIVE)                 # -> the boot volume
        time.sleep(2.0)
        shot(mac, "seg-2-boot-volume.png")

        mac.click(*SF_FIRST_ROW)             # archive.sit = part 1
        mac.key("Return")
        accept_destination(mac)              # onto the boot volume
        time.sleep(10.0)
        shot(mac, "seg-3-asked.png")         # part 2 is not beside part 1

        # Since v0.45.0 the part is asked for in Standard File's Open with a
        # prompt (mac/macextract_partdlg.r), and the dialog scans whatever
        # folder it is shown: switching it to the Parts floppy is the whole
        # answer. Part 2 is found there and the dialog closes by itself,
        # and part 3 with it, from the same scan — so the wrong part this
        # phase used to offer first is never asked for. Drive sits where
        # Standard File's own Open dialog has it; System 7 relabels it
        # Desktop, which this walk does not take.
        if args.system == "Sys7.img":
            raise SystemExit("interactive: --segments walks Drive, which System 7 "
                             "relabels Desktop; run it on System 3.0 or 6.0.8")
        mac.click(*PART_DRIVE)               # over to the Parts floppy
        elapsed = mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                             timeout=args.complete_timeout)
        shot(mac, "seg-4-complete.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    # The bytes, not the screenshot — but the RIGHT bytes, which took a
    # correction. This phase used to read back a file named after the
    # original archive and compare it to the archive the parts were cut
    # from. That file never appears: the shipped application unwraps
    # envelope chains, so the joined `.sit` is consumed and its CONTENTS
    # are what land on the volume. The check therefore failed on every run
    # while the Mac was doing exactly the right thing — the same shape of
    # error `expected_names` documents for chained fixtures, and in the
    # same direction, "looks like an application bug" (DECISIONS.md
    # 2026-08-27). Verified 2026-08-31: the volume held `Cal 3.02`,
    # `Cal.Intro` and `Calendar Tools`, both forks and type/creator intact.
    written = os.path.join(workdir, "boot.hfv")     # Mac()'s private copy
    want = expected_names(args.fixture, workdir)
    if not want:
        return False
    on_boot = volume_names(written)
    missing = sorted(n for n in want if n not in on_boot)
    print(f"interactive: the joined archive's contents on the boot volume: "
          f"{sorted(CD.mac_path(n) for n in on_boot)}")
    if missing:
        print("interactive: MISSING after the join: "
              + ", ".join(CD.mac_path(n) for n in missing))
    if elapsed is not None:
        print(f"interactive: settled ~{elapsed:.0f}s after the part was given")
    print("interactive: joined set extracted: "
          + ("COMPLETE" if not missing else "INCOMPLETE"))
    return not missing


# Every layer is written into a folder named after the archive
# (DECISIONS.md 2026-12-13, *the folder around the root*), and the password phase's
# archive is `Secret.*`: its entries are in `Secret`, not in the root, where
# this phase looked until 2026-12-19 and failed every kind.
SURROUND = b"Secret:"


# --password-kind: the archive, and the password its RAR was given.
ACCENTED = {
    "rar151-accents": ("made-rar151-pwdos.rar", "h\u00e9ll\u00f6"),
    "rar3-accents": ("made-r3-pwuni.rar", "h\u00e9llo"),
    "rar7-accents": ("made-r5-pwuni.rar", "\u20acuro \u00f1"),
}


def phase_password(args, appbin, workdir, shot):
    """Does the application ask for a password, and take one?

    The engine asks its host for a password when an entry turns out to
    need one — not before — so the only way to see that path is to drive
    the dialog. The archive is the encrypted StuffIt classic one
    tools/synth_crypt.py writes, which is also the one shape where the
    key material is NOT in the file being read: 'MKey' lives in the
    archive's resource fork, so this checks the Mac side of that too.
    A MacBinary file is what carries both forks onto the volume.

    Two asks, deliberately: the first password given is WRONG, so the
    dialog has to come back saying so. That is the retry path, and it is
    the one a user meets most.

    Ends on the extracted bytes read off the volume, so the phase can
    fail on its own rather than on somebody reading a screenshot.
    """
    sys.path.insert(0, os.path.join(R.REPO, "tools"))
    import synth_crypt as SC                                # noqa: E402
    import synth_wrapped as W                               # noqa: E402

    password = "hushnow"
    surround = SURROUND
    kind = args.password_kind
    stock = os.path.join(R.VMAC_HOME, args.system)
    bootimg = os.path.join(workdir, "boot-password.hfv")
    sitcases = list(SC.SIT_CASES)
    if args.password_big:
        # A stored entry big enough that the bar is still moving after the
        # dialog has gone: the ticks that follow a modal dialog are the
        # ones that draw through whatever port it left (DECISIONS.md
        # 2026-11-07, *the port a dialog leaves*). Last, so the first entry
        # asks and this one only decrypts.
        sitcases.append(("Big Secret", bytes((i * 7 + (i >> 9)) & 0xFF
                                             for i in range(args.password_big
                                                            * 1024)), b""))
    if kind in ("sit", "sit-bin"):
        sit, rsrc, _ = SC.build_sit_des(password.encode("mac_roman"),
                                        sitcases)
        binpath = os.path.join(workdir, "secret.bin")
        open(binpath, "wb").write(W.macbinary("Secret.sit", sit, rsrc,
                                              b"SIT!", b"SIT!"))
        if kind == "sit":
            R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock,
                 appbin, bootimg, "--macbin", f"{binpath}:Secret.sit")
        else:
            # The same archive under an envelope: a MacBinary FILE, so the
            # release plan peeks into it and the StuffIt archive is a layer
            # whose own plan is made from what the envelope's output said
            # (release_layer); 'MKey' is in the envelope's resource fork.
            R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock,
                 appbin, bootimg, "--data", f"{binpath}:Secret.bin")
    else:
        # zip and Compact Pro: the two formats whose directory says,
        # before anything is decoded, whether an entry is encrypted, so
        # the shipped build's release keeps the ciphers for these only
        # when unc_archive_encrypted answers yes (mac/ovl_load_eager.c).
        # A data fork is all either needs. Neither gives this reader a
        # verifier to refuse a wrong password with, so the right one is
        # typed at the first ask.
        import synth_cpt as CPT                             # noqa: E402
        if kind == "zip":
            blob, _ = SC.build_zip_crypt(password.encode("mac_roman"))
            cases = [(n, plain, b"") for n, _m, plain in SC.ZIP_CASES]
        elif kind == "zip-gz":
            # A zip under gzip, so the release plans it from a PEEK at its
            # first 512 bytes (src/unc_peek.c), and those hold an end record
            # that is not the archive's own: the first entry, stored and in
            # the clear, is an empty zip. Until 2026-12-24 the peek answered
            # "not encrypted", the ciphers went back with the bundle and the
            # three encrypted entries failed with no password asked for.
            import gzip
            zblob, _ = SC.build_zip_crypt(password.encode("mac_roman"),
                                          lead=[("A.zip", SC.EMPTY_ZIP)])
            blob = gzip.compress(zblob, mtime=0)
            cases = [("A.zip", SC.EMPTY_ZIP, b"")]
            cases += [(n, plain, b"") for n, _m, plain in SC.ZIP_CASES]
        elif kind == "zip-aes":
            blob, _ = SC.build_zip_aes(password.encode("mac_roman"))
            cases = [(n, plain, b"") for n, _m, plain in SC.ZIP_CASES]
        elif kind == "zip-ses":
            blob, _ = SC.build_zip_ses(password.encode("mac_roman"))
            cases = [(n, plain, b"") for n, _m, plain in SC.ZIP_CASES]
        elif kind == "sit5":
            blob, _ = SC.build_sit5_rc4(password.encode("mac_roman"))
            cases = list(SC.SIT5_CASES)
        elif kind in ("pit-xor", "pit-des"):
            # PackIt's PMa5 / PMa6 and ARC's garble: no directory and no
            # flag the release could read, so the shipped build keeps the
            # ciphers unless a listing walked the whole archive and saw no
            # encrypted entry (mac/release_plan.inc.c). An archive that has
            # encrypted entries must still ask and decrypt.
            blob, _ = SC.build_packit(password.encode("mac_roman"),
                                      kind == "pit-des")
            cases = [("Read Me", b"not a secret\n", b""),
                     ("Trailer", b"after the secret\n", b"")]
            cases += list(SC.PIT_CASES)
        elif kind == "rar":
            # MacRAR's own, each file's two forks under the 2.0 cipher. Only
            # a member's checksum judges the key, so the reader decodes the
            # first to its end before it takes one.
            import synth_rar                                # noqa: E402
            blob = open(os.path.join(R.REPO, "fixtures",
                                     "made-macrar-crypt.rar"), "rb").read()
            cases = [(n, d, r) for n, _t, _c, d, r in synth_rar.subjects()
                     if n in ("Short", "TwoForks")]
        elif kind in ACCENTED:
            # A password no US key has, in an archive RAR itself wrote for DOS
            # or Linux: what the keys give here is MacRoman.
            name, password = ACCENTED[kind]
            blob = open(os.path.join(R.REPO, "fixtures", name), "rb").read()
            cases = [("ONE.TXT", b"The first file.\r\n" * 20, b"")]
            surround = b""
        elif kind in ("rar3", "rar5"):
            # The headers are encrypted too: the password is asked for before
            # there is a name to show.
            import rar_subjects                             # noqa: E402
            blob = open(os.path.join(R.REPO, "fixtures",
                                     "made-r%s-hp.rar" % kind[3]), "rb").read()
            cases = [(n, rar_subjects.FILES[n](), b"")
                     for n in rar_subjects.SMALL]
        elif kind == "arc":
            blob, _ = SC.build_arc_garble(password.encode("mac_roman"))
            cases = [(n, plain, b"") for n, _m, plain in SC.ARC_CASES]
        else:
            blob, _ = SC.build_cpt(password.encode("mac_roman"))
            cases = [(n, d, r) for n, _t, _c, d, r in CPT.CASES]
        ext = {"pit-xor": "pit", "pit-des": "pit", "zip-aes": "zip",
               "zip-ses": "zip", "sit5": "sit", "zip-gz": "zip.gz", "rar3": "rar",
               "rar5": "rar", **{k: "rar" for k in ACCENTED}}.get(kind, kind)
        apath = os.path.join(workdir, "secret." + ext)
        open(apath, "wb").write(blob)
        R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock, appbin,
             bootimg, "--data", f"{apath}:Secret.{ext}")

    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(bootimg, args.emu, workdir)
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        shot(mac, "pw-1-sfgetfile.png")
        # FIRST row. The invisible `Desktop` file sorted before
        # `Secret.sit` until v0.45.0's Open dialog hid invisible files
        # (HideInvisible); the second row is now the Expander folder,
        # which looks exactly like a failure to read the archive.
        mac.click(*SF_FIRST_ROW)
        mac.key("Return")                     # Open -> destination dialog
        time.sleep(3.0)
        shot(mac, "pw-2-destination.png")
        mac.key("Return")                     # Save -> extraction starts
        time.sleep(8.0)
        shot(mac, "pw-3-asked.png")
        if kind in ("sit", "sit-bin"):
            # OK on the EMPTY field first: it is a wrong password, so the
            # dialog comes back with "Incorrect password." under the request.
            # Until 2026-10-16 it was taken for Cancel and every encrypted
            # entry was skipped; then nothing typed below reaches a dialog and
            # this phase fails on the volume.
            mac.key("Return")
            time.sleep(3.0)
            shot(mac, "pw-3b-empty-ok.png")
            for ch in "wrongone":                 # the refused one, first
                mac.key(ch)
            shot(mac, "pw-4-typed-wrong.png")
            mac.key("Return")
            time.sleep(4.0)
            shot(mac, "pw-5-asked-again.png")
        if kind.startswith("rar") or kind == "zip-ses":
            for ch in "wrongone":
                mac.key(ch)
            mac.key("Return")
            if kind != "rar" and args.emu.endswith("-1x"):  # a key is eight or nine minutes of a Plus
                time.sleep(620.0)
            # The key is stirred and a member decoded before it is refused:
            # some seconds of a Mac Plus, and a key typed sooner is lost.
            time.sleep(15.0)
            shot(mac, "pw-5-asked-again.png")
        for ch in password:
            mac.accent(ch)
        shot(mac, "pw-6-typed.png")
        mac.key("Return")
        if kind in ("rar3", "rar5", "zip-aes"): # "<N>%   verifying the password"
            time.sleep(8.0 if kind == "zip-aes" else 200.0)
            shot(mac, "pw-6b-verifying.png")
        if args.password_big:
            for i, wait in enumerate((2.0, 6.0, 12.0)):
                time.sleep(wait)
                shot(mac, "pw-6%c-ticking.png" % "abc"[i])
        # A key is minutes of a Mac Plus, and says how far it is, so a screen
        # that stands still for a minute is a finished extraction (until
        # 2026-12-30 it said nothing, and 15 minutes were waited).
        mac.settle(scratch, interval=5.0,
                   quiet=60.0 if kind in ("zip-aes", "rar3", "rar5")
                   else EXTRACT_QUIET,
                   timeout=max(args.complete_timeout, 3000.0)
                   if kind in ("zip-aes", "rar3", "rar5") else args.complete_timeout)
        shot(mac, "pw-7-complete.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    written = os.path.join(workdir, "boot.hfv")
    bad = 0
    if args.password_big:
        # Where the ticks after the dialog drew. The bar's inside (DITL 146
        # item 3, {55, 10, 66, 198} at DLOG 146's (80, 80)) has filled, and
        # the desktop at the screen's top-left, where a tick drawing through
        # the Window Manager's port lands, is untouched. Before 2026-11-07
        # both failed: the bar stayed white and the line was drawn at 0,0.
        last = os.path.join(args.outdir, "pw-6c-ticking.png")
        inside = frame_mean(last, (91, 136, 186, 9))
        stray = off_pattern(last, (0, 24, 280, 70))
        print("interactive: after the dialog, bar inside %.2f white, "
              "%d stray pixels at the top-left" % (inside, stray))
        if inside > 0.9 or stray:
            print("interactive: progress drawn outside its window")
            bad += 1
    if kind not in ("sit", "sit-bin"):
        # A resource fork is compared with bytes 16..127 masked, the
        # convention every on-Mac check here uses: the system stamps that
        # region of the header (Compact Pro's cases came back with their
        # own names at 48), so a fork written on a Mac is never
        # byte-identical there (tools/vmac_check.py, mask_reserved).
        sys.path.insert(0, os.path.join(R.REPO, "tools"))
        from vmac_check import mask_reserved                # noqa: E402
        for name, data, rsrcfork in cases:
            got = read_forks(written, surround + name.encode("mac_roman"),
                             workdir)
            if got is not None:
                got = (got[0], mask_reserved(got[1]))
                rsrcfork = mask_reserved(rsrcfork)
            if got is None:
                print(f"interactive: {name!r} is not on the volume")
                bad += 1
            elif got != (data, rsrcfork):
                where = []
                for fork, a, b in (("data", got[0], data),
                                   ("rsrc", got[1], rsrcfork)):
                    if a != b:
                        k = next((i for i in range(min(len(a), len(b)))
                                  if a[i] != b[i]), min(len(a), len(b)))
                        where.append("%s from byte %d (%s, wanted %s)"
                                     % (fork, k, a[k:k + 8].hex(),
                                        b[k:k + 8].hex()))
                print(f"interactive: {name!r} came out {len(got[0])}+"
                      f"{len(got[1])} bytes, wanted {len(data)}+"
                      f"{len(rsrcfork)}: " + "; ".join(where))
                bad += 1
        print("interactive: password dialog, %s: " % kind
              + ("WORKS — every entry decrypted" if not bad else "FAILED"))
        return bad == 0
    for name, data, rsrcfork in sitcases:
        got = read_joined(written, SURROUND + name.encode("mac_roman"),
                          workdir)
        if got is None:
            print(f"interactive: {name!r} is not on the volume")
            bad += 1
            continue
        if got != data:
            print(f"interactive: {name!r} came out {len(got)} bytes, "
                  f"wanted {len(data)}")
            bad += 1
    print("interactive: password dialog "
          + ("WORKS — every entry decrypted" if not bad else "FAILED"))
    return bad == 0


def read_forks(image, name, workdir):
    """(data, rsrc) of a file in the root of an HFS image, or None."""
    out = os.path.join(workdir, "forks-read.bin")
    home = tempfile.mkdtemp(prefix="hfs-")
    env = dict(os.environ, HOME=home)
    try:
        if CD.hfs(env, "hmount", image).returncode != 0:
            return None
        got = CD.hfs(env, "hcopy", "-m", b":" + name, out.encode())
        if got.returncode != 0:
            listing = CD.hfs(env, "hls", "-a", "-l").stdout.decode("mac_roman")
            print("interactive: not on the volume, which holds:\n" + listing)
        CD.hfs(env, "humount")
        if got.returncode != 0:
            return None
        b = open(out, "rb").read()
        dl = int.from_bytes(b[83:87], "big")
        rl = int.from_bytes(b[87:91], "big")
        roff = 128 + (dl + 127) // 128 * 128
        return b[128:128 + dl], b[roff:roff + rl]
    finally:
        shutil.rmtree(home, ignore_errors=True)


def phase_privatefile(args, appbin, workdir, shot):
    """Does the APPLICATION read a Private File — the one format whose
    reader keys its cipher through the crypt overlay's own entry
    (`OVL_CRYPT_PF`) and whose payload is a second archive?

    The specimen is one Aladdin's PF Encrypt™ wrote under Mini vMac
    (tools/vmac/privatefile.py), from the `Forked` subject: both forks,
    password `hushnow`. Answered wrongly once, as `--password` does,
    and graded on the host: both forks of `Forked`, read off the volume,
    against the bytes that subject was made of.
    """
    import glob
    import importlib.util
    spec = importlib.util.spec_from_file_location(
        "privatefile", os.path.join(HERE, "privatefile.py"))
    pf = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(pf)
    subj = {n: (d, r, pw) for n, _t, _c, d, r, pw in pf.SUBJECTS}
    found = sorted(glob.glob(os.path.join(pf.SPECIMENS, "*",
                                          "Forked.pf.bin")))
    if not found:
        raise SystemExit("interactive: no Forked.pf.bin specimen — "
                         "tools/vmac/privatefile.py --make makes one")
    data, rsrc, password = subj["Forked"]
    stock = os.path.join(R.VMAC_HOME, args.system)
    bootimg = os.path.join(workdir, "boot-pf.hfv")
    # System 3.0 reads no shell name (sys30.py), so there the application
    # is double-clicked out of the Finder, as --e2e does it.
    finder = args.system == "Sys30.img"
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock, appbin,
         bootimg, *(["--finder"] if finder else []),
         "--macbin", f"{found[-1]}:Forked.pf")

    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(bootimg, args.emu, workdir)
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never settled")
        if finder:
            mac.click(*FINDER_VOLUME_ICON, double=True)
            time.sleep(4.0)
            shot(mac, "pf-0-volume.png")
            mac.click(*FINDER_APP_ICON, double=True)
            time.sleep(args.launch_wait)
        shot(mac, "pf-1-sfgetfile.png")
        # First row, as in --password: `Forked.pf` sorts first now that
        # the Open dialog hides the invisible `Desktop`.
        mac.click(*SF_FIRST_ROW)
        mac.key("Return")
        time.sleep(3.0)
        shot(mac, "pf-2-destination.png")
        mac.key("Return")
        time.sleep(8.0)
        shot(mac, "pf-3-asked.png")
        for ch in args.wrong_password:
            mac.key(ch)
        shot(mac, "pf-3b-typed.png")
        mac.key("Return")
        time.sleep(4.0)
        shot(mac, "pf-4-asked-again.png")
        for ch in password:
            mac.key(ch)
        mac.key("Return")
        mac.settle(scratch, interval=5.0, quiet=EXTRACT_QUIET,
                   timeout=args.complete_timeout)
        shot(mac, "pf-5-complete.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    got = read_forks(os.path.join(workdir, "boot.hfv"), b"Forked", workdir)
    # Bytes 16..127 of a resource fork are restamped by the Macintosh as
    # it writes one, and every on-Mac harness masks them (DECISIONS.md,
    # M10; tools/vmac_check.py). This subject's fork is not a resource
    # map, so the first run here read the system's stamp — the file's
    # own name at byte 48 — as a decoding error.
    sys.path.insert(0, os.path.join(R.REPO, "tools"))
    import vmac_check as VC                                   # noqa: E402
    ok = (got is not None and got[0] == data and
          VC.mask_reserved(got[1]) == VC.mask_reserved(rsrc))
    if got is not None and not ok:
        print("interactive: Forked came out data %d B (%s), rsrc %d B (%s)"
              % (len(got[0]), got[0] == data, len(got[1]),
                 VC.mask_reserved(got[1]) == VC.mask_reserved(rsrc)))
        for tag, b in (("data", got[0]), ("rsrc", got[1])):
            open(os.path.join(args.outdir, "Forked.got." + tag), "wb").write(b)
    print("interactive: Private File "
          + ("WORKS — both forks byte-exact (resource fork outside the "
             "system-reserved 16..127)" if ok else "FAILED"))
    return ok


def phase_drop(args, appbin, workdir, shot):
    """Does the FINDER hand a dropped document to this application?

    The application has no code to receive one — nothing here reads
    AppParmHandle — so what this measures is the FINDER's half: whether
    dropping an archive on the application's icon launches it at all, on the
    system being booted. That is the question that decides whether the
    receiving code is worth its bytes, and it is a property of the system
    rather than of anything in this repository.

    Get Info is photographed in the same boot, because the 'vers' resources
    have never been seen displayed either (DECISIONS.md 2026-08-31, *the drop
    the Finder does not make, and the version it does show*).

        drop-1-desktop.png    booted to the Finder
        drop-2-volume.png     boot volume open: the archive and the application
        drop-3-getinfo.png    Get Info on the application: the version line,
                              taken FIRST because the drop lands the archive
                              on top of the icon this clicks
        drop-4-control.png    THE CONTROL — the archive icon dragged to empty
                              space. If it did not move, no later frame means
                              anything, because the drag was never delivered
        drop-5-dropped.png    the archive dragged onto the application's icon
        drop-6-after-wait.png the same, after a launch's worth of seconds
        drop-7-extracted.png  the destination dialog accepted and the
                              extraction run, so the frame says the
                              application was handed the right FILE rather
                              than merely woken up

    **What this cannot see.** It photographs; it reads nothing off the volume.
    A frame showing Standard File proves the application launched, but not
    that it was told WHICH file — nothing in the application looks, so that
    half cannot be tested until the receiving code exists. A frame showing the
    desktop unchanged is only evidence once drop-3 shows the control drag
    moved the icon."""
    if args.system not in FINDER_ICONS:
        raise SystemExit(f"interactive: no Finder icon geometry for "
                         f"{args.system} — boot it once with --e2e, look at "
                         f"e2e-2-volume.png, and add its icons to FINDER_ICONS")
    icons = FINDER_ICONS[args.system]
    bootimg = os.path.join(workdir, "boot-drop.hfv")
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock_image(args),
         appbin, bootimg, "--finder", "--data", f"{args.fixture}:archive.sit")

    # The archive has to LOOK like one to the Finder. mkboot's --data copies
    # a data fork and nothing else, so the file lands with hfsutils' default
    # type — and a Finder that gates a drop on the application's 'FREF' list
    # would refuse a type nobody declared, which is indistinguishable from a
    # Finder that has no such gesture at all. 'SIT!' is what StuffIt itself
    # writes and what a downloaded .sit carries.
    import mkboot as MB
    hfs = MB.HFS(bootimg)
    hfs.run("hattrib", "-t", args.drop_type, "-c", "SIT!",
            hfs.path("archive.sit"))
    hfs.run("humount", bootimg, check=False)

    mac = Mac(bootimg, args.emu, workdir)
    try:
        if mac.settle(os.path.join(args.outdir, ".settle.png"),
                      interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never reached the Finder")
        shot(mac, "drop-1-desktop.png")

        mac.click(*icons["volume"], double=True)          # open the boot volume
        time.sleep(4.0)
        shot(mac, "drop-2-volume.png")

        # Get Info BEFORE anything is dragged. After the drop the archive
        # sits ON TOP of the application's icon, so a click there selects
        # the archive and photographs the wrong file's Info window — which
        # is exactly what the first System 7 run did.
        mac.click(*icons["app"])
        time.sleep(1.0)
        mac.command_key("i")
        time.sleep(4.0)
        shot(mac, "drop-3-getinfo.png")
        mac.command_key("w")                              # close the Info window
        time.sleep(2.0)

        arc = icons.get("archive")
        if arc is None:
            print("interactive: no `archive` icon coordinate for "
                  f"{args.system} — read it off drop-2-volume.png and add it "
                  "to FINDER_ICONS; doing Get Info only")
        else:
            # The control: does a drag reach the Finder at all? Move the
            # archive a little way into empty space and photograph that it
            # went there. Without this frame, an application that fails to
            # launch and a drag that never happened are the same picture.
            # Down, unless the window sits low enough that down is off the
            # screen — System 7 opens its volume window near the bottom edge.
            dy = -70 if arc[1] > 200 else 70
            mac.drag(arc[0], arc[1], arc[0], arc[1] + dy)
            time.sleep(2.0)
            shot(mac, "drop-4-control.png")

            # And the question: the same gesture, onto the application.
            mac.drag(arc[0], arc[1] + dy, *icons["app"])
            time.sleep(2.0)
            shot(mac, "drop-5-dropped.png")
            time.sleep(args.launch_wait)
            shot(mac, "drop-6-after-wait.png")

            # If it launched, it went straight to the DESTINATION dialog —
            # the Open dialog is what the dropped document replaces. Let it
            # extract, so the run says the application was handed the right
            # file and not merely woken up. Harmless when nothing launched:
            # Return goes to a Finder with nothing selected.
            mac.key("Return")
            time.sleep(2.0)
            elapsed = mac.settle(os.path.join(args.outdir, ".settle.png"),
                                 interval=5.0, quiet=EXTRACT_QUIET,
                                 timeout=args.complete_timeout)
            shot(mac, "drop-7-extracted.png")
            print(f"interactive: drop settled after "
                  f"~{elapsed if elapsed is None else round(elapsed)}s")

    finally:
        mac.close()
    return True

# The menu bar on System 7.0.1, measured off the Finder's in switch frames:
# the Apple menu and its first item, and the Application menu (the icon at
# the right-hand end) with ITS first item, "Hide <frontmost application>" —
# the one row whose position does not depend on what else is running.
APPLE_MENU = (23, 10)
APPLE_MENU_ABOUT = (70, 28)
FILE_MENU = (42, 10)
FILE_MENU_QUIT = (60, 28)
APP_MENU = (486, 10)
APP_MENU_HIDE = (440, 28)
APP_MENU_LAST = (440, 110)      # the last application listed: MacExtract


def hold_and_shoot(mac, x, y, path, hold=4.0):
    """Press at (x, y), keep the button down, photograph, and return with it
    still down. The application sees a press only at its next event pump,
    and MenuSelect tracks only while the button is held, so a click would
    be lost; Mac.shot cannot be used here because it parks the pointer."""
    ox, oy = mac.origin()
    mac._xdo("mousemove", str(ox + x), str(oy + y))
    time.sleep(0.5)
    mac._xdo("mousedown", "1")
    time.sleep(hold)
    for _ in range(40):
        if mac.dpy.screenshot(path):
            break
        time.sleep(0.5)
    subprocess.run(["convert", path, "-scale", "200%", path],
                   check=True, capture_output=True)


def pick(mac, menu, item, path):
    """Pull `menu` down, photograph it open, and release on `item`.

    Straight DOWN first, then across: a diagonal from the Application menu
    passes over the Help menu's title, opens it, and releases on "About
    Balloon Help…" — a system box the extraction then waits behind."""
    hold_and_shoot(mac, *menu, path)
    ox, oy = mac.origin()
    for x, y in ([(menu[0], menu[1] + (item[1] - menu[1]) * i // 4)
                  for i in range(1, 5)] +
                 [(menu[0] + (item[0] - menu[0]) * i // 6, item[1])
                  for i in range(1, 7)]):
        mac._xdo("mousemove", str(ox + x), str(oy + y))
        time.sleep(0.15)
    time.sleep(0.8)
    mac._xdo("mouseup", "1")


def phase_switch(args, appbin, workdir, shot):
    """Can the user switch out of an extraction, and what happens when it
    finishes behind another application?

    Launched from the Finder, because that is the only arrangement with
    something to switch to; two launches in one boot, one per route out.

        switch-1-progress.png    the progress window and the menu bar
        switch-3-applemenu.png   the Apple menu held open
        switch-4-about.png       About MacExtract, mid-extraction
        switch-5-clicked.png     the Finder's disk icon clicked: route 1
        switch-5b-appmenu.png    the Application menu, from wherever that left us
        switch-6-back.png        MacExtract chosen from it: in front again
        switch-7-done.png        the first extraction over
        switch-8-appmenu.png     second launch: the Application menu open
        switch-9-hidden.png      "Hide MacExtract" chosen: route 2
        switch-10-finder.png     the Finder answering while it extracts
        switch-11-behind.png     the second extraction over, behind
        switch-12-back.png       MacExtract double-clicked: what waits
        switch-13-dismissed.png  that dismissed
        switch-14-filemenu.png   third launch: the File menu held open
        switch-15-quit.png       Quit chosen: "Extraction cancelled."
        switch-16-gone.png       that dismissed: the application has quit

    Ends on the first launch's names on the volume, so a switch that cost
    the extraction fails the run. **What it cannot see**: how much of the
    processor the Finder got while the archive ran — switch-10 shows it
    answered a click, not how fast; and the second launch's output, whose
    names collide with the first's and are numbered."""
    if args.system not in FINDER_ICONS:
        raise SystemExit(f"interactive: no Finder icon geometry for "
                         f"{args.system}")
    icons = FINDER_ICONS[args.system]
    bootimg = os.path.join(workdir, "boot-switch.hfv")
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock_image(args),
         appbin, bootimg, "--finder", "--data", f"{args.fixture}:archive.sit")
    scratch = os.path.join(args.outdir, ".settle.png")
    out = lambda n: os.path.join(args.outdir, n)

    def launch():
        mac.click(*icons["app"], double=True)
        time.sleep(args.launch_wait)
        mac.click(*SF_FIRST_ROW)
        mac.key("Return")
        accept_destination(mac)
        time.sleep(args.extract_wait)

    mac = Mac(bootimg, args.emu, workdir)
    try:
        if mac.settle(scratch, interval=5.0,
                      timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: the machine never reached the Finder")
        mac.click(*icons["volume"], double=True)
        time.sleep(4.0)

        launch()
        shot(mac, "switch-1-progress.png")
        pick(mac, APPLE_MENU, APPLE_MENU_ABOUT, out("switch-3-applemenu.png"))
        time.sleep(4.0)
        shot(mac, "switch-4-about.png")
        mac.key("Return")
        time.sleep(2.0)
        mac.click(*icons["volume"])                  # a Finder icon
        time.sleep(6.0)
        shot(mac, "switch-5-clicked.png")
        pick(mac, APP_MENU, APP_MENU_LAST, out("switch-5b-appmenu.png"))
        time.sleep(8.0)
        shot(mac, "switch-6-back.png")
        mac.settle(scratch, interval=10.0, quiet=EXTRACT_QUIET,
                   timeout=args.complete_timeout)
        shot(mac, "switch-7-done.png")
        mac.key("Return")
        time.sleep(args.launch_wait)                 # it quits

        launch()
        pick(mac, APP_MENU, APP_MENU_HIDE, out("switch-8-appmenu.png"))
        time.sleep(6.0)
        shot(mac, "switch-9-hidden.png")
        mac.click(*icons["volume"])
        time.sleep(4.0)
        shot(mac, "switch-10-finder.png")
        elapsed = mac.settle(scratch, interval=10.0, quiet=EXTRACT_QUIET,
                             timeout=args.complete_timeout)
        shot(mac, "switch-11-behind.png")
        mac.click(*icons["app"], double=True)
        time.sleep(args.launch_wait)
        shot(mac, "switch-12-back.png")
        mac.key("Return")
        time.sleep(args.launch_wait)
        shot(mac, "switch-13-dismissed.png")

        launch()
        pick(mac, FILE_MENU, FILE_MENU_QUIT, out("switch-14-filemenu.png"))
        wait_for_alert(mac, scratch)
        shot(mac, "switch-15-quit.png")
        mac.key("Return")
        time.sleep(args.launch_wait)
        shot(mac, "switch-16-gone.png")
    finally:
        mac.close()

    want = expected_names(args.fixture, workdir)
    got = volume_names(os.path.join(workdir, "boot.hfv"))
    absent = sorted(n for n in want if n not in got)
    print(f"interactive: switch settled after "
          f"~{elapsed if elapsed is None else round(elapsed)}s")
    if absent:
        print("interactive: NOT on the volume: "
              + ", ".join(CD.mac_path(n) for n in absent))
    print("interactive: output " + ("INCOMPLETE" if absent else "COMPLETE"))
    return bool(want) and not absent


# The inside of the progress window's Cancel button, (x, y, w, h): DITL 146
# item 1 is {51, 211, 71, 270} at DLOG 146's (80, 80), so the button is x
# 291..350, y 131..151 (mac/macextract_colorbar.r), less its frame and
# rounded corners. At rest it is white with "Cancel" in black; flashed, it
# is inverted.
CANCEL_INSIDE = (295, 134, 52, 14)
# All black only while the progress window is up, (x, y, w, h): Cancel's
# top edge and left edge, and the bar's left edge (item 3, {55, 10, 66,
# 198}). One line was not enough: Standard File's selected row crosses the
# bar's top edge, and a run waited on it photographed Standard File.
PROGRESS_MARKS = ((295, 131, 52, 1), (291, 135, 1, 12), (90, 135, 1, 11))
# The desktop below the progress window, outside every window.
OFF_CANCEL = (256, 300)


# The part dialog's prompt line, "Part N of ... has not been found", as
# (x, y, w, h), measured off swap-2-locate.png (2026-11-17).
PART_PROMPT = (100, 283, 320, 30)


def region_bytes(path, box):
    """The 8-bit grey pixels of `box` in a screenshot, for comparing."""
    x, y, w, h = box
    shave = ["-shave", "4x4", "+repage"] if path.endswith(".xwd") else []
    return subprocess.run(["convert", path, *shave, "-crop",
                           f"{w}x{h}+{x}+{y}", "+repage", "-depth", "8",
                           "gray:-"], check=True, capture_output=True).stdout


def frame_mean(path, box):
    """Mean brightness, 0 black to 1 white, of `box` in a screenshot."""
    x, y, w, h = box
    # xwd keeps the window's 4-pixel X border, 520x350 where `import`
    # gives the Mac's 512x342: every mark landed 4 px off until it was cut.
    shave = ["-shave", "4x4", "+repage"] if path.endswith(".xwd") else []
    out = subprocess.run(["convert", path, *shave, "-crop", f"{w}x{h}+{x}+{y}",
                          "+repage", "-format", "%[fx:mean]", "info:"],
                         check=True, capture_output=True, text=True).stdout
    return float(out)


def xwd(mac, path):
    """One frame of the emulator window, fast: xwd costs a fraction of
    ImageMagick's `import`, which is too slow to catch an 8-tick flash."""
    subprocess.run(["xwd", "-display", mac.dpy.name, "-id", mac.dpy.window(),
                    "-silent", "-out", path], check=True, capture_output=True)


def phase_cancel_tap(args, appbin, workdir, shot):
    """A press on Cancel that is over before the application looks at it.

    The progress window's events are read at the engine's progress
    callbacks and the shell's writes, up to 0.9 s apart on a slow format
    (FORMATS.md, *How long a click waits*), so the mouseDown is dequeued
    after the button has come up. Each trial prints how long after the
    press the button first went dark, in host seconds (at 1x, the Mac's).
    Each trial is its own boot of a fresh volume:

    - **tap**: press and release on Cancel, then move the pointer off at
      once. Must cancel, and the button must flash; the build before
      2026-11-06 (`--app`) cancels without one.
    - **drag**: press on Cancel, drag off at a hand's speed, release. Must
      NOT cancel, as a button does not. A 170 ms drag did, on every build:
      the busy emulator replayed it late and whole (DECISIONS.md
      2026-11-06, *the tap the pump read too late*).
    - **cmd**: Cmd-. Must cancel, and the button must flash.

    "Cancelled" is graded on the volume, a strict subset of what the CLI
    writes; "complete" is all of it. The flash is graded on a burst of
    `xwd` frames over CANCEL_INSIDE, any frame darker than half.

    What this CANNOT see: the report window — a Cancel reported as a
    failed entry as well passes here, and only the `-2-after.png` frame
    shows it (DECISIONS.md 2026-12-11, *the click a write answers*); a
    tap released while the pump happens to run
    (the race is a few tenths of a second in seconds); a flash shorter
    than the burst's frame interval, which it prints; and anything about
    a press still held when the pump runs, which is TrackControl's and the
    default phase's. Pick a fixture with long gaps: derived-MacPass390.sea
    (DiskDoubler, three entries, gaps to 4.2 s).
    """
    want = expected_names(args.fixture, workdir)
    if not want:
        return False
    trials = ["tap"] * args.taps + ["drag"] * args.drags + ["cmd"]
    ok = True
    for n, kind in enumerate(trials, 1):
        bootimg = os.path.join(workdir, f"boot-tap{n}.hfv")
        R.sh(sys.executable, os.path.join(HERE, "mkboot.py"),
             stock_image(args), appbin, bootimg,
             *(["--finder"] if args.via_finder else []),
             "--data", f"{args.fixture}:archive.sit")
        scratch = os.path.join(args.outdir, ".settle.png")
        frames = os.path.join(workdir, f"frames{n}")
        os.makedirs(frames, exist_ok=True)
        mac = Mac(bootimg, args.emu, workdir)
        try:
            if mac.settle(scratch, interval=5.0,
                          timeout=args.boot_timeout) is None:
                raise SystemExit("interactive: the machine never settled")
            if args.via_finder:
                # System 3.0 ignores the boot blocks' shell name: launched
                # from the Finder, as --e2e does.
                mac.click(*FINDER_VOLUME_ICON, double=True)
                time.sleep(4.0)
                mac.click(*FINDER_APP_ICON, double=True)
                time.sleep(args.launch_wait)
            else:
                sf_to_volume_root(mac, args.system)
            mac.click(*SF_FIRST_ROW)
            mac.key("Return")
            time.sleep(4.0)
            accept_destination(mac)
            t0 = time.time()
            poll = os.path.join(frames, "poll.xwd")
            xwd(mac, poll)
            while any(frame_mean(poll, b) > 0.1 for b in PROGRESS_MARKS):
                if time.time() - t0 > 120:
                    raise SystemExit("interactive: no progress window")
                xwd(mac, poll)
            os.remove(poll)
            shot(mac, f"tap{n}-{kind}-1-progress.png")
            ox, oy = mac.origin()
            cx = ox + CANCEL_INSIDE[0] + CANCEL_INSIDE[2] // 2
            cy = oy + CANCEL_INSIDE[1] + CANCEL_INSIDE[3] // 2
            # Frames from BEFORE the gesture: command_key holds its keys
            # long enough for a cancel and its 8 ticks to be over by the
            # time it returns, and a burst started after it saw neither
            # (System 3.0, 2026-11-06).
            count = [0]
            stamps = []    # host time each frame was taken
            pressed = [None]

            def burst():
                t1 = time.time()
                while time.time() - t1 < args.burst:
                    xwd(mac, os.path.join(frames, f"{count[0]:04d}.xwd"))
                    stamps.append(time.time())
                    count[0] += 1
            import threading
            grab = threading.Thread(target=burst)
            grab.start()
            time.sleep(0.2)
            if kind == "cmd":
                pressed[0] = time.time()
                mac.command_key("period")
            else:
                mac._xdo("mousemove", str(cx), str(cy))
                time.sleep(0.3)
                pressed[0] = time.time()
                mac._xdo("mousedown", "1")
                time.sleep(0.05)
                if kind == "drag":
                    # At a hand's speed, ~1.4 s: a 170 ms drag reached a
                    # busy Mac late and whole, the moves lost, so the Mac saw
                    # a press held on Cancel and released there (2026-11-06,
                    # a frame timeline: no tracking highlight during the
                    # drag, the cancel 0.4 s after the host's release).
                    time.sleep(0.3)
                    for i in range(1, 9):
                        mac._xdo("mousemove",
                                 str(cx + (ox + OFF_CANCEL[0] - cx) * i // 8),
                                 str(cy + (oy + OFF_CANCEL[1] - cy) * i // 8))
                        time.sleep(0.1)
                    time.sleep(0.3)
                    mac._xdo("mouseup", "1")
                else:
                    # Released on the button, then moved off: Mini vMac
                    # samples the mouse once a tick, and an up and a move in
                    # one tick is a release off the button.
                    mac._xdo("mouseup", "1")
                    time.sleep(0.1)
                    mac._xdo("mousemove", str(ox + OFF_CANCEL[0]),
                             str(oy + OFF_CANCEL[1]))
            grab.join()
            interval = args.burst / max(count[0], 1)
            mac.settle(scratch, interval=2.0,
                       quiet=EXTRACT_QUIET if kind == "drag" else CANCEL_QUIET,
                       timeout=args.complete_timeout)
            shot(mac, f"tap{n}-{kind}-2-after.png")
        finally:
            mac.close()
            if os.path.exists(scratch):
                os.remove(scratch)
        shots = sorted(os.listdir(frames))
        # The window must be up as the gesture starts, or the trial asked
        # nothing: an extraction already over is COMPLETE whatever a press
        # does.
        up = bool(shots) and all(
            frame_mean(os.path.join(frames, shots[0]), b) <= 0.1
            for b in PROGRESS_MARKS)
        means = [frame_mean(os.path.join(frames, f), CANCEL_INSIDE)
                 for f in shots]
        shutil.rmtree(frames, ignore_errors=True)
        flashed = sum(1 for m in means if m < 0.5)
        # How long the press waited for the button to answer: the first
        # dark frame taken after the press, in host seconds (a frame's
        # interval late at most; at 1x, host time is the Mac's).
        late = next((stamps[i] - pressed[0] for i, m in enumerate(means)
                     if m < 0.5 and i < len(stamps)
                     and stamps[i] >= pressed[0]), None)
        got = volume_names(os.path.join(workdir, "boot.hfv"))
        os.remove(bootimg)
        have = want & got
        outcome = "COMPLETE" if have == want else "CANCELLED"
        expect = "COMPLETE" if kind == "drag" else "CANCELLED"
        if not up:
            outcome = "VOID (no progress window at the press)"
        good = outcome == expect and (kind == "drag" or flashed > 0)
        ok = ok and good
        print(f"interactive: trial {n} {kind}: {outcome} "
              f"({len(have)} of {len(want)} files), button dark in "
              f"{flashed} of {len(means)} frames "
              f"(~{interval * 1000:.0f} ms apart, lightest "
              f"{max(means, default=0):.2f}, darkest "
              f"{min(means, default=0):.2f}"
              + (f"; first dark {late:.2f} s after the press"
                 if late is not None else "") + ") — "
              + ("as expected" if good else f"WANTED {expect}"
                 + ("" if kind == "drag" else " and a flash")))
    return ok


def stock_image(args):
    return os.path.join(R.VMAC_HOME, args.system)


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("fixture", help="archive to put on the boot volume")
    ap.add_argument("-o", "--outdir", default="vmac-shots",
                    help="where to write the screenshots")
    ap.add_argument("--emu", default="mv-4M-1x",
                    help="emulator build under $UNC_VMAC_HOME. The default is "
                         "the 1x (authentic Mac Plus speed) one: at all-out "
                         "speed the extraction is over before the progress "
                         "dialog can be photographed, and Cmd-. has nothing "
                         "left to cancel")
    ap.add_argument("--boot-timeout", type=float, default=300.0,
                    help="seconds to allow for boot + launch before giving up")
    ap.add_argument("--extract-wait", type=float, default=15.0,
                    help="seconds to let the extraction run before Cmd-.")
    ap.add_argument("--complete-timeout", type=float, default=900.0,
                    help="seconds to allow the second run to finish (Mac Plus "
                         "speed: minutes, not seconds)")
    ap.add_argument("--launch-wait", type=float, default=25.0,
                    help="seconds to allow a Finder double-click to open an "
                         "application (Mac Plus speed)")
    ap.add_argument("--system", default="System6.hfv",
                    help="system image under $UNC_VMAC_HOME (System6.hfv or "
                         "Sys7.img)")
    ap.add_argument("--wd", action="store_true",
                    help="the working-directory phase: put the archive in a "
                         "SUBFOLDER, navigate into it with SFGetFile, and "
                         "check the extraction lands beside the archive rather "
                         "than at the volume root. On System 7 and later "
                         "SFReply.vRefNum is a working-directory reference, "
                         "and this is the only arrangement that can tell a "
                         "mishandled one from a correct one — at the volume "
                         "root the two are the same directory.")
    ap.add_argument("--dest", action="store_true",
                    help="the destination phase: switch the destination "
                         "dialog to a second volume and check on the HOST "
                         "that the files landed there and not beside the "
                         "archive. Asserts; does not just photograph.")
    ap.add_argument("--surround", action="store_true",
                    help="--dest, asserting the SURROUNDING FOLDER: the "
                         "archive must hold more than one item at its root "
                         "(else this fails: a single-root run proves "
                         "nothing about the folder), and the Mac must have "
                         "left everything in a folder named after the "
                         "archive. The autotest build keeps the flat "
                         "layout; only this shipping-build phase sees the "
                         "folder (DECISIONS.md 2026-12-13, the folder "
                         "around the root)")
    ap.add_argument("--stage-name", default="archive.sit",
                    help="with --dest/--surround: the name the archive has "
                         "on the Mac, e.g. archive.sit.hqx for a chain; the "
                         "folder is that name less its archive suffixes")
    ap.add_argument("--taken", action="store_true",
                    help="with --dest/--surround: the destination already "
                         "holds a folder of the surrounding folder's name, "
                         "so the new one must be numbered `~1`")
    ap.add_argument("--dest-from", metavar="IMG",
                    help="with --dest: start the second volume as a copy of "
                         "IMG (its name must be Dest) instead of a blank "
                         "floppy, e.g. one already full")
    ap.add_argument("--diaset", choices=("cut", "real"),
                    help="as --abk, a Diamond set: three disks cut from an "
                         "archive Diamond packed, or the two it wrote")
    ap.add_argument("--cutset", choices=sorted(CUTSETS),
                    help="as --abk, the pieces Split & Join (asdg), "
                         "SplitIt!, SplitsVille or DiskDoubler cut one file "
                         "into, a floppy each")
    ap.add_argument("--abk", action="store_true",
                    help="an Apple Backup set across three 1.44 MB floppies, "
                         "a decoy disk of another backup first; run it on a "
                         "one-drive emulator (mv-1M-1d, mv-512Ke-1d)")
    ap.add_argument("--diskswap", action="store_true",
                    help="the disk-swap phase: hold the fixture's parts on "
                         "a floppy that is NOT in the machine, let the "
                         "application ask for one, and INSERT IT while the "
                         "alert is up. A decoy disk goes in first and must "
                         "not dismiss anything. Ends on the joined bytes.")
    ap.add_argument("--yenc", action="store_true",
                    help="with --diskswap or --diskeject: the set is three "
                         "yEnc part files (run_yenc.py's writer) instead of "
                         "StuffIt segments; graded by the CLI's join of the "
                         "same parts")
    ap.add_argument("--mimeseg", action="store_true",
                    help="with --diskswap or --diskeject: the set is three "
                         "message/partial files (run_mime.py's partial_set, "
                         "the fixture as a base64 part) instead of StuffIt "
                         "segments; graded by the CLI's join of the same "
                         "parts")
    ap.add_argument("--diskeject", action="store_true",
                    help="the eject phase: part 1 on a floppy of its own, "
                         "the rest on a second one that is not in. The "
                         "application should eject the first before it "
                         "asks, and the second going in should finish the "
                         "set with nothing clicked. Asserts the eject from "
                         "the emulator's open files.")
    ap.add_argument("--wrapped", action="store_true",
                    help="drive a set whose parts are each inside an "
                         "envelope (Archive.sit.1.hqx)")
    ap.add_argument("--wrapped-set", choices=("cpt", "zip", "rar"),
                    help="a Compact Pro set (fixture: a single-volume .cpt) "
                         "or a spanned zip whose first part is in a BinHex "
                         "envelope, the rest plain: the layer the envelope's "
                         "peek names is a set, which needs the set code")
    ap.add_argument("--chain", action="store_true",
                    help="drive a chained file (.sit.hqx) and check that "
                         "every envelope layer comes off")
    ap.add_argument("--named", choices=("zip", "split", "rar", "rar3", "rar5"),
                    help="drive a set placed by FILENAME: a spanned zip "
                         "a plain .NNN split, a split RAR whose first "
                         "part is a DOS program, or RAR 3's or 5's "
                         ".part1.rar, through Standard File")
    ap.add_argument("--named-floppy", action="store_true",
                    help="with --named: the later parts on a second floppy, "
                         "found through the part dialog")
    ap.add_argument("--segments", action="store_true",
                    help="the segmented-archive phase: cut the fixture into "
                         "three parts, leave part 1 alone on the boot volume "
                         "and put the others on a second floppy, so the "
                         "'locate part N' alert has to come up. Offers the "
                         "WRONG part first. Ends by reading the joined file "
                         "back off the boot volume and comparing it to the "
                         "fixture, so this phase can fail on its own.")
    ap.add_argument("--password-kind",
                    choices=("sit", "sit-bin", "zip", "zip-aes", "zip-ses", "cpt",
                             "pit-xor", "pit-des", "arc", "sit5", "zip-gz", "rar",
                             "rar3", "rar5", *ACCENTED),
                    default="sit",
                    help="with --password: which encrypted archive. zip and "
                         "cpt are the two whose ciphers the shipped build "
                         "keeps only if the directory says an entry needs "
                         "them")
    ap.add_argument("--password", action="store_true",
                    help="the password phase: extract an ENCRYPTED archive, "
                         "answer the dialog wrongly once and then correctly, "
                         "and check on the host that every entry came out. "
                         "Ignores the fixture argument: the archive is "
                         "generated, because nothing in the corpus is "
                         "encrypted.")
    ap.add_argument("--password-big", type=int, default=0, metavar="KB",
                    help="with --password (sit): add a last entry of this "
                         "many KB, so progress is still drawn after the "
                         "dialog closes; shots pw-6a..c are taken then")
    ap.add_argument("--privatefile", action="store_true",
                    help="extract a Private File that PF Encrypt wrote "
                         "(tools/vmac/privatefile.py), answering the "
                         "password dialog wrongly once, and check both "
                         "forks of the result on the host. Ignores the "
                         "fixture argument.")
    ap.add_argument("--wrong-password", default="wrongone",
                    help="with --privatefile: what is typed at the first "
                         "ask. 65 characters drive the dialog's limit: 64 "
                         "taken, the 65th refused (DECISIONS.md 2026-11-06, "
                         "*the 64th character of a password*).")
    ap.add_argument("--report", action="store_true",
                    help="the end-of-run report phase: extract a generated "
                         "archive whose names cannot be written as they "
                         "stand and one of whose entries is damaged, "
                         "photograph the report box, scroll it, save it as "
                         "a document, and read that document back off the "
                         "volume. Ignores the fixture argument.")
    ap.add_argument("--read", action="store_true",
                    help="Read: Option held in the destination dialog lists "
                         "the fixture instead of extracting it; the saved "
                         "listing is checked against the CLI's, and the "
                         "volume for anything written.")
    ap.add_argument("--keep-dest", action="store_true",
                    help="with --dest: copy the destination volume to "
                         "OUTDIR/dest.dsk when the phase ends")
    ap.add_argument("--read-parts", metavar="DIR",
                    help="with --read: put every file in DIR on the volume, "
                         "a set's parts; the fixture is the one opened.")
    ap.add_argument("--read-click", action="store_true",
                    help="with --read: Option-click the button rather than "
                         "Option-Return.")
    ap.add_argument("--report-utf8", action="store_true",
                    help="the report line a generated archive cannot make: "
                         "a StuffIt 5 archive whose names are UTF-8 and "
                         "hold characters MacRoman has no byte for, so the "
                         "shell writes '_' and says so per component. Uses "
                         "fixtures/" + UTF8_REPORT_FIXTURE + " and ignores "
                         "the fixture argument.")
    ap.add_argument("--utf8-to-boot", action="store_true",
                    help="the CONTROL for --report-utf8's floppy: extract "
                         "onto the BOOT volume, the way that phase did "
                         "before the workaround, keep the image and say "
                         "which of this run's writes reached it. Settles "
                         "whether the report alone is lost or nothing the "
                         "guest wrote arrives at all.")
    ap.add_argument("--utf8-second", action="store_true",
                    help="the DISCRIMINATOR for --utf8-to-boot: save the "
                         "report a second time under its own name, so one "
                         "more catalog update follows the lost one, and say "
                         "which of the two entries reached the image. Tells "
                         "an ordering problem from an unflushed buffer "
                         "tail.")
    ap.add_argument("--drop-type", default="SIT!",
                    help="the four-character TYPE to give the archive in the "
                         "--drop phase. The Finder matches this against the "
                         "application's 'FREF' list, so it is half the "
                         "experiment; '????' is what a raw download carries "
                         "and matches no declared type.")
    ap.add_argument("--drop", action="store_true",
                    help="the Finder-drop phase: drag an archive onto the "
                         "application's icon and photograph what the FINDER "
                         "does, with a control drag first so a drag that was "
                         "never delivered cannot pass for a refusal. "
                         "Photographs Get Info in the same boot.")
    ap.add_argument("--switch", action="store_true",
                    help="the switching phase: launch from the Finder, drag "
                         "the progress window, hide the application from "
                         "System 7's Application menu mid-extraction, let "
                         "it finish behind the Finder, then bring it back. "
                         "Ends on the names on the volume.")
    ap.add_argument("-D", dest="defines", action="append", default=[],
                    help="probe build switch (repeatable), e.g. -D UNC_AT_RESERVE")
    ap.add_argument("--cancel-tap", action="store_true",
                    help="a press on Cancel released before the application "
                         "reads it: --taps tap trials, one dragged off, one "
                         "Cmd-., each its own boot (phase_cancel_tap)")
    ap.add_argument("--taps", type=int, default=1,
                    help="--cancel-tap: how many tap trials")
    ap.add_argument("--drags", type=int, default=1,
                    help="--cancel-tap: how many drag-off trials")
    ap.add_argument("--burst", type=float, default=6.0,
                    help="--cancel-tap: seconds of xwd frames after the "
                         "press, longer than the widest gap between pumps")
    ap.add_argument("--via-finder", action="store_true",
                    help="--cancel-tap: launch from the Finder, as --e2e "
                         "does; System 3.0 needs it (it ignores the shell "
                         "name)")
    ap.add_argument("--sysheap-extra", type=int, default=0, metavar="BYTES",
                    help="boot with a System heap this much larger, which "
                         "leaves the application less memory, as INITs do")
    ap.add_argument("--app", metavar="MACBINARY",
                    help="drive this application instead of building one "
                         "from the tree: the control build, for instance")
    ap.add_argument("--e2e", action="store_true",
                    help="run the Finder end-to-end phase INSTEAD of the "
                         "cancel phases: launch by double-click, navigate "
                         "volumes with Drive, extract to completion, quit, "
                         "then double-click the application that was "
                         "extracted. Needs a fixture containing an APPL.")
    args = ap.parse_args()
    if args.utf8_to_boot and not args.report_utf8:
        ap.error("--utf8-to-boot is the control for --report-utf8 and means "
                 "nothing without it")
    if args.utf8_second and not args.utf8_to_boot:
        ap.error("--utf8-second discriminates between two readings of what "
                 "--utf8-to-boot measures, and needs it")

    if args.sysheap_extra:       # read by mkboot.py, in every phase
        os.environ["UNC_SYSHEAP_EXTRA"] = str(args.sysheap_extra)
    calibrate(args.system)
    os.makedirs(args.outdir, exist_ok=True)
    appbin = args.app or build_interactive_app(tuple(args.defines))
    Mac.limit = int(args.boot_timeout + args.complete_timeout) + 900
    # In <repo>/.tmp/ (tools/guard.py): every phase below removes it, and
    # guard deletes its images at exit if a phase dies first.
    workdir = guard.run_dir("vmac-interactive")
    bootimg = os.path.join(workdir, "boot-interactive.hfv")
    stock = os.path.join(R.VMAC_HOME, args.system)
    if not os.path.exists(stock):
        raise SystemExit(f"interactive: no {args.system} — run tools/vmac/setup.sh")

    def shot(mac, name):
        # e2e shots are upscaled: they are read for Finder icon positions and
        # for dialog text, not decoded, and a 512x342 1bpp screen is hard work
        # at native size.
        mac.shot(os.path.join(args.outdir, name),
                 scale="200%" if (args.e2e or args.drop or args.switch)
                 else None)

    if args.cancel_tap:
        try:
            ok = phase_cancel_tap(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.switch:
        try:
            ok = phase_switch(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.drop:
        try:
            ok = phase_drop(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.report:
        try:
            ok = phase_report(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.read:
        try:
            ok = phase_read(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.report_utf8:
        try:
            ok = phase_report_utf8(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.diskeject:
        try:
            ok = phase_diskeject(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.abk or args.diaset or args.cutset:
        try:
            ok = phase_abk(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.diskswap:
        try:
            ok = phase_diskswap(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.password:
        try:
            ok = phase_password(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.privatefile:
        try:
            ok = phase_privatefile(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.dest or args.surround:
        try:
            ok = phase_dest(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.wrapped:
        try:
            ok = phase_wrapped(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.wrapped_set:
        try:
            ok = phase_wrapped_set(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.chain:
        try:
            ok = phase_chain(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.named:
        try:
            ok = phase_named(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.segments:
        try:
            ok = phase_segments(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.wd:
        try:
            ok = phase_wd(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0 if ok else 1

    if args.e2e:
        try:
            phase_e2e(args, appbin, workdir, shot)
        finally:
            shutil.rmtree(workdir, ignore_errors=True)
        print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
        return 0

    # The archive goes on the boot volume: the application extracts next to it,
    # so it must be writable, and SFGetFile opens on the boot volume.
    R.sh(sys.executable, os.path.join(HERE, "mkboot.py"), stock, appbin, bootimg,
         "--data", f"{args.fixture}:archive.sit")

    # Phase 1: cancel part way through. Fresh boot, so the volume holds
    # nothing but the archive and anything visible afterwards was left by
    # this run.
    scratch = os.path.join(args.outdir, ".settle.png")
    mac = Mac(bootimg, args.emu, workdir)
    try:
        boot = mac.settle(scratch, interval=5.0, timeout=args.boot_timeout)
        if boot is None:
            raise SystemExit("interactive: the machine never settled — no SFGetFile")
        shot(mac, "1-launched.png")

        sf_to_volume_root(mac, args.system)  # System 7 opens in the System Folder
        mac.click(*SF_FIRST_ROW)            # select the archive
        mac.key("Return")                   # Open
        # Since v0.45.0 the destination dialog opens once the archive has
        # been sniffed, a moment after Return, not with it.
        time.sleep(4.0)
        shot(mac, "1b-destination.png")     # "Extract into this folder."
        accept_destination(mac)             # Return: beside the archive
        time.sleep(args.extract_wait)
        shot(mac, "2-extracting.png")

        mac.click(*PROGRESS_CANCEL)         # Cancel button
        wait_for_alert(mac, scratch)
        shot(mac, "3-cancelled.png")

        mac.key("Return")                   # dismiss the alert
        time.sleep(2.0)
        shot(mac, "4-back.png")

        # Cmd-. is a separate route to the same cancel: it is caught by hand
        # in ProgressPump rather than by the Dialog Manager.
        mac.click(*SF_FIRST_ROW)
        mac.key("Return")
        accept_destination(mac)
        time.sleep(args.extract_wait)
        mac.command_key("period")
        wait_for_alert(mac, scratch)
        shot(mac, "6-cmd-period.png")
    finally:
        mac.close()

    # Phase 2: let it finish. A second boot rather than a second pass in the
    # same session, so the success alert is not confused by the half-extracted
    # output phase 1 left behind (which would also drag the name-collision
    # path in and make the screenshot mean two things at once).
    mac = Mac(bootimg, args.emu, workdir)
    try:
        if mac.settle(scratch, interval=5.0, timeout=args.boot_timeout) is None:
            raise SystemExit("interactive: second boot never settled")
        sf_to_volume_root(mac, args.system)
        mac.click(*SF_FIRST_ROW)
        mac.key("Return")
        accept_destination(mac)
        elapsed = mac.settle(scratch, interval=10.0, quiet=EXTRACT_QUIET,
                             timeout=args.complete_timeout)
        shot(mac, "5-complete.png")
    finally:
        mac.close()
        if os.path.exists(scratch):
            os.remove(scratch)

    # One assertion, on the volume phase 2 wrote to. The rest of this phase
    # is photographs, and a photograph of the wrong dialog is indistinguishable
    # from a photograph of the right one unless somebody looks: on 2026-08-09
    # this run reported "settled after ~134s" having spent every second of it
    # in a "Replace existing" alert, with nothing extracted at all. The names
    # cannot be argued with.
    try:
        want = expected_names(args.fixture, workdir)
        got = volume_names(os.path.join(workdir, "boot.hfv"))
        absent = sorted(n for n in want if n not in got)
    finally:
        shutil.rmtree(workdir, ignore_errors=True)

    if elapsed is None:
        print(f"interactive: still working after {args.complete_timeout:.0f}s")
    else:
        print(f"interactive: extraction settled after ~{elapsed:.0f}s "
              f"of emulated Mac Plus time (boot took ~{boot:.0f}s)")
    if absent:
        print("interactive: NOT on the boot volume after phase 2: "
              + ", ".join(CD.mac_path(n) for n in absent))
    print("interactive: phase 2 output " + ("INCOMPLETE" if absent else "COMPLETE"))
    print(f"interactive: screenshots in {args.outdir} — LOOK AT THEM.")
    print("Everything else here is judged by eye: this driver guarantees the")
    print("same clicks in the same order, and asserts only on those names.")
    return 1 if absent or not want else 0


if __name__ == "__main__":
    sys.exit(main())
