/*
 * fmt_sit5.c — StuffIt 5+ container (.sit).
 *
 * Source: reference/notes/sit5_specs_theunarchiver.md — the format's
 * own published description (The Unarchiver's wiki, StuffIt5Format),
 * plus the one correction it needs and the one thing it does not say:
 * docs/formats/stuffit5-container.md. A reader written from that page
 * alone reads all 31 StuffIt 5 fixtures — 525 entries, every path and
 * both fork lengths (tools/derive_sit5.py).
 *
 * NOT Russotto's write-up, which this file claimed until 2026-09-22:
 * reference/notes/arsenic_russotto.md is method 15 and nothing else.
 * The ENCRYPTED archive is measured too, on archives Aladdin's own
 * software wrote: where the password hash sits behind bits 4 and 5, and
 * how a password is graded against it (docs/formats/stuffit5-container.md,
 * since 2026-09-27 and 2026-10-06). The page says only "Encrypted
 * (algorithm used is unknown)". Bit 6, which XADStuffIt5Parser.m reads
 * and no archive here sets, is not read: nothing below rests on it.
 *
 * Archive header: an 80-byte banner ("StuffIt (c)1997-....") with 4
 * wildcard bytes, then u8 version (= 5), u8 flags, u32 total size,
 * u32 ?, u16 top-level entry count, u32 offset of the first entry,
 * u16 crc, plus flag-dependent extras we skip via the entry offset.
 *
 * Entry header, at each entry offset:
 *    0 u32 id 0xA5A5A5A5 | 4 u8 version | 5 skip | 6 u16 header size |
 *    8 skip | 9 u8 flags | 10 u32 createdate | 14 u32 moddate |
 *   18 u32 prevoffs | 22 u32 nextoffs | 26 u32 diroffs (parent) |
 *   30 u16 namelen | 32 u16 headercrc |
 *   34 u32 datalen | 38 u32 datacomplen | 42 u16 datacrc | 44 skip2 |
 *   directory (flags & 0x40): u16 numfiles; a locked file has 0x80
 *   file: 46 u8 datamethod | 47 u8 passlen | key[passlen]
 *   name[namelen], then if header space remains: u16 commentlen,
 *   skip2, comment. Then a second block: u16 flags2 (bit 0 = has
 *   rsrc), skip2, u32 type, u32 creator, u16 finderflags, then skip
 *   22 (entry version 1) or 18 bytes (version 3, whose type, creator
 *   and flags are not read: Expander 5.5 restores none), and when
 *   flags2 & 1:
 *   u32 rsrclen, u32 rsrccomplen, u16 rsrccrc, skip2, u8 rsrcmethod,
 *   u8 passlen, key[passlen].
 * Fork data follows the header: rsrc fork first, then data fork.
 *
 * Quirk (from the reference): after every directory entry an extra
 * entry with datalen == SIT5_DATALEN_NONE appears; it is skipped and does
 * not count against the entry total. Directory entries add their
 * (recursive) child count to the total. Parent chains are tracked by
 * header offset (diroffs), not by nesting order.
 *
 * Harness: tests/harness/run_sit5dirs.py
 * Harness: tests/harness/run_sit5short.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"
#include "fmt_sit5_priv.h"

/* The datalen of the extra entry that follows every directory entry —
 * the format's own marker, not a ceiling. */
#define SIT5_DATALEN_NONE 0xFFFFFFFFu

#define SIT5_ID          0xA5A5A5A5u
#define SIT5_DIRECTORY   0x40
#define SIT5_CRYPTED     0x20
/* Source: one file packed locked and not by DropStuff 5.5, 0x90 and 0x10;
 * Expander 5.5 locks the first again (tools/vmac/os9doc.py, sitmeta.py). */
#define SIT5_LOCKED      0x80
/* Archive-level flags (header byte 83). */
#define SIT5_ARCH_14BYTES 0x10
#define SIT5_ARCH_20      0x20
#define SIT5_ARCH_CRYPTED 0x80

/* Every folder's path, found by the offset of its entry, which is how an
 * entry names its folder — XADStuffIt5Parser.m keeps the same map in a
 * dictionary. One record per folder, [offset u32][length u8][path], in a
 * block that starts small and doubles: until 2026-11-03 it was a fixed
 * 18,440 B table of 256 folders and 16 KB of paths, and a folder past
 * either was dropped without a word, its contents put at the root
 * (DECISIONS.md 2026-11-03, *the folders past the table*). A block that
 * cannot grow sets `lost`, and an entry whose folder is not found then
 * fails for want of memory rather than landing at the root. */
typedef struct Sit5Dirs {
    uint8_t *buf;
    uint32_t used, cap;
    int      lost;
} Sit5Dirs;

static const uint8_t *sit5_dir_lookup(const Sit5Dirs *d, uint32_t offs,
                                      uint32_t *lenout)
{
    uint32_t at = 0;
    while (at < d->used) {
        if (unc_get_u32be(d->buf + at) == offs) {
            *lenout = d->buf[at + 4];
            return d->buf + at + 5;
        }
        at += 5u + d->buf[at + 4];
    }
    *lenout = 0;
    return NULL;
}

static void sit5_dir_add(UncCtx *c, Sit5Dirs *d, uint32_t offs,
                         const uint8_t *path, uint32_t len)
{
    uint32_t i;
    if (d->used + 5u + len > d->cap) {
        uint32_t want = d->cap ? d->cap * 2u : 512u;
        uint8_t *nb = (uint8_t *)unc_alloc(c->al, want);
        if (!nb) { d->lost = 1; return; }
        for (i = 0; i < d->used; i++) nb[i] = d->buf[i];
        unc_free(c->al, d->buf);
        d->buf = nb;
        d->cap = want;
    }
    unc_put_u32be(d->buf + d->used, offs);
    d->buf[d->used + 4] = (uint8_t)len;
    for (i = 0; i < len; i++) d->buf[d->used + 5 + i] = path[i];
    d->used += 5u + len;
}

/* StuffIt 5's archive key is MD5(password) cut to five bytes, and the
 * header carries MD5 of THAT, also cut to five: a password is graded
 * before anything is decoded. Asks the host until one verifies.
 * MEASURED, since 2026-09-27, against the three archives DropStuff
 * 5.0.1 wrote under Mac OS 9.2: the five bytes each stores ARE
 * MD5(MD5(password)[:5])[:5], at passwords of 4, 9 and 17 characters
 * (tools/derive_sit5crypt.py, which needs no engine and no reference —
 * the bytes Aladdin wrote and hashlib). It was
 * XADStuffIt5Parser.m keyForEntryWithDictionary's until then;
 * no published description covers it
 * (docs/formats/stuffit5-container.md, "What is still nobody else's"). */
static int sit5_archive_key(UncCtx *c, const uint8_t hash[UNC_SIT5_KEYLEN],
                            uint8_t key[UNC_SIT5_KEYLEN])
{
    int attempt = 0;
    for (;;) {
        int err = unc_password(c, attempt > 0);
        if (err != UNC_OK) return err;
        if (unc_crypt_sit5_key(c->pw, c->pwlen, hash, key) == UNC_OK)
            return UNC_OK;
        attempt++;
    }
}

/* Each fork is RC4 under the archive key followed by the fork's own
 * five bytes, which the entry header carries in clear. */
static void sit5_fork_key(UncCrypt *cr, const uint8_t archivekey[UNC_SIT5_KEYLEN],
                          const uint8_t forkkey[UNC_SIT5_KEYLEN])
{
    uint8_t key[2 * UNC_SIT5_KEYLEN];
    int i;
    for (i = 0; i < UNC_SIT5_KEYLEN; i++) {
        key[i] = archivekey[i];
        key[UNC_SIT5_KEYLEN + i] = forkkey[i];
    }
    unc_crypt_rc4(cr, key, (uint16_t)sizeof key);
}

int unc_sit5_extract(UncCtx *c)
{
    uint8_t hdr[128], name[256];
    uint32_t firstoffs, pos, fsize;
    int32_t numentries, i;
    Sit5Dirs dirs;
    uint8_t *iobuf, *obuf;
    UncCrypt *cr;
    uint8_t pwhash[UNC_SIT5_KEYLEN], archivekey[UNC_SIT5_KEYLEN];
    uint8_t datakey[UNC_SIT5_KEYLEN], rsrckey[UNC_SIT5_KEYLEN];
    int havehash = 0, havekey = 0;
    uint32_t iocap = UNC_IOBUF, ocap = UNC_IOBUF;
    uint8_t *cmt = NULL;       /* the entries' comments, allocated when
                                * the first one turns up */
    int err = UNC_OK;

    fsize = unc_io_size32(c->io);

    if (unc_read_at(c->io, 0, hdr, 100) != UNC_OK) return UNC_ERR_FORMAT;
    if (!unc_sit5_probe(hdr, 100, NULL)) return UNC_ERR_FORMAT;
    if (hdr[82] != 5) return UNC_ERR_FORMAT;      /* archive version */
    /* 80-byte banner, u8 version, u8 flags, u32 totalsize @84,
     * u32 ? @88, u16 numfiles @92, u32 firstoffs @94, u16 crc @98.
     * The published table gives offset 84 TWICE and then jumps to 86;
     * 92 and 94 are what reads all 31 archives here, and what the
     * other published copy of the same table says
     * (docs/formats/stuffit5-container.md, "The correction it needs"). */
    numentries = unc_get_u16be(hdr + 92);
    firstoffs = unc_get_u32be(hdr + 94);

    /* Optional blocks follow the fixed header, and one of them is the
     * five-byte hash that says whether a password is the right one.
     * Their order is fixed; only their presence is flagged.
     *
     * The published description says of this byte's bit 7 only
     * "Encrypted (algorithm used is unknown)", and nothing anywhere
     * describes bits 4 and 5.
     *
     * BITS 7 AND 4 ARE MEASURED, since 2026-09-27, against the three
     * archives DropStuff 5.0.1 wrote: all three read 0x90, and with
     * bit 4's 14-byte shift the length byte at the computed offset is
     * 5, the key length, where the unshifted offset reads 13 — so the
     * shift is load-bearing and not merely consistent
     * (tools/derive_sit5crypt.py). This comment said the reading
     * "has no specimen either" until that day, and three had been in
     * the cache since 2026-08-26 (BLOCKERS.md, *Withdrawn claims*).
     *
     * BIT 5 IS MEASURED TOO, since 2026-10-06: it marks an archive
     * COMMENT, and the block it adds is four bytes — the comment's
     * length and its style scrap's length. The archive that says so is
     * the `Sample Archive.sit` StuffIt Deluxe 5.5 ships in its own
     * Tutorial Files, where 100 + 14 + 4 + 204 + 22 is exactly the
     * offset its header gives for the first entry, and no other block
     * width closes that sum (FORMATS.md, *StuffIt 5's archive flag
     * byte, and what bit 5 is*).
     *
     * AND THE HASH COMES AFTER BOTH BLOCKS — the `hp += 4` below —
     * measured the same day on two archives StuffIt Deluxe 7.0.3 wrote
     * by Apple event, the only two here that set bits 5 and 7 together:
     * the length byte reads 5 at 100+14+4 and 0 at 100+14, so the shift
     * is load-bearing (tools/derive_sit5crypt.py).
     *
     * Source: docs/formats/stuffit5-container.md (measured; the same
     * layout XADStuffIt5Parser.m's parse reads). */
    if (hdr[83] & SIT5_ARCH_CRYPTED) {
        uint32_t hp = 100;
        uint8_t hb[8];
        if (hdr[83] & SIT5_ARCH_14BYTES) hp += 14;
        if (hdr[83] & SIT5_ARCH_20) hp += 4;   /* comment size, length_b */
        if (unc_read_at(c->io, hp, hb, 6) != UNC_OK) return UNC_ERR_TRUNCATED;
        if (hb[0] != UNC_SIT5_KEYLEN) return UNC_ERR_UNSUPPORTED;
        for (i = 0; i < UNC_SIT5_KEYLEN; i++) pwhash[i] = hb[1 + i];
        havehash = 1;
    }

    /* The archive's own comment, behind bit 5: its block is two u16
     * lengths, the comment's and its TextEdit style scrap's, and the two
     * texts are the last things before the first entry — measured,
     * 2026-10-17, on all three archives here that set the bit (`Sample
     * Archive.sit` of StuffIt Deluxe 5.5's Tutorial Files, and the two
     * 7.0.3 wrote with a password): the block's end plus the hash's six
     * bytes where there is one, plus both lengths, is exactly the
     * header's `firstoffs` (FORMATS.md, *StuffIt 5's archive flag
     * byte*). XADStuffIt5Parser.m reads them in that order too, with
     * bit 6's block between the hash and the text, which no archive here
     * sets — so the text is located from `firstoffs` backwards, and only
     * where that leaves room for every block before it. The style scrap
     * is not delivered: the sink's comment is text. */
    if ((hdr[83] & SIT5_ARCH_20) && c->sink->comment) {
        uint32_t hp = 100u + ((hdr[83] & SIT5_ARCH_14BYTES) ? 14u : 0u);
        uint8_t lb[4];
        if (unc_read_at(c->io, hp, lb, 4) == UNC_OK) {
            uint32_t clen = unc_get_u16be(lb), slen = unc_get_u16be(lb + 2);
            hp += 4u + ((hdr[83] & SIT5_ARCH_CRYPTED) ? 1u + UNC_SIT5_KEYLEN
                                                       : 0u);
            if (clen && firstoffs >= hp && firstoffs - hp >= clen + slen) {
                uint8_t *cb = (uint8_t *)unc_alloc(c->al, clen);
                if (cb) {
                    int cret = 0;
                    if (unc_read_at(c->io, firstoffs - slen - clen, cb,
                                    (int32_t)clen) == UNC_OK)
                        cret = c->sink->comment(c->sink->ctx, cb,
                                                (uint16_t)clen);
                    unc_free(c->al, cb);
                    if (cret < 0) return UNC_ERR_SINK;
                }
            }
        }
    }

    dirs.buf = NULL;
    dirs.used = dirs.cap = 0;
    dirs.lost = 0;
    iobuf = (uint8_t *)unc_alloc(c->al, iocap + ocap + (uint32_t)sizeof *cr);
    if (!iobuf) return UNC_ERR_MEM;
    obuf = iobuf + iocap;
    cr = (UncCrypt *)(void *)(obuf + ocap);
    unc_crypt_init(cr);

    pos = firstoffs;
    for (i = 0; i < numentries; i++) {
        uint32_t headersize, headerend, diroffs, namelen;
        uint32_t datalen, datacomp, datastart;
        uint32_t rsrclen = 0, rsrccomp = 0;
        uint32_t hpos, flags2, cmtlen = 0, blen;
        uint16_t datacrc, rsrccrc = 0;
        int entryver, flags, datamethod = 0, rsrcmethod = 0;
        int isdir = 0, encrypted;
        int hasdatakey = 0, hasrsrckey = 0;
        uint32_t dirfiles = 0;
        UncEntryInfo e;
        int sret, nomem;

        if (unc_read_at(c->io, pos, hdr, 48) != UNC_OK) {
            err = i == 0 ? UNC_ERR_FORMAT : UNC_ERR_TRUNCATED;
            goto out;
        }
        if (unc_get_u32be(hdr) != SIT5_ID) {
            err = UNC_ERR_CORRUPT;
            goto out;
        }
        entryver   = hdr[4];
        headersize = unc_get_u16be(hdr + 6);
        headerend  = pos + headersize;
        flags      = hdr[9];
        diroffs    = unc_get_u32be(hdr + 26);
        namelen    = unc_get_u16be(hdr + 30);
        datalen    = unc_get_u32be(hdr + 34);
        datacomp   = unc_get_u32be(hdr + 38);
        datacrc    = unc_get_u16be(hdr + 42);
        isdir      = flags & SIT5_DIRECTORY;
        encrypted  = flags & SIT5_CRYPTED;
        hpos = pos + 46;

        if (isdir) {
            if (unc_read_at(c->io, hpos, hdr, 2) != UNC_OK) {
                err = UNC_ERR_TRUNCATED;
                goto out;
            }
            dirfiles = unc_get_u16be(hdr);
            hpos += 2;
            if (datalen == SIT5_DATALEN_NONE) {
                /* The marker entry after each directory: skip, and
                 * do not count it. Published — "if the Data fork
                 * uncompressed length field is set to 0xffffffff for
                 * a folder entry, this entry is a special marker
                 * whose meaning is unknown. It should be ignored when
                 * reading" (sit5_specs_theunarchiver.md). */
                /* The marker must advance the walk: a zero (or backward)
                 * header size leaves `pos` where it is, and the loop then
                 * re-reads this entry forever while `numentries++` keeps
                 * `i < numentries` true. */
                if (headerend <= pos) { err = UNC_ERR_CORRUPT; goto out; }
                numentries++;
                pos = headerend;
                continue;
            }
        } else {
            uint8_t fb[2];
            if (unc_read_at(c->io, hpos, fb, 2) != UNC_OK) {
                err = UNC_ERR_TRUNCATED;
                goto out;
            }
            datamethod = fb[0];
            hpos += 2;
            if (fb[1]) {                    /* password key bytes */
                if (!encrypted || !datalen || fb[1] != UNC_SIT5_KEYLEN) {
                    err = UNC_ERR_CORRUPT;
                    goto out;
                }
                if (unc_read_at(c->io, hpos, datakey, UNC_SIT5_KEYLEN)
                    != UNC_OK) { err = UNC_ERR_TRUNCATED; goto out; }
                hasdatakey = 1;
                hpos += fb[1];
            }
        }

        if (namelen > sizeof name) namelen = sizeof name;
        if (namelen &&
            unc_read_at(c->io, hpos, name, (int32_t)namelen) != UNC_OK) {
            err = UNC_ERR_TRUNCATED;
            goto out;
        }
        hpos += unc_get_u16be(hdr + 30);    /* true namelen, uncapped */

        if (hpos < headerend) {
            /* The entry's comment, files and folders alike: u16 size,
             * two bytes, the text — which is what Expander's Get Info
             * shows. Source: reference/notes/sit5_specs_theunarchiver.md
             * ("if header space remains"); its one specimen,
             * derived-Cool_Tools__.sit, is graded against lsar's
             * XADComment by tools/run_meta.py. A text longer than the
             * engine carries is cut to UNC_ENTRY_COMMENT_MAX; a buffer
             * that cannot be had loses the comment, not the entry. */
            uint32_t clen;
            if (unc_read_at(c->io, hpos, hdr, 2) != UNC_OK) {
                err = UNC_ERR_TRUNCATED;
                goto out;
            }
            clen = unc_get_u16be(hdr);
            if (clen && !cmt)
                cmt = (uint8_t *)unc_alloc(c->al, UNC_ENTRY_COMMENT_MAX);
            if (clen && cmt) {
                cmtlen = clen < UNC_ENTRY_COMMENT_MAX ? clen
                                                      : UNC_ENTRY_COMMENT_MAX;
                if (unc_read_at(c->io, hpos + 4, cmt, (int32_t)cmtlen)
                    != UNC_OK) {
                    err = UNC_ERR_TRUNCATED;
                    goto out;
                }
            }
            hpos += 4 + clen;
        }

        /* Second block: u16 flags2, u16 CRC, then the Finder info, 36
         * bytes in all at entry version 1 and 32 at version 3, then the
         * resource fork's fields. */
        blen = entryver == 1 ? 36u : 32u;
        if (unc_read_at(c->io, hpos, hdr, (int32_t)blen) != UNC_OK) {
            err = UNC_ERR_TRUNCATED;
            goto out;
        }
        flags2 = unc_get_u16be(hdr);
        unc_entry_clear(&e);
        /* This format's names are UTF-8 where StuffIt classic's are
         * MacRoman. Source: reference/deark/modules/stuffit.c, which
         * sets `d->input_encoding` to UTF-8 for `file_fmt==2` and to
         * MacRoman otherwise; `lsar -nr` unforced reads them the same
         * way. The engine converts nothing — it says which it is and
         * the host decides (macextract.h, name_utf8). */
        e.name_utf8    = 1;
        if (!isdir) e.locked = flags & SIT5_LOCKED ? UNC_LOCK_YES : UNC_LOCK_NO;
        /* Type, creator and flags at b+4..13 at entry version 1 only.
         * A version 3 block is 32 bytes (Source:
         * reference/notes/sit5_specs_theunarchiver.md, *Second file
         * header*: b+32 "not included in version 3") and StuffIt
         * Expander 5.5 restores NONE of it: on a sentinel copy of an
         * archive Aladdin's `stuff` 5.2 for Linux wrote, every file came
         * back TEXT/ttxt with no flag, location or FXInfo of the block's
         * — MEASURED 2026-11-13 under Mac OS 9.2 (DECISIONS.md, *the
         * version 3 that Linux wrote*). That writer leaves b+4..15 zero
         * and puts the modification date at b+16. */
        if (entryver == 1) {
            e.type         = unc_get_u32be(hdr + 4);
            e.creator      = unc_get_u32be(hdr + 8);
            e.finder_flags = unc_get_u16be(hdr + 12);
        }
        hpos += blen;
        if (cmtlen) {
            e.comment = cmt;
            e.comment_len = (uint16_t)cmtlen;
        }

        if (flags2 & 1) {
            uint8_t *r = hdr + 36;
            if (unc_read_at(c->io, hpos, r, 16) != UNC_OK) {
                err = UNC_ERR_TRUNCATED;
                goto out;
            }
            rsrclen  = unc_get_u32be(r);
            rsrccomp = unc_get_u32be(r + 4);
            rsrccrc  = unc_get_u16be(r + 8);
            rsrcmethod = r[12];
            hpos += 14;
            if (r[13]) {                    /* rsrc password key */
                if (!encrypted || !rsrclen || r[13] != UNC_SIT5_KEYLEN) {
                    err = UNC_ERR_CORRUPT;
                    goto out;
                }
                if (unc_read_at(c->io, hpos, rsrckey, UNC_SIT5_KEYLEN)
                    != UNC_OK) { err = UNC_ERR_TRUNCATED; goto out; }
                hasrsrckey = 1;
                hpos += r[13];
            }
        }
        datastart = hpos;

        /* The whole FInfo/DInfo at b+4..19 and FXInfo/DXInfo at b+20..35,
         * which StuffIt Expander 5.5 restores verbatim — MEASURED
         * 2026-10-17 on a sentinel copy of derived-FloatingNotes.sit
         * under Mac OS 9.2 (FORMATS.md, *Finder info in the archive*,
         * StuffIt 5; DECISIONS.md 2026-10-17, *the window StuffIt kept
         * in the name*). Version 1 only: at version 3 Expander 5.5
         * restores nothing of the block, above.
         *
         * Stated only where the block's own CRC holds. b+2 is CRC-16/ARC
         * of the whole second block, its own two bytes taken as zero —
         * measured on all 587 entries of the 53 Aladdin-written StuffIt 5
         * archives here, and Expander 5.5 refuses an entry whose word
         * disagrees. Type, creator and flags are delivered either way,
         * as they were before the word was read; the fork CRCs grade the
         * forks. What the word decides is whether the REST of the block
         * is trusted — a decision recorded in DECISIONS.md 2026-10-17,
         * *the archives' own Finder info*. */
        if (entryver == 1) {
            uint16_t bcrc, want = unc_get_u16be(hdr + 2);
            hdr[2] = hdr[3] = 0;
            bcrc = unc_crc16_arc(0, hdr, (flags2 & 1) ? 50 : 36);
            if (hasrsrckey) bcrc = unc_crc16_arc(bcrc, rsrckey, UNC_SIT5_KEYLEN);
            if (bcrc == want) {
                int k;
                for (k = 0; k < 32; k++) e.finder_info[k] = hdr[4 + k];
                /* Expander 5.5 clears a folder's on-desk (0x0001), as
                 * measured; the shell does that for every item
                 * (DECISIONS.md 2026-11-06, *the desk no folder is put
                 * on*). */
                e.meta |= UNC_META_FINFO | UNC_META_FXINFO;
            }
        }

        /* Path: parent from diroffs map, then this component. */
        {
            uint32_t plen;
            const uint8_t *ppath = sit5_dir_lookup(&dirs, diroffs, &plen);
            if (ppath) unc_entry_set_path(&e, ppath, plen);
            else       unc_entry_set_path(&e, name, 0);
            nomem = !ppath && diroffs && dirs.lost;
        }
        unc_entry_path_append(&e, name, namelen);

        {
            uint8_t rd[16];
            if (unc_read_at(c->io, pos + 10, rd, 8) == UNC_OK) {
                e.create_date = unc_get_u32be(rd);
                e.mod_date    = unc_get_u32be(rd + 4);
            }
        }

        if (isdir) {
            e.is_dir = 1;
            e.data_size = e.rsrc_size = 0;
            e.comp_data_size = e.comp_rsrc_size = 0;
            sret = c->sink->begin_entry(c->sink->ctx, &e);
            if (sret < 0) { err = UNC_ERR_SINK; goto out; }
            if (sret == 0 && c->sink->end_entry(c->sink->ctx, nomem ?
                                                UNC_ERR_MEM : UNC_OK) < 0) {
                err = UNC_ERR_SINK;
                goto out;
            }
            if (!nomem) sit5_dir_add(c, &dirs, pos, e.name, e.name_len);
            /* `numentries` is signed; a directory's declared child count is
             * attacker-controlled, so a sum past INT32_MAX is undefined and
             * can wrap negative, ending the walk early with success. */
            if ((uint32_t)numentries + dirfiles > 0x7FFFFFFFu) {
                err = UNC_ERR_CORRUPT;
                goto out;
            }
            numentries += (int32_t)dirfiles;
            pos = datastart;
            continue;
        }

        e.data_size = datalen;
        e.rsrc_size = (flags2 & 1) ? rsrclen : 0;
        e.comp_data_size = datacomp;
        e.comp_rsrc_size = rsrccomp;
        e.method_data = (uint8_t)datamethod;
        e.method_rsrc = (uint8_t)rsrcmethod;

        sret = c->sink->begin_entry(c->sink->ctx, &e);
        if (sret < 0) { err = UNC_ERR_SINK; goto out; }

        if (sret == 0) {
            int est = UNC_OK;
            if (nomem) {
                est = UNC_ERR_MEM;
            } else if (!c->opt.list_only) {
                if (encrypted && !havehash) {
                    /* Encrypted, but the archive header carries no hash
                     * to check a password against — nothing here can
                     * derive the key. */
                    est = UNC_ERR_ENCRYPTED;
                } else if (encrypted && !havekey &&
                           (est = sit5_archive_key(c, pwhash, archivekey))
                           != UNC_OK) {
                    /* est is UNC_ERR_PASSWORD: no usable password */
                } else if (datastart + rsrccomp < datastart ||
                           datastart + rsrccomp + datacomp < datastart ||
                           (fsize != UNC_SIZE_UNKNOWN &&
                            datastart + rsrccomp + datacomp > fsize)) {
                    est = UNC_ERR_TRUNCATED;
                } else {
                    if (encrypted) havekey = 1;
                    if (flags2 & 1) {
                        if (hasrsrckey) sit5_fork_key(cr, archivekey, rsrckey);
                        est = unc_sit_decode_fork(c, UNC_FORK_RSRC, datastart,
                                                  rsrccomp, rsrclen, rsrcmethod,
                                                  0, rsrccrc, iobuf, iocap,
                                                  obuf, ocap,
                                                  hasrsrckey ? cr : NULL);
                    }
                    if (est == UNC_OK) {
                        if (hasdatakey) sit5_fork_key(cr, archivekey, datakey);
                        est = unc_sit_decode_fork(c, UNC_FORK_DATA,
                                                  datastart + rsrccomp,
                                                  datacomp, datalen, datamethod,
                                                  0, datacrc, iobuf, iocap,
                                                  obuf, ocap,
                                                  hasdatakey ? cr : NULL);
                    }
                }
            }
            if (c->sink->end_entry(c->sink->ctx, est) < 0) {
                err = UNC_ERR_SINK;
                goto out;
            }
            if (unc_fatal(est)) {
                err = est;
                goto out;
            }
        }

        if (datastart + rsrccomp + datacomp < datastart) {
            err = UNC_ERR_CORRUPT;
            goto out;
        }
        pos = datastart + rsrccomp + datacomp;
    }

out:
    unc_free(c->al, cmt);
    unc_free(c->al, iobuf);
    unc_free(c->al, dirs.buf);
    return err;
}
