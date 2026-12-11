/*
 * fmt_applesingle.c — AppleSingle / AppleDouble decoder.
 *
 * Source: reference/notes/rfc1740.txt, appendices A and B — the whole
 * header, the predefined entry ids, and the epoch entry 8's dates are
 * counted from.
 *
 *   u32 magic     0x00051600 = AppleSingle, 0x00051607 = AppleDouble
 *   u32 version   0x00020000
 *   16 bytes filler (RFC: "all zeros")
 *   u16 count
 *   count × { u32 id, u32 offset, u32 length }
 *
 * Entry ids used: 1 = data fork, 2 = resource fork, 3 = real name,
 * 4 = comment ("Standard Macintosh comment"), 8 = dates ("the number of
 * seconds before or after 12:00 a.m. (midnight), January 1, 2000
 * Greenwich Mean Time", create/modify/backup/access, "Any unknown
 * entries are set to 0x80000000"), 9 = Finder info (FInfo then FXInfo,
 * 16 bytes each: type 4, creator 4, flags 2, ...), 10 = Macintosh file
 * info (three filler bytes, then ioFlAttrib, whose 0x01 is AS_LOCKED),
 * 12 = MS-DOS file info (a filler byte, then the attribute, whose 0x01
 * is AS_DOS_READONLY). Read-only on DOS is how HFS spells locked, so
 * either bit locks the file. 11 = ProDOS file info (access, file type,
 * aux type: the lock, and a type and creator where entry 9 gives none;
 * as_prodos, below).
 *
 * ONE tolerance here is not the RFC's, and cannot be, because the RFC
 * forbids what it tolerates: "byte ordering in the file fields follows
 * MC68000 conventions, most significant byte first". The byte-swapped
 * magics 0x00160500 / 0x07160500 and version 0x00000200 below accept a
 * header written the other way round, and read the entry table to
 * match. XADMaster is the sole source of that (NOTICE).
 * Source: reference/XADMaster/XADAppleSingleParser.m. It stops at the table:
 * the CONTENTS of entries 8 and 9 are read big-endian whatever the
 * header said, because the RFC defines them as Macintosh structures
 * rather than as header fields.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_applesingle_priv.h"

/* Cap on the entry table: real files have <10 entries; 64 is generous
 * and keeps the on-stack table small (64 * 12 = 768 bytes). */
#define AS_MAX_ENTRIES 64

/* unc_as_record, entries 8, 9, 10 and 12, is in fmt_applesingle_probe.c:
 * MIME's appledouble and the Mac OS X sidecars read it too, so it stays
 * resident on the Macintosh while this reader is an overlay. */

/* AppleSingle entry 11, ProDOS File Info: `access`, the file type and the
 * aux type, as a Macintosh file's lock, type and creator.
 *
 * Source: the layout, 8 bytes big-endian — access u16 (ProDOS's access
 * byte in the low byte), file type u16, aux type u32 — is CiderPress II
 * 1.2.0's reader and writer (DiskArc/Arc/AppleSingle_FileEntry.cs, read
 * 527-540, write 972-982); rfc1740.txt gives only the length. The lock:
 * ProDOS's write-enable bit, 0x02, clear is HFS's locked
 * (DiskArc/FS/HFS_FileEntry.cs, Access). The type: FileAttribs.cs,
 * ProDOSToHFS, which follows "GS/OS AppleShare File System Translator
 * External ERS" (1992) as that file quotes it, creator 'pdos' and
 * TXT/$0000 'TEXT', SYS 'PSYS', S16 'PS16' unless its aux is $DBxx,
 * MDI/$0000 'MIDI', SND/$0000 'AIFF' and /$0001 'AIFC', LBR/$0005 a Disk
 * Copy image, and otherwise 'p', the type byte and the aux word. Two
 * choices, each held to CiderPress II writing the same files to an HFS
 * disk (tools/run_meta.py, PRODOS_CP2; DECISIONS.md 2026-12-11, *the
 * ProDOS file info*): SRC is 'p'-encoded, as its code does, where the
 * comment it quotes says 'TEXT'; and NON/$0000, which it treats as no
 * type at all, states none. Entry 9, where present, wins the type and
 * creator, as there; the lock is the access byte's either way.
 *
 * Here, in the reader, and not in unc_as_record: that one is resident on
 * the Macintosh for MIME's appledouble part and the Mac OS X sidecars,
 * which this would cost every extraction's budget, and Mac OS X's
 * copyfile writes no entry 11; MIME and the sidecars leave it unread
 * (OPEN_ITEMS.md, *The metadata the archives hold and the readers
 * drop*). */
/* The named types: file type, how the aux type must match (0 equal to
 * `aux`, 1 anything, 2 anything but $DBxx), aux, the Macintosh type. */
static const uint8_t AS_PRODOS_NAMED[7][8] = {
    { 0x04, 0, 0x00, 0x00, 'T', 'E', 'X', 'T' },
    { 0xFF, 1, 0x00, 0x00, 'P', 'S', 'Y', 'S' },
    { 0xB3, 2, 0x00, 0x00, 'P', 'S', '1', '6' },
    { 0xD7, 0, 0x00, 0x00, 'M', 'I', 'D', 'I' },
    { 0xD8, 0, 0x00, 0x00, 'A', 'I', 'F', 'F' },
    { 0xD8, 0, 0x00, 0x01, 'A', 'I', 'F', 'C' },
    { 0xE0, 0, 0x00, 0x05, 'd', 'I', 'm', 'g' },  /* creator 'dCpy' */
};

static void as_prodos(UncEntryInfo *e, uint8_t access, uint8_t ft,
                          uint16_t aux)
{
    const uint8_t *r;
    unsigned i;
    if (e->locked != UNC_LOCK_YES)
        e->locked = (access & 0x02) ? UNC_LOCK_NO : UNC_LOCK_YES;
    if ((e->meta & UNC_META_FINFO) || e->type || e->creator
        || (ft == 0 && aux == 0))
        return;
    e->creator = 0x70646F73u;                          /* 'pdos' */
    e->type = 0x70000000u | (uint32_t)ft << 16 | aux;  /* 'p' ft aux */
    for (i = 0; i < 7; i++) {
        r = AS_PRODOS_NAMED[i];
        if (r[0] != ft) continue;
        if (r[1] == 0 ? aux != unc_get_u16be(r + 2)
                      : r[1] == 2 && (aux >> 8) == 0xDB) continue;
        e->type = unc_get_u32be(r + 4);
        if (i == 6) e->creator = 0x64437079u;          /* 'dCpy' */
        return;
    }
}


static uint32_t as_get_u32(const uint8_t *p, int be)
{
    return be ? unc_get_u32be(p) : unc_get_u32le(p);
}

static int as_stream_fork(UncCtx *c, UncFork fork, uint32_t offs,
                          uint32_t size, uint8_t *buf, uint32_t bufsz)
{
    if (c->io->seek(c->io->ctx, offs) < 0) return UNC_ERR_IO;
    return unc_copy_fork(c, fork, size, buf, bufsz);
}

int unc_appledouble_extract(UncCtx *c)
{
    uint8_t hdr[26];
    uint8_t etab[AS_MAX_ENTRIES * 12];
    /* Big enough for the longest name the engine carries: this
     * was 64 until 2026-08-27, which cut a real-name entry
     * without saying so (DECISIONS.md, the name cap). */
    uint8_t tmp[UNC_NAME_MAX + 1];
    UncEntryInfo e;
    uint32_t magic, filesize;
    int be, i, n, err, sret;
    uint32_t dataoffs = 0, datalen = 0, rsrcoffs = 0, rsrclen = 0;
    int have_data = 0, have_rsrc = 0;
    uint32_t cmtoffs = 0, cmtlen = 0, n32;
    int cut = 0;


    err = unc_read_at(c->io, 0, hdr, 26);
    if (err != UNC_OK) return err;

    magic = unc_get_u32be(hdr);
    if (magic == AS_MAGIC_SINGLE || magic == AS_MAGIC_DOUBLE) be = 1;
    else if (magic == AS_MAGIC_SINGLE_LE || magic == AS_MAGIC_DOUBLE_LE) be = 0;
    else return UNC_ERR_FORMAT;

    filesize = unc_io_size32(c->io);

    n = be ? unc_get_u16be(hdr + 24) : unc_get_u16le(hdr + 24);
    if (n > AS_MAX_ENTRIES) n = AS_MAX_ENTRIES;  /* ignore the excess */
    err = unc_read_full(c->io, etab, n * 12);
    if (err != UNC_OK) return err;

    unc_entry_clear(&e);

    for (i = 0; i < n; i++) {
        const uint8_t *ent = etab + i * 12;
        uint32_t id   = as_get_u32(ent, be);
        uint32_t offs = as_get_u32(ent + 4, be);
        uint32_t elen = as_get_u32(ent + 8, be);

        /* An entry that runs past the end of the file means the file was
         * CUT: the table states every entry's offset and length (RFC 1740,
         * appendix B), so bytes it promises and the file lacks are bytes
         * that went missing. Until 2026-10-17 such an entry was skipped and
         * the file called complete — `unar` calls it broken, and so does
         * every other walk here (tools/run_truncation.py, which found it
         * with the corpus's first AppleSingle fixtures). The forks are
         * still streamed, so what is there comes out and their own read
         * ends the entry as truncated; any other entry is dropped. */
        if (filesize != UNC_SIZE_UNKNOWN &&
            (offs > filesize || elen > filesize - offs)) {
            cut = 1;
            if (id != 1 && id != 2) continue;
        }

        /* Entries 8 to 12 are fixed records of at most 32 bytes: one read
         * for all of them, before the switch. */
        n32 = 0;
        if (id >= 8 && id <= 12) {
            n32 = elen < 32 ? elen : 32;
            if (unc_read_at(c->io, offs, tmp, (int32_t)n32) != UNC_OK)
                continue;
        }

        switch (id) {
        case 1: dataoffs = offs; datalen = elen; have_data = 1; break;
        case 2: rsrcoffs = offs; rsrclen = elen; have_rsrc = 1; break;
        case 3: /* real name */
            if (elen > 0) {
                uint32_t nl = elen < sizeof tmp ? elen : (uint32_t)sizeof tmp;
                if (unc_read_at(c->io, offs, tmp, (int32_t)nl) == UNC_OK) {
                    unc_entry_set_name(&e, tmp, nl);
                    if (elen > nl) {
                        e.name_truncated = 1;
                        e.name_full_len = (uint16_t)(elen > 65535u ? 65535u
                                                                   : elen);
                        /* The entry is still on disk in front of us, so
                         * a host with room can be handed all of it. */
                        if (c->opt.long_name && c->opt.long_name_cap > 1) {
                            uint32_t want = elen < c->opt.long_name_cap - 1u
                                          ? elen : c->opt.long_name_cap - 1u;
                            if (unc_read_at(c->io, offs, c->opt.long_name,
                                            (int32_t)want) == UNC_OK) {
                                c->opt.long_name[want] = 0;
                                e.name_truncated = 2;
                            }
                        }
                    }
                }
            }
            break;
        case 4: /* comment: read once the table is done, into tmp */
            cmtoffs = offs;
            cmtlen = elen;
            break;
        case 8:  /* dates: always big-endian, epoch 2000 (file comment) */
        case 9:  /* Finder info: FInfo, then FXInfo */
        case 10: /* Macintosh file info: ioFlAttrib in the fourth byte */
        case 12: /* MS-DOS file info: the attribute in the second byte */
            unc_as_record(&e, id, tmp, n32);
            break;
        case 11: /* ProDOS file info: access, file type, aux type */
            if (n32 >= 8)
                as_prodos(&e, tmp[1], tmp[3], unc_get_u16be(tmp + 6));
            break;
        default:
            break;
        }
    }

    /* A file with no "real name" entry has no name at all — Netatalk
     * writes AppleDouble sidecars that way, and every `._X` beside an
     * `X` on a Mac volume is one. The host's filename is then the only
     * name there is, which is what every other name-less format here
     * does (gzip, .Z, the DiskDoubler single-file container, `SPLT`,
     * uuencode). Without this the sink is handed an empty name and
     * writes "_". */
    if (e.name_len == 0 && c->opt.name_hint && c->opt.name_hint_len)
        unc_entry_set_name(&e, c->opt.name_hint, c->opt.name_hint_len);

    /* The comment, into tmp now that the name is out of it: tmp lives
     * until this function returns, which is after end_entry. */
    if (cmtlen) {
        uint32_t cl = cmtlen < UNC_ENTRY_COMMENT_MAX ? cmtlen
                                                    : UNC_ENTRY_COMMENT_MAX;
        if (unc_read_at(c->io, cmtoffs, tmp, (int32_t)cl) == UNC_OK) {
            e.comment = tmp;
            e.comment_len = (uint16_t)cl;
        }
    }

    e.data_size = have_data ? datalen : 0;
    e.rsrc_size = have_rsrc ? rsrclen : 0;
    e.comp_data_size = e.data_size;
    e.comp_rsrc_size = e.rsrc_size;

    sret = c->sink->begin_entry(c->sink->ctx, &e);
    if (sret < 0) return UNC_ERR_SINK;
    if (sret > 0) return UNC_OK;

    err = UNC_OK;
    if (!c->opt.list_only) {
        uint32_t bufsz = UNC_COPY_BUF;
        uint8_t *buf = (uint8_t *)unc_alloc(c->al, bufsz);
        if (!buf) err = UNC_ERR_MEM;
        if (err == UNC_OK) {
            if (have_data && datalen > 0)
                err = as_stream_fork(c, UNC_FORK_DATA, dataoffs, datalen,
                                     buf, bufsz);
            if (err == UNC_OK && have_rsrc && rsrclen > 0)
                err = as_stream_fork(c, UNC_FORK_RSRC, rsrcoffs, rsrclen,
                                     buf, bufsz);
            unc_free(c->al, buf);
        }
        if (cut && (err == UNC_OK || err == UNC_ERR_IO))
            err = UNC_ERR_TRUNCATED;
    }

    if (c->sink->end_entry(c->sink->ctx, err) < 0) return UNC_ERR_SINK;
    if (unc_fatal(err))
        return err;
    return UNC_OK;
}
