/*
 * fmt_tar.c — tar: POSIX ustar, pre-POSIX v7 headers (accepted by their
 * checksum alone), and pax extended headers.
 *
 * Source: reference/notes/posix_ustar.txt (POSIX.1-2017, the pax page,
 * "ustar Interchange Format" and "pax Extended Header"), cited at each
 * field below. The probe and the octal field readers are fmt_exo_probe.c's.
 *
 * Its own file, out of fmt_exo.c, since 2026-10-17: that file's 'OVLY'
 * image was within 600 B of the 32 KB a 68000's 16-bit PC-relative
 * references reach, and the metadata the three readers gained that day
 * would not fit beside it (DECISIONS.md 2026-10-17, *the archives' own
 * Finder info*). Tar calls no codec and nothing else in that image, so
 * it went into the small image only zip kept until then, `ovl_zipold`,
 * and since 2026-12-19 it has an image of its own, `ovl_tar`, with the
 * sidecars (a copy of them is in zip's).
 *
 * Mac OS X's sidecars since 2026-10-17: bsdtar's `._name`, the member
 * before `name`, is held and put on it (src/unc_sidecar.c; DECISIONS.md
 * 2026-10-17, *the sidecars Mac OS X left beside the file*).
 *
 * Names past ustar's 100 + 155 bytes: a pax `path` record and GNU tar's
 * typeflag 'L' member name the member after them in full.
 *
 * Harness: tests/harness/run_tar.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"
#include "fmt_tar_priv.h"
#include "unc_date.h"

/* Twice UNC_IOBUF, as fmt_exo.c's readers: member data is copied
 * straight through. */
#define TAR_BUF (2u * UNC_IOBUF)

/* ------------------------------------------------------------------ */
/* tar (POSIX ustar; pre-POSIX v7 headers accepted via checksum)      */
/* ------------------------------------------------------------------ */

/* A member's path: ustar prefix + '/' + name, raw bytes, '/' native,
 * "." components dropped and the trailing '/' gone. Sets *isdir. A name
 * already in `path`, `plen` bytes (a pax `path` or a GNU 'L' name), is
 * normalised in place and replaces the header's. */
static uint32_t tar_path(const uint8_t *h, uint8_t *path, uint32_t plen,
                         int *isdirp)
{
    int32_t i;
    int isdir;
    /* Name: ustar prefix + '/' + name (raw bytes, '/' native). The
     * field is the prefix only under POSIX's magic, "ustar" and a NUL;
     * GNU's own "ustar  " NUL (two spaces) keeps the files' atime and
     * ctime at 345, which are not a folder. Source: reference/deark/
     * modules/tar.c (prefix read for "ustar\0" only); XADMaster's
     * XADTarParser.m (getTarType, "ustar\000" / "ustar  \0") agrees. */
    if (!plen) {
        if (h[345] && h[257] == 'u' && h[262] == 0) {   /* prefix in use */
            for (i = 0; i < 155 && h[345 + i]; i++) path[plen++] = h[345 + i];
            path[plen++] = '/';
        }
        for (i = 0; i < 100 && h[i]; i++) path[plen++] = h[i];
    }
    /* Directory: typeflag '5' (ustar) or a trailing '/' in the
     * name (the only marking pre-POSIX v7 tar has). */
    isdir = h[156] == '5' ||
            (plen > 0 && path[plen - 1] == '/');
    /* Strip the trailing '/' of directory names. */
    while (plen > 0 && path[plen - 1] == '/') plen--;
    /* Drop "." components ("./name" prefixes are routine in v7
     * tars; GNU tar and unar both strip them on extraction). */
    {
        uint32_t r = 0, w = 0, cs = 0;
        for (r = 0; r <= plen; r++) {
            if (r == plen || path[r] == '/') {
                if (r - cs == 1 && path[cs] == '.')
                    w = w > 0 ? w - 1 : 0;   /* drop ".", undo sep */
                if (r < plen && w > 0 && path[w - 1] != '/')
                    path[w++] = '/';
                cs = r + 1;
            } else path[w++] = path[r];
        }
        plen = w;
        while (plen > 0 && path[plen - 1] == '/') plen--;
    }
    *isdirp = isdir;
    return plen;
}

/* Which of the keywords read here is the one at b, `n` bytes (a record's,
 * before its '=')? 1 mtime, 2 comment, 3 path, 4 hdrcharset; 0 none. */
static int tar_key(const uint8_t *b, uint32_t n)
{
    static const char kw[] = "mtime\0comment\0path\0hdrcharset";
    const char *k = kw;
    uint32_t i;
    int w;
    for (w = 1; w <= 4; w++) {
        for (i = 0; i < n && k[i] && b[i] == (uint8_t)k[i]; i++) {}
        if (i == n && !k[i]) return w;
        while (*k++) {}
    }
    return 0;
}

/* bsdtar's sidecar, `._name` just before `name` (unc_sidecar.c): what is
 * kept between the two members. Allocated at the first member named as a
 * sidecar, so a tar without one pays nothing. */
typedef struct TarSide {
    UncAdCap cap;
    unc_off_t at;               /* where the sidecar's bytes start */
    uint8_t pend;               /* the next member takes `cap`     */
    uint8_t h[512];
    uint8_t path[256];
} TarSide;

/* The member at `pos`, `len` bytes, is named as a sidecar: 1 if the next
 * member, at `next`, is the file or folder it names and it reads as one —
 * then it is held for that member and not emitted. 0 otherwise, including
 * when there is no memory for it: it then comes out as itself. */
static int tar_side(UncCtx *c, TarSide **pts, const uint8_t *path,
                    uint32_t plen, unc_off_t pos, uint32_t len, int64_t next,
                    uint8_t *buf, uint32_t cap)
{
    TarSide *ts = *pts;
    uint32_t n2, left = len;
    unc_off_t at = pos + 512;
    int dir2, t2, k2;
    int64_t sz;
    if (!ts) {
        ts = (TarSide *)unc_alloc(c->al, (uint32_t)sizeof *ts);
        if (!ts) return 0;
        ts->pend = 0;
        ts->cap.buf = NULL;
        *pts = ts;
    }
    /* Over a pax header or two, which bsdtar writes for a member whose
     * name or times ustar cannot hold: the member they describe is the
     * one the sidecar must name. */
    for (k2 = 0; ; k2++) {
        if (next < 0 || (uint64_t)next > (uint64_t)UNC_OFF_MAX - 512 ||
            unc_read_at(c->io, (unc_off_t)next, ts->h, 512) != UNC_OK ||
            !tar_checksum_ok(ts->h))
            return 0;
        t2 = ts->h[156];
        if ((t2 != 'x' && t2 != 'g') || k2 == 2) break;
        sz = tar_octal(ts->h + 124, 12);
        if (sz < 0) return 0;
        next += 512 + ((sz + 511) & ~(int64_t)511);
    }
    n2 = tar_path(ts->h, ts->path, 0, &dir2);
    if (!dir2 && ((t2 != '0' && t2 != 0) ||
                  tar_octal(ts->h + 124, 12) > (int64_t)UNC_MAC_MAX))
        return 0;
    if (!unc_side_of(path, plen, ts->path, n2)) return 0;
    unc_ad_init(&ts->cap, len, c->al);
    while (left > 0) {
        uint32_t k = left < cap ? left : cap;
        if (unc_read_at(c->io, at, buf, (int32_t)k) != UNC_OK ||
            unc_ad_feed(&ts->cap, buf, k))
            break;
        at += k;
        left -= k;
    }
    unc_ad_end(&ts->cap);
    if (ts->cap.state != UNC_AD_YES) return 0;
    ts->at = pos + 512;
    ts->pend = 1;
    return 1;
}

int unc_tar_extract(UncCtx *c)
{
    uint8_t h[512];
    unc_off_t pos = 0, fsize;
    int seen = 0;
    int err = UNC_OK;
    uint8_t *iobuf;
    uint32_t iocap = TAR_BUF;
    /* What a pax 'x' header said about the member after it, and what
     * 'g' headers said about every member after them: an mtime (Mac
     * date, 0 for none) and a comment each, the two comments in one
     * buffer ('x' first, 'g' at UNC_ENTRY_COMMENT_MAX) allocated the
     * first time either turns up. */
    uint32_t xmtime = 0, xclen = 0, gmtime = 0, gclen = 0;
    uint8_t *xcmt = NULL;
    /* A name for the member after, not held but remembered: where its
     * bytes lie in the file (`at`), how long it is (`n`, 0 for none) and
     * whether it is UTF-8 (`u`). [0] is an 'x' or an 'L' one, [1] a 'g'
     * one; they are read back into `nb` when the member comes. `nb`
     * is where every name is built: the host's `long_name` where it gave
     * one, else `path`; it holds `ncap` bytes of one. */
    struct PN { unc_off_t at; uint32_t n; uint8_t u; } pn[2], *pq;
    uint8_t path[256], *nb = path;
    uint32_t ncap = sizeof path;
    TarSide *ts = NULL;

    pn[0].n = pn[1].n = 0;
    if (c->opt.long_name && c->opt.long_name_cap > sizeof path) {
        nb = c->opt.long_name;
        ncap = c->opt.long_name_cap - 1u;
    }
    fsize = c->io->size(c->io->ctx);
    iobuf = (uint8_t *)unc_alloc(c->al, iocap);
    if (!iobuf) return UNC_ERR_MEM;

    for (;;) {
        int64_t size;
        uint32_t datalen;
        int typeflag, zero = 1, sret, est, isdir, oversize;
        int64_t next;
        int32_t i;
        UncEntryInfo e;
        uint32_t plen = 0, wn = 0;
        int pend, lost = 0, utf8 = 0;

        if (unc_read_at(c->io, pos, h, 512) != UNC_OK) {
            /* EOF at a block boundary: tolerated (missing end blocks) */
            err = seen ? UNC_OK : UNC_ERR_FORMAT;
            break;
        }
        for (i = 0; i < 512; i++) if (h[i]) { zero = 0; break; }
        if (zero) break;   /* end-of-archive marker */

        if (!tar_checksum_ok(h)) {
            err = seen ? UNC_ERR_CORRUPT : UNC_ERR_FORMAT;
            break;
        }
        seen = 1;

        size = tar_octal(h + 124, 12);
        typeflag = h[156];
        if (size < 0) { err = UNC_ERR_CORRUPT; break; }
        /* A member past the engine's 32-bit reach is refused as an
         * ENTRY, not as an archive: its header states how long it is,
         * so where the NEXT member begins is known exactly and the
         * rest of the tar still reads. What ends the walk is the NEXT
         * member's position leaving 32 bits — the 4 GB container limit,
         * which is every format's (FORMATS.md, *Size limits*), and it
         * is checked after this member is reported rather than before,
         * so the last one a header describes is still named. */
        oversize = size > UNC_MAC_MAX;
        datalen = oversize ? UNC_SIZE_UNKNOWN : (uint32_t)size;
        next = (int64_t)pos + 512 + ((size + 511) & ~(int64_t)511);

        /* A pax extended header, 'x' for the member after it and 'g' for
         * all those after it, is records "%d %s=%s\n" of a decimal
         * length counting the whole record, a keyword and a value.
         * Source: reference/notes/posix_ustar.txt, *pax Extended Header*
         * ("This record shall override the mtime field in the following
         * header block(s)"; `comment`; *pax Extended Header File Times*:
         * decimal seconds, an optional fraction). Read: mtime, comment,
         * path (remembered for the member, in `pn`) and hdrcharset (only
         * whether it says BINARY); every other keyword is stepped over by
         * its length. A 'g' value holds for "all subsequent files that do
         * not override that value in their own extended header record and
         * until another global extended header record is reached that
         * provides another value for the same field" (*pax Header Block*,
         * typeflag g), so a 'g' header sets only what it names and an
         * 'x' header wins over it. GNU tar 1.35 and CPython's tarfile
         * read a 'g' mtime so; `lsar` keeps the header's own. Not
         * done: a zero-length 'x' value deleting the 'g' one. */
        if (typeflag == 'L' || typeflag == 'K' ||
            ((typeflag == 'x' || typeflag == 'g') && !oversize)) {
            /* GNU tar's own long names: a member of typeflag 'L' whose
             * data is the NEXT member's name, NUL-terminated and counted
             * in the size ('K' is the link target's, ignored here and not
             * a member). Source: reference/deark/modules/tar.c,
             * read_gnu_longpath (typeflag 'L' and 'K', the name is
             * ext_name_len-1 bytes of the member's data). XADMaster's
             * parseGnuTarHeader reads it the same way: compared, and
             * nothing is taken from it. A later 'L' or an 'x' `path`
             * replaces an earlier one; GNU tar's own order for two at
             * once is not known here. */
            if (typeflag == 'L' && size > 0) {
                pn[0].at = pos + 512;
                pn[0].n = datalen - 1u;     /* the NUL is not the name */
                pn[0].u = 0;
            }
            if ((typeflag == 'x' || typeflag == 'g') &&
                datalen <= iocap &&
                unc_read_at(c->io, pos + 512, iobuf, (int32_t)datalen)
                    == UNC_OK) {
                uint32_t r = 0;
                uint32_t *pm = &gmtime;
                uint32_t *pl = &gclen, co = UNC_ENTRY_COMMENT_MAX;
                int bin = 0;
                pq = pn + (typeflag == 'g');
                if (typeflag == 'x') {
                    pm = &xmtime;
                    pl = &xclen;
                    co = 0;
                    xmtime = 0;
                    xclen = 0;
                }
                while (r < datalen) {
                    uint32_t len = 0, k = r, key, val, kl;
                    int kw;
                    while (k < datalen && iobuf[k] >= '0' && iobuf[k] <= '9'
                           && len < 100000u)
                        len = len * 10u + (uint32_t)(iobuf[k++] - '0');
                    if (k == r || k >= datalen || iobuf[k] != ' ' ||
                        len > datalen - r || len < 4)
                        break;
                    key = k + 1;
                    for (val = key; val < r + len && iobuf[val] != '='; val++) {}
                    if (val + 1 >= r + len) break;
                    kl = val - key;
                    val++;                     /* past '=' */
                    kw = tar_key(iobuf + key, kl);
                    if (kw == 1) {
                        uint32_t t = 0, q = val;
                        while (q < r + len && iobuf[q] >= '0' &&
                               iobuf[q] <= '9' && t <= 429496728u)
                            t = t * 10u + (uint32_t)(iobuf[q++] - '0');
                        if (q > val && q < r + len &&
                            (iobuf[q] == '.' || iobuf[q] == '\n'))
                            *pm = unc_unix_to_mac(t);
                    } else if (kw == 2) {
                        uint32_t n = r + len - 1 - val;   /* less '\n' */
                        if (!xcmt)
                            xcmt = (uint8_t *)unc_alloc(c->al,
                                                    2 * UNC_ENTRY_COMMENT_MAX);
                        if (xcmt) {
                            uint32_t q;
                            /* UTF-8 ("the value field for all other
                             * keywords ... shall be encoded using UTF-8",
                             * reference/notes/posix_ustar.txt, pax), so
                             * the cut backs off a continuation byte. */
                            uint32_t cut = 0;
                            if (n > UNC_ENTRY_COMMENT_MAX) {
                                n = UNC_ENTRY_COMMENT_MAX;
                                while (n && (iobuf[val + n] & 0xC0u) == 0x80u)
                                    n--;
                                cut = 0x100u;
                            }
                            for (q = 0; q < n; q++)
                                xcmt[co + q] = iobuf[val + q];
                            *pl = n | cut;   /* bit 8: UNC_META_CMT_CUT */
                        }
                    } else if (kw == 3) {
                        /* Overrides the name and prefix fields of the
                         * header after it (*pax Extended Header*, `path`);
                         * UTF-8 unless `hdrcharset` says otherwise. */
                        pq->at = pos + 512 + val;
                        pq->n = r + len - 1 - val;     /* less '\n' */
                        pq->u = !bin;
                    } else if (kw == 4) {
                        /* BINARY: the value of gname, linkpath, path and
                         * uname is the host's own bytes (*pax Extended
                         * Header*, `hdrcharset`), so no claim of UTF-8. */
                        if (iobuf[val] == 'B') {
                            bin = 1;
                            pq->u = 0;
                        }
                    }
                    r += len;
                }
            }
            if (next < 0 || (uint64_t)next > (uint64_t)UNC_OFF_MAX) {
                err = UNC_ERR_CORRUPT; break;
            }
            pos = (unc_off_t)next;
            continue;
        }

        /* A name remembered for this member (an 'x' or 'L' one, else a
         * 'g' one) is read back into `nb` and replaces the header's. One
         * that `nb` cannot hold whole is cut, and says so below; one
         * that cannot be read back leaves the header's, marked cut. */
        pq = pn[0].n ? pn : pn + 1;
        wn = pq->n;
        pn[0].n = 0;
        if (wn) {
            uint32_t m = wn < ncap ? wn : ncap;
            if (unc_read_at(c->io, pq->at, nb, (int32_t)m) != UNC_OK)
                m = 0;
            while (plen < m && nb[plen]) plen++;
            lost = plen == m && wn > m;
            utf8 = plen && pq->u;
        }
        plen = tar_path(h, nb, plen, &isdir);
        if (plen == 0 && isdir) {
            /* The "./" root entry itself: nothing to create. */
            if (next < 0 || (uint64_t)next > (uint64_t)UNC_OFF_MAX) {
                err = UNC_ERR_CORRUPT; break;
            }
            pos = (unc_off_t)next;
            continue;
        }

        /* Mac OS X's sidecars (unc_sidecar.c): their folders are never
         * emitted, and one held for this member is put on it. A sidecar
         * held for the next member takes its own pax header's values with
         * it, so they do not land on that member. */
        if (isdir && unc_side_kind(nb, plen, 1) == UNC_SIDE_DIR)
            goto tar_next;
        pend = ts && ts->pend;
        if (ts) ts->pend = 0;
        if (!isdir && !oversize && (typeflag == '0' || typeflag == 0) &&
            unc_side_kind(nb, plen, 0) == UNC_SIDE_FILE &&
            tar_side(c, &ts, nb, plen, pos, datalen, next, iobuf, iocap)) {
            xmtime = xclen = 0;
            goto tar_next;
        }

        unc_entry_clear(&e);
        unc_entry_set_path(&e, nb, plen);
        /* ustar can state 256 bytes (155 + '/' + 100) and the engine
         * carries 255, so `nb` still holds what the entry lost. */
        if (e.name_truncated) unc_entry_long_name(c, &e, nb, plen);
        /* A name `nb` held only the start of, or could not be read back:
         * cut, and how long it was (macextract.h, name_truncated,
         * name_full_len). */
        if (lost) {
            e.name_truncated = 1;
            e.name_full_len = (uint16_t)(wn > 65535u ? 65535u : wn);
        }
        /* A pax path is UTF-8 (macextract.h, name_utf8); the Linux CLI
         * passes it on, the Macintosh shell folds it into MacRoman. */
        /* GNU tar and a plain ustar say nothing, and on a Unix of today it is
         * too: taken as it where the bytes are valid, as MacRoman's and
         * Shift-JIS's hardly ever are. */
        e.name_utf8 = (uint8_t)(utf8 || unc_utf8_is(nb, plen));
        /* The mode's owner-write bit, 00200 (S_IWUSR), is the lock, and
         * mtime the modification date, a Unix time; a pax mtime before
         * this header overrides it. Source: reference/notes/posix_ustar.txt,
         * *ustar Interchange Format* (mode at 100, mtime at 136, octal;
         * the mode table). */
        e.locked = (tar_octal(h + 100, 8) & 0200) ? UNC_LOCK_NO
                                                  : UNC_LOCK_YES;
        {
            int64_t mt = tar_octal(h + 136, 12);
            if (mt > 0 && mt <= 0xFFFFFFFFll)
                e.mod_date = unc_unix_to_mac((uint32_t)mt);
        }
        if (xmtime) e.mod_date = xmtime;
        else if (gmtime) e.mod_date = gmtime;
        /* Both are Unix times: an instant (macextract.h). */
        if (e.mod_date) e.meta |= UNC_META_MD_UTC;
        if (xclen || gclen) {
            uint32_t l = xclen ? xclen : gclen;
            e.comment = xclen ? xcmt : xcmt + UNC_ENTRY_COMMENT_MAX;
            e.comment_len = (uint16_t)(l & 0xFFu);
            e.meta |= (uint8_t)(UNC_META_CMT_UTF8 | ((l >> 1) & UNC_META_CMT_CUT));
        }
        xmtime = xclen = 0;
        e.rsrc_size = 0;
        if (pend) {
            unc_ad_apply(&ts->cap, &e);
            if (!isdir) e.rsrc_size = ts->cap.rlen;
        }

        if (isdir) {
            e.is_dir = 1;
            e.data_size = 0;
            sret = c->sink->begin_entry(c->sink->ctx, &e);
            if (sret < 0) { err = UNC_ERR_SINK; break; }
            if (sret == 0 && c->sink->end_entry(c->sink->ctx, UNC_OK) < 0) {
                err = UNC_ERR_SINK;
                break;
            }
        } else if (!oversize &&
                   (typeflag == '0' || typeflag == 0)) {  /* regular file */
            e.data_size = datalen;
            e.comp_data_size = datalen;
            sret = c->sink->begin_entry(c->sink->ctx, &e);
            if (sret < 0) { err = UNC_ERR_SINK; break; }
            if (sret == 0) {
                est = UNC_OK;
                if (!c->opt.list_only) {
                    uint32_t left = datalen;
                    unc_off_t at = pos + 512;
                    if (fsize != UNC_SIZE_UNKNOWN && at + datalen > fsize) {
                        est = UNC_ERR_TRUNCATED;
                    } else if (c->io->seek(c->io->ctx, at) < 0) {
                        est = UNC_ERR_IO;
                    } else {
                        while (left > 0 && est == UNC_OK) {
                            int32_t n = left < iocap ? (int32_t)left
                                                     : (int32_t)iocap;
                            est = unc_read_full(c->io, iobuf, n);
                            if (est == UNC_OK) {
                                int perr = unc_progress_add(&c->ps, (uint32_t)n);
                                if (perr != UNC_OK) est = perr;
                            }
                            if (est == UNC_OK && !c->opt.test_only &&
                                c->sink->write(c->sink->ctx, UNC_FORK_DATA,
                                               iobuf, n) < 0)
                                est = UNC_ERR_SINK;
                            left -= (uint32_t)n;
                        }
                    }
                    /* The held sidecar's resource fork, read in place. */
                    if (est == UNC_OK && pend && ts->cap.rlen) {
                        if (c->io->seek(c->io->ctx,
                                        ts->at + ts->cap.roff) < 0)
                            est = UNC_ERR_IO;
                        else
                            est = unc_copy_fork(c, UNC_FORK_RSRC,
                                                ts->cap.rlen, iobuf, iocap);
                    }
                }
                if (c->sink->end_entry(c->sink->ctx, est) < 0) {
                    err = UNC_ERR_SINK;
                    break;
                }
                if (unc_fatal(est)) {
                    err = est;
                    break;
                }
            }
        } else {
            /* Links, devices, GNU extensions and members over 2 GB:
             * reported, not extracted. */
            e.data_size = datalen;
            sret = c->sink->begin_entry(c->sink->ctx, &e);
            if (sret < 0) { err = UNC_ERR_SINK; break; }
            if (sret == 0 &&
                c->sink->end_entry(c->sink->ctx, oversize
                                   ? UNC_ERR_TOOLARGE
                                   : UNC_ERR_UNSUPPORTED) < 0) {
                err = UNC_ERR_SINK;
                break;
            }
        }

      tar_next:
        if (next < 0 || (uint64_t)next > (uint64_t)UNC_OFF_MAX) {
            err = UNC_ERR_CORRUPT; break;
        }
        pos = (unc_off_t)next;
    }

    if (ts) unc_ad_free(&ts->cap);
    unc_free(c->al, ts);
    unc_free(c->al, xcmt);
    unc_free(c->al, iobuf);
    return err;
}
