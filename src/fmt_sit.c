/*
 * fmt_sit.c — StuffIt classic (1.5.1–4.x) container, methods 0/1/2/3
 * in M5; further methods land with M6.
 *
 * Sources. The CONTAINER is the format's own published description
 * since 2026-09-20 — docs/formats/stuffit-method-13.md and
 * reference/notes/sit_format_theunarchiver.md, which a reader written
 * from it alone walks 103 archives with, every entry matching the name
 * the oracle recorded (tools/derive_sit13.py). Method 3's tree is
 * docs/formats/serialized-huffman-tree.md, method 8's coder is
 * docs/formats/stuffit-method-8-mw.md, method 13's is the first note
 * above, and method 6's code book and framing are
 * docs/formats/stuffit-method-6.md. Nothing in this file is
 * XADCompressHandle.m's or macunpack/sit.c's any more, and nothing
 * on the PLAIN path is XADStuffItParser.m's, since 2026-09-21:
 * method 6's framing was the last of it, and the RLE90 filter left
 * the same day for the format's own published description,
 * reference/notes/rle90_theunarchiver.md, which states every rule it
 * implements. The ENCRYPTED fork's key layout left XADStuffItParser.m
 * on 2026-09-27 for Aladdin's own output (sit_fork_crypt; corrected
 * here 2026-11-22, where it still said otherwise).
 *
 * Archive header (22 bytes): u32 magic ('SIT!' or installer 'ST..'
 * variants), u16 numfiles, u32 totalsize, u32 magic2 'rLau', u8
 * version, 1 reserved byte, u32 headersize, u16 crc. The entry walk
 * simply runs while another 112-byte entry header fits below
 * totalsize.
 *
 * Entry header (112 bytes, u16 CRC-16/ARC of bytes 0..109 at 110):
 *   0 u8 rsrc method | 1 u8 data method | 2 u8 namelen | 3 name[31]
 *   34 u16 name crc | ... | 48 u16 numfiles (dirs) | 50..65 offsets |
 *   66 u32 type | 70 u32 creator | 74 u16 finderflags |
 *   76 u32 createdate | 80 u32 moddate | 84 u32 rsrclen |
 *   88 u32 datalen | 92 u32 rsrccomplen | 96 u32 datacomplen |
 *   100 u16 rsrc crc | 102 u16 data crc | 104 u8 rsrc crypt pad |
 *   105 u8 data crypt pad | 106 u8 data optimizer | 107 u8 data
 *   encryptor | 108 u8 rsrc optimizer | 109 u8 rsrc encryptor |
 *   110 u16 header crc
 * and, in the same per-fork pattern, 46 u8 data compressor module,
 * 47 u8 rsrc compressor module.
 * Fork data follows the header: rsrc fork first, then data fork.
 *
 * Method byte: 0x80 = encrypted flag, 0x40 = an Optimizer ran on this
 * fork; masked value 0x20 = folder start, 0x21 = folder end. **0x10 on
 * a FILE entry is `NewDE`**, the second cipher built into StuffIt
 * Deluxe 2.0.1 — not a folder flag: measured 2026-10-02 on an archive
 * its own script wrote with `Stuff … with fast newde`, whose method
 * bytes are 0x12 and whose 286 compressed bytes differ from the
 * unencrypted archive's in 285 places. The folder markers carry it
 * too, where it does mean "this folder holds encrypted entries", which
 * is why SIT_FOLDER_MASK takes it out of the comparison.
 * Plain methods: 0 store, 1 RLE90, 2 compress LZW (14-bit, block
 * mode), 3 Huffman (bit-serialized tree), 5 LZAH, 6 fixed Huffman,
 * 7 an external Compressor module, 8 MW, 13 LZSS+Huffman,
 * 14 installer, 15 Arsenic.
 *
 * THE SIX MODULE-ID BYTES, the 0x40 flag and method 7 —
 *   Source: StuffIt Deluxe 2.0.1's own application, disassembled
 *   (`CODE` 8 and 11 of `StuffIt Deluxe™`, off the installer payload
 *   on disk 1 of `stuffit-deluxe-v2.sit`). Nothing published names
 *   these bytes; XADStuffItParser.m calls all six unknown.
 * — are read rather than guessed: the Get Info pane
 * hands a fork's method byte and those three bytes to the module
 * manager in its CODE 8, which matches an installed module whose
 * 'COMP'/'DCMP' resource id is (class << 8) | the byte — class 0 for
 * an Optimizer, 1 for a Compressor, 2 for an Encryptor. The same call
 * gets the two lengths from offsets 84/92 and 88/96, which is what
 * fixes the base and so the six offsets above. FORMATS.md, *StuffIt
 * 2.0's pluggable modules, and what an "Optimizer" was*, has the
 * derivation; DECISIONS.md 2026-09-28, *the six bytes Aladdin's own
 * Get Info pane reads*, has why it is a reading and not an
 * observation.
 *
 * Harness: tests/harness/run_sitopt.py
 * Harness: tests/harness/run_sitcombo.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define SIT_FILEHDRSIZE 112
#define SIT_ENCRYPTED   0x80
#define SIT_NEWDE       0x10  /* on a FILE entry: `NewDE`, built in    */
#define SIT_OPTIMIZED   0x40  /* an Optimizer module ran on this fork  */
#define SIT_FOLDER_MASK 0x6F  /* ~(0x80|0x10) */
#define SIT_STARTFOLDER 0x20
#define SIT_ENDFOLDER   0x21
#define SIT_METH_MODULE 7     /* nibble: an external Compressor module */

/* Which add-on module one fork needs, or UNC_MODULE_NONE. `rsrc` is 1
 * for the resource fork, which is what every one of these fields keeps
 * next to the data fork's: method 0 beside 1, optimizer 108 beside 106,
 * encryptor 109 beside 107, compressor 47 beside 46 — so the offsets
 * are arithmetic rather than a branch each.
 *
 * An Optimizer and an Encryptor can both have run; the Optimizer is
 * reported, because encryption has an error code of its own and this
 * one does not. A fork of length zero went through nothing, whatever
 * its method byte says. */
/* Optimizer id 255 is not an id. It is the value StuffIt Deluxe 2.0.1
 * writes for an Optimizer that CANNOT BE UNDONE, and the entry is then
 * decoded normally rather than refused — measured, against the only
 * implementation there is: 2.0.1 stuffed a text file with `Text 1`
 * enabled, wrote 255, and unstuffing that archive with 2.0.1 ITSELF
 * gives back the optimized bytes and no resource fork (FORMATS.md,
 * *Where an archive names the module*). `Text 1` has no 'DCMP' because
 * there is nothing to undo, the application's own Get Info pane
 * special-cases 255 before it looks any module up, and refusing such an
 * entry would withhold the only bytes that exist. */
/* What an Optimizer's id means for decoding. Every one of these is the
 * module's own 'DCMP' resource, disassembled, and every one that is
 * undone here is graded against an archive StuffIt Deluxe 2.0.1 wrote
 * (tests/harness/run_sitopt.py; FORMATS.md, *What an Optimizer did to the
 * fork*). An id that is not listed is REFUSED by name — this engine
 * undoes what it has read and nothing it has guessed at. */
#define SIT_OPT_SOUND1       1   /* byte-wise delta over the fork       */
#define SIT_OPT_PHOTOSHOP1   2   /* the same filter, same code          */
#define SIT_OPT_JPEGLOSSY    3   /* C-Cube JPEG in a TIFF (sit_ccube.c) */
#define SIT_OPT_MACPAINT1    4   /* drops a painting's 512-byte header  */
#define SIT_OPT_IRREVERSIBLE 255

/* The ENCRYPTOR id, at header 107 (data) and 109 (rsrc), beside the
 * Optimizer's at 106/108. `src/unc_crypt.c` implements exactly one
 * scheme — StuffItDES, the one StuffIt Deluxe 3.5.1 writes — and 3.5.1's
 * own three archives carry **4** there (tools/vmac/sitcrypt.py).
 * `PassLock`, the 1990 plug-in, carries **2**: measured 2026-10-02 on
 * the first archive this project has from any of 2.x's three encryptor
 * modules (tools/vmac/sitopt.py --psencgui). Its container is the same
 * shape — sixteen bytes of key after the ciphertext, the pad count at
 * 104/105, an 'MKey' in the archive's resource fork — so nothing but
 * this id tells the two apart, and without it the built-in cipher runs
 * on PassLock's bytes and reports the garbage it produces as a corrupt
 * archive.
 *
 * **Zero is accepted too, and is not the same claim.** It is what this
 * project's own `tools/synth_crypt.py` writes, and no real writer has
 * been seen to leave it unset — so zero means "the field says nothing"
 * and is read as the built-in scheme, where 2 is a positive statement
 * that some other module did the work. Refusing zero would reject
 * sixteen cases of `tools/run_crypt.py` that decrypt correctly. */
#define SIT_ENC_STUFFITDES   4
#define SIT_ENC_UNSET        0
/* And `PassLock` is id 2, which this engine reads WITHOUT a password,
 * because there is nothing to read past: measured 2026-10-02 on two
 * archives StuffIt Deluxe 2.0.1 wrote with the module armed — an
 * optimized 22,097-byte stored fork and a 286-byte LZW one — against
 * the unencrypted archives of the same subjects. Every compressed byte
 * of both forks is IDENTICAL; the module appends sixteen bytes of key
 * material and the method's padding and enciphers nothing. So its
 * protection is enforced by the application that wrote it and not by
 * the file, and refusing such an entry withholds bytes that are in the
 * clear (FORMATS.md, *Encryption*).
 *
 * **And the module's own code says the same.** Its `DCMP`'s data path
 * — `*selector > 0`, the one handed a block of the fork — pushes the
 * buffer pointer and calls a routine that sets a flag in the module's
 * globals and returns; the pointer is never dereferenced, and the
 * `COMP` side is the same shape. So nothing is transformed in either
 * direction, by design, and the entry's own CRC-16 then verifies what
 * this engine produces. PassLock's About box puts it in its author's
 * words: *"PassLock provides simple password protection for files"*
 * (Graven Imagery, 1990). */
#define SIT_ENC_PASSLOCK     2
#define SIT_ENC_DES          1   /* 2.x's built-in `DES`              */
#define SIT_ENC_NEWDEX       3   /* the optional disk's `NewDEx`      */
#define SIT_ENC_DESEX       64   /* the optional disk's `DESex`       */

/* Which cipher a fork's bytes are under — FIVE ways of saying three
 * things, measured 2026-10-02 against a known plaintext on archives
 * StuffIt Deluxe 2.0.1 wrote (FORMATS.md, *The three ways 2.0.1
 * encrypts*):
 *
 *   `NewDE` built in   0x10 on the method byte, no id   StuffItDES, CBC
 *   `NewDEx` module    0x80, id 3                       the same
 *   `DES` built in     0x80, id 1                       standard DES, CBC
 *   `DESex` module     0x80, id 64                      the same
 *   3.5's built-in     0x80, id 4 (or unset)            the 8-byte feedback
 *
 * So the two plug-ins off the optional disk are the two built-in
 * ciphers packaged as modules, which is what their names say and what
 * an archive from each confirms. The key derivation above all of them
 * is one piece of code. */
static int sit_scheme(unsigned meth, unsigned id)
{
    if (meth & SIT_NEWDE)        return UNC_SIT_SCHEME_NEWDE;
    if (id == SIT_ENC_NEWDEX)    return UNC_SIT_SCHEME_NEWDE;
    if (id == SIT_ENC_DES || id == SIT_ENC_DESEX)
        return UNC_SIT_SCHEME_DES;
    return UNC_SIT_SCHEME_FEEDBACK;
}

/* The id is read only where a module could have written it. Method 13
 * is "unknown method" to 2.0.1 (STR# 261), so no 2.x module wrote a
 * method-13 fork, and 3.x's own scheme is the built-in one. InstallerMaker
 * 1.0.3 leaves other values there: measured 2026-10-10 on Aladdin's
 * Shortcut 1.5.3 Update, whose `Shortcut™` carries 3 (`NewDEx`) and
 * `Viewer Engine™` 5 at 109, and both decrypt under the built-in scheme
 * and the password their eleven siblings take, byte for byte what
 * Aladdin's own installer writes (FORMATS.md, *Where an archive names
 * the module*). */
#define SIT_METH_LZH 13
#define sit_enc_id(meth, id) \
    (((meth) & 0x0f) == SIT_METH_LZH ? SIT_ENC_UNSET : (unsigned)(id))

/* All six this engine knows what to do with: 0 (the field unset) and 4
 * (3.5's built-in feedback); 1 and 64, which are `DES` and `DESex`;
 * 3, `NewDEx`; and 2, `PassLock`, which enciphers nothing. An id
 * outside this set is some third party's module and is refused by
 * number — nothing here has one. */
#define sit_enc_known(id) ((id) == SIT_ENC_STUFFITDES || \
                           (id) == SIT_ENC_UNSET || \
                           (id) == SIT_ENC_DES || \
                           (id) == SIT_ENC_DESEX || \
                           (id) == SIT_ENC_NEWDEX || \
                           (id) == SIT_ENC_PASSLOCK)

#include "fmt_sit_priv.h"


static int sit_opt_decodable(uint8_t id)
{
    switch (id) {
    case SIT_OPT_IRREVERSIBLE: return SIT_OPTDEC_ASIS;
    case SIT_OPT_SOUND1:
    case SIT_OPT_PHOTOSHOP1:   return SIT_OPTDEC_DELTA;
    case SIT_OPT_MACPAINT1:    return SIT_OPTDEC_PNTG;
    case SIT_OPT_JPEGLOSSY:    return SIT_OPTDEC_JPEG;
    default:                   return SIT_OPTDEC_REFUSE;
    }
}
static unsigned sit_fork_module(const uint8_t *hdr, int rsrc, uint32_t len,
                                uint8_t *id)
{
    uint8_t meth = hdr[1 - rsrc];

    *id = 0;
    if (len == 0) return UNC_MODULE_NONE;
    /* An ENCRYPTOR this engine cannot read outranks an Optimizer, and
     * an entry can carry both: StuffIt Deluxe 2.0.1 with `JPEG Lossy`
     * enabled and `PassLock` armed writes 0xc0 as the method byte, the
     * Optimizer's 3 at 106 and the encryptor's 2 at 107. Reporting the
     * Optimizer there would be true and useless — nothing can get as
     * far as running it — and until 2026-10-02 it is what happened, so
     * the entry came back as a corrupt archive instead of as one
     * nothing can open (cli/main.c names the module). */
    if ((meth & SIT_ENCRYPTED) && !sit_enc_known(hdr[107 + 2 * rsrc])) {
        *id = hdr[107 + 2 * rsrc];
        return UNC_MODULE_ENCRYPTOR;
    }
    if (meth & SIT_OPTIMIZED) {
        *id = hdr[106 + 2 * rsrc];
        return UNC_MODULE_OPTIMIZER;
    }
    if ((meth & 0x0f) == SIT_METH_MODULE) {
        *id = hdr[46 + rsrc];
        return UNC_MODULE_COMPRESSOR;
    }
    if (meth & SIT_ENCRYPTED) {
        *id = hdr[107 + 2 * rsrc];
        return UNC_MODULE_ENCRYPTOR;
    }
    return UNC_MODULE_NONE;
}



/* ------------------------------------------------------------------ */
/* Encryption                                                         */
/*                                                                    */
/* An encrypted fork carries sixteen bytes of key material at its END  */
/* (so its compressed length is sixteen more than the ciphertext), and */
/* the byte at header offset 104/105 says how many bytes the last      */
/* plaintext block was padded with — which nothing here reads, because */
/* every method stops when it has produced the fork's declared length  */
/* and so never consumes the padding. XADMaster shortens the stream by */
/* it instead; same result — and since nothing here reads the byte,    */
/* it is an observation and not a source. The other half of the key is */
/* the                                                                 */
/* ARCHIVE's 'MKey' resource, which is in its resource fork and not in */
/* the stream at all: without it nothing can decrypt this, and the     */
/* entry fails UNC_ERR_ENCRYPTED rather than asking for a password it  */
/* could not use.                                                     */
/* THE LAYOUT IS MEASURED, since 2026-09-27, against the three         */
/* archives StuffIt Deluxe 3.5.1 wrote itself under Mini vMac          */
/* (tools/vmac/sitcrypt.py, passwords of 8, 9 and 17 characters).      */
/* Moving the sixteen bytes to the START of the fork, or eight bytes   */
/* earlier than its end, makes all three fail to decode — 24 problems  */
/* against 0 in tools/run_crypt.py — so the key material is at the     */
/* END and exactly there, on the evidence of Aladdin's own output      */
/* rather than XADStuffItParser.m's word                               */
/* (DECISIONS.md 2026-09-27, *the layout Aladdin's own output          */
/* settled*).                                                          */
/* ------------------------------------------------------------------ */

static int sit_fork_crypt(UncCtx *c, UncCrypt *cr, uint32_t at,
                          uint32_t complen, int scheme)
{
    uint8_t entrykey[16];
    int attempt = 0;

    if (!c->opt.mkey) return UNC_ERR_ENCRYPTED;
    if (complen < 16) return UNC_ERR_CORRUPT;
    if (unc_read_at(c->io, at + complen - 16, entrykey, 16) != UNC_OK)
        return UNC_ERR_TRUNCATED;
    for (;;) {
        int err = unc_password(c, attempt > 0);
        if (err != UNC_OK) return err;
        err = unc_crypt_sit(cr, c->al, c->pw, c->pwlen, entrykey,
                            c->opt.mkey, scheme);
        if (err == UNC_OK) return UNC_OK;
        attempt++;              /* the archive rejected it; ask again */
    }
}

/* ------------------------------------------------------------------ */
/* Container walk                                                     */
/* ------------------------------------------------------------------ */

#define SIT_MAX_DEPTH 32

/* The Finder info, the lock and a folder's window, stated exactly as
 * StuffIt Expander 4.0.2 puts them back: no more and no less, garbage
 * values included, which it writes as they stand.
 *
 * Source: FORMATS.md, *Finder info in the archive*, table *StuffIt
 * classic, read by StuffIt Expander 4.0.2*; DECISIONS.md 2026-10-17,
 * *the window StuffIt kept in the name*. Measured, not published: 225
 * corpus archives and 21 sentinel archives through Expander under
 * emulation, every catalog record read back (tools/vmac/sitmeta.py).
 *
 *   gate "crc": @34 is the CRC-16/ARC of bytes 2..33 (the name's length
 *     byte and its 31-byte field). Writers that do not compute it leave
 *     name leftovers in @34..65, and Expander then restores no position,
 *     rectangle, scroll or lock.
 *   gate "v2": archive byte 14 >= 2, for a folder's flags and view.
 *   file:   type @66, creator @70, fdFlags @74;
 *           fdLocation @62..65 (v, h) under "crc", except (-1,-1); where
 *           no location is restored, inited (0x0100) goes too, so the
 *           Finder places the icon; fdFldr 0; locked = bit 15 of @36,
 *           under "crc" (any version).
 *   folder: frRect @38..45 under "crc"; frFlags @74 under "v2";
 *           frLocation @70..73 under "crc", else (-1,-1); frView
 *           @68 under "v2"; frScroll @100..103 under "crc", stored h
 *           then v. The rest of DXInfo is 0.
 * Nothing in the header becomes FXInfo, a backup date or fdFldr: the
 * measurement found no byte Expander reads for them (DECISIONS.md, same
 * entry). All 16 bytes are stated, the parts Expander does not restore
 * at what it writes, so the shell's inited rule behaves as Expander's.
 * Expander also clears on-desk (0x0001) everywhere and writes a top
 * folder at (-1,-1): the shell does both for every format (DECISIONS.md
 * 2026-11-06, *the desk no folder is put on*), so they are not done here.
 * finder_flags is left as the archive stores it: the flags written are
 * fi[8..9]. */
static void sit_finder(UncEntryInfo *e, const uint8_t *h, int v2)
{
    uint8_t *fi = e->finder_info;
    int crc = unc_crc16_arc(0, h + 2, 32) == unc_get_u16be(h + 34);
    unsigned fl = unc_get_u16be(h + 74);
    int k;

    if (e->is_dir) {
        if (!v2) fl = 0;
        for (k = 0; k < 4; k++) {
            if (crc) {
                fi[k] = h[38 + k];
                fi[4 + k] = h[42 + k];
                fi[16 + k] = h[100 + (k ^ 2)];       /* stored h, v */
            }
            fi[10 + k] = crc ? h[70 + k] : 0xFF;
        }
        if (v2) {
            fi[14] = h[68];
            fi[15] = h[69];
        }
        e->meta = UNC_META_FINFO | UNC_META_FXINFO;
    } else {
        int placed = crc && unc_get_u32be(h + 62) != 0xFFFFFFFFu;
        for (k = 0; k < 8; k++) fi[k] = h[66 + k];
        for (k = 0; k < 4; k++) fi[10 + k] = placed ? h[62 + k] : 0;
        if (!placed) fl &= 0xFEFFu;
        e->meta = UNC_META_FINFO;
        e->locked = !crc ? UNC_LOCK_UNKNOWN
                  : (h[36] & 0x80) ? UNC_LOCK_YES : UNC_LOCK_NO;
    }
    fi[8] = (uint8_t)(fl >> 8);
    fi[9] = (uint8_t)fl;
    /* finder_flags stays the header's own word, as stored (what `unar`
     * reports, and what the differential suite holds it to); the flags
     * a host WRITES are fi[8..9] (include/macextract.h). */
    e->finder_flags = unc_get_u16be(h + 74);
}

int unc_sit_extract(UncCtx *c)
{
    uint8_t hdr[SIT_FILEHDRSIZE];
    uint32_t totalsize, pos, fsize;
    uint8_t path[UNC_NAME_MAX + 1];
    uint16_t plen = 0;
    uint16_t pathlens[SIT_MAX_DEPTH];
    int depth = 0, v2;
    uint8_t *iobuf, *obuf;
    UncCrypt *cr;
    uint32_t iocap = UNC_IOBUF, ocap = UNC_IOBUF;
    int err = UNC_OK, cut = 0;

    fsize = unc_io_size32(c->io);

    if (unc_read_at(c->io, 0, hdr, 22) != UNC_OK) return UNC_ERR_FORMAT;
    if (!unc_sit_probe(hdr, 22, NULL)) return UNC_ERR_FORMAT;
    v2 = hdr[14] >= 2;           /* sit_finder's "v2" gate */
    /* The archive states its own length. A file SHORTER than that is
     * cut, and clamping the walk to what is there — which is what keeps
     * it inside the file — is exactly the step that used to erase the
     * evidence: the loop then ended tidily at the new end and the run
     * reported success with the entries beyond the cut missing. Clamp,
     * and remember (2026-08-29; BLOCKERS.md). */
    totalsize = unc_get_u32be(hdr + 6);
    if (fsize != UNC_SIZE_UNKNOWN && totalsize > fsize) {
        totalsize = fsize;
        cut = 1;
    }
    pos = 22;

    iobuf = (uint8_t *)unc_alloc(c->al, iocap + ocap + (uint32_t)sizeof *cr);
    if (!iobuf) return UNC_ERR_MEM;
    obuf = iobuf + iocap;
    cr = (UncCrypt *)(void *)(obuf + ocap);
    unc_crypt_init(cr);

    while (pos + SIT_FILEHDRSIZE <= totalsize) {
        uint32_t namelen, rmeth, dmeth, rlen, dlen, rcomp, dcomp, start;
        UncEntryInfo e;
        int sret, est, needmod, ddec = SIT_OPTDEC_ASIS,
            rdec = SIT_OPTDEC_ASIS;

        if (unc_read_at(c->io, pos, hdr, SIT_FILEHDRSIZE) != UNC_OK) {
            err = UNC_ERR_TRUNCATED;
            break;
        }
        if (unc_crc16_arc(0, hdr, 110) != unc_get_u16be(hdr + 110)) {
            /* Without a valid header there is no way to find the next
             * entry (XADStuffItParser raises a checksum exception). */
            err = UNC_ERR_CORRUPT;
            break;
        }

        rmeth = hdr[0];
        dmeth = hdr[1];
        namelen = hdr[2];
        if (namelen > 31) namelen = 31;
        rlen  = unc_get_u32be(hdr + 84);
        dlen  = unc_get_u32be(hdr + 88);
        rcomp = unc_get_u32be(hdr + 92);
        dcomp = unc_get_u32be(hdr + 96);
        start = pos + SIT_FILEHDRSIZE;

        if ((rmeth & SIT_FOLDER_MASK) == SIT_STARTFOLDER ||
            (dmeth & SIT_FOLDER_MASK) == SIT_STARTFOLDER) {
            unc_entry_clear(&e);
            unc_entry_set_path(&e, path, plen);
            unc_entry_path_append(&e, hdr + 3, namelen);
            e.is_dir = 1;
            e.data_size = e.rsrc_size = 0;
            e.comp_data_size = e.comp_rsrc_size = 0;
            sit_finder(&e, hdr, v2);
            e.create_date  = unc_get_u32be(hdr + 76);
            e.mod_date     = unc_get_u32be(hdr + 80);
            sret = c->sink->begin_entry(c->sink->ctx, &e);
            if (sret < 0) { err = UNC_ERR_SINK; goto out; }
            if (sret == 0 && c->sink->end_entry(c->sink->ctx, UNC_OK) < 0) {
                err = UNC_ERR_SINK;
                goto out;
            }
            if (depth + 1 >= SIT_MAX_DEPTH) { err = UNC_ERR_CORRUPT; goto out; }
            pathlens[depth++] = plen;
            plen = e.name_len;
            {
                uint32_t i;
                for (i = 0; i < e.name_len; i++) path[i] = e.name[i];
            }
            pos = start;
            continue;
        }
        if ((rmeth & SIT_FOLDER_MASK) == SIT_ENDFOLDER ||
            (dmeth & SIT_FOLDER_MASK) == SIT_ENDFOLDER) {
            if (depth > 0) plen = pathlens[--depth];
            pos = start;
            continue;
        }

        unc_entry_clear(&e);
        unc_entry_set_path(&e, path, plen);
        unc_entry_path_append(&e, hdr + 3, namelen);
        e.type         = unc_get_u32be(hdr + 66);
        e.creator      = unc_get_u32be(hdr + 70);
        sit_finder(&e, hdr, v2);
        e.create_date  = unc_get_u32be(hdr + 76);
        e.mod_date     = unc_get_u32be(hdr + 80);
        e.rsrc_size = rlen;
        e.data_size = dlen;
        e.comp_rsrc_size = rcomp;
        e.comp_data_size = dcomp;
        /* The method bytes as stored, 0x80 and `NewDE`'s 0x10 included: a
         * listing says an entry is encrypted by them (UncEntryInfo,
         * method_data), a fork with no bytes counted, which is a "maybe"
         * that costs a release nothing it was not going to give. */
        e.method_rsrc = (uint8_t)rmeth;
        e.method_data = (uint8_t)dmeth;
        {
            uint8_t did = 0, rid = 0;
            unsigned dmod = sit_fork_module(hdr, 0, dlen, &did);
            unsigned rmod = sit_fork_module(hdr, 1, rlen, &rid);

            if (dmod != UNC_MODULE_NONE) {
                e.module_kind = (uint8_t)dmod;
                e.module_id   = did;
            } else if (rmod != UNC_MODULE_NONE) {
                e.module_kind = (uint8_t)rmod;
                e.module_id   = rid;
            }
            /* An Optimizer ran BEFORE the compressor, so decoding the
             * method succeeds and hands back the OPTIMIZED bytes — a
             * file with its resources dropped or its header thrown
             * away, under the original's name. What to do about that
             * is the id's to say, and this engine undoes the modules
             * it has read and refuses every other by name:
             *
             *   255  there is nothing to undo (`Text 1` has no 'DCMP'),
             *        those bytes are all that exists, and 2.0.1 itself
             *        hands back exactly them.
             *   1, 2 `Sound 1` and `Photoshop 1` delta-code the fork
             *        and change nothing else — same length, and the
             *        header still carries the ORIGINAL file's CRC, so
             *        undoing it is exact AND checked.
             *   4    `MacPaint 1` throws a painting's 512-byte header
             *        and its whole resource fork away. What comes back
             *        is a valid document and not the user's file, and
             *        the entry carries no checksum to say otherwise —
             *        so it is restored and FLAGGED, never silently.
             *   3    `JPEG Lossy` stores C-Cube's JPEG in a TIFF, and
             *        sit_ccube.c decodes it byte-exactly against what
             *        2.0.1 itself restores. Lossy, so FLAGGED like 4.
             *   else refused by name.
             *
             * An external Compressor is refused whatever its id: there
             * is no decoding that at all. It is refused here rather
             * than at the method switch so the report names the
             * module instead of a method number. */
            ddec = dmod == UNC_MODULE_OPTIMIZER ? sit_opt_decodable(did)
                                                : SIT_OPTDEC_ASIS;
            rdec = rmod == UNC_MODULE_OPTIMIZER ? sit_opt_decodable(rid)
                                                : SIT_OPTDEC_ASIS;
            needmod = (ddec == SIT_OPTDEC_REFUSE ||
                       rdec == SIT_OPTDEC_REFUSE ||
                       dmod == UNC_MODULE_COMPRESSOR ||
                       rmod == UNC_MODULE_COMPRESSOR);
            if (!needmod) {
                if (ddec == SIT_OPTDEC_PNTG || rdec == SIT_OPTDEC_PNTG ||
                    ddec == SIT_OPTDEC_JPEG || rdec == SIT_OPTDEC_JPEG)
                    e.module_restored = 2;
                else if (ddec == SIT_OPTDEC_DELTA || rdec == SIT_OPTDEC_DELTA)
                    e.module_restored = 1;
            }
            /* `MacPaint 1` deletes the resource fork outright: its
             * entry declares the original's 501 bytes and stores a
             * remnant of nothing, and 2.0.1's own unstuffer gives back
             * a file with no resource fork at all. So the entry yields
             * none, and says so here rather than promising one no
             * decoder can fill. */
            if (rdec == SIT_OPTDEC_PNTG) { rlen = 0; e.rsrc_size = 0; }
        }

        sret = c->sink->begin_entry(c->sink->ctx, &e);
        if (sret < 0) { err = UNC_ERR_SINK; goto out; }

        if (sret == 0) {
            est = UNC_OK;
            /* Forks past EOF are a truncated archive — checked in LIST
             * mode too, so `l` reports what `x`/`t` would and cannot
             * silently accept an entry whose extent overruns the file. */
            if (start + rcomp < start || start + rcomp + dcomp < start ||
                (fsize != UNC_SIZE_UNKNOWN && start + rcomp + dcomp > fsize)) {
                est = UNC_ERR_TRUNCATED;
            } else if (!c->opt.list_only) {
                if (needmod) {
                    est = UNC_ERR_MODULE;
                } else {
                    /* Sixteen bytes of key sit at the end of an
                     * encrypted fork and are not part of its stream. */
                    uint32_t rc = rcomp, dc = dcomp;
                    /* `NewDE` marks a fork with a bit of its own rather
                     * than with 0x80 and an encryptor id, and that bit
                     * is the value the FOLDER markers use for "this
                     * folder holds encrypted entries" — which is why an
                     * entry carrying it was decoded as though the
                     * ciphertext were the method's own bytes, and came
                     * back as a corrupt archive, until 2026-10-02. */
                    int renc = ((rmeth & SIT_ENCRYPTED) ||
                                (rmeth & SIT_NEWDE)) && rlen;
                    int denc = ((dmeth & SIT_ENCRYPTED) ||
                                (dmeth & SIT_NEWDE)) && dlen;
                    unsigned rid = sit_enc_id(rmeth, hdr[109]);
                    unsigned did = sit_enc_id(dmeth, hdr[107]);

                    est = UNC_OK;
                    /* A scheme we do not implement is refused as such,
                     * rather than decrypted into rubbish and reported
                     * as a corrupt archive (SIT_ENC_STUFFITDES). */
                    if ((renc && !sit_enc_known(rid)) ||
                        (denc && !sit_enc_known(did)))
                        est = UNC_ERR_ENCRYPTED;

                    /* `PassLock` enciphers nothing, so the sixteen key
                     * bytes come off and no cipher is keyed and no
                     * password is asked for — the entry decodes as it
                     * would unprotected, and the host is told that is
                     * what happened. */
                    if (renc && rid == SIT_ENC_PASSLOCK) {
                        /* The sibling crypt path rejects a fork shorter
                         * than its 16 trailing key bytes (sit_fork_crypt);
                         * PassLock must too, or `rc -= 16` wraps to ~4 GB. */
                        if (rc < 16) est = UNC_ERR_CORRUPT;
                        else { rc -= 16; renc = 0; }
                    }
                    if (est == UNC_OK && denc && did == SIT_ENC_PASSLOCK) {
                        if (dc < 16) est = UNC_ERR_CORRUPT;
                        else { dc -= 16; denc = 0; }
                    }
                    if (est == UNC_OK && renc) {
                        est = sit_fork_crypt(c, cr, start, rcomp,
                                             sit_scheme(rmeth, rid));
                        if (est == UNC_OK) rc -= 16;
                    }
                    if (est == UNC_OK)
                        est = unc_sit_decode_fork(c, UNC_FORK_RSRC, start,
                                       rc, rlen,
                                       (int)rmeth, rdec,
                                       unc_get_u16be(hdr + 100),
                                       iobuf, iocap, obuf, ocap,
                                       renc ? cr : NULL);
                    if (est == UNC_OK && denc) {
                        est = sit_fork_crypt(c, cr, start + rcomp, dcomp,
                                             sit_scheme(dmeth, did));
                        if (est == UNC_OK) dc -= 16;
                    }
                    if (est == UNC_OK)
                        est = unc_sit_decode_fork(c, UNC_FORK_DATA,
                                       start + rcomp,
                                       dc, dlen, (int)dmeth, ddec,
                                       unc_get_u16be(hdr + 102),
                                       iobuf, iocap, obuf, ocap,
                                       denc ? cr : NULL);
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

        if (start + rcomp + dcomp < start) { err = UNC_ERR_CORRUPT; break; }
        pos = start + rcomp + dcomp;
    }

out:
    unc_crypt_free(cr, c->al);
    unc_free(c->al, iobuf);
    /* A walk that finished tidily over a file shorter than the archive
     * says it is finished over half an archive. What was decoded stands
     * — it is on the disk and it is correct — but the run is not
     * complete, and until 2026-08-29 it said it was. */
    if (err == UNC_OK && cut) err = UNC_ERR_TRUNCATED;
    return err;
}
