/*
 * macextract_strings.h — every piece of text the Macintosh application
 * shows, in one place. SPDX-License-Identifier: 0BSD
 *
 * Included by BOTH macextract.r (Rez) and macextract_mac.c (C), so it holds
 * nothing but #defines of plain string literals. The two languages do not
 * share escapes: Rez writes the ellipsis as "\0xC9", C would need "\xC9", so
 * a string meant for one of them is never used by the other. Each section
 * says which.
 *
 * Fragments joined at run time keep their spaces; <...> in a comment is what
 * the code fills in. Rewording a report line? tools/run_macnames.py matches
 * some of them word for word.
 *
 * The engine's own text (format names, unc_strerror) is in src/unc_engine.c,
 * shared with the CLI; one of its strings reaches this application:
 * unc_strerror(UNC_ERR_MODULE) in a report line. The version in S_ABOUT is held to UNC_VERSION by
 * tools/check_docs.py.
 */
#ifndef MACEXTRACT_STRINGS_H
#define MACEXTRACT_STRINGS_H

/* ---- Rez: menus, dialogs and alerts (macextract.r) ----------------- */

#define S_MENU_ABOUT        "About MacExtract\0xC9"
#define S_MENU_FILE         "File"
#define S_MENU_OPEN         "Open\0xC9"
#define S_MENU_QUIT         "Quit"

#define S_ABOUT             "MacExtract 0.48.0"

#define S_BTN_OK            "OK"
#define S_BTN_CANCEL        "Cancel"

/* The progress window. Its status line is replaced before it is drawn. */
#define S_PROGRESS_TITLE    "MacExtract"
#define S_PROGRESS_STATUS   "Extracting"
/* Rez: the progress window's title, named for the action, as the Finder's
 * "Copy" and "Move" windows are. */
#define S_BAR_TITLE         "Extract"

/* The decoders could not be read again for the next archive. */
#define S_NO_RELOAD         "MacExtract could not get ready for the next " \
                            "archive. Open it again."

/* The Macintosh has too little memory left for MacExtract to run. */
#define S_NO_MEMORY         "Not enough memory for MacExtract. Quit other " \
                            "programs, or turn off extensions and restart."

/* A part of a segmented archive was not found. ^0 is
 * `Part <N> of "<name>"`, ^1 is S_SEG_LEFT_* or empty. */
#define S_SEG_FIND          "Find\0xC9"
#define S_SEG_SKIP          "Skip"
#define S_SEG_MISSING       "^0 has not been found.^1"
#define S_SEG_EJECTED       "Please insert the disk containing ^0.^1"

#define S_REPORT_SAVE       "Save as Text\0xC9"
/* The System's alert when a dialog waits for MacExtract to come forward. */
#define S_NM_ATTENTION      "MacExtract needs your attention."

/* ---- C: progress window (macextract_mac.c) -------------------------- */

/* "Extracting <archive>" */
#define S_PROG_EXTRACTING   "Extracting "
/* "<N>%   about <N> minutes left", "<N>%   estimating time left" */
#define S_PROG_PERCENT      "%"
#define S_PROG_ESTIMATING   "   estimating time left"
/* "<N>%   verifying the password": a RAR's key, minutes of a 68000 */
#define S_PROG_PASSWORD     "   verifying the password"
/* "Part <N>   <N>K extracted": a set whose end nobody knows yet */
#define S_PROG_PART         "Part "
#define S_PROG_GAP          "   "
#define S_PROG_KB           "K extracted"
#define S_PROG_ABOUT        "   about "
#define S_PROG_SECONDS      " seconds left"
#define S_PROG_MINUTE       " minute left"
#define S_PROG_MINUTES      " minutes left"
#define S_PROG_START        "0" S_PROG_PERCENT S_PROG_ESTIMATING

/* ---- C: password dialog --------------------------------------------- */

/* Every ask: 'Enter the password for "<archive>".'; after a refused
 * password, S_PASS_REFUSED as well, on the dialog's third line. */
#define S_PASS_ENTER        "Enter the password for \""
#define S_PASS_ENTER_END    "\"."
#define S_PASS_REFUSED      "Incorrect password."

/* ---- C: segmented archives ------------------------------------------ */

/* ^0 of the alerts above: `Part <N> of "<name>"` */
#define S_SEG_PART          "Part "
/* ...or, asked for before any other disk, `the last part of "<name>"`:
 * Compact Pro and a spanned zip keep their directory there. */
#define S_SEG_LAST          "the last part"
#define S_SEG_OF            " of \""
#define S_SEG_CLOSE_QUOTE   "\""
/* ^1: " About <N>K still to read." or " About <N> bytes still to read." */
#define S_SEG_LEFT_ABOUT    " About "
#define S_SEG_LEFT_K        "K"
#define S_SEG_LEFT_BYTES    " bytes"
#define S_SEG_LEFT_END      " left."
/* The part dialog. After an eject it says S_SEG_INSERT, else
 * S_SEG_MISSING; ^1 is " About <n>K left." or, for a plain split's next
 * part, which may not exist, " No part <N>? Click Cancel." Each fits the
 * dialog's two lines with a 31-character name (Chicago 12's widths). */
#define S_SEG_INSERT        "Insert the disk with ^0.^1"
#define S_SEG_NO_PART       " No part "
#define S_SEG_NO_PART_END   "? Click Cancel."
/* Find... picked another part of the set: "That is part <N>, not
 * part <M>." */
#define S_SEG_THAT_PART     "That is part "
#define S_SEG_NOT_PART_N    ", not part "
/* Find... picked the wrong part: "This is part <N>. Please choose Part <M>." */
#define S_SEG_OTHER_PART    "This is part "
#define S_SEG_OTHER_SAME    ". Please choose Part "
#define S_SEG_OTHER_NEEDED  "."
#define S_SEG_NOT_PART      "Incorrect file."
/* A set the shell cannot join for its number of parts, after the set's
 * name: more than the engine's 256 (kSegMaxKnown, mac/seg_types.h), or
 * more than the heap has a table for (SegGrow, mac/seg_run.inc.c). */
#define S_SEG_TOO_MANY      ": too many parts to join"

/* ---- C: Standard File ----------------------------------------------- */

/* Standard File's prompt does not wrap: about 200 points, then it is cut. */
#define S_SF_DEST_PROMPT    "Extract into this folder:"
#define S_SF_DEST_NAME      "Extract here"
/* Rez: the destination dialog's own layout, and its
 * New Folder window, whose words are System 7's (DITL -6046). */
#define S_DEST_PROMPT       "Extract into this folder."
#define S_DEST_EXTRACT      "Extract"
#define S_DEST_READ         "Read"      /* item 1 while Option is down */
#define S_DEST_EJECT        "Eject"
#define S_DEST_DRIVE        "Drive"         /* System 7 on relabels it Desktop */
/* C: the destination dialog's size line (item 12) */
#define S_DEST_SIZE         "Size: "
#define S_DEST_TOOBIG       "Too big: only "  /* then the free space */
#define S_DEST_ONDISK       " on disk"  /* the size the disk's blocks make it */
#define S_DEST_FREE         " free."   /* the size line's second row */
#define S_DEST_K            " K"
#define S_DEST_MB           " MB"
#define S_NF_ASK            "Name of new folder:"
#define S_NF_UNTITLED       "untitled folder"
#define S_NF_CREATE         "Create"
/* C: drawn over the New button (DrawNewButton), not its title */
#define S_NF_NEW            "New"
#define S_SF_REPORT_PROMPT  "Save the report as:"
#define S_SF_REPORT_NAME    "Extraction Report"

/* ---- C: names written to the disk ----------------------------------- */

#define S_FILE_COMMENTS     "Comments"
/* "MacExtract part <N>", temporary, deleted after the run */
#define S_FILE_PART         "MacExtract part "

/* ---- C: the report's lines ------------------------------------------ */

/* Every line starts with the entry's name, <name> below. */
#define S_REP_UNNAMED       "Unnamed entry"
/* "...and <N> more": lines the report had no room for. The ellipsis is
 * MacRoman 0xC9, a literal of its own so the "a" is not read as one more
 * hex digit of the escape. */
#define S_REP_MORE          "\xC9" "and "
#define S_REP_MORE_END      " more"
#define S_LST_RSRC          " resource"   /* a Read's line: "48 K + 210 K resource" */

/* "[Folder ]<name> renamed to <new>", "Folder <name> combined with <other>" */
#define S_REP_FOLDER        "Folder "
#define S_REP_RENAMED       " renamed to "
#define S_REP_COMBINED      " combined with "
#define S_REP_LOST_CHARS    ": unknown characters replaced"
#define S_REP_PATH_CUT      ": folder path shortened"
/* "Archive comment saved as <new>", when "Comments" was taken */
#define S_REP_COMMENT       "Archive comment saved as "
#define S_REP_NOTE_LOST     "This archive's comment could not be saved"

/* "<name>" followed by one of these. */
#define S_REP_DIR_FAILED    ": folder could not be created"
#define S_REP_NO_NAME       ": no free name"
#define S_REP_NOT_CREATED   ": could not be created"
#define S_REP_INEXACT       ": not identical to the original"
#define S_REP_LINK          ": hard link replaced by a copy"
#define S_REP_FINFO_REFUSED ": Finder info refused"
#define S_REP_CMT_CUT       ": comment shortened"
#define S_REP_CMT_LOST      ": comment could not be saved"
/* After the lines above, once a run: the File Manager took the file and
 * both its forks, and only the Finder info was refused, which is what a
 * guard does (GateKeeper 1.3, measured; DECISIONS.md 2026-10-25, *the two
 * that said nothing*). "Probably", because it is the one guard measured. */
#define S_REP_FINFO_WHY     "Probably virus protection such as Gatekeeper " \
                            "refused these files' type, creator and " \
                            "dates. Turn it off and extract again."
/* The same words for both: what the engine cannot hold, and a fork the
 * File Manager cannot write, which is 2 GB on every Macintosh. */
#define S_REP_TOOLARGE      ": file too large (>2GB)"
#define S_REP_OVER_2GB      S_REP_TOOLARGE
#define S_REP_MEM           ": not enough memory"
#define S_REP_UNSUPPORTED   ": unsupported method"
#define S_REP_CRC           ": checksum mismatch"
#define S_REP_TRUNCATED     ": archive incomplete"
#define S_REP_ENCRYPTED     ": skipped (encrypted)"
#define S_REP_SINK          ": write error"
#define S_REP_IO            ": read error"
#define S_REP_FAILED        ": could not be extracted"

/* ---- C: how the run ended -------------------------------------------- */

/* An alert of its own, or the report's last line. Listed in the order
 * they are tested in: the first that applies is the one shown. The alert
 * wraps between 32 and 36 characters, and a third line sits level with
 * the OK button. */
#define S_OUT_DISK_FULL     "Disk full."
#define S_OUT_CANCELLED     "Extraction cancelled."
#define S_OUT_MORE_PARTS    "Parts missing."
#define S_OUT_CANNOT_OPEN   "Could not open the archive."
/* "Needs at least <N>K more memory. ..." */
#define S_OUT_NEEDS         "Needs at least "
#define S_OUT_NEEDS_GROW    "K more memory. Give MacExtract more in Get " \
                            "Info."
#define S_OUT_NEEDS_FREE    "K more memory than this Macintosh has free."
#define S_OUT_FRAGMENTED    "Memory is too broken up. Quit other programs " \
                            "and try again."
#define S_OUT_STOPPED       "Extraction stopped part way through this " \
                            "archive."
/* Nothing here reads it, and a format this reads but could not: the
 * maintainer's two words, 2026-10-18 (DECISIONS.md, *the format
 * nobody reads*). */
#define S_OUT_UNKNOWN       "Unknown format."
#define S_OUT_DAMAGED       "Archive damaged."
#define S_OUT_SOME_UNSUPP   "Unsupported method."
#define S_OUT_SOME_FAILED   "Some entries could not be extracted."
/* Instead of the two above when the report lists the entries. */
#define S_OUT_FINISHED      "Extraction finished."
#define S_OUT_COMPLETE      "Extraction complete."
/* A Read's last line: "12 files, 3 folders, 1.2 MB." */
#define S_OUT_READ_NONE     "No files."
#define S_OUT_READ_FILE     " file"
#define S_OUT_READ_FILES    " files"
#define S_OUT_READ_FOLDER   " folder"
#define S_OUT_READ_FOLDERS  " folders"

#endif
