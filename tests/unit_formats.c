/*
 * unit_formats.c — per-format unit tests, included by unit_main.c.
 * Grows milestone by milestone.
 * SPDX-License-Identifier: 0BSD
 */

/* Helpers from unit_main.c */
void test_make_memio(UncIO *io, MemIO *m, const uint8_t *data, uint32_t size);
void test_make_alloc(UncAlloc *al);

/* ------------------------------------------------------------------ */
/* Capture sink: collects both forks + metadata into fixed buffers.   */
/* ------------------------------------------------------------------ */

typedef struct {
    UncEntryInfo info[8];
    uint8_t data[8][4096];
    uint8_t rsrc[8][4096];
    uint32_t dlen[8], rlen[8];
    int status[8];
    int count;
    /* The archive's own comment, and how many times it was delivered:
     * an archive without one must not call back at all. Sized for what
     * these tests hand in rather than for UNC_COMMENT_MAX, which is
     * zip's 64 KB ceiling; cap_comment refuses anything longer, so a
     * test that outgrows it fails loudly instead of truncating. */
    uint8_t comment[2048];
    uint16_t comment_len;
    int comments;
    /* Each entry's Get Info comment, copied in begin_entry: the engine's
     * bytes are only valid until that entry's end_entry returns. */
    uint8_t ecomment[8][256];
} CapSink;

static int cap_begin(void *ctx, const UncEntryInfo *info)
{
    CapSink *s = (CapSink *)ctx;
    if (s->count >= 8) return -1;
    s->info[s->count] = *info;
    s->dlen[s->count] = s->rlen[s->count] = 0;
    if (info->comment_len > sizeof s->ecomment[0]) return -1;
    if (info->comment_len)
        memcpy(s->ecomment[s->count], info->comment, info->comment_len);
    return 0;
}

static int cap_write(void *ctx, UncFork fork, const void *buf, int32_t len)
{
    CapSink *s = (CapSink *)ctx;
    uint8_t *dst = fork == UNC_FORK_DATA ? s->data[s->count] : s->rsrc[s->count];
    uint32_t *dl = fork == UNC_FORK_DATA ? &s->dlen[s->count] : &s->rlen[s->count];
    if (*dl + (uint32_t)len > 4096) return -1;
    memcpy(dst + *dl, buf, (size_t)len);
    *dl += (uint32_t)len;
    return 0;
}

static int cap_end(void *ctx, int status)
{
    CapSink *s = (CapSink *)ctx;
    s->status[s->count] = status;
    s->count++;
    return 0;
}

static int cap_comment(void *ctx, const uint8_t *buf, uint16_t len)
{
    CapSink *s = (CapSink *)ctx;
    if (len > sizeof s->comment) return -1;
    memcpy(s->comment, buf, len);
    s->comment_len = len;
    s->comments++;
    /* The comment must arrive BEFORE the first entry, and this is where
     * that is checked: by the time any entry has been seen, it is late. */
    if (s->count) return -1;
    return 0;
}

static void cap_make(UncSink *sk, CapSink *s)
{
    memset(s, 0, sizeof *s);
    sk->ctx = s;
    sk->begin_entry = cap_begin;
    sk->write = cap_write;
    sk->end_entry = cap_end;
    sk->comment = cap_comment;
    sk->set_info = NULL;
}

/* UncSink.set_info: what the format says of the entry after its data,
 * over begin_entry's copy as a host applies it — and counted, with the
 * sizes begin_entry was offered, so a test can tell the late path ran. */
static int cap_set_info(void *ctx, const UncEntryInfo *info)
{
    CapSink *s = (CapSink *)ctx;
    UncEntryInfo *e = &s->info[s->count];
    e->type = info->type;
    e->creator = info->creator;
    e->finder_flags = info->finder_flags;
    memcpy(e->finder_info, info->finder_info, sizeof e->finder_info);
    e->meta = (uint8_t)((e->meta & ~UNC_META_FINFO) |
                        (info->meta & UNC_META_FINFO));
    e->locked = info->locked;
    s->comments += 100;     /* the late call, kept apart from comments */
    return 0;
}

/* ------------------------------------------------------------------ */
/* M1: MacBinary                                                      */
/* ------------------------------------------------------------------ */

/* Build a minimal valid MacBinary II file in buf; returns total len. */
static uint32_t mb_synth(uint8_t *buf, const char *name,
                         const char *data, uint32_t dlen,
                         const char *rsrc, uint32_t rlen)
{
    uint32_t nl = (uint32_t)strlen(name), off = 128, i;
    uint16_t crc;
    memset(buf, 0, 128);
    buf[1] = (uint8_t)nl;
    memcpy(buf + 2, name, nl);
    memcpy(buf + 65, "TEXT", 4);
    memcpy(buf + 69, "ttxt", 4);
    buf[83] = (uint8_t)(dlen >> 24); buf[84] = (uint8_t)(dlen >> 16);
    buf[85] = (uint8_t)(dlen >> 8);  buf[86] = (uint8_t)dlen;
    buf[87] = (uint8_t)(rlen >> 24); buf[88] = (uint8_t)(rlen >> 16);
    buf[89] = (uint8_t)(rlen >> 8);  buf[90] = (uint8_t)rlen;
    /* dates: arbitrary nonzero */
    buf[91] = 0xA0; buf[95] = 0xA1;
    buf[122] = 129; buf[123] = 129;  /* MacBinary II versions */
    crc = unc_crc16_xmodem(0, buf, 124);
    buf[124] = (uint8_t)(crc >> 8); buf[125] = (uint8_t)crc;
    memcpy(buf + off, data, dlen);
    off += dlen;
    for (i = dlen; i % 128; i++) buf[off++] = 0;
    memcpy(buf + off, rsrc, rlen);
    off += rlen;
    for (i = rlen; i % 128; i++) buf[off++] = 0;
    return off;
}

static void test_macbinary(void)
{
    uint8_t arc[1024];
    uint32_t len = mb_synth(arc, "test.txt", "hello, fork", 11, "RSRC", 4);
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_MACBINARY);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MACBINARY, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1);
    CHECK(cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == 8);
    CHECK(memcmp(cap.info[0].name, "test.txt", 8) == 0);
    CHECK(cap.info[0].type == 0x54455854u);    /* 'TEXT' */
    CHECK(cap.info[0].creator == 0x74747874u); /* 'ttxt' */
    CHECK(cap.dlen[0] == 11 && memcmp(cap.data[0], "hello, fork", 11) == 0);
    CHECK(cap.rlen[0] == 4 && memcmp(cap.rsrc[0], "RSRC", 4) == 0);

    /* Truncated: cut mid data fork -> clean per-entry error. */
    test_make_memio(&io, &m, arc, 130);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MACBINARY, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_TRUNCATED);

    /* MacBinary I with zero dates (the btoa/atob Translator's): taken
     * where the file's length fits its forks, refused where it does not
     * (fmt_macbinary_probe.c, mb_length_fits). */
    {
        static uint8_t z[1024];
        memcpy(z, arc, len);
        memset(z + 91, 0, 8);                   /* the two dates */
        memset(z + 99, 0, 27);                  /* 99..125: no CRC, I */
        test_make_memio(&io, &m, z, len);
        CHECK(unc_sniff(&io) == UNC_FORMAT_MACBINARY);
        /* Bytes after the forks do not count against it, as StuffIt
         * Expander 4.0.2 unwraps such a file (DECISIONS.md, *the
         * tolerances only XADMaster had*). */
        test_make_memio(&io, &m, z, len + 300);
        CHECK(unc_sniff(&io) == UNC_FORMAT_MACBINARY);
        test_make_memio(&io, &m, z, 128 + 11);   /* cut in the rsrc fork */
        CHECK(unc_sniff(&io) != UNC_FORMAT_MACBINARY);

        /* WITH dates, the same: the length decides every I header since
         * 2026-12-14, where XADMaster's date test took a cut one too. */
        z[91] = 0xA0; z[95] = 0xA1;
        test_make_memio(&io, &m, z, len);
        CHECK(unc_sniff(&io) == UNC_FORMAT_MACBINARY);
        test_make_memio(&io, &m, z, len + 300);
        CHECK(unc_sniff(&io) == UNC_FORMAT_MACBINARY);
        test_make_memio(&io, &m, z, 128 + 11);   /* cut in the rsrc fork */
        CHECK(unc_sniff(&io) != UNC_FORMAT_MACBINARY);
        test_make_memio(&io, &m, arc, len);
    }

    /* Corrupt CRC -> not recognized. */
    arc[124] ^= 0xFF;
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    arc[124] ^= 0xFF;

    /* A header whose CRC was computed with the reflected 0xA001 table
     * instead of CRC-16/XMODEM is NOT MacBinary: XADMaster accepted one,
     * no standard does, and the fallback went 2026-12-14 (DECISIONS.md,
     * *the tolerances only XADMaster had*). Pinned so that it cannot come
     * back silently. */
    {
        uint16_t a = 0xFFFF;
        uint32_t i, j;
        for (i = 0; i < 124; i++) {
            a ^= arc[i];
            for (j = 0; j < 8; j++)
                a = (a & 1) ? (uint16_t)((a >> 1) ^ 0xA001)
                            : (uint16_t)(a >> 1);
        }
        a ^= 0xFFFF;
        arc[124] = (uint8_t)(a >> 8); arc[125] = (uint8_t)a;
        test_make_memio(&io, &m, arc, len);
        CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    }
}

/* The rest of the Finder info a MacBinary header holds, the lock and the
 * Get Info comment (DECISIONS.md 2026-10-17, *the envelopes' own Finder
 * info*). The header is mb_synth's, edited and re-checksummed. */
static void mb_recrc(uint8_t *b)
{
    uint16_t crc = unc_crc16_xmodem(0, b, 124);
    b[124] = (uint8_t)(crc >> 8); b[125] = (uint8_t)crc;
}

/* MacBinary I written with no padding after the data fork (DECISIONS.md
 * 2026-11-04, *the padding six files never had*): read where the file is
 * exactly that long and the resource fork's own header ends at the fork's
 * end, and nowhere else. */
static void mb_unpadded_run(const uint8_t *arc, uint32_t len,
                            uint32_t rsrc_at, int whole)
{
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    test_make_memio(&io, &m, arc, len);
    test_make_alloc(&al);
    cap_make(&sk, &cap);
    unc_extract_as(UNC_FORMAT_MACBINARY, &io, &sk, &al, NULL, NULL);
    CHECK(cap.count == 1);
    CHECK(cap.dlen[0] == 11 && memcmp(cap.data[0], "hello, fork", 11) == 0);
    if (whole) {
        CHECK(cap.status[0] == UNC_OK);
        CHECK(cap.rlen[0] == 46 && memcmp(cap.rsrc[0], arc + rsrc_at, 46) == 0);
    } else {
        /* Read as padded, past the end: under the CLI "file is truncated";
         * this MemIO refuses the seek over the absent padding instead. */
        CHECK(cap.status[0] != UNC_OK);
        CHECK(cap.rlen[0] < 46);
    }
}

static void test_macbinary_unpadded(void)
{
    uint8_t arc[1024], rsrc[46];
    uint32_t len;
    /* A resource fork with no resources: header (data at 16, map at 16,
     * no data, a 30-byte map), then the map, which opens with a copy of
     * the header. */
    memset(rsrc, 0, sizeof rsrc);
    rsrc[3] = 16; rsrc[7] = 16; rsrc[15] = 30;
    memcpy(rsrc + 16, rsrc, 16);
    rsrc[16 + 25] = 0x1C; rsrc[16 + 27] = 0x1E;
    rsrc[16 + 28] = 0xFF; rsrc[16 + 29] = 0xFF;

    len = mb_synth(arc, "test.txt", "hello, fork", 11, (const char *)rsrc, 46);
    memset(arc + 99, 0, 27);                /* MacBinary I: no CRC, 99..125 zero */
    mb_unpadded_run(arc, len, 256, 1);      /* padded, as before */

    /* The same forks back to back. */
    memmove(arc + 128 + 11, arc + 256, 46);
    len = 128 + 11 + 46;
    mb_unpadded_run(arc, len, 128 + 11, 1);
    /* One byte more than the forks: not that layout. */
    arc[len] = 0;
    mb_unpadded_run(arc, len + 1, 0, 0);
    /* A fork header whose map does not end at the fork's end. */
    arc[128 + 11 + 15] = 29;
    mb_unpadded_run(arc, len, 0, 0);
    arc[128 + 11 + 15] = 30;
    /* MacBinary II, which has a CRC, has not been seen without padding. */
    arc[122] = 129; arc[123] = 129;
    mb_recrc(arc);
    mb_unpadded_run(arc, len, 0, 0);
}

/* What the disk says of a file packed where it lies (UncOwn): SpaceSaver takes
 * all of it, DiskDoubler all but the dates, which its
 * header has, and the lock, which it never packs. */
static void test_own_record(void)
{
    static const uint8_t ss[] = "SIT!DFD3\0\0\0\3\0\0\0\x54\0\0\0\x41";
    UncOwn own;
    uint8_t arc[84];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    const UncEntryInfo *e = &cap.info[0];
    int dd, k, with;

    test_make_alloc(&al);
    memset(&own, 0, sizeof own);
    own.made = 1000; own.changed = 2000; own.backup = 3000;
    own.flags = 0x400C;                       /* a label, and a bit not taken */
    own.locked = UNC_LOCK_YES;
    for (k = 0; k < 16; k++) own.fx[k] = (uint8_t)(0x51 + k);
    memcpy(own.comment, "Mine", 4);
    own.comment_len = 4;
    for (dd = 0; dd < 2; dd++)
        for (with = 0; with < 2; with++) {
            memset(arc, 0, sizeof arc);
            if (dd) {
                unc_put_u32be(arc, 0xABCD0054u);
                unc_put_u32be(arc + 20, 500); unc_put_u32be(arc + 24, 400);
                memcpy(arc + 32, "TEXTttxt\x21\x02\0\x50\0\x64", 14);
            } else {
                memcpy(arc, ss, 20);
                memcpy(arc + 52, "TEXTttxt\x21\x02", 10);
            }
            memset(&opt, 0, sizeof opt);
            opt.list_only = 1;
            opt.own = with ? &own : NULL;
            test_make_memio(&io, &m, arc, sizeof arc);
            cap_make(&sk, &cap);
            CHECK(unc_extract_as(dd ? UNC_FORMAT_DISKDOUBLER
                                    : UNC_FORMAT_SPACESAVER,
                                 &io, &sk, &al, NULL, &opt) == UNC_OK);
            CHECK(cap.count == 1);
            CHECK(e->finder_flags == (with ? 0x210C : 0x2102));
            CHECK(e->locked == (with && !dd ? UNC_LOCK_YES : UNC_LOCK_UNKNOWN));
            CHECK(e->backup_date == (with ? 3000u : 0u));
            CHECK(e->comment_len == (with ? 4 : 0));
            CHECK(!(e->meta & UNC_META_FXINFO) == !with);
            if (dd) {
                CHECK(e->mod_date != 2000 && e->create_date != 1000);
                CHECK(e->finder_info[9] == (with ? 0x0C : 0x02));
                CHECK(e->finder_info[11] == 0x50);
            } else {
                CHECK(e->mod_date == (with ? 2000u : 0u));
                CHECK(e->create_date == (with ? 1000u : 0u));
            }
            if (with) {
                CHECK(memcmp(e->finder_info + 16, own.fx, 16) == 0);
                CHECK(memcmp(cap.ecomment[0], "Mine", 4) == 0);
            }
        }
}

/* The lock StuffIt 5 keeps: the headers of two archives DropStuff 5.5 made of
 * one file on Mac OS 9.2, locked and not (tools/vmac/os9doc.py). */
static void test_sit5_lock(void)
{
    static const uint8_t lockd[203] = {
        0x53, 0x74, 0x75, 0x66, 0x66, 0x49, 0x74, 0x20, 0x28, 0x63, 0x29, 0x31,
        0x39, 0x39, 0x37, 0x2D, 0x31, 0x39, 0x39, 0x38, 0x20, 0x41, 0x6C, 0x61,
        0x64, 0x64, 0x69, 0x6E, 0x20, 0x53, 0x79, 0x73, 0x74, 0x65, 0x6D, 0x73,
        0x2C, 0x20, 0x49, 0x6E, 0x63, 0x2E, 0x2C, 0x20, 0x68, 0x74, 0x74, 0x70,
        0x3A, 0x2F, 0x2F, 0x77, 0x77, 0x77, 0x2E, 0x61, 0x6C, 0x61, 0x64, 0x64,
        0x69, 0x6E, 0x73, 0x79, 0x73, 0x2E, 0x63, 0x6F, 0x6D, 0x2F, 0x53, 0x74,
        0x75, 0x66, 0x66, 0x49, 0x74, 0x2F, 0x0D, 0x0A, 0x1A, 0x00, 0x05, 0x10,
        0x00, 0x00, 0x02, 0x24, 0x00, 0x00, 0x00, 0x72, 0x00, 0x01, 0x00, 0x00,
        0x00, 0x72, 0x8C, 0x9C, 0x0D, 0xA5, 0xA5, 0x52, 0x65, 0x73, 0x65, 0x72,
        0x76, 0x65, 0x64, 0xA5, 0xA5, 0x00, 0xA5, 0xA5, 0xA5, 0xA5, 0x01, 0x00,
        0x00, 0x35, 0x00, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x05, 0xA5, 0x7D, 0x00, 0x00, 0x1E, 0x0A, 0x00, 0x00, 0x01, 0x59,
        0x00, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x6C, 0x6F, 0x63, 0x6B, 0x64, 0x00,
        0x00, 0x54, 0x64, 0x54, 0x45, 0x58, 0x54, 0x44, 0x53, 0x74, 0x66, 0x01,
        0x00, 0x00, 0x00, 0x00, 0x81, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    static const uint8_t plain[203] = {
        0x53, 0x74, 0x75, 0x66, 0x66, 0x49, 0x74, 0x20, 0x28, 0x63, 0x29, 0x31,
        0x39, 0x39, 0x37, 0x2D, 0x31, 0x39, 0x39, 0x38, 0x20, 0x41, 0x6C, 0x61,
        0x64, 0x64, 0x69, 0x6E, 0x20, 0x53, 0x79, 0x73, 0x74, 0x65, 0x6D, 0x73,
        0x2C, 0x20, 0x49, 0x6E, 0x63, 0x2E, 0x2C, 0x20, 0x68, 0x74, 0x74, 0x70,
        0x3A, 0x2F, 0x2F, 0x77, 0x77, 0x77, 0x2E, 0x61, 0x6C, 0x61, 0x64, 0x64,
        0x69, 0x6E, 0x73, 0x79, 0x73, 0x2E, 0x63, 0x6F, 0x6D, 0x2F, 0x53, 0x74,
        0x75, 0x66, 0x66, 0x49, 0x74, 0x2F, 0x0D, 0x0A, 0x1A, 0x00, 0x05, 0x10,
        0x00, 0x00, 0x02, 0x24, 0x00, 0x00, 0x00, 0x72, 0x00, 0x01, 0x00, 0x00,
        0x00, 0x72, 0x8C, 0x9C, 0x0D, 0xA5, 0xA5, 0x52, 0x65, 0x73, 0x65, 0x72,
        0x76, 0x65, 0x64, 0xA5, 0xA5, 0x00, 0xA5, 0xA5, 0xA5, 0xA5, 0x01, 0x00,
        0x00, 0x35, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x05, 0xA4, 0x6D, 0x00, 0x00, 0x1E, 0x0A, 0x00, 0x00, 0x01, 0x59,
        0x00, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x70, 0x6C, 0x61, 0x69, 0x6E, 0x00,
        0x00, 0x5B, 0x70, 0x54, 0x45, 0x58, 0x54, 0x44, 0x53, 0x74, 0x66, 0x01,
        0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
    };
    uint8_t arc[548];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    int k;

    test_make_alloc(&al);
    for (k = 0; k < 2; k++) {
        memset(arc, 0, sizeof arc);
        memcpy(arc, k ? lockd : plain, 203);
        memset(&opt, 0, sizeof opt);
        opt.list_only = 1;
        test_make_memio(&io, &m, arc, sizeof arc);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_SIT5, &io, &sk, &al, NULL, &opt) == UNC_OK);
        CHECK(cap.count == 1);
        CHECK(cap.info[0].type == 0x54455854u);
        CHECK(cap.info[0].locked == (k ? UNC_LOCK_YES : UNC_LOCK_NO));
    }
}

/* Easy-GZ's and Easy-BZ's note of the type and creator, and comments that are not one. */
static void test_easy_note(void)
{
    static const struct { const char *note; int is; } c[] = {
        {"[GLFr/EZbz]", 1}, {"[GLFr/EZbz] ", 0}, {"[GLFr/EZbz", 0},
        {"(GLFr/EZbz]", 0}, {"[GLFr-EZbz]", 0}, {"[GLFr/EZbz)", 0}, {"", 0}
    };
    /* gzip and bzip2 of nothing */
    static const uint8_t g[] = "\x1F\x8B\x08\0\0\0\0\0\0\x03\x03\0\0\0\0\0\0\0\0\0";
    static const uint8_t z[] = "BZh9\x17\x72\x45\x38\x50\x90\0\0\0";
    UncOwn own;
    uint8_t arc[20];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    uint32_t i, k;

    test_make_alloc(&al);
    for (i = 0; i < 2 * (sizeof c / sizeof c[0] + 1); i++) {
        int gz = i & 1, none, is;
        uint32_t n = gz ? 20 : 14;
        k = i / 2;
        none = k == sizeof c / sizeof c[0];
        is = !none && c[k].is;
        memcpy(arc, gz ? g : z, n);
        memset(&own, 0, sizeof own);
        memset(&opt, 0, sizeof opt);
        if (!none) {
            own.comment_len = (uint8_t)strlen(c[k].note);
            memcpy(own.comment, c[k].note, own.comment_len);
            opt.own = &own;
        }
        test_make_memio(&io, &m, arc, n);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(gz ? UNC_FORMAT_GZIP : UNC_FORMAT_BZIP2, &io, &sk, &al, NULL, &opt) == UNC_OK);
        CHECK(cap.count == 1);
        CHECK(cap.info[0].type == (is ? 0x474C4672u : 0u));
        CHECK(cap.info[0].creator == (is ? 0x455A627Au : 0u));
        CHECK(cap.info[0].comment_len == 0);
    }
}

static void test_macbinary_meta(void)
{
    static const char cmt[] = "A comment after the resource fork.";
    uint8_t arc[1024];
    uint32_t len, cl = (uint32_t)sizeof cmt - 1;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    const UncEntryInfo *e = &cap.info[0];

    test_make_alloc(&al);

    /* II: location, folder, Protected, and a comment. */
    len = mb_synth(arc, "placed", "hello, fork", 11, "RSRC", 4);
    arc[73] = 0x01; arc[101] = 0x20;
    arc[75] = 0x00; arc[76] = 0x50; arc[77] = 0x00; arc[78] = 0x64;
    arc[79] = 0x00; arc[80] = 0x07;
    arc[81] = 0x01;
    arc[99] = 0; arc[100] = (uint8_t)cl;
    mb_recrc(arc);
    memcpy(arc + len, cmt, cl);
    test_make_memio(&io, &m, arc, len + cl);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MACBINARY, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(e->meta == UNC_META_FINFO);
    CHECK(memcmp(e->finder_info, "TEXTttxt\x01\x20\x00\x50\x00\x64\x00\x07", 16) == 0);
    CHECK(e->locked == UNC_LOCK_YES);
    CHECK(e->comment_len == cl && memcmp(cap.ecomment[0], cmt, cl) == 0);
    CHECK(cap.dlen[0] == 11 && cap.rlen[0] == 4);

    /* The same in list mode: the comment is read without the copy buffer. */
    memset(&opt, 0, sizeof opt);
    opt.list_only = 1;
    test_make_memio(&io, &m, arc, len + cl);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MACBINARY, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(e->comment_len == cl && memcmp(cap.ecomment[0], cmt, cl) == 0);

    /* Cut inside the comment: the forks are whole, the comment is dropped
     * and the entry is not an error (fmt_macbinary.c says why). */
    test_make_memio(&io, &m, arc, len + cl - 1);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MACBINARY, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK && e->comment_len == 0);

    /* III: fdScript and fdXFlags, and 73's bit 7 is isAlias, not a lock. */
    len = mb_synth(arc, "alias", "hello, fork", 11, "RSRC", 4);
    arc[73] = 0x80;
    memcpy(arc + 102, "mBIN", 4);
    arc[106] = 0x81; arc[107] = 0x02;
    mb_recrc(arc);
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MACBINARY, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(e->meta == (UNC_META_FINFO | UNC_META_FXINFO));
    CHECK(e->finder_info[24] == 0x81 && e->finder_info[25] == 0x02);
    CHECK(e->finder_info[16] == 0 && e->finder_info[31] == 0);
    CHECK(e->locked == UNC_LOCK_NO && e->comment_len == 0);
    CHECK((e->finder_flags & 0x8000) && (e->finder_info[8] & 0x80));

    /* I: no CRC, and 73's bit 7, "Locked", is the lock. */
    len = mb_synth(arc, "old", "hello, fork", 11, "RSRC", 4);
    arc[73] = 0x80;
    arc[122] = arc[123] = arc[124] = arc[125] = 0;
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_MACBINARY);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MACBINARY, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(e->locked == UNC_LOCK_YES && e->meta == UNC_META_FINFO);
    /* ...and only the lock: left in the flags it is System 7's isAlias. */
    CHECK((e->finder_flags & 0x8000) && (e->finder_info[8] & 0x80) == 0);
    arc[73] = 0x00;
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MACBINARY, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(e->locked == UNC_LOCK_NO);
}

/* ------------------------------------------------------------------ */
/* M1: AppleSingle/AppleDouble                                        */
/* ------------------------------------------------------------------ */

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}

/* Mac OS X's sidecars (src/unc_sidecar.c): the names, and the capture fed
 * a byte at a time and all at once to the same answer. */
static void test_sidecar(void)
{
    static const uint8_t ad[] = {
        0x00,0x05,0x16,0x07, 0x00,0x02,0x00,0x00,
        'M','a','c',' ','O','S',' ','X',' ',' ',' ',' ',' ',' ',' ',' ',
        0x00,0x02,
        0,0,0,9, 0,0,0,50, 0,0,0,32,
        0,0,0,2, 0,0,0,82, 0,0,0,3,
        'T','E','X','T','t','t','x','t', 0x01,0x20, 0,0x50, 0,0x64, 0,0,
        0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,
        'r','e','s' };
    static const uint8_t zero[82 + 3] = { 0x00,0x05,0x16,0x07, 0x00,0x02,0x00,0x00 };
    UncAdCap a;
    UncAlloc al;
    UncEntryInfo e;
    uint32_t i;

    test_make_alloc(&al);
    memset(&a, 0, sizeof a);

    CHECK(unc_side_kind((const uint8_t *)"__MACOSX", 8, 1) == UNC_SIDE_DIR);
    CHECK(unc_side_kind((const uint8_t *)"__MACOSX/a", 10, 1) == UNC_SIDE_DIR);
    CHECK(unc_side_kind((const uint8_t *)"__MACOSXa", 9, 1) == UNC_SIDE_NO);
    CHECK(unc_side_kind((const uint8_t *)"a/._b", 5, 0) == UNC_SIDE_FILE);
    CHECK(unc_side_kind((const uint8_t *)"a/._", 4, 0) == UNC_SIDE_NO);
    CHECK(unc_side_kind((const uint8_t *)"a/._b", 5, 1) == UNC_SIDE_NO);
    CHECK(unc_side_of((const uint8_t *)"__MACOSX/d/e/._f", 16,
                      (const uint8_t *)"d/e/f", 5));
    CHECK(unc_side_of((const uint8_t *)"__MACOSX/._f", 12,
                      (const uint8_t *)"f", 1));
    CHECK(unc_side_of((const uint8_t *)"d/._f", 5, (const uint8_t *)"d/f", 3));
    CHECK(!unc_side_of((const uint8_t *)"d/._f", 5, (const uint8_t *)"e/f", 3));
    CHECK(!unc_side_of((const uint8_t *)"d/._f", 5, (const uint8_t *)"d/ff", 4));
    CHECK(!unc_side_of((const uint8_t *)"__MACOSX/._f", 12,
                       (const uint8_t *)"x/f", 3));

    unc_ad_free(&a);
    unc_ad_init(&a, sizeof ad, &al);
    for (i = 0; i < sizeof ad && !unc_ad_feed(&a, ad + i, 1); i++) {}
    CHECK(a.state == UNC_AD_YES && a.roff == 82 && a.rlen == 3);
    unc_entry_clear(&e);
    unc_ad_apply(&a, &e);
    CHECK(e.type == 0x54455854u && e.finder_flags == 0x0120);
    CHECK((e.meta & (UNC_META_FINFO | UNC_META_FXINFO)) ==
          (UNC_META_FINFO | UNC_META_FXINFO));
    CHECK(e.finder_info[11] == 0x50 && e.finder_info[13] == 0x64);

    unc_ad_free(&a);
    unc_ad_init(&a, sizeof ad, &al);
    CHECK(unc_ad_feed(&a, ad, sizeof ad) == 1 && a.state == UNC_AD_YES);
    /* A resource fork past the end: not a sidecar. */
    unc_ad_free(&a);
    unc_ad_init(&a, sizeof ad - 1, &al);
    (void)unc_ad_feed(&a, ad, sizeof ad - 1);
    unc_ad_end(&a);
    CHECK(a.state == UNC_AD_NOT);
    /* Cut inside the table: not a sidecar either. */
    unc_ad_free(&a);
    unc_ad_init(&a, sizeof ad, &al);
    (void)unc_ad_feed(&a, ad, 40);
    unc_ad_end(&a);
    CHECK(a.state == UNC_AD_NOT);
    /* No entry 2 or 9: copyfile always has both; this is not one. */
    unc_ad_free(&a);
    unc_ad_init(&a, sizeof zero, &al);
    CHECK(unc_ad_feed(&a, zero, sizeof zero) == 1 && a.state == UNC_AD_NOT);
    /* 32 zero bytes of Finder info state nothing. */
    {
        uint8_t z[sizeof ad];
        memcpy(z, ad, sizeof ad);
        memset(z + 50, 0, 32);
        unc_ad_free(&a);
        unc_ad_init(&a, sizeof z, &al);
        (void)unc_ad_feed(&a, z, sizeof z);
        unc_entry_clear(&e);
        unc_ad_apply(&a, &e);
        CHECK(a.state == UNC_AD_YES && e.meta == 0 && e.type == 0);
    }
    unc_ad_free(&a);
}

/* A copyfile sidecar whose only attribute is a Spotlight comment of `n`
 * ASCII 'x's, laid out as copyfile does (unc_sidecar.c): entry 9 at 50,
 * the attribute block at 84, its one entry at 120, the property list at
 * 172 — `bplist00`, the string at 8 with a two-byte count, an offset
 * table of offsets wide enough to reach it (CF refuses narrower) and the
 * trailer — and an empty entry 2 after it. */
static uint32_t spot_sidecar(uint8_t *b, uint32_t n)
{
    static const char nm[] = "com.apple.metadata:kMDItemFinderComment";
    uint32_t L = 172, otab = 12 + n, ois = otab > 255 ? 2 : 1;
    uint32_t dlen = otab + ois + 32, end = L + dlen;
    memset(b, 0, end);
    put32(b, 0x00051607u);
    put32(b + 4, 0x00020000u);
    b[25] = 2;
    put32(b + 26, 9); put32(b + 30, 50); put32(b + 34, end - 50);
    put32(b + 38, 2); put32(b + 42, end); put32(b + 46, 0);
    memcpy(b + 50, "TEXTttxt", 8);
    memcpy(b + 84, "ATTR", 4);
    b[119] = 1;                                     /* num_attrs */
    put32(b + 120, L); put32(b + 124, dlen);
    b[130] = (uint8_t)sizeof nm;                    /* the NUL counted */
    memcpy(b + 131, nm, sizeof nm);
    memcpy(b + L, "bplist00", 8);
    b[L + 8] = 0x5F; b[L + 9] = 0x11;
    b[L + 10] = (uint8_t)(n >> 8); b[L + 11] = (uint8_t)n;
    memset(b + L + 12, 'x', n);
    b[L + otab + ois - 1] = 8;                      /* the string's offset */
    otab += ois;                                    /* now the trailer's */
    b[L + otab + 6] = (uint8_t)ois; b[L + otab + 7] = 1;
    b[L + otab + 15] = 1;                           /* one object */
    put32(b + L + otab + 28, otab - ois);
    return end;
}

/* A comment the engine cuts is marked UNC_META_CMT_CUT where it is UTF-8,
 * whose fold can come out under the shell's own limit (DECISIONS.md
 * 2026-11-07, *the comment the Desktop Manager cut*): a Spotlight list
 * that ends past the sidecar's window, fed a byte at a time and whole,
 * and a pax `comment` over 255 bytes. Neither at the limit is marked. */
static void test_comment_cut(void)
{
    static uint8_t b[1200];
    static const uint32_t ns[2] = { 900, 100 };
    UncAdCap a;
    UncAlloc al;
    UncEntryInfo e;
    uint32_t i, k, step, sz;

    test_make_alloc(&al);
    memset(&a, 0, sizeof a);
    for (k = 0; k < 2; k++)
        for (step = 1; step <= 2; step++) {
            sz = spot_sidecar(b, ns[k]);
            CHECK(ns[k] < 255 || sz > UNC_AD_WIN);
            unc_ad_free(&a);
            unc_ad_init(&a, sz, &al);
            if (step == 1) {
                for (i = 0; i < sz && !unc_ad_feed(&a, b + i, 1); i++) {}
            } else {
                CHECK(unc_ad_feed(&a, b, sz) == 1);
            }
            CHECK(a.state == UNC_AD_YES);
            unc_entry_clear(&e);
            unc_ad_apply(&a, &e);
            CHECK(e.comment_len == (ns[k] < 255 ? ns[k] : 255));
            CHECK(e.comment && e.comment[0] == 'x' &&
                  e.comment[e.comment_len - 1] == 'x');
            CHECK((e.meta & (UNC_META_CMT_UTF8 | UNC_META_CMT_CUT)) ==
                  (ns[k] < 255 ? UNC_META_CMT_UTF8
                               : UNC_META_CMT_UTF8 | UNC_META_CMT_CUT));
        }
    /* The trailer past the window, one byte of it wrong: refused. */
    sz = spot_sidecar(b, 900);
    b[sz - 1] ^= 1;
    unc_ad_free(&a);
    unc_ad_init(&a, sz, &al);
    (void)unc_ad_feed(&a, b, sz);
    unc_entry_clear(&e);
    unc_ad_apply(&a, &e);
    CHECK(a.state == UNC_AD_YES && e.comment_len == 0);
    unc_ad_free(&a);

    /* pax: "NNN comment=<n x>\n", then the member it describes. */
    for (k = 0; k < 2; k++) {
        static uint8_t arc[512 * 5];
        uint32_t n = k ? 255 : 300, len = n + 10, sum, j;
        uint8_t *h;
        char rec[400];
        MemIO m;
        UncIO io;
        UncSink sk = {0};
        CapSink cap;

        len += len + 3 >= 1000 ? 4 : 3;   /* ' ', "comment=", '\n', digits */
        memset(arc, 0, sizeof arc);
        sprintf(rec, "%u comment=", (unsigned)len);
        memset(rec + strlen(rec), 'x', n);
        rec[len - 1] = '\n';
        for (j = 0; j < 2; j++) {
            h = arc + 1024 * j;
            memcpy(h, j ? "f" : "PaxHeader/f", j ? 1 : 11);
            memcpy(h + 100, "0000644", 7);
            snprintf((char *)h + 124, 12, "%011o", j ? 0u : (unsigned)len);
            memcpy(h + 136, "00000000000", 11);
            h[156] = j ? '0' : 'x';
            memcpy(h + 257, "ustar", 5);
            h[263] = '0'; h[264] = '0';
            memset(h + 148, ' ', 8);
            for (i = 0, sum = 0; i < 512; i++) sum += h[i];
            snprintf((char *)h + 148, 8, "%06o", (unsigned)sum);
            h[155] = ' ';
        }
        memcpy(arc + 512, rec, len);
        test_make_memio(&io, &m, arc, sizeof arc);
        test_make_alloc(&al);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.info[0].comment_len == 255 &&
              cap.ecomment[0][0] == 'x' && cap.ecomment[0][254] == 'x');
        CHECK((cap.info[0].meta & (UNC_META_CMT_UTF8 | UNC_META_CMT_CUT))
              == (k ? UNC_META_CMT_UTF8
                    : UNC_META_CMT_UTF8 | UNC_META_CMT_CUT));
    }
}

static void test_applesingle(void)
{
    /* AppleSingle with name, Finder info, data + rsrc forks. */
    uint8_t arc[512];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    uint32_t off = 26 + 4 * 12;

    memset(arc, 0, sizeof arc);
    put32(arc, 0x00051600u);
    put32(arc + 4, 0x00020000u);
    arc[24] = 0; arc[25] = 4;
    /* entry 3: name */
    put32(arc + 26, 3); put32(arc + 30, off); put32(arc + 34, 5);
    memcpy(arc + off, "hello", 5); off += 5;
    /* entry 9: finder info */
    put32(arc + 38, 9); put32(arc + 42, off); put32(arc + 46, 32);
    memcpy(arc + off, "APPLaust", 8);
    arc[off + 8] = 0x01; arc[off + 9] = 0x00;
    off += 32;
    /* entry 1: data fork */
    put32(arc + 50, 1); put32(arc + 54, off); put32(arc + 58, 9);
    memcpy(arc + off, "DATA-FORK", 9); off += 9;
    /* entry 2: rsrc fork */
    put32(arc + 62, 2); put32(arc + 66, off); put32(arc + 70, 6);
    memcpy(arc + off, "RSRC!!", 6); off += 6;

    /* The same header written little-endian is not AppleSingle (RFC 1740
     * fields are big-endian; XADMaster's tolerance of the other order went
     * 2026-12-14): neither the probe nor the reader takes it. */
    {
        /* magic, version, then the four entries' id, offset and length */
        static const uint32_t at[] = { 0, 4, 26, 30, 34, 38, 42, 46,
                                       50, 54, 58, 62, 66, 70 };
        uint8_t sw[512];
        uint32_t q;
        memcpy(sw, arc, sizeof sw);
        for (q = 0; q < sizeof at / sizeof at[0]; q++) {
            uint32_t w = at[q];
            sw[w] = arc[w + 3]; sw[w + 1] = arc[w + 2];
            sw[w + 2] = arc[w + 1]; sw[w + 3] = arc[w];
        }
        sw[24] = arc[25]; sw[25] = arc[24];          /* the entry count */
        test_make_memio(&io, &m, sw, off);
        CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
        test_make_alloc(&al);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_APPLESINGLE, &io, &sk, &al, NULL, NULL)
              == UNC_ERR_FORMAT);
    }

    test_make_memio(&io, &m, arc, off);
    CHECK(unc_sniff(&io) == UNC_FORMAT_APPLESINGLE);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_APPLESINGLE, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == 5 && memcmp(cap.info[0].name, "hello", 5) == 0);
    CHECK(cap.info[0].type == 0x4150504Cu);     /* 'APPL' */
    CHECK(cap.info[0].creator == 0x61757374u);  /* 'aust' */
    CHECK(cap.info[0].finder_flags == 0x0100);
    CHECK(cap.dlen[0] == 9 && memcmp(cap.data[0], "DATA-FORK", 9) == 0);
    CHECK(cap.rlen[0] == 6 && memcmp(cap.rsrc[0], "RSRC!!", 6) == 0);

    /* RFC 1740's "unknown" date, 0x80000000, is left unknown in all
     * three places it can be (it came out as 1931-12-13 before
     * 2026-10-17), and a 16-byte entry 9 states its FInfo alone. */
    {
        unc_entry_clear(&cap.info[1]);
        memset(arc, 0, 16);
        put32(arc, 0x80000000u); put32(arc + 4, 0x00000010u);
        put32(arc + 8, 0x80000000u);
        unc_as_record(&cap.info[1], 8, arc, 16);
        CHECK(cap.info[1].create_date == 0);
        CHECK(cap.info[1].mod_date == 0x10u + 0xB492F400u);
        CHECK(!(cap.info[1].meta & UNC_META_BACKUP));
        /* The one date stated is GMT, so marked an instant; the two
         * unknown ones carry no mark (DECISIONS.md 2026-10-17, *dates in
         * the Macintosh's own zone*). */
        CHECK(cap.info[1].meta == UNC_META_MD_UTC);
        memcpy(arc, "APPLausT\x01\x00\x00\x10\x00\x20\x00\x00", 16);
        unc_as_record(&cap.info[1], 9, arc, 16);
        CHECK(cap.info[1].meta == (UNC_META_FINFO | UNC_META_MD_UTC));
        CHECK(cap.info[1].finder_info[11] == 0x10);
        CHECK(cap.info[1].finder_flags == 0x0100);
    }
}

/* An AppleDouble sidecar with NO "real name" entry — the shape Netatalk
 * writes, and the shape every `._X` beside an `X` on a Mac volume has.
 * The name is then the host's, as it is for every other name-less
 * format here; before 2026-08-21 the sink got an empty name and wrote a
 * file called "_". */
static void test_appledouble_noname(void)
{
    uint8_t arc[256];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    static const uint8_t hint[] = "Foo";
    uint32_t off = 26 + 12;

    memset(arc, 0, sizeof arc);
    put32(arc, 0x00051607u);                    /* AppleDouble */
    put32(arc + 4, 0x00020000u);
    memcpy(arc + 8, "Netatalk        ", 16);
    arc[24] = 0; arc[25] = 1;
    put32(arc + 26, 2); put32(arc + 30, off); put32(arc + 34, 6);
    memcpy(arc + off, "RSRC!!", 6); off += 6;

    memset(&opt, 0, sizeof opt);
    opt.name_hint = hint;
    opt.name_hint_len = (uint16_t)(sizeof hint - 1);
    test_make_alloc(&al);
    test_make_memio(&io, &m, arc, off);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_APPLESINGLE, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == 3 &&
          memcmp(cap.info[0].name, "Foo", 3) == 0);
    CHECK(cap.rlen[0] == 6 && memcmp(cap.rsrc[0], "RSRC!!", 6) == 0);
    CHECK(cap.dlen[0] == 0);

    /* No hint, no name: the entry still extracts, and the host names it.
     * This is the case the CLI cannot reach — it always has a filename —
     * and a caller that passes none must not get a truncated read. */
    test_make_memio(&io, &m, arc, off);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_APPLESINGLE, &io, &sk, &al, NULL,
                         NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == 0);
    CHECK(cap.rlen[0] == 6 && memcmp(cap.rsrc[0], "RSRC!!", 6) == 0);
}

/* ------------------------------------------------------------------ */
/* M3: bit reader, serialized Huffman trees, PackIt                   */
/* ------------------------------------------------------------------ */

static void test_bitin(void)
{
    /* 0xB6 0x01 = bits 1,0,1,1,0,1,1,0, 0,0,0,0,0,0,0,1 (MSB first) */
    static const uint8_t bytes[2] = { 0xB6, 0x01 };
    MemIO m;
    UncIO io;
    uint8_t storage[8];
    UncBufIn in;
    UncBitIn bi;

    test_make_memio(&io, &m, bytes, 2);
    unc_bufin_init(&in, &io, NULL, storage, sizeof storage);
    unc_bitin_init(&bi, &in);
    CHECK(unc_bitin_bit(&bi) == 1);
    CHECK(unc_bitin_bits(&bi, 3) == 3);        /* 011 */
    CHECK(unc_bitin_bits(&bi, 4) == 6);        /* 0110 */
    CHECK(unc_bitin_bits(&bi, 8) == 1);
    CHECK(unc_bitin_bit(&bi) == -1);           /* EOF */
    CHECK(bi.err == UNC_ERR_TRUNCATED);
}

static void test_huffman_tree(void)
{
    /* Serialized tree (XADStuffItHuffmanHandle parseTree order):
     *   0                       internal root
     *     1 'A'                 leaf on the 0-branch
     *     0                     internal on the 1-branch
     *       1 'B'  1 'C'        leaves
     * Codes: A=0, B=10, C=11.
     * Then payload bits: 0 10 11 -> "ABC". */
    uint8_t buf[8];
    MemIO m;
    UncIO io;
    uint8_t storage[8];
    UncBufIn in;
    UncBitIn bi;
    UncHuff h;
    uint32_t acc = 0;
    int nb = 0, i;
    uint8_t bits[] = { 0, 1, 0,1,0,0,0,0,0,1, 0, 1, 0,1,0,0,0,0,1,0,
                       1, 0,1,0,0,0,0,1,1,
                       0, 1,0, 1,1 };
    uint32_t len = 0;

    for (i = 0; i < (int)(sizeof bits); i++) {
        acc = (acc << 1) | bits[i];
        if (++nb == 8) { buf[len++] = (uint8_t)acc; acc = 0; nb = 0; }
    }
    if (nb) buf[len++] = (uint8_t)(acc << (8 - nb));

    test_make_memio(&io, &m, buf, len);
    unc_bufin_init(&in, &io, NULL, storage, sizeof storage);
    unc_bitin_init(&bi, &in);
    CHECK(unc_huff_read_tree(&h, &bi) == UNC_OK);
    CHECK(unc_huff_decode(&h, &bi) == 'A');
    CHECK(unc_huff_decode(&h, &bi) == 'B');
    CHECK(unc_huff_decode(&h, &bi) == 'C');

    /* Degenerate tree: root is a single leaf. Decoding then consumes
     * zero bits per symbol (PackIt one-symbol files rely on this). */
    buf[0] = 0xA1; buf[1] = 0x80;   /* 1 01000011 -> leaf 'C' + pad */
    test_make_memio(&io, &m, buf, 2);
    unc_bufin_init(&in, &io, NULL, storage, sizeof storage);
    unc_bitin_init(&bi, &in);
    CHECK(unc_huff_read_tree(&h, &bi) == UNC_OK);
    CHECK(unc_huff_decode(&h, &bi) == 'C');
    CHECK(unc_huff_decode(&h, &bi) == 'C');

    /* Truncated serialization -> clean error. */
    buf[0] = 0x00;                  /* internal node, then EOF */
    test_make_memio(&io, &m, buf, 1);
    unc_bufin_init(&in, &io, NULL, storage, sizeof storage);
    unc_bitin_init(&bi, &in);
    CHECK(unc_huff_read_tree(&h, &bi) != UNC_OK);
}

/* Build a stored (PMag) PackIt archive with one entry. */
static uint32_t pit_synth(uint8_t *out, const char *name,
                          const char *data, uint32_t dlen,
                          const char *rsrc, uint32_t rlen)
{
    uint8_t *h = out + 4;
    uint32_t n = (uint32_t)strlen(name);
    uint16_t crc;

    memcpy(out, "PMag", 4);
    memset(h, 0, 94);
    h[0] = (uint8_t)n;
    memcpy(h + 1, name, n);
    memcpy(h + 64, "TEXTttxt", 8);                /* type + creator */
    put32(h + 76, dlen);
    put32(h + 80, rlen);
    crc = unc_crc16_xmodem(0, h, 92);
    h[92] = (uint8_t)(crc >> 8); h[93] = (uint8_t)crc;
    memcpy(out + 98, data, dlen);
    memcpy(out + 98 + dlen, rsrc, rlen);
    crc = unc_crc16_xmodem(0, out + 98, (int32_t)(dlen + rlen));
    out[98 + dlen + rlen] = (uint8_t)(crc >> 8);
    out[99 + dlen + rlen] = (uint8_t)crc;
    memcpy(out + 100 + dlen + rlen, "PEnd", 4);
    return 104 + dlen + rlen;
}

static void test_packit(void)
{
    uint8_t arc[512];
    uint32_t len = pit_synth(arc, "pit test", "data-fork!", 10, "RSRC", 4);
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_PACKIT);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_PACKIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == 8);
    CHECK(memcmp(cap.info[0].name, "pit test", 8) == 0);
    CHECK(cap.info[0].type == 0x54455854u);     /* 'TEXT' */
    CHECK(cap.dlen[0] == 10 && memcmp(cap.data[0], "data-fork!", 10) == 0);
    CHECK(cap.rlen[0] == 4 && memcmp(cap.rsrc[0], "RSRC", 4) == 0);

    /* Flip a payload bit -> per-entry CRC error, archive still OK. */
    arc[100] ^= 0x01;
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_PACKIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
    arc[100] ^= 0x01;

    /* Corrupt header CRC -> archive-level corrupt error. */
    arc[10] ^= 0xFF;
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_PACKIT, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_CORRUPT);
    arc[10] ^= 0xFF;

    /* Truncated mid-fork -> clean stop. */
    test_make_memio(&io, &m, arc, 105);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_PACKIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_TRUNCATED);
}

/* ------------------------------------------------------------------ */
/* M4: canonical Huffman + Compact Pro                                */
/* ------------------------------------------------------------------ */

/* Every code of a set, one at a time, through an LSB-first table:
 * each code is written in front of zeros and must decode to its own
 * symbol. A wrong table entry — the reversal done wrong — shows here;
 * one that is merely missing walks and decodes right. Measured: a table
 * filled unreversed passed the cases in test_canon, and passed this too
 * while each code was decoded once, the first decode of a fresh reader
 * being a walk. */
static void canon_le_every_code(const uint8_t *lens, int32_t n)
{
    UncCanon cn;
    uint32_t code = 0;
    uint32_t next[UNC_CANON_MAX_BITS + 2];
    uint16_t count[UNC_CANON_MAX_BITS + 2];
    int32_t i;
    int l;

    for (l = 0; l <= UNC_CANON_MAX_BITS + 1; l++) count[l] = 0;
    for (i = 0; i < n; i++) count[lens[i]]++;
    count[0] = 0;
    for (l = 1; l <= UNC_CANON_MAX_BITS; l++) {
        next[l] = code;
        code = (code + count[l]) << 1;
    }
    CHECK(unc_canon_build_le(&cn, lens, n) == UNC_OK);
    for (i = 0; i < n; i++) {
        uint8_t buf[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
        uint8_t storage[8];
        MemIO m;
        UncIO io;
        UncBufIn in;
        UncBitIn bi;
        uint32_t c, k;
        if (!lens[i]) continue;
        c = next[lens[i]]++;
        for (k = 0; k < 2u * lens[i]; k++) {      /* MSB of the code first */
            uint32_t b = k % lens[i];
            if ((c >> (lens[i] - 1u - b)) & 1u)
                buf[k >> 3] |= (uint8_t)(1u << (k & 7u));
        }
        test_make_memio(&io, &m, buf, sizeof buf);
        unc_bufin_init(&in, &io, NULL, storage, sizeof storage);
        unc_bitin_init_le(&bi, &in);
        /* Twice: a fresh reader's window is empty, so the first decode
         * walks and fills it; the second is the table's. */
        CHECK(unc_canon_decode(&cn, &bi) == i);
        CHECK(unc_canon_decode(&cn, &bi) == i);
    }
}

static void test_canon(void)
{
    /* Lengths: A=1, B=2, C=3, D=3 -> codes 0, 10, 110, 111. */
    uint8_t lens[4] = { 1, 2, 3, 3 };
    UncCanon cn;
    uint8_t buf[4];
    MemIO m;
    UncIO io;
    uint8_t storage[8];
    UncBufIn in;
    UncBitIn bi;

    CHECK(unc_canon_build(&cn, lens, 4) == UNC_OK);
    /* Bits: 0 10 110 111 -> 0101 1011 1... = 0x5B 0x80 */
    buf[0] = 0x5B; buf[1] = 0x80;
    test_make_memio(&io, &m, buf, 2);
    unc_bufin_init(&in, &io, NULL, storage, sizeof storage);
    unc_bitin_init(&bi, &in);
    CHECK(unc_canon_decode(&cn, &bi) == 0);
    CHECK(unc_canon_decode(&cn, &bi) == 1);
    CHECK(unc_canon_decode(&cn, &bi) == 2);
    CHECK(unc_canon_decode(&cn, &bi) == 3);

    /* Incomplete code (Compact Pro allows it): A=1, B=2; '11' invalid. */
    lens[0] = 1; lens[1] = 2; lens[2] = 0; lens[3] = 0;
    CHECK(unc_canon_build(&cn, lens, 4) == UNC_OK);
    buf[0] = 0xC0;   /* bits 11... */
    test_make_memio(&io, &m, buf, 1);
    unc_bufin_init(&in, &io, NULL, storage, sizeof storage);
    unc_bitin_init(&bi, &in);
    CHECK(unc_canon_decode(&cn, &bi) == -1);

    /* ONE symbol, written with a length of 1 -> Kraft 0.5, the most
     * incomplete a code can be. Now Compress writes exactly this: a
     * block matched entirely out of the member before it codes one
     * match symbol and no literal at all (docs/formats/now-compress.md,
     * *The main table*). No fixture comes near it — the smallest main
     * alphabet in the two real Now archives is 47 symbols, measured by
     * tools/derive_now.py over both — so the two bytes here are what
     * covers the shape. Enough of them to fill the fast table's ten
     * bits, because that is the path at risk: half of
     * fastlen[] names the symbol and the other half must fall through
     * to the walk and be refused. */
    lens[0] = 0; lens[1] = 0; lens[2] = 1; lens[3] = 0;
    CHECK(unc_canon_build(&cn, lens, 4) == UNC_OK);
    buf[0] = 0x40; buf[1] = 0x00;   /* bits 0, then 1: the code, then not */
    test_make_memio(&io, &m, buf, 2);
    unc_bufin_init(&in, &io, NULL, storage, sizeof storage);
    unc_bitin_init(&bi, &in);
    CHECK(unc_canon_decode(&cn, &bi) == 2);
    CHECK(unc_canon_decode(&cn, &bi) == -1);

    /* Over-subscribed code -> rejected at build time. */
    lens[0] = 1; lens[1] = 1; lens[2] = 1;
    CHECK(unc_canon_build(&cn, lens, 3) == UNC_ERR_CORRUPT);

    /* The deepest length the type allows. UNC_CANON_MAX_BITS is 31, so
     * the code space reaches 1 << 31 here — which is not an int32_t, and
     * carrying it signed the way puff.c does at 15 bits is undefined
     * behaviour the sanitizer build catches. Two symbols at 31 bits are
     * a legal (very incomplete) code; 1 << 31 of them would not be, and
     * nothing can declare that many, so the check being made BEFORE the
     * subtraction is what keeps the arithmetic in range. */
    {
        uint8_t deep[2];
        deep[0] = UNC_CANON_MAX_BITS; deep[1] = UNC_CANON_MAX_BITS;
        CHECK(unc_canon_build(&cn, deep, 2) == UNC_OK);
        CHECK(cn.maxlen == UNC_CANON_MAX_BITS);
        /* One length past it is refused rather than truncated. */
        deep[0] = UNC_CANON_MAX_BITS + 1;
        CHECK(unc_canon_build(&cn, deep, 2) == UNC_ERR_CORRUPT);
    }

    /* LSB-first (unc_canon_build_le, StuffIt method 13): the same codes,
     * each bit leaving the stream from the low end of a byte. B A D is
     * bits 1,0 0 1,1,1 -> bits 0..5 of one byte, 0x39. */
    lens[0] = 1; lens[1] = 2; lens[2] = 3; lens[3] = 3;
    CHECK(unc_canon_build_le(&cn, lens, 4) == UNC_OK);
    buf[0] = 0x39; buf[1] = 0x00;
    test_make_memio(&io, &m, buf, 2);
    unc_bufin_init(&in, &io, NULL, storage, sizeof storage);
    unc_bitin_init_le(&bi, &in);
    CHECK(unc_canon_decode(&cn, &bi) == 1);
    CHECK(unc_canon_decode(&cn, &bi) == 0);
    CHECK(unc_canon_decode(&cn, &bi) == 3);

    /* LSB-first, one symbol at length 1: '0' is it, '1' is refused —
     * half the table must fall through to the walk. */
    lens[0] = 0; lens[1] = 0; lens[2] = 1; lens[3] = 0;
    CHECK(unc_canon_build_le(&cn, lens, 4) == UNC_OK);
    buf[0] = 0x02; buf[1] = 0x00;   /* bits 0, then 1 */
    test_make_memio(&io, &m, buf, 2);
    unc_bufin_init(&in, &io, NULL, storage, sizeof storage);
    unc_bitin_init_le(&bi, &in);
    CHECK(unc_canon_decode(&cn, &bi) == 2);
    CHECK(unc_canon_decode(&cn, &bi) == -1);

    /* LSB-first across the table's edge: lengths 1..9, 10, 10 make the
     * nine-bit code 111111110 (symbol 8) the longest the table holds and
     * 1111111111 (symbol 10) one the walk decodes. Bits: 8 x 1, 0 (the
     * 8), 10 x 1 (the 10), 0 (a 0), then zeros. */
    {
        uint8_t ladder[11] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10 };
        uint8_t lb[5] = { 0xFF, 0xFE, 0x07, 0x00, 0x00 };
        uint8_t st2[8];
        CHECK(unc_canon_build_le(&cn, ladder, 11) == UNC_OK);
        test_make_memio(&io, &m, lb, 5);
        unc_bufin_init(&in, &io, NULL, st2, sizeof st2);
        unc_bitin_init_le(&bi, &in);
        CHECK(unc_canon_decode(&cn, &bi) == 8);
        CHECK(unc_canon_decode(&cn, &bi) == 10);
        CHECK(unc_canon_decode(&cn, &bi) == 0);
        CHECK(unc_canon_decode(&cn, &bi) == 0);
        canon_le_every_code(ladder, 11);
    }

    /* Every code of three more sets through the LSB-first table: the
     * four above; 16 five-bit and 32 six-bit codes; and 255 nine-bit
     * codes beside two ten-bit ones, the table's edge on every entry. */
    {
        static uint8_t wide[257];
        uint8_t mid[48];
        int32_t i;
        lens[0] = 1; lens[1] = 2; lens[2] = 3; lens[3] = 3;
        canon_le_every_code(lens, 4);
        for (i = 0; i < 48; i++) mid[i] = (uint8_t)(i < 16 ? 5 : 6);
        canon_le_every_code(mid, 48);
        for (i = 0; i < 257; i++) wide[i] = (uint8_t)(i < 255 ? 9 : 10);
        canon_le_every_code(wide, 257);
    }
}

/* Build a one-entry RLE-only Compact Pro archive around `comp`, with
 * the archive comment `cmt` (NULL for none — what most archives have). */
static uint32_t cpt_synth(uint8_t *out, const uint8_t *comp, uint32_t clen,
                          const uint8_t *plain, uint32_t plen,
                          const uint8_t *cmt, uint32_t cmtlen)
{
    uint32_t off = 8 + clen, crc;
    uint8_t *ix = out + off;
    uint8_t *e;

    out[0] = 1; out[1] = 1; out[2] = out[3] = 0;
    put32(out + 4, off);
    memcpy(out + 8, comp, clen);

    /* index: u32 crc, u16 nentries, u8 commentlen, comment, one file entry */
    ix[4] = 0; ix[5] = 1;          /* nentries = 1 */
    ix[6] = (uint8_t)cmtlen;
    if (cmtlen) memcpy(ix + 7, cmt, cmtlen);
    e = ix + 7 + cmtlen;
    e[0] = 4; memcpy(e + 1, "test", 4);
    memset(e + 5, 0, 45);
    e[5] = 1;                      /* volume */
    put32(e + 6, 8);               /* fileoffs */
    memcpy(e + 10, "TEXTttxt", 8); /* type + creator */
    crc = unc_crc32(0xFFFFFFFFu, plain, (int32_t)plen);
    put32(e + 28, crc);            /* fileCRC (rsrc empty + data) */
    /* flags 0 (@32), rsrclen 0 (@34), datalen (@38), rcomp 0, dcomp */
    put32(e + 38, plen);
    put32(e + 46, clen);
    crc = unc_crc32(0xFFFFFFFFu, ix + 4, (int32_t)(3 + cmtlen + 50));
    put32(ix, crc);                /* index CRC */
    return off + 7 + cmtlen + 50;
}

static void test_cpt(void)
{
    /* RLE stream exercising the escape corners:
     *   A B <81 82 05>=4xB C <81 82 00>=lit 81 82 <81>D=lit 81 D */
    static const uint8_t comp[] = { 0x41, 0x42, 0x81, 0x82, 0x05, 0x43,
                                    0x81, 0x82, 0x00, 0x81, 0x44 };
    static const uint8_t plain[] = { 0x41, 0x42, 0x42, 0x42, 0x42, 0x42,
                                     0x43, 0x81, 0x82, 0x81, 0x44 };
    uint8_t arc[256];
    uint32_t len = cpt_synth(arc, comp, sizeof comp, plain, sizeof plain,
                             NULL, 0);
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_COMPACTPRO);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_COMPACTPRO, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == 4 && memcmp(cap.info[0].name, "test", 4) == 0);
    CHECK(cap.info[0].type == 0x54455854u);
    CHECK(cap.dlen[0] == sizeof plain);
    CHECK(memcmp(cap.data[0], plain, sizeof plain) == 0);
    CHECK(cap.rlen[0] == 0);

    /* Flip a payload byte -> per-entry CRC error, archive still walks. */
    arc[9] ^= 0x01;
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_COMPACTPRO, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
    arc[9] ^= 0x01;

    /* Payload corruption must also de-recognize the file? No: the
     * index CRC does not cover file data, so sniff still matches. But
     * an index bit flip must fail the probe. */
    arc[len - 3] ^= 0xFF;
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    arc[len - 3] ^= 0xFF;

    /* Truncated inside the file data -> engine must not produce a
     * silently-OK entry. */
    test_make_memio(&io, &m, arc, 12);   /* cut inside file data */
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_COMPACTPRO, &io, &sk, &al, NULL, NULL)
          != UNC_OK || cap.count == 0 || cap.status[0] != UNC_OK);

    /* This archive has no comment, so the sink must not be told about
     * one. An empty comment and no comment are the same thing here. */
    CHECK(cap.comments == 0);
}

/* The archive's own comment: Compact Pro is the only format that has
 * one, and until 2026-08-23 the engine read it, folded it into the
 * index CRC and dropped it. */
static void test_cpt_comment(void)
{
    static const uint8_t comp[] = { 0x41 };
    static const uint8_t plain[] = { 0x41 };
    /* A comment as a Mac writes one: two lines separated by CR, and an
     * 8-bit MacRoman byte (0xA5, bullet) that no ASCII reading gets
     * right. Neither is rewritten on the way out. */
    static const uint8_t cmt[] = { 'R', 'e', 'a', 'd', ' ', 0xA5, '\r',
                                   'm', 'e' };
    /* 255 is what COMPACT PRO can express — its length is one byte —
     * and no longer what the sink's contract allows. */
    uint8_t arc[512], big[512], full[255];
    uint32_t len, i;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_alloc(&al);

    len = cpt_synth(arc, comp, sizeof comp, plain, sizeof plain,
                    cmt, sizeof cmt);
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_COMPACTPRO);
    cap_make(&sk, &cap);
    /* cap_comment refuses a comment that arrives after an entry, which
     * would fail this call: reaching UNC_OK is the ordering check. */
    CHECK(unc_extract_as(UNC_FORMAT_COMPACTPRO, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.comments == 1);
    CHECK(cap.comment_len == sizeof cmt);
    CHECK(memcmp(cap.comment, cmt, sizeof cmt) == 0);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);

    /* The longest one the format can express: the length is a byte. */
    for (i = 0; i < sizeof full; i++) full[i] = (uint8_t)('a' + i % 26);
    len = cpt_synth(big, comp, sizeof comp, plain, sizeof plain,
                    full, sizeof full);
    test_make_memio(&io, &m, big, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_COMPACTPRO, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.comments == 1 && cap.comment_len == sizeof full);
    CHECK(memcmp(cap.comment, full, sizeof full) == 0);

    /* A sink with no comment callback is not a broken sink: it is every
     * host that has no use for one, and the archive must extract as it
     * always did. */
    test_make_memio(&io, &m, arc, (uint32_t)(len = cpt_synth(
        arc, comp, sizeof comp, plain, sizeof plain, cmt, sizeof cmt)));
    cap_make(&sk, &cap);
    sk.comment = NULL;
    CHECK(unc_extract_as(UNC_FORMAT_COMPACTPRO, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.comments == 0);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == sizeof plain);
}

/* ------------------------------------------------------------------ */
/* M5: StuffIt classic container + RLE90. Method 1 is NOT absent from  */
/* the corpus, as this comment claimed until 2026-08-08: one resource  */
/* fork in derived-New_Python.sit, oracle-adjudicated since the        */
/* manifest builder learned to record per-entry oracle failures, plus  */
/* the edge cases in synth-sit-rle90.sit. These stay as the fast check.*/
/* ------------------------------------------------------------------ */

static uint16_t crc16arc_ref(const uint8_t *p, uint32_t n)
{
    /* Independent bitwise CRC-16/ARC for cross-checking the table. */
    uint16_t crc = 0;
    uint32_t i;
    int j;
    for (i = 0; i < n; i++) {
        crc ^= p[i];
        for (j = 0; j < 8; j++)
            crc = (crc & 1) ? (uint16_t)((crc >> 1) ^ 0xA001) : (uint16_t)(crc >> 1);
    }
    return crc;
}

/* One-entry StuffIt archive; data fork uses `method` with `comp`
 * given; rsrc fork empty (method 0). */
static uint32_t sit_synth(uint8_t *out, const char *name, int method,
                          const uint8_t *comp, uint32_t clen,
                          const uint8_t *plain, uint32_t plen)
{
    uint8_t *h = out + 22;
    uint32_t n = (uint32_t)strlen(name);
    uint32_t total = 22 + 112 + clen;
    uint16_t crc;

    memset(out, 0, total);
    memcpy(out, "SIT!", 4);
    out[5] = 1;                        /* numfiles */
    put32(out + 6, total);
    memcpy(out + 10, "rLau", 4);

    h[0] = 0;                          /* rsrc: method 0 */
    h[1] = (uint8_t)method;            /* data method */
    h[2] = (uint8_t)n;
    memcpy(h + 3, name, n);
    memcpy(h + 66, "TEXTttxt", 8);
    put32(h + 84, 0);                  /* rsrclen */
    put32(h + 88, plen);               /* datalen */
    put32(h + 92, 0);                  /* rsrc comp len */
    put32(h + 96, clen);               /* data comp len */
    /* fork CRCs: rsrc over nothing (0), data over decoded bytes */
    crc = unc_crc16_arc(0, plain, (int32_t)plen);
    h[102] = (uint8_t)(crc >> 8); h[103] = (uint8_t)crc;
    crc = unc_crc16_arc(0, h, 110);
    h[110] = (uint8_t)(crc >> 8); h[111] = (uint8_t)crc;
    memcpy(h + 112, comp, clen);
    return total;
}

static void test_sit(void)
{
    /* RLE90: "A"x6 -> 'A' 0x90 0x06; literal 0x90 -> 0x90 0x00. */
    static const uint8_t comp[] = { 'A', 0x90, 0x06, 'B', 'C', 0x90, 0x00, 'D' };
    static const uint8_t plain[] = { 'A','A','A','A','A','A','B','C',0x90,'D' };
    uint8_t arc[256];
    uint32_t len;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    /* Table vs independent bitwise CRC-16/ARC + check value. */
    CHECK(unc_crc16_arc(0, (const uint8_t *)"123456789", 9) == 0xBB3D);
    CHECK(crc16arc_ref((const uint8_t *)"123456789", 9) == 0xBB3D);

    len = sit_synth(arc, "rle test", 1, comp, sizeof comp,
                    plain, sizeof plain);
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SIT);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].method_data == 1);
    CHECK(cap.dlen[0] == sizeof plain);
    CHECK(memcmp(cap.data[0], plain, sizeof plain) == 0);

    /* A listing says an entry is encrypted from its header alone: the
     * method byte it reports is the one stored, with 0x80, then with
     * `NewDE`'s 0x10 (header CRC restored each time, so the walk still
     * reaches the entry). */
    {
        uint8_t enc[256];
        UncOptions lo;
        static const uint8_t bit[2] = { 0x80, 0x10 };
        int k;
        memset(&lo, 0, sizeof lo);
        lo.list_only = 1;
        for (k = 0; k < 2; k++) {
            uint16_t crc;
            memcpy(enc, arc, len);
            enc[22 + 1] = (uint8_t)(enc[22 + 1] | bit[k]);
            crc = (uint16_t)unc_crc16_arc(0, enc + 22, 110);
            enc[22 + 110] = (uint8_t)(crc >> 8);
            enc[22 + 111] = (uint8_t)crc;
            test_make_memio(&io, &m, enc, len);
            cap_make(&sk, &cap);
            CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, &lo)
                  == UNC_OK);
            CHECK(cap.count == 1);
            CHECK(cap.info[0].method_data == (1 | bit[k]));
        }
        test_make_memio(&io, &m, arc, len);
    }
    cap_make(&sk, &cap);

    /* Flip a data byte -> per-entry CRC error. */
    arc[22 + 112 + 3] ^= 0x01;
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
    arc[22 + 112 + 3] ^= 0x01;

    /* Corrupt entry header -> walk stops with a corrupt error. */
    arc[25] ^= 0xFF;
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_CORRUPT);
    arc[25] ^= 0xFF;

    /* Method 6, "fixed Huffman": one STORED segment followed by one
     * Huffman-coded segment, both expanding to the same PackBits stream
     * (three literals then a five-byte run). The bytes come from
     * tools/synth_sit6.py, whose code tree is generated from
     * reference/macutils/macunpack/sit.c; the corpus has a single
     * method-6 fork and it uses neither the stored branch nor a run this
     * short, so without this the fixtureless build tests neither. */
    {
        static const uint8_t m6[] = {
            /* stored: size -(6+4), then the PackBits bytes */
            0xFF, 0xFF, 0xFF, 0xF6, 0x02, 'A', 'B', 'C', 0xFC, 0x2A,
            /* Huffman: size 21, expanded 6, 6 codes, alphabet, bitstream */
            0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00, 0x06, 0x00, 0x06,
            0x02, 0x2A, 'A', 'B', 'C', 0xFC, 0x06, 0x3A, 0x12, 0x5F, 0xFE
        };
        static const uint8_t m6plain[] = {
            'A','B','C',0x2A,0x2A,0x2A,0x2A,0x2A,
            'A','B','C',0x2A,0x2A,0x2A,0x2A,0x2A
        };
        uint8_t six[256];
        uint32_t slen = sit_synth(six, "fixhuf", 6, m6, sizeof m6,
                                  m6plain, sizeof m6plain);
        test_make_memio(&io, &m, six, slen);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        CHECK(cap.info[0].method_data == 6);
        CHECK(cap.dlen[0] == sizeof m6plain);
        CHECK(memcmp(cap.data[0], m6plain, sizeof m6plain) == 0);

        /* A segment claiming more expanded bytes than any segment can
         * hold is a per-entry error, not a big allocation. */
        six[22 + 112 + 10 + 4] = 0x7F;      /* explen high byte */
        test_make_memio(&io, &m, six, slen);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] != UNC_OK);
    }

    /* Encrypted method flag -> reported, not decoded. */
    {
        uint8_t enc[256];
        uint32_t elen = sit_synth(enc, "enc", 1, comp, sizeof comp,
                                  plain, sizeof plain);
        uint16_t crc;
        enc[22 + 1] |= 0x80;   /* data method: encrypted */
        crc = unc_crc16_arc(0, enc + 22, 110);
        enc[22 + 110] = (uint8_t)(crc >> 8);
        enc[22 + 111] = (uint8_t)crc;
        test_make_memio(&io, &m, enc, elen);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_ENCRYPTED);
    }

    /* An Optimizer, a Compressor and an Encryptor module, each named.
     *
     * WHAT THIS CANNOT SEE: no archive written by StuffIt 2.x is in
     * hand, so these entries are built to the layout read out of
     * StuffIt Deluxe 2.0.1's own application (src/fmt_sit.c) rather
     * than measured. What it does check is the thing that matters
     * either way — that a fork the archive says went through a module
     * is REFUSED. The first case decodes perfectly as method 1 and its
     * CRC agrees, so with the flag ignored it comes back UNC_OK with
     * the optimized bytes under the original's name; the control below
     * is the same archive with bit 0x40 cleared and it must extract,
     * which is what makes the refusal a discrimination and not a
     * blanket. */
    {
        uint8_t mod[256];
        uint32_t mlen;
        uint16_t crc;
        int i;
        /* flag/nibble to set, the id byte's offset, its value, and what
         * the entry should then report. The NAME a host prints for an id
         * is not graded here and cannot be: the table is the CLI's
         * (cli/main.c, module_name), because on the 68000 target it
         * would be resident A5 for every extraction. */
        static const struct {
            uint8_t meth; int off; uint8_t id; unsigned kind;
        } cases[] = {
            { 0x41, 106,  5, UNC_MODULE_OPTIMIZER  },
            { 0x41, 106, 99, UNC_MODULE_OPTIMIZER  },
            { 0x07,  46,  1, UNC_MODULE_COMPRESSOR },
        };
        /* 255 is NOT one of them: it is the id StuffIt Deluxe 2.0.1
         * writes for an Optimizer nothing can undo, and such an entry
         * decodes. The ids above are the refused case, and it is not a
         * guess either — `MacPaint 1` carries a 'DCMP' and writes its
         * real id of 4, which Aladdin's own Engine refuses to unstuff.
         * tests/harness/run_sitopt.py grades both against five archives 2.0.1
         * wrote. */

        for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); i++) {
            mlen = sit_synth(mod, "opt", 1, comp, sizeof comp,
                             plain, sizeof plain);
            mod[22 + 1] = cases[i].meth;
            mod[22 + cases[i].off] = cases[i].id;
            crc = unc_crc16_arc(0, mod + 22, 110);
            mod[22 + 110] = (uint8_t)(crc >> 8);
            mod[22 + 111] = (uint8_t)crc;
            test_make_memio(&io, &m, mod, mlen);
            cap_make(&sk, &cap);
            CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL)
                  == UNC_OK);
            CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_MODULE);
            CHECK(cap.info[0].module_kind == cases[i].kind);
            CHECK(cap.info[0].module_id == cases[i].id);
            CHECK(cap.dlen[0] == 0);       /* nothing was written */
        }

        /* The control: bit 0x40 cleared, everything else identical. */
        mlen = sit_synth(mod, "opt", 1, comp, sizeof comp, plain, sizeof plain);
        mod[22 + 106] = 5;
        crc = unc_crc16_arc(0, mod + 22, 110);
        mod[22 + 110] = (uint8_t)(crc >> 8);
        mod[22 + 111] = (uint8_t)crc;
        test_make_memio(&io, &m, mod, mlen);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        CHECK(cap.info[0].module_kind == UNC_MODULE_NONE);
        CHECK(cap.dlen[0] == sizeof plain);

        /* Optimizer id 255: decoded, not refused, and the fields still
         * say what happened so a host can report it. */
        mlen = sit_synth(mod, "lossy", 1, comp, sizeof comp,
                         plain, sizeof plain);
        mod[22 + 1] = 0x41;
        mod[22 + 106] = 255;
        crc = unc_crc16_arc(0, mod + 22, 110);
        mod[22 + 110] = (uint8_t)(crc >> 8);
        mod[22 + 111] = (uint8_t)crc;
        test_make_memio(&io, &m, mod, mlen);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        CHECK(cap.info[0].module_kind == UNC_MODULE_OPTIMIZER);
        CHECK(cap.info[0].module_id == 255);
        CHECK(cap.dlen[0] == sizeof plain);
        CHECK(memcmp(cap.data[0], plain, sizeof plain) == 0);

        /* An encrypted fork names its encryptor too, and still fails as
         * encrypted — that code says something this one does not. The
         * id is 4, which is what StuffIt Deluxe 3.5.1 wrote for the
         * built-in scheme on the three archives it made here. */
        mlen = sit_synth(mod, "enc", 1, comp, sizeof comp, plain, sizeof plain);
        mod[22 + 1] = 0x81;
        mod[22 + 107] = 4;
        crc = unc_crc16_arc(0, mod + 22, 110);
        mod[22 + 110] = (uint8_t)(crc >> 8);
        mod[22 + 111] = (uint8_t)crc;
        test_make_memio(&io, &m, mod, mlen);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL) == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_ENCRYPTED);
        CHECK(cap.info[0].module_kind == UNC_MODULE_ENCRYPTOR);
        CHECK(cap.info[0].module_id == 4);
    }
}

/* ------------------------------------------------------------------ */
/* M8: gzip / tar / zip (deflate "stored block" built by hand from    */
/* RFC 1951/1952 and the PKWARE APPNOTE / POSIX ustar specs).         */
/* ------------------------------------------------------------------ */

static void put32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static void put16le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

/* A MemIO whose reads fail at its end rather than return 0: an I/O
 * error, at the one place a clean end of file is also legal. */
static int32_t memio_failend_read(void *ctx, void *buf, int32_t len)
{
    MemIO *m = (MemIO *)ctx;
    int32_t n;
    if (m->pos >= m->size) return -1;
    n = (int32_t)(m->size - m->pos);
    if (n > len) n = len;
    memcpy(buf, m->data + m->pos, (size_t)n);
    m->pos += (uint32_t)n;
    return n;
}

static void test_gzip(void)
{
    /* gzip header + one stored deflate block + CRC/ISIZE trailer. */
    static const char *payload = "hello, gzip world";
    uint8_t arc[128];
    uint32_t n = (uint32_t)strlen(payload), len, crc;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    memset(arc, 0, sizeof arc);
    arc[0] = 0x1F; arc[1] = 0x8B; arc[2] = 8;   /* magic + deflate */
    /* flg=0, mtime=0, xfl=0, os=255 */
    arc[9] = 255;
    arc[10] = 0x01;                              /* final stored block */
    arc[11] = (uint8_t)n; arc[12] = (uint8_t)(n >> 8);
    arc[13] = (uint8_t)~n; arc[14] = (uint8_t)(~n >> 8);
    memcpy(arc + 15, payload, n);
    crc = unc_crc32(0xFFFFFFFFu, (const uint8_t *)payload, (int32_t)n)
          ^ 0xFFFFFFFFu;
    put32le(arc + 15 + n, crc);
    put32le(arc + 19 + n, n);
    len = 23 + n;

    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_GZIP);
    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_GZIP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == n && memcmp(cap.data[0], payload, n) == 0);

    /* Flip a payload bit -> CRC error. */
    arc[16] ^= 1;
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_GZIP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
    arc[16] ^= 1;

    /* A read that FAILS after a member is not the end of the file: the
     * entry was reported whole even when more members were to come. */
    test_make_memio(&io, &m, arc, len);
    io.read = memio_failend_read;
    cap_make(&sk, &cap);
    (void)unc_extract_as(UNC_FORMAT_GZIP, &io, &sk, &al, NULL, NULL);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_IO);

    /* Concatenated members (RFC 1952): one entry whose data is the
     * concatenation of every member, each member's own trailer verified. */
    {
        uint8_t two[256];
        memcpy(two, arc, len);              /* member 1 */
        memcpy(two + len, arc, len);        /* member 2, identical */
        test_make_memio(&io, &m, two, len * 2u);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_GZIP, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        CHECK(cap.dlen[0] == 2u * n &&
              memcmp(cap.data[0], payload, n) == 0 &&
              memcmp(cap.data[0] + n, payload, n) == 0);
    }
}

static void test_tar(void)
{
    uint8_t arc[512 * 4];
    static const char *payload = "tar file contents\n";
    uint32_t n = (uint32_t)strlen(payload), sum = 0;
    int i;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    memset(arc, 0, sizeof arc);
    memcpy(arc, "dir1/file.txt", 13);
    memcpy(arc + 100, "0000644", 7);
    memcpy(arc + 108, "0000000", 7);
    memcpy(arc + 116, "0000000", 7);
    snprintf((char *)arc + 124, 12, "%011o", n);
    memcpy(arc + 136, "00000000000", 11);
    arc[156] = '0';
    memcpy(arc + 257, "ustar", 5);
    arc[263] = '0'; arc[264] = '0';
    memset(arc + 148, ' ', 8);
    for (i = 0; i < 512; i++) sum += arc[i];
    snprintf((char *)arc + 148, 8, "%06o", sum);
    arc[155] = ' ';
    memcpy(arc + 512, payload, n);
    /* two zero blocks already present (arc is zeroed) */

    test_make_memio(&io, &m, arc, sizeof arc);
    CHECK(unc_sniff(&io) == UNC_FORMAT_TAR);
    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == 13);
    CHECK(memcmp(cap.info[0].name, "dir1/file.txt", 13) == 0);
    CHECK(cap.dlen[0] == n && memcmp(cap.data[0], payload, n) == 0);

    /* Corrupt checksum -> no longer recognized / clean error. */
    arc[148] ^= 1;
    test_make_memio(&io, &m, arc, sizeof arc);
    CHECK(unc_sniff(&io) != UNC_FORMAT_TAR);
    arc[148] ^= 1;

    /* A member past the 32-bit reach is a PER-ENTRY refusal: the first
     * member still extracts, the big one is reported as an entry, and
     * the walk ends without declaring the archive corrupt. That the
     * member AFTER it is still read cannot be shown here — it lies
     * gigabytes away — and is what tools/run_sizelimits.py grades
     * against GNU tar. */
    memcpy(arc + 1024, arc, 512);
    memcpy(arc + 1024, "huge.bin\0\0\0\0\0", 13);
    snprintf((char *)arc + 1024 + 124, 12, "%011o", 0x80000000u);
    memset(arc + 1024 + 148, ' ', 8);
    sum = 0;
    for (i = 0; i < 512; i++) sum += arc[1024 + i];
    snprintf((char *)arc + 1024 + 148, 8, "%06o", sum);
    arc[1024 + 155] = ' ';

    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2);
    CHECK(cap.status[0] == UNC_OK && cap.dlen[0] == n);
    CHECK(cap.status[1] == UNC_ERR_TOOLARGE);
    CHECK(cap.info[1].data_size == UNC_SIZE_UNKNOWN);
    memset(arc + 1024, 0, 512);
}

/* One stored entry: LFH + data + central dir + EOCD, followed by
 * `cmtlen` bytes of ARCHIVE comment. `cdp` and `eop` come back with the
 * offsets of the central directory and of the EOCD, for a caller that
 * wants to spoil a field of either. `out` needs 256 bytes plus the
 * comment. */
#define ZIP_SYNTH_PAYLOAD "zip stored data"

static uint32_t zip_synth(uint8_t *out, const uint8_t *cmt, uint32_t cmtlen,
                          uint32_t *cdp, uint32_t *eop)
{
    static const char *payload = ZIP_SYNTH_PAYLOAD;
    static const char *name = "f.txt";
    uint32_t n = (uint32_t)strlen(payload), nl = (uint32_t)strlen(name);
    uint32_t crc, lfh = 0, cd, eocd;

    memset(out, 0, 256 + cmtlen);
    crc = unc_crc32(0xFFFFFFFFu, (const uint8_t *)payload, (int32_t)n)
          ^ 0xFFFFFFFFu;

    /* local file header */
    memcpy(out, "PK\x03\x04", 4);
    out[4] = 20;
    put32le(out + 14, crc);
    put32le(out + 18, n);
    put32le(out + 22, n);
    out[26] = (uint8_t)nl;
    memcpy(out + 30, name, nl);
    memcpy(out + 30 + nl, payload, n);
    cd = 30 + nl + n;

    memcpy(out + cd, "PK\x01\x02", 4);
    put32le(out + cd + 16, crc);
    put32le(out + cd + 20, n);
    put32le(out + cd + 24, n);
    out[cd + 28] = (uint8_t)nl;
    put32le(out + cd + 42, lfh);
    memcpy(out + cd + 46, name, nl);
    eocd = cd + 46 + nl;

    memcpy(out + eocd, "PK\x05\x06", 4);
    out[eocd + 8] = 1; out[eocd + 10] = 1;       /* entry counts */
    put32le(out + eocd + 12, eocd - cd);         /* cd size */
    put32le(out + eocd + 16, cd);                /* cd offset */
    put16le(out + eocd + 20, (uint16_t)cmtlen);  /* .ZIP file comment */
    if (cmtlen) memcpy(out + eocd + 22, cmt, cmtlen);

    if (cdp) *cdp = cd;
    if (eop) *eop = eocd;
    return eocd + 22 + cmtlen;
}

static void test_zip(void)
{
    static const char *payload = ZIP_SYNTH_PAYLOAD;
    static const char *name = "f.txt";
    uint8_t arc[256];
    uint32_t n = (uint32_t)strlen(payload), nl = (uint32_t)strlen(name);
    uint32_t cd, eocd, len;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    len = zip_synth(arc, NULL, 0, &cd, &eocd);
    (void)eocd;

    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_ZIP);
    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == nl);
    CHECK(cap.dlen[0] == n && memcmp(cap.data[0], payload, n) == 0);

    /* Unknown method -> clean per-entry unsupported. */
    arc[cd + 10] = 99;
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_UNSUPPORTED);
    arc[cd + 10] = 0;
}

/* ------------------------------------------------------------------ */
/* Mac OS X sidecars through the two walks that pair them              */
/* ------------------------------------------------------------------ */

/* The checksum of a tar header, over the header with the field blank. */
static void tar_sum(uint8_t *h)
{
    uint32_t sum = 0;
    int i;
    memset(h + 148, ' ', 8);
    for (i = 0; i < 512; i++) sum += h[i];
    snprintf((char *)h + 148, 8, "%06o", (unsigned)sum);
    h[155] = ' ';
}

/* A ustar header for `name`: `size` bytes, typeflag `type`. */
static void tar_head(uint8_t *h, const char *name, uint32_t size, int type)
{
    memset(h, 0, 512);
    memcpy(h, name, strlen(name));
    memcpy(h + 100, "0000644", 7);
    snprintf((char *)h + 124, 12, "%011o", (unsigned)size);
    memcpy(h + 136, "00000000000", 11);
    h[156] = (uint8_t)type;
    memcpy(h + 257, "ustar", 5);
    h[263] = '0'; h[264] = '0';
    tar_sum(h);
}

/* GNU tar's own format has "ustar  " and a NUL for a magic, and holds
 * the file's atime where POSIX's ustar holds a folder: members named
 * for the atime ("15313011640/top.txt") until 2026-12-24. The same
 * header under POSIX's magic is the control: its field IS a folder. */
static void test_tar_gnu_magic(void)
{
    static uint8_t arc[512 * 4];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    int gnu;

    test_make_alloc(&al);
    for (gnu = 0; gnu < 2; gnu++) {
        memset(arc, 0, sizeof arc);
        tar_head(arc, "top.txt", 4, '0');
        memcpy(arc + 345, "15313011640", 11);
        if (gnu) memcpy(arc + 257, "ustar  ", 8);     /* with its NUL */
        tar_sum(arc);
        memcpy(arc + 512, "abc\n", 4);
        test_make_memio(&io, &m, arc, sizeof arc);
        CHECK(unc_sniff(&io) == UNC_FORMAT_TAR);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        if (gnu) {
            CHECK(cap.info[0].name_len == 7 &&
                  memcmp(cap.info[0].name, "top.txt", 7) == 0);
        } else {
            CHECK(cap.info[0].name_len == 19 &&
                  memcmp(cap.info[0].name, "15313011640/top.txt", 19) == 0);
        }
    }
}

/* A zip of `n` stored members (8 at most), with its central directory. */
typedef struct { const char *name; const uint8_t *data; uint32_t len; } ZipMem;
static uint32_t zip_stored(uint8_t *out, const ZipMem *m, int n)
{
    uint32_t at = 0, cd, lfh[8], crc[8];
    int i;
    for (i = 0; i < n; i++) {
        uint32_t nl = (uint32_t)strlen(m[i].name);
        lfh[i] = at;
        crc[i] = unc_crc32(0xFFFFFFFFu, m[i].data, (int32_t)m[i].len)
                 ^ 0xFFFFFFFFu;
        memset(out + at, 0, 30);
        memcpy(out + at, "PK\x03\x04", 4);
        out[at + 4] = 20;
        put32le(out + at + 14, crc[i]);
        put32le(out + at + 18, m[i].len);
        put32le(out + at + 22, m[i].len);
        put16le(out + at + 26, nl);
        memcpy(out + at + 30, m[i].name, nl);
        memcpy(out + at + 30 + nl, m[i].data, m[i].len);
        at += 30 + nl + m[i].len;
    }
    cd = at;
    for (i = 0; i < n; i++) {
        uint32_t nl = (uint32_t)strlen(m[i].name);
        memset(out + at, 0, 46);
        memcpy(out + at, "PK\x01\x02", 4);
        put32le(out + at + 16, crc[i]);
        put32le(out + at + 20, m[i].len);
        put32le(out + at + 24, m[i].len);
        put16le(out + at + 28, nl);
        put32le(out + at + 42, lfh[i]);
        memcpy(out + at + 46, m[i].name, nl);
        at += 46 + nl;
    }
    memset(out + at, 0, 22);
    memcpy(out + at, "PK\x05\x06", 4);
    put16le(out + at + 8, (uint32_t)n);
    put16le(out + at + 10, (uint32_t)n);
    put32le(out + at + 12, at - cd);
    put32le(out + at + 16, cd);
    return at + 22;
}

/* An allocator that hands out blocks filled with 0xA5, fills one with 0xDD
 * when the engine frees it, and keeps it until the test lets go. So a field
 * the engine never set reads 0xA5A5..., and bytes it handed to the sink and
 * then freed read 0xDD — with or without a sanitizer, and without the test
 * itself reading freed memory. */
typedef struct { uint32_t *blk[32]; int n; } ScribAlloc;
static void *scrib_alloc(void *ctx, uint32_t size)
{
    uint32_t *p = (uint32_t *)malloc((size_t)size + 8u);
    (void)ctx;
    if (!p) return NULL;
    p[0] = size;
    memset(p + 2, 0xA5, size);
    return p + 2;
}
static void scrib_free(void *ctx, void *ptr)
{
    ScribAlloc *a = (ScribAlloc *)ctx;
    uint32_t *p;
    if (!ptr) return;
    p = (uint32_t *)ptr - 2;
    memset(ptr, 0xDD, p[0]);
    if (a->n < 32) a->blk[a->n++] = p;
    else free(p);
}
static void scrib_make(UncAlloc *al, ScribAlloc *a)
{
    a->n = 0;
    al->ctx = a; al->alloc = scrib_alloc; al->free = scrib_free;
}
static void scrib_done(ScribAlloc *a)
{
    while (a->n) free(a->blk[--a->n]);
}

/* A sink that does what include/macextract.h allows: it keeps the comment
 * POINTER begin_entry was given and reads the bytes in end_entry ("stay
 * valid until end_entry returns for this entry"), as the Macintosh shell
 * does for a file. And what each entry was offered and sent as a resource
 * fork. */
typedef struct {
    const uint8_t *cmt[4];
    uint16_t clen[4];
    uint8_t got[4][256];
    uint32_t rsize[4], rlen[4];
    uint8_t r0[4];
    int status[4];
    int count;
} HoldSink;
static int hold_begin(void *ctx, const UncEntryInfo *info)
{
    HoldSink *s = (HoldSink *)ctx;
    if (s->count >= 4) return -1;
    s->cmt[s->count] = info->comment;
    s->clen[s->count] = info->comment_len;
    s->rsize[s->count] = info->rsrc_size;
    s->rlen[s->count] = 0;
    return 0;
}
static int hold_write(void *ctx, UncFork fork, const void *buf, int32_t len)
{
    HoldSink *s = (HoldSink *)ctx;
    if (fork == UNC_FORK_RSRC && len > 0) {
        if (!s->rlen[s->count]) s->r0[s->count] = *(const uint8_t *)buf;
        s->rlen[s->count] += (uint32_t)len;
    }
    return 0;
}
static int hold_end(void *ctx, int status)
{
    HoldSink *s = (HoldSink *)ctx;
    if (s->clen[s->count] > 255) return -1;
    if (s->clen[s->count])
        memcpy(s->got[s->count], s->cmt[s->count], s->clen[s->count]);
    s->status[s->count] = status;
    s->count++;
    return 0;
}
static void hold_make(UncSink *sk, HoldSink *s)
{
    memset(s, 0, sizeof *s);
    memset(sk, 0, sizeof *sk);
    sk->ctx = s;
    sk->begin_entry = hold_begin;
    sk->write = hold_write;
    sk->end_entry = hold_end;
}
static int hold_all_x(const HoldSink *s, int i, uint32_t n)
{
    uint32_t k;
    if (s->clen[i] != n) return 0;
    for (k = 0; k < n; k++) if (s->got[i][k] != 'x') return 0;
    return 1;
}

/* A sidecar's Spotlight comment is still there in end_entry: for a tar's
 * file and folder and for a zip's file, each from a sidecar whose metadata
 * needed a block of its own (417 bytes, over UNC_AD_HD). The block was
 * freed right after begin_entry until 2026-12-24.
 *
 * What this cannot see: a comment read after end_entry has returned, which
 * the header does not promise. */
static void test_sidecar_comment_held(void)
{
    static uint8_t side[600], arc[512 * 10], zip[1400];
    uint32_t sz = spot_sidecar(side, 200), len;
    ZipMem zm[2];
    MemIO m;
    UncIO io;
    UncAlloc al;
    ScribAlloc sa;
    UncSink sk;
    HoldSink hold;

    CHECK(sz > UNC_AD_HD && sz <= 512);
    memset(arc, 0, sizeof arc);
    tar_head(arc, "._f", sz, '0');
    memcpy(arc + 512, side, sz);
    tar_head(arc + 1024, "f", 4, '0');
    memcpy(arc + 1536, "data", 4);
    tar_head(arc + 2048, "._d", sz, '0');
    memcpy(arc + 2560, side, sz);
    tar_head(arc + 3072, "d/", 0, '5');
    test_make_memio(&io, &m, arc, sizeof arc);
    scrib_make(&al, &sa);
    hold_make(&sk, &hold);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(hold.count == 2);
    CHECK(hold_all_x(&hold, 0, 200));
    CHECK(hold_all_x(&hold, 1, 200));
    scrib_done(&sa);

    zm[0].name = "f"; zm[0].data = (const uint8_t *)"data"; zm[0].len = 4;
    zm[1].name = "__MACOSX/._f"; zm[1].data = side; zm[1].len = sz;
    len = zip_stored(zip, zm, 2);
    test_make_memio(&io, &m, zip, len);
    scrib_make(&al, &sa);
    hold_make(&sk, &hold);
    CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(hold.count == 1);
    CHECK(hold_all_x(&hold, 0, 200));
    scrib_done(&sa);
}

/* A copyfile sidecar with Finder info and, with `rsrc`, a resource fork of
 * three bytes after it; without, no entry 2 at all (RFC 1740 lets a writer
 * carry either). */
static uint32_t plain_sidecar(uint8_t *b, int rsrc)
{
    memset(b, 0, 85);
    put32(b, 0x00051607u);
    put32(b + 4, 0x00020000u);
    b[25] = rsrc ? 2 : 1;
    put32(b + 26, 9); put32(b + 30, 50); put32(b + 34, 32);
    if (rsrc) { put32(b + 38, 2); put32(b + 42, 82); put32(b + 46, 3); }
    memcpy(b + 50, "TEXTttxt", 8);
    memcpy(b + 82, "res", 3);
    return rsrc ? 85 : 82;
}

/* A sidecar without a resource fork gives its file none: neither the one
 * the sidecar before it had (tar and zip keep one capture for the walk),
 * nor whatever the allocator left in the capture (a zip's first sidecar).
 * unc_ad_init left `roff` and `rlen` alone until 2026-12-24. */
static void test_sidecar_no_fork(void)
{
    static uint8_t with[85], without[85], arc[512 * 10], zip[800];
    uint32_t wl = plain_sidecar(with, 1), ol = plain_sidecar(without, 0), len;
    ZipMem zm[4];
    MemIO m;
    UncIO io;
    UncAlloc al;
    ScribAlloc sa;
    UncSink sk;
    HoldSink hold;
    int first;

    memset(arc, 0, sizeof arc);
    tar_head(arc, "._a", wl, '0');
    memcpy(arc + 512, with, wl);
    tar_head(arc + 1024, "a", 1, '0');
    arc[1536] = 'A';
    tar_head(arc + 2048, "._b", ol, '0');
    memcpy(arc + 2560, without, ol);
    tar_head(arc + 3072, "b", 1, '0');
    arc[3584] = 'B';
    test_make_memio(&io, &m, arc, sizeof arc);
    scrib_make(&al, &sa);
    hold_make(&sk, &hold);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(hold.count == 2);
    CHECK(hold.rsize[0] == 3 && hold.rlen[0] == 3 && hold.r0[0] == 'r');
    CHECK(hold.rsize[1] == 0 && hold.rlen[1] == 0);
    scrib_done(&sa);

    /* zip: after a sidecar with a fork, and as the first sidecar. */
    for (first = 0; first < 2; first++) {
        int n = 0;
        if (!first) {
            zm[n].name = "a"; zm[n].data = (const uint8_t *)"A"; zm[n++].len = 1;
            zm[n].name = "__MACOSX/._a"; zm[n].data = with; zm[n++].len = wl;
        }
        zm[n].name = "b"; zm[n].data = (const uint8_t *)"B"; zm[n++].len = 1;
        zm[n].name = "__MACOSX/._b"; zm[n].data = without; zm[n++].len = ol;
        len = zip_stored(zip, zm, n);
        test_make_memio(&io, &m, zip, len);
        scrib_make(&al, &sa);
        hold_make(&sk, &hold);
        CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(hold.count == n / 2);
        CHECK(hold.rsize[n / 2 - 1] == 0 && hold.rlen[n / 2 - 1] == 0);
        CHECK(hold.status[n / 2 - 1] == UNC_OK);
        scrib_done(&sa);
    }
}

/* ------------------------------------------------------------------ */
/* tar: names past ustar's 100 + 155 bytes (pax `path`, GNU 'L')       */
/* ------------------------------------------------------------------ */

/* One member at `at`: a ustar header named `hname`, typeflag `type`, and
 * `dlen` bytes of `data` padded to a block. Returns where the next goes. */
static uint32_t tar_put(uint8_t *arc, uint32_t at, const char *hname,
                        int type, const void *data, uint32_t dlen)
{
    tar_head(arc + at, hname, dlen, type);
    if (dlen) memcpy(arc + at + 512, data, dlen);
    return at + 512 + ((dlen + 511u) & ~511u);
}

/* A pax record "%d %s=%s\n" for keyword `kw` and a value of `vl` bytes. */
static uint32_t pax_rec(uint8_t *out, const char *kw, const void *val,
                        uint32_t vl)
{
    uint32_t base = (uint32_t)strlen(kw) + vl + 3, len = 0, d, k;
    char num[16];
    for (d = 1; d < 6 && !len; d++) {      /* the digits count in the length */
        snprintf(num, sizeof num, "%u", (unsigned)(base + d));
        if (strlen(num) == d) len = base + d;
    }
    CHECK(len != 0);
    snprintf(num, sizeof num, "%u", (unsigned)len);
    k = (uint32_t)strlen(num);
    memcpy(out, num, k);
    out[k] = ' ';
    memcpy(out + k + 1, kw, strlen(kw));
    out[k + 1 + strlen(kw)] = '=';
    memcpy(out + k + 2 + strlen(kw), val, vl);
    out[len - 1] = '\n';
    return len;
}

/* `n` bytes of a path: "dir…/" components of 40 'd's, ending "/leaf.txt". */
static uint32_t long_path(char *out, uint32_t n)
{
    uint32_t o = 0;
    while (o + 9 + 41 < n) {
        memset(out + o, 'd', 40);
        out[o + 40] = '/';
        o += 41;
    }
    memset(out + o, 'e', n - 9 - o);
    memcpy(out + n - 9, "/leaf.txt", 9);
    out[n] = 0;
    return n;
}

/* The three ways a member's name reaches the engine past ustar's fields:
 * a pax 'x' `path`, a 'g' one for every member after it, and GNU tar's
 * 'L' member; what each does at the engine's 255 bytes with and without a
 * `long_name` buffer; UTF-8 and `hdrcharset`; and what a hostile length
 * does. Before 2026-12-25 every one of these members came out under its
 * ustar fields' first 100 bytes.
 *
 * What this cannot see: that GNU tar and Python's tarfile write what these
 * synthetic headers do (tests/harness/run_tar.py grades real ones). */
static void test_tar_long_names(void)
{
    static uint8_t arc[512 * 24], rec[8192];
    static uint8_t lbuf[1024];
    char name[600], big[5000];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    uint32_t at, rl, n;

    test_make_alloc(&al);

    /* 'x' path, 130 bytes; the member's own name is a stub. */
    n = long_path(name, 130);
    memset(arc, 0, sizeof arc);
    rl = pax_rec(rec, "path", name, n);
    at = tar_put(arc, 0, "PaxHeader/x", 'x', rec, rl);
    at = tar_put(arc, at, "stub", '0', "hi", 2);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == n && memcmp(cap.info[0].name, name, n) == 0);
    CHECK(cap.info[0].name_truncated == 0 && cap.info[0].name_utf8 == 1);
    CHECK(cap.dlen[0] == 2 && memcmp(cap.data[0], "hi", 2) == 0);

    /* The override is for ONE member: the next has its own name. A
     * folder's trailing '/' and a "./" prefix go as a ustar name's do. */
    memset(arc, 0, sizeof arc);
    rl = pax_rec(rec, "path", "./top/dir/", 10);
    at = tar_put(arc, 0, "PaxHeader/x", 'x', rec, rl);
    at = tar_put(arc, at, "stub", '5', NULL, 0);
    at = tar_put(arc, at, "second", '0', "2", 1);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2 && cap.info[0].is_dir == 1);
    CHECK(cap.info[0].name_len == 7 &&
          memcmp(cap.info[0].name, "top/dir", 7) == 0);
    CHECK(cap.info[1].name_len == 6 &&
          memcmp(cap.info[1].name, "second", 6) == 0);

    /* A UTF-8 path passes as bytes, marked as UTF-8; `hdrcharset=BINARY`
     * says the bytes are the host's own, and it is not marked. */
    memset(arc, 0, sizeof arc);
    rl = pax_rec(rec, "path", "caf\xC3\xA9.txt", 9);
    at = tar_put(arc, 0, "PaxHeader/x", 'x', rec, rl);
    at = tar_put(arc, at, "caf?.txt", '0', "u", 1);
    rl = pax_rec(rec, "hdrcharset", "BINARY", 6);
    rl += pax_rec(rec + rl, "path", "caf\xE9.txt", 8);
    at = tar_put(arc, at, "PaxHeader/x", 'x', rec, rl);
    at = tar_put(arc, at, "caf?.txt", '0', "b", 1);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2);
    CHECK(cap.info[0].name_len == 9 &&
          memcmp(cap.info[0].name, "caf\xC3\xA9.txt", 9) == 0 &&
          cap.info[0].name_utf8 == 1);
    CHECK(cap.info[1].name_len == 8 &&
          memcmp(cap.info[1].name, "caf\xE9.txt", 8) == 0 &&
          cap.info[1].name_utf8 == 0);

    /* A 'g' path names every member after it, and an 'x' one wins. */
    memset(arc, 0, sizeof arc);
    rl = pax_rec(rec, "path", "global.txt", 10);
    at = tar_put(arc, 0, "PaxHeader/g", 'g', rec, rl);
    at = tar_put(arc, at, "a", '0', "A", 1);
    rl = pax_rec(rec, "path", "local.txt", 9);
    at = tar_put(arc, at, "PaxHeader/x", 'x', rec, rl);
    at = tar_put(arc, at, "b", '0', "B", 1);
    at = tar_put(arc, at, "c", '0', "C", 1);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 3);
    CHECK(cap.info[0].name_len == 10 &&
          memcmp(cap.info[0].name, "global.txt", 10) == 0);
    CHECK(cap.info[1].name_len == 9 &&
          memcmp(cap.info[1].name, "local.txt", 9) == 0);
    CHECK(cap.info[2].name_len == 10 &&
          memcmp(cap.info[2].name, "global.txt", 10) == 0);

    /* GNU 'L': the next member's name, NUL-terminated, in the size. */
    n = long_path(name, 200);
    memset(arc, 0, sizeof arc);
    at = tar_put(arc, 0, "././@LongLink", 'L', name, n + 1);
    at = tar_put(arc, at, "dddddddddd", '0', "gnu", 3);
    at = tar_put(arc, at, "next", '0', "n", 1);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == n && memcmp(cap.info[0].name, name, n) == 0);
    CHECK(cap.info[0].name_utf8 == 0 && cap.info[0].name_truncated == 0);
    CHECK(cap.dlen[0] == 3 && memcmp(cap.data[0], "gnu", 3) == 0);
    CHECK(cap.info[1].name_len == 4 &&
          memcmp(cap.info[1].name, "next", 4) == 0);

    /* Past the engine's 255 bytes: cut and said so, with the length
     * where it is known; with a `long_name` buffer, whole in it. */
    n = long_path(name, 300);
    memset(arc, 0, sizeof arc);
    at = tar_put(arc, 0, "././@LongLink", 'L', name, n + 1);
    at = tar_put(arc, at, "cut", '0', "x", 1);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.info[0].name_len == UNC_NAME_MAX);
    CHECK(cap.info[0].name_truncated == 1 && cap.info[0].name_full_len == 300);
    CHECK(memcmp(cap.info[0].name, name, UNC_NAME_MAX) == 0);
    memset(&opt, 0, sizeof opt);
    opt.long_name = lbuf;
    opt.long_name_cap = sizeof lbuf;
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.info[0].name_truncated == 2);
    CHECK(memcmp(lbuf, name, 301) == 0);       /* with its NUL */

    /* The same through a pax record; a name longer than the host's buffer
     * less one is cut AND said to be, with its length: name_truncated
     * stays 1. With no buffer (the Macintosh shell) it is cut at 255 the
     * same way; with room, it is whole. */
    memset(big, 'p', sizeof big);
    memset(arc, 0, sizeof arc);
    rl = pax_rec(rec, "path", big, sizeof big);
    at = tar_put(arc, 0, "PaxHeader/x", 'x', rec, rl);
    at = tar_put(arc, at, "cut", '0', "x", 1);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.info[0].name_truncated == 1 &&
          cap.info[0].name_full_len == sizeof big &&
          cap.info[0].name_len == UNC_NAME_MAX);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.info[0].name_truncated == 1 &&
          cap.info[0].name_full_len == sizeof big &&
          cap.info[0].name_len == UNC_NAME_MAX);
    opt.long_name_cap = 6000;                   /* more than the name */
    {
        static uint8_t lb2[6000];
        opt.long_name = lb2;
        test_make_memio(&io, &m, arc, sizeof arc);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, &opt)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.info[0].name_truncated == 2 &&
              memcmp(lb2, big, sizeof big) == 0 && lb2[sizeof big] == 0);
    }

    /* Hostile: a record of length 0, one past the header, a keyword with
     * no '=', and a 'L' of 4 GB and of 8 GB (past what a 32-bit offset
     * reaches) end a walk or are skipped; the member keeps the name its
     * own header gave it, and nothing loops or reads past the data. */
    {
        static const char *bad[] = {
            "0 path=evil\n", "99999 path=evil\n", "7 path\n\n",
            "3 path=evil\n", "12 pat\0=evil\n"
        };
        int k;
        for (k = 0; k < 5; k++) {
            memset(arc, 0, sizeof arc);
            at = tar_put(arc, 0, "PaxHeader/x", 'x', bad[k],
                         k == 4 ? 13 : (uint32_t)strlen(bad[k]));
            at = tar_put(arc, at, "real", '0', "r", 1);
            test_make_memio(&io, &m, arc, sizeof arc);
            cap_make(&sk, &cap);
            CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL)
                  == UNC_OK);
            CHECK(cap.count == 1 && cap.info[0].name_len == 4 &&
                  memcmp(cap.info[0].name, "real", 4) == 0);
        }
    }
    for (n = 0; n < 2; n++) {
        memset(arc, 0, sizeof arc);
        tar_head(arc, "././@LongLink", 0, 'L');
        if (n) snprintf((char *)arc + 124, 12, "%011llo",
                        (unsigned long long)077777777777ull);
        else   snprintf((char *)arc + 124, 12, "%011o", 037777777777u);
        tar_sum(arc);
        memcpy(arc + 512, "xyz", 3);
        test_make_memio(&io, &m, arc, sizeof arc);
        cap_make(&sk, &cap);
        (void)unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL);
        CHECK(cap.count == 0);
    }
    /* 'L' with only its NUL, and one cut off by the end of the file. */
    memset(arc, 0, sizeof arc);
    at = tar_put(arc, 0, "././@LongLink", 'L', "", 1);
    at = tar_put(arc, at, "own", '0', "o", 1);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.info[0].name_len == 3 &&
          memcmp(cap.info[0].name, "own", 3) == 0);
    memset(arc, 0, sizeof arc);
    tar_put(arc, 0, "././@LongLink", 'L', name, 300);
    test_make_memio(&io, &m, arc, 512 + 100);
    cap_make(&sk, &cap);
    (void)unc_extract_as(UNC_FORMAT_TAR, &io, &sk, &al, NULL, NULL);
    CHECK(cap.count == 0);
}

/* A zip's end-of-central-directory comment, which the engine read past
 * and dropped until 2026-08-26. It leaves by the same sink callback
 * Compact Pro's does, and it is the reason that callback's length is no
 * longer bounded by 255: zip states it in two bytes, and the one corpus
 * archive that has one has 495 (FORMATS.md, *The archive comment*). */
static void test_zip_comment(void)
{
    uint8_t arc[256 + 512];
    uint8_t cmt[400];
    uint32_t i, cd, eocd, len;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_alloc(&al);

    /* Longer than a Compact Pro comment can be, with an 8-bit MacRoman
     * byte in it that no ASCII reading gets right, and a CR: neither is
     * rewritten on the way out. */
    for (i = 0; i < sizeof cmt; i++) cmt[i] = (uint8_t)('a' + i % 26);
    cmt[3] = 0xA5;
    cmt[7] = '\r';

    len = zip_synth(arc, cmt, sizeof cmt, &cd, &eocd);
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_ZIP);
    cap_make(&sk, &cap);
    /* cap_comment refuses a comment that arrives after an entry, so
     * reaching UNC_OK is the ordering check as well. */
    CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.comments == 1);
    CHECK(cap.comment_len == sizeof cmt);
    CHECK(memcmp(cap.comment, cmt, sizeof cmt) == 0);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);

    /* A length that runs off the end of the file describes bytes that
     * are not there: no comment, and no failure either — the entries
     * are all still readable. (This grades the OUTCOME. The length
     * check in fmt_exo.c bounds the allocation rather than the result,
     * so removing it leaves this passing.) */
    put16le(arc + eocd + 20, 0xFFFFu);
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.comments == 0);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);

    /* No comment at all: the sink must not be told about one. */
    len = zip_synth(arc, NULL, 0, &cd, &eocd);
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.comments == 0);

    /* And a host with no comment callback is not a broken host: the
     * archive extracts exactly as it did before 2026-08-26. */
    len = zip_synth(arc, cmt, sizeof cmt, &cd, &eocd);
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    sk.comment = NULL;
    CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.comments == 0);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == strlen(ZIP_SYNTH_PAYLOAD));
}

/* A zip BEHIND something else — a self-extracting archive, whose first
 * bytes are executable code. Nothing in the corpus is one and nothing
 * here can be: the five specimens ZipIt wrote are not committable
 * (fixtures/SOURCES.md), and `tests/harness/run_zipit.py` grades those. What is
 * pinned here is the probe's reasoning, which no whole archive isolates:
 * the claim rests on the end-of-central-directory record alone, and each
 * of the five things that record has to agree with is bent in turn.
 *
 * The stub is a PEF container's first bytes — "Joy!peff" — because that
 * is what all five of those specimens begin with, measured 2026-10-05.
 * Its content is irrelevant to the engine, which never looks at it; what
 * matters is that the archive's offsets count from the start of the FILE
 * and not from the start of the zip, which is what Info-ZIP's `zip -A`
 * and ZipIt both write (FORMATS.md, *What the zip pair claims, and what
 * it costs*). */
#define ZIP_STUB_LEN 200u

static uint32_t zip_synth_behind_stub(uint8_t *out, uint32_t *cdp,
                                      uint32_t *eop)
{
    uint32_t cd, eocd, len;

    memset(out, 0, ZIP_STUB_LEN);
    memcpy(out, "Joy!peffpwpc", 12);
    len = zip_synth(out + ZIP_STUB_LEN, NULL, 0, &cd, &eocd);
    cd += ZIP_STUB_LEN;
    eocd += ZIP_STUB_LEN;
    /* The two offsets a stub displaces: "relative offset of local
     * header" (APPNOTE.TXT 4.4.16) and "offset of start of central
     * directory" (4.4.24). Both are from the start of the file. */
    put32le(out + cd + 42, 0 + ZIP_STUB_LEN);
    put32le(out + eocd + 16, cd);
    if (cdp) *cdp = cd;
    if (eop) *eop = eocd;
    return ZIP_STUB_LEN + len;
}

static void test_zip_behind_a_stub(void)
{
    static const char *payload = ZIP_SYNTH_PAYLOAD;
    uint8_t arc[256 + ZIP_STUB_LEN];
    uint32_t n = (uint32_t)strlen(payload);
    uint32_t cd, eocd, len;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_alloc(&al);
    len = zip_synth_behind_stub(arc, &cd, &eocd);

    /* Recognised with nothing forced, and extracted from the directory
     * the record points at. This is the whole of the 2026-10-05 change:
     * before it, the sniff of this buffer was UNC_FORMAT_UNKNOWN. */
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_ZIP);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == n && memcmp(cap.data[0], payload, n) == 0);

    /* --- the five tests, one bend each ----------------------------- *
     * Each must take the claim away. A corroboration nothing can fail
     * is not one (CLAUDE.md), and four bytes of `PK\5\6` on their own
     * claimed five files of 8,364 that are not archives at all. */

    /* 1. the central file header is not where the record says. This is
     *    a stub glued in front of an archive whose offsets were never
     *    adjusted — the file cannot be read as a zip, and must not be
     *    claimed as one. */
    put32le(arc + eocd + 16, cd - ZIP_STUB_LEN);
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    put32le(arc + eocd + 16, cd);

    /* 2. no entries: nothing to extract, and the count every walk is
     *    bounded by. */
    put16le(arc + eocd + 10, 0);
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    put16le(arc + eocd + 10, 1);

    /* 3. more entries on this disk than in the whole directory. */
    put16le(arc + eocd + 8, 2);
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    put16le(arc + eocd + 8, 1);

    /* 4. a directory too small to hold the entries it declares: a
     *    central file header is 46 bytes before its name (4.3.12). */
    put32le(arc + eocd + 12, 45);
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);

    /* 5. ...and one that does not fit in front of the record pointing
     *    at it. 0xFFFFFFFF is Zip64's escape (4.4.23), so this is also
     *    the test that the arithmetic cannot wrap. */
    put32le(arc + eocd + 12, 0xFFFFFFFFu);
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    put32le(arc + eocd + 12, eocd - cd);

    /* Restored, it is claimed again — so the five checks above were
     * measuring the bend and not something they broke on the way. */
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_ZIP);

    /* --- a signature by chance, which is what the five files had ---- *
     * `PK\5\6` in a buffer that is not an archive, with the fields that
     * follow it being whatever was there. It must be claimed as neither
     * zip NOR zip segment: the segment half took exactly this on the
     * strength of a nonzero disk number until 2026-10-05 (BLOCKERS.md,
     * *Withdrawn claims*). Four shapes, because a chance record's disk
     * number is as likely to be nonzero as zero. */
    {
        static const uint16_t disk[4] = { 0, 1, 626, 0xFFFFu };
        unsigned k;
        for (k = 0; k < 4; k++) {
            uint8_t junk[600];
            uint32_t at = 400;
            unsigned j;
            for (j = 0; j < sizeof junk; j++)
                junk[j] = (uint8_t)(j * 37u + 11u);     /* not an archive */
            memcpy(junk + at, "PK\x05\x06", 4);
            put16le(junk + at + 4, disk[k]);
            test_make_memio(&io, &m, junk, sizeof junk);
            CHECK(unc_sniff(&io) != UNC_FORMAT_ZIP);
            CHECK(unc_sniff(&io) != UNC_FORMAT_ZIPSEG);
        }
    }
}

/* A Shrink entry that is nothing but partial clears ticks once per
 * clear — the zip peek's decode too, which until 2026-10-09 had no
 * progress state at all — and a Cancel inside the peek ends the archive
 * before the entry is begun. Each clear walks the table twice for 18
 * bits of input, so a crafted 100 KB stream is ~3 hours of a Mac Plus;
 * before this its only ticks were the reader's, ~17 minutes apart
 * (FORMATS.md, *Shrink*). 373 bytes here, which the reader alone never
 * ticks for: the counts below are 0 without the per-clear tick. */
#define SHR_TICK_OUT 131u
static long shr_ticks, shr_cancel_at;
static uint32_t shr_overrun;    /* the most `done` ever exceeded `total` */
static int shr_tick(void *ctx, uint32_t done, uint32_t total)
{
    (void)ctx;
    if (done > total && done - total > shr_overrun)
        shr_overrun = done - total;
    return ++shr_ticks != shr_cancel_at;
}

static uint32_t zip_shrink_clears(uint8_t *out, int zipit)
{
    static const char *name = "c";
    uint8_t *d = out + 31;                  /* past the local header */
    uint32_t acc = 0, bits = 0, n = 0, crc, cd, eocd, ex = zipit ? 18 : 0;
    uint8_t plain[SHR_TICK_OUT];
    int i;

    for (i = 0; i < 331; i++) {
        /* 'A', then 100 escapes of code 2 (partial clear), then 130
         * more 'A's: 131 bytes, because the peek skips an entry
         * shorter than a MacBinary header. Codes are 9 bits, LSB
         * first. */
        uint32_t code = i == 0 || i > 200 ? 65u : (i & 1) ? 256u : 2u;
        acc |= code << bits;
        bits += 9;
        while (bits >= 8) { d[n++] = (uint8_t)acc; acc >>= 8; bits -= 8; }
    }
    if (bits) d[n++] = (uint8_t)acc;
    memset(plain, 'A', sizeof plain);
    crc = unc_crc32(0xFFFFFFFFu, plain, SHR_TICK_OUT) ^ 0xFFFFFFFFu;

    memset(out, 0, 31);
    memcpy(out, "PK\x03\x04", 4);
    out[4] = 10;
    out[8] = 1;                             /* method 1, Shrink */
    put32le(out + 14, crc);
    put32le(out + 18, n);
    put32le(out + 22, SHR_TICK_OUT);
    out[26] = 1;
    out[30] = (uint8_t)name[0];

    cd = 31 + n;
    memset(out + cd, 0, 47 + ex + 22);
    memcpy(out + cd, "PK\x01\x02", 4);
    out[cd + 10] = 1;
    put32le(out + cd + 16, crc);
    put32le(out + cd + 20, n);
    put32le(out + cd + 24, SHR_TICK_OUT);
    out[cd + 28] = 1;
    out[cd + 30] = (uint8_t)ex;
    out[cd + 46] = (uint8_t)name[0];
    if (zipit) {
        /* APPNOTE.TXT 4.6.4: 'ZPIT', FnLen, FileName, fdType,
         * fdCreator. The entry is not MacBinary, so the peek decodes
         * it and says no — which is the decode being measured. */
        uint8_t *x = out + cd + 47;
        put16le(x, 0x2605);
        put16le(x + 2, 14);
        memcpy(x + 4, "ZPIT\x01" "cTEXTttxt", 14);
    }
    eocd = cd + 47 + ex;
    memcpy(out + eocd, "PK\x05\x06", 4);
    out[eocd + 8] = 1; out[eocd + 10] = 1;
    put32le(out + eocd + 12, eocd - cd);
    put32le(out + eocd + 16, cd);
    return eocd + 22;
}

static void test_zip_shrink_ticks(void)
{
    uint8_t arc[512], plain[SHR_TICK_OUT];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncProgress pg;
    uint32_t len;
    int zipit;

    test_make_alloc(&al);
    memset(plain, 'A', sizeof plain);
    memset(&pg, 0, sizeof pg);
    pg.tick = shr_tick;
    for (zipit = 0; zipit < 2; zipit++) {
        len = zip_shrink_clears(arc, zipit);
        test_make_memio(&io, &m, arc, len);
        cap_make(&sk, &cap);
        shr_ticks = 0;
        shr_cancel_at = -1;
        shr_overrun = 0;
        CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, &pg, NULL)
              == UNC_OK);
        /* The peek reads the entry once and the decode again; only one
         * of them may count toward the bar, or a ZipIt archive reads
         * 100 % halfway through (152 % here until 2026-10-09). */
        CHECK(shr_overrun == 0);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        CHECK(cap.dlen[0] == SHR_TICK_OUT &&
              memcmp(cap.data[0], plain, SHR_TICK_OUT) == 0);
        CHECK(shr_ticks >= (zipit ? 200 : 100));
    }
    /* Cancelled at the first tick, which is the peek's. */
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    shr_ticks = 0;
    shr_cancel_at = 1;
    CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, &pg, NULL)
          == UNC_ERR_ABORTED);
    CHECK(cap.count == 0 && shr_ticks == 1);
}

/* Zip's Reduce (src/unc_reduce.c), on hand-built streams: every follower
 * set empty (256 six-bit zeros, 192 bytes), so each byte after them is
 * an 8-bit literal of stage 1, and stage 2 is what is tested. The wild
 * fixtures pin the zero window and the literal 144; a copy longer than
 * its distance and an index past a set's count are in no CRC-good entry,
 * so only these can fail on them (FORMATS.md, *Reduce*). */
static int red_out_len;
static uint8_t red_out[64];
static int red_put(void *ctx, const uint8_t *p, uint32_t n)
{
    (void)ctx;
    if (red_out_len + (int)n > (int)sizeof red_out) return UNC_ERR_CORRUPT;
    memcpy(red_out + red_out_len, p, n);
    red_out_len += (int)n;
    return UNC_OK;
}

static int red_run(const uint8_t *tail, uint32_t ntail, uint32_t usize)
{
    static uint8_t s[192 + 16], obuf[4096];
    UncBufIn in;
    UncAlloc al;
    uint32_t crc = UNC_CRC32_INIT;

    memset(s, 0, 192);
    memcpy(s + 192, tail, ntail);
    test_make_alloc(&al);
    unc_bufin_init_mem(&in, s, 192 + ntail);
    red_out_len = 0;
    return unc_reduce_decode(&al, &in, 1, usize, &crc, obuf, sizeof obuf,
                             red_put, NULL);
}

/* LSB-first bit writer for the follower-set streams below. */
static uint32_t red_bw_put(uint8_t *buf, uint32_t at, uint32_t v, int n)
{
    int k;
    for (k = 0; k < n; k++, at++)
        if ((v >> k) & 1u) buf[at >> 3] |= (uint8_t)(1u << (at & 7u));
    return at;
}

/* Set 0 (the one the first byte is coded against) holds 'x', 'y', 'z':
 * N = 3, so B(N) = 2 and an index of 3 can be SENT and names nothing. */
static int red_run_index(uint32_t index, uint8_t *got)
{
    static uint8_t s[256], obuf[4096];
    UncBufIn in;
    UncAlloc al;
    uint32_t at = 255u * 6u, crc = UNC_CRC32_INIT;   /* 255 empty sets */
    int r;

    memset(s, 0, sizeof s);
    at = red_bw_put(s, at, 3, 6);
    at = red_bw_put(s, at, 'x', 8);
    at = red_bw_put(s, at, 'y', 8);
    at = red_bw_put(s, at, 'z', 8);
    at = red_bw_put(s, at, 0, 1);                    /* "from the set" */
    at = red_bw_put(s, at, index, 2);
    test_make_alloc(&al);
    unc_bufin_init_mem(&in, s, (at + 7u) / 8u);
    red_out_len = 0;
    r = unc_reduce_decode(&al, &in, 1, 1, &crc, obuf, sizeof obuf,
                          red_put, NULL);
    *got = red_out_len ? red_out[0] : 0;
    return r;
}

static void test_zip_reduce_rules(void)
{
    /* Factor 1: V = 0x05 is length 5 + 3, and D = 7 a distance of 8,
     * which reaches 7 bytes before the start: zeros. */
    static const uint8_t back[] = { 'A', 144, 0x05, 7 };
    static const uint8_t lit[] = { 144, 0, 'B' };
    /* The same copy at distance 1: longer than its distance, so it
     * repeats the one byte before it (APPNOTE.TXT 5.2.5). */
    static const uint8_t over[] = { 'A', 144, 0x05, 0 };
    static const uint8_t run[] = { 'A', 'A', 'A', 'A', 'A', 'A', 'A', 'A', 'A' };
    static const uint8_t want[] = { 'A', 0, 0, 0, 0, 0, 0, 0, 'A' };

    CHECK(red_run(back, sizeof back, 9) == UNC_OK);
    CHECK(red_out_len == 9 && memcmp(red_out, want, 9) == 0);
    CHECK(red_run(lit, sizeof lit, 2) == UNC_OK);
    CHECK(red_out_len == 2 && red_out[0] == 144 && red_out[1] == 'B');
    CHECK(red_run(over, sizeof over, 9) == UNC_OK);
    CHECK(red_out_len == 9 && memcmp(red_out, run, 9) == 0);
    /* A stream that ends before `usize` is truncated, not padded. */
    CHECK(red_run(lit, sizeof lit, 3) == UNC_ERR_TRUNCATED);
    /* Index 2 is the set's third byte; index 3 is past its count, which
     * `ozur` turns into a 0 and this refuses. */
    {
        uint8_t got = 0;
        CHECK(red_run_index(2, &got) == UNC_OK && got == 'z');
        CHECK(red_run_index(3, &got) == UNC_ERR_CORRUPT);
    }
}

/* LZH/LHA, in scope since 2026-08-23. The corpus and lhasa's collection
 * cover the decoders (tests/harness/run_lzh.py, fixtures/manifests); what a
 * whole archive cannot isolate is covered here: every method byte the
 * probe must accept and reject, the three header levels a hand-built
 * archive can carry, the per-entry CRC failure, and MacLHA's MacBinary
 * payload with a resource fork in it.
 *
 * Source: reference/XADMaster/XADLZHParser.m +recognizeFileWithHandle:,
 * which matches bytes[2..6] as "-lh?-" with ? in 0-7 or 'd', and "-lz?-"
 * with ? in 0, 4 or 5 — plus "-lzs-", which that recogniser omits and
 * its own parser can decode (fmt_lzh.c). Bytes 0 and 1 are the header
 * size and its checksum and are not part of the recognition. */
static void test_lzh_probe(void)
{
    uint8_t h[32];
    UncIO io;
    MemIO m;
    int i;
    static const char *ok_lh = "01234567d";
    static const char *ok_lz = "045s";
    static const char *no_lh = "89abcex-";
    static const char *no_lz = "1236789";

    for (i = 0; i < (int)sizeof h; i++) h[i] = 0;
    h[0] = 0x20;                       /* header size, not checked */
    h[1] = 0x00;                       /* header checksum, not checked */
    h[2] = '-'; h[6] = '-';

    h[3] = 'l'; h[4] = 'h';
    for (i = 0; ok_lh[i]; i++) {
        h[5] = (uint8_t)ok_lh[i];
        test_make_memio(&io, &m, h, sizeof h);
        CHECK(unc_sniff(&io) == UNC_FORMAT_LZH);
    }
    for (i = 0; no_lh[i]; i++) {
        h[5] = (uint8_t)no_lh[i];
        test_make_memio(&io, &m, h, sizeof h);
        CHECK(unc_sniff(&io) != UNC_FORMAT_LZH);
    }

    h[4] = 'z';                        /* LArc */
    for (i = 0; ok_lz[i]; i++) {
        h[5] = (uint8_t)ok_lz[i];
        test_make_memio(&io, &m, h, sizeof h);
        CHECK(unc_sniff(&io) == UNC_FORMAT_LZH);
    }
    for (i = 0; no_lz[i]; i++) {
        h[5] = (uint8_t)no_lz[i];
        test_make_memio(&io, &m, h, sizeof h);
        CHECK(unc_sniff(&io) != UNC_FORMAT_LZH);
    }

    /* Both dashes are required, and so is the length. */
    h[4] = 'h'; h[5] = '5';
    test_make_memio(&io, &m, h, sizeof h);
    CHECK(unc_sniff(&io) == UNC_FORMAT_LZH);
    h[2] = '+';
    test_make_memio(&io, &m, h, sizeof h);
    CHECK(unc_sniff(&io) != UNC_FORMAT_LZH);
    h[2] = '-';
    h[6] = '+';
    test_make_memio(&io, &m, h, sizeof h);
    CHECK(unc_sniff(&io) != UNC_FORMAT_LZH);
    h[6] = '-';
    test_make_memio(&io, &m, h, 6);            /* one byte short of a decision */
    CHECK(unc_sniff(&io) != UNC_FORMAT_LZH);
}

/* Build a level 0 or level 1 "-lh0-" (stored) entry into `out`, and
 * return its length. Level 1 adds the OS byte and an empty extended
 * header chain; both are what LHa itself writes. */
static uint32_t lzh_make_entry(uint8_t *out, int level, const char *name,
                               int os, const uint8_t *body, uint32_t blen)
{
    uint32_t nl = (uint32_t)strlen(name), i, at;
    uint32_t base = 22 + nl + 2 + (level == 1 ? 3u : 0u);
    uint16_t crc = unc_crc16_arc(0, body, (int32_t)blen);
    uint32_t sum = 0;

    for (i = 0; i < base; i++) out[i] = 0;
    out[0] = (uint8_t)(base - 2);
    out[2] = '-'; out[3] = 'l'; out[4] = 'h'; out[5] = '0'; out[6] = '-';
    out[7]  = (uint8_t)blen; out[8]  = (uint8_t)(blen >> 8);
    out[9]  = (uint8_t)(blen >> 16); out[10] = (uint8_t)(blen >> 24);
    out[11] = out[7]; out[12] = out[8]; out[13] = out[9]; out[14] = out[10];
    out[20] = (uint8_t)level;
    out[21] = (uint8_t)nl;
    for (i = 0; i < nl; i++) out[22 + i] = (uint8_t)name[i];
    out[22 + nl] = (uint8_t)crc;
    out[23 + nl] = (uint8_t)(crc >> 8);
    if (level == 1) out[24 + nl] = (uint8_t)os;   /* then a zero ext size */
    /* The checksum byte: every header byte from 2 on. Nothing in this
     * reader looks at it, which is exactly why the test sets it — a
     * future version that starts checking must not fail here. */
    for (i = 2; i < base; i++) sum += out[i];
    out[1] = (uint8_t)sum;
    at = base;
    for (i = 0; i < blen; i++) out[at + i] = body[i];
    return at + blen;
}

/* A MacLHA entry (OS 'm', level 1, stored) whose MacBinary header says
 * a 0xFFFFFFF0-byte data fork in a stream of 0xFFFFFFF8 bytes. That
 * cannot fit, but the data fork padded to 128 wrapped to 0 and the sum
 * then did: the entry listed as a 4,294,967,280-byte TEXT/ttxt data
 * fork. Written by build/lha (`azq11`) over the 128-byte header, then
 * the OS byte and the size patched and the header sum redone. */
static const uint8_t lzh_mbwrap[] = {
    0x1A, 0xEE, 0x2D, 0x6C, 0x68, 0x30, 0x2D, 0x93, 0x00, 0x00, 0x00, 0xF8,
    0xFF, 0xFF, 0xFF, 0xD2, 0x3C, 0x63, 0x5D, 0x20, 0x01, 0x01, 0x66, 0x50,
    0xF0, 0x6D, 0x05, 0x00, 0x50, 0xA4, 0x81, 0x07, 0x00, 0x51, 0xE8, 0x03,
    0xE8, 0x03, 0x07, 0x00, 0x54, 0x7D, 0x8F, 0xE9, 0x6A, 0x00, 0x00, 0x00,
    0x01, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x54, 0x45, 0x58, 0x54, 0x74, 0x74, 0x78, 0x74,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
    0xFF, 0xF0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x81, 0x81, 0x47, 0x52, 0x00, 0x00, 0x00
};

static void test_lzh_macbinary_wrap(void)
{
    uint8_t arc[sizeof lzh_mbwrap];
    uint32_t i, sum;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;

    memset(&opt, 0, sizeof opt);
    opt.list_only = 1;
    test_make_alloc(&al);

    memcpy(arc, lzh_mbwrap, sizeof arc);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_LZH, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.info[0].data_size == 0xFFFFFFF8u);

    /* The control: a stream of 128 bytes and a header that fits it (no
     * data fork) is taken as MacBinary, so the test can tell. */
    put32le(arc + 11, 128);
    put32(arc + 47 + 83, 0);
    for (i = 2, sum = 0; i < 2u + arc[0]; i++) sum += arc[i];
    arc[1] = (uint8_t)sum;
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_LZH, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.info[0].data_size == 0);
}

static void test_lzh_extract(void)
{
    static const uint8_t body[] = "hello, LHarc";
    uint8_t arc[1024];
    uint32_t n;
    UncIO io;
    MemIO m;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    /* Level 0, one stored entry. */
    n = lzh_make_entry(arc, 0, "hello.txt", 0, body, sizeof body - 1);
    arc[n++] = 0;                                  /* end-of-archive */
    test_make_memio(&io, &m, arc, n);
    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1);
    CHECK(cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == sizeof body - 1);
    CHECK(memcmp(cap.data[0], body, sizeof body - 1) == 0);
    CHECK(strcmp((char *)cap.info[0].name, "hello.txt") == 0);

    /* A `|` in a name is a link only under -lhd- with a Unix mode of
     * type 0120000 (lhasa's sanity check in lha_file_header_read); any
     * other entry is a file with a bar in its name, which lhasa and
     * unar extract. It was taken for a link wherever it stood. */
    n = lzh_make_entry(arc, 0, "a|b.txt", 0, body, sizeof body - 1);
    arc[n++] = 0;
    test_make_memio(&io, &m, arc, n);
    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1);
    CHECK(cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == sizeof body - 1);
    CHECK(strcmp((char *)cap.info[0].name, "a|b.txt") == 0);
    {
        /* -lhd-, level 0 with the Unix extension: 'U', minor version,
         * mtime, mode, uid, gid. The mode decides. */
        static const uint32_t modes[2] = { 0120777u, 0100644u };
        uint32_t k, i, base;
        for (k = 0; k < 2; k++) {
            memset(arc, 0, 64);
            base = 22 + 3 + 2 + 12;
            arc[0] = (uint8_t)(base - 2);
            memcpy(arc + 2, "-lhd-", 5);
            arc[20] = 0;                              /* level 0 */
            arc[21] = 3;
            memcpy(arc + 22, "l|t", 3);
            arc[27] = 'U';
            arc[33] = (uint8_t)modes[k];
            arc[34] = (uint8_t)(modes[k] >> 8);
            for (i = 2, n = 0; i < base; i++) n += arc[i];
            arc[1] = (uint8_t)n;
            n = base;
            arc[n++] = 0;
            test_make_memio(&io, &m, arc, n);
            cap_make(&sk, &cap);
            CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
            CHECK(cap.count == 1);
            CHECK(k == 0 ? strcmp((char *)cap.info[0].name, "l") == 0
                         : strcmp((char *)cap.info[0].name, "l|t") == 0);
            CHECK(k == 0 ? cap.status[0] == UNC_ERR_UNSUPPORTED
                         : cap.status[0] == UNC_OK);
        }
    }

    /* A wrong CRC is a per-entry error and not a dead archive. */
    n = lzh_make_entry(arc, 0, "hello.txt", 0, body, sizeof body - 1);
    arc[22 + 9] ^= 0xFF;
    arc[n++] = 0;
    test_make_memio(&io, &m, arc, n);
    cap_make(&sk, &cap);
    CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1);
    CHECK(cap.status[0] == UNC_ERR_CRC);

    /* Level 1: the same entry, with an OS byte and an empty extended
     * header chain the walk has to step over to find the data. */
    n = lzh_make_entry(arc, 1, "hello.txt", 'U', body, sizeof body - 1);
    arc[n++] = 0;
    test_make_memio(&io, &m, arc, n);
    cap_make(&sk, &cap);
    CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1);
    CHECK(cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == sizeof body - 1);
    CHECK(memcmp(cap.data[0], body, sizeof body - 1) == 0);

    /* MacLHA: OS byte 'm' and a MacBinary stream as the payload, so the
     * entry's forks, name, type and creator come from the Mac header
     * and not from the LZH one. The resource fork is the half no
     * `.lzh` fixture in the corpus carries. */
    {
        static const uint8_t dfork[] = "data fork bytes";
        static const uint8_t rfork[] = "RSRC";
        uint8_t mb[128 + 128 + 128];
        uint32_t dlen = sizeof dfork - 1, rlen = sizeof rfork - 1, i;
        uint16_t hcrc;

        for (i = 0; i < sizeof mb; i++) mb[i] = 0;
        mb[1] = 6;
        memcpy(mb + 2, "Mac It", 6);
        memcpy(mb + 65, "TEXTttxt", 8);
        mb[83 + 3] = (uint8_t)dlen;
        mb[87 + 3] = (uint8_t)rlen;
        unc_put_u32be(mb + 91, 0x11223344u);       /* creation date */
        unc_put_u32be(mb + 95, 0x55667788u);       /* modification   */
        hcrc = unc_crc16_xmodem(0, mb, 124);
        mb[124] = (uint8_t)(hcrc >> 8);
        mb[125] = (uint8_t)hcrc;
        memcpy(mb + 128, dfork, dlen);
        memcpy(mb + 256, rfork, rlen);

        n = lzh_make_entry(arc, 1, "macfile", 'm', mb, sizeof mb);
        arc[n++] = 0;
        test_make_memio(&io, &m, arc, n);
        cap_make(&sk, &cap);
        CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
        CHECK(cap.count == 1);
        CHECK(cap.status[0] == UNC_OK);
        CHECK(cap.info[0].type == 0x54455854u);    /* 'TEXT' */
        CHECK(cap.info[0].creator == 0x74747874u); /* 'ttxt' */
        CHECK(cap.info[0].create_date == 0x11223344u);
        CHECK(cap.info[0].mod_date == 0x55667788u);
        CHECK(cap.dlen[0] == dlen);
        CHECK(cap.rlen[0] == rlen);
        CHECK(memcmp(cap.data[0], dfork, dlen) == 0);
        CHECK(memcmp(cap.rsrc[0], rfork, rlen) == 0);
        /* The name stays the LZH one: MacLHA writes the same name into
         * both headers, and the oracle reports the archive's. */
        CHECK(strcmp((char *)cap.info[0].name, "macfile") == 0);

        /* MacLHA 2.00's shape: a MacBinary I header with BOTH DATES
         * ZERO, which XADMaster's probe refuses (it requires them
         * non-zero) and lhasa refuses too (it wants the modification
         * date to match the LZH header's). The fallback accepts it on
         * arithmetic instead — the name matches the entry's, and the
         * two padded fork lengths plus the header come to exactly the
         * uncompressed size. Measured on an archive MacLHA 2.00 wrote
         * under Mini vMac (tools/vmac/maclha.py). */
        {
            uint8_t old124 = mb[124], old125 = mb[125];
            unc_put_u32be(mb + 91, 0);
            unc_put_u32be(mb + 95, 0);
            mb[124] = mb[125] = 0;                 /* no MacBinary II CRC */
            CHECK(unc_macbinary_probe(mb, 128, 0) == 0);   /* both refuse */
            n = lzh_make_entry(arc, 1, "Mac It", 'm', mb, sizeof mb);
            arc[n++] = 0;
            test_make_memio(&io, &m, arc, n);
            cap_make(&sk, &cap);
            CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
            CHECK(cap.count == 1);
            CHECK(cap.dlen[0] == dlen);
            CHECK(cap.rlen[0] == rlen);
            CHECK(memcmp(cap.rsrc[0], rfork, rlen) == 0);

            /* The name has to be the entry's, or it is not this shape:
             * the same bytes under a different entry name are one
             * file again. */
            n = lzh_make_entry(arc, 1, "Other", 'm', mb, sizeof mb);
            arc[n++] = 0;
            test_make_memio(&io, &m, arc, n);
            cap_make(&sk, &cap);
            CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
            CHECK(cap.dlen[0] == sizeof mb);
            CHECK(cap.rlen[0] == 0);

            /* And so does the arithmetic: one byte more of payload and
             * the lengths no longer add up. */
            n = lzh_make_entry(arc, 1, "Mac It", 'm', mb, sizeof mb - 1);
            arc[n++] = 0;
            test_make_memio(&io, &m, arc, n);
            cap_make(&sk, &cap);
            CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
            CHECK(cap.dlen[0] == sizeof mb - 1);
            CHECK(cap.rlen[0] == 0);

            mb[124] = old124;
            mb[125] = old125;
            unc_put_u32be(mb + 91, 0x11223344u);
            unc_put_u32be(mb + 95, 0x55667788u);
        }

        /* The same bytes under any other OS byte are NOT unwrapped —
         * one file, MacBinary header and padding included, which is
         * what `unar` does with MacLHA's own level 0 archives. */
        n = lzh_make_entry(arc, 1, "macfile", 'U', mb, sizeof mb);
        arc[n++] = 0;
        test_make_memio(&io, &m, arc, n);
        cap_make(&sk, &cap);
        CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
        CHECK(cap.count == 1);
        CHECK(cap.dlen[0] == sizeof mb);
        CHECK(cap.rlen[0] == 0);
        CHECK(cap.info[0].type == 0);
    }

    /* A method with no decoder is a per-entry refusal, not a broken
     * archive. This asked about -lh2- until 2026-08-25 and then -lh3-,
     * and both landed the same day, each time failing this check —
     * correctly, because its premise had changed.
     *
     * It now uses -lz0-, and the choice is deliberate: a method that does
     * not exist at all (-lh9-) is rejected by the PROBE, so the archive
     * stops being an archive and the per-entry contract is never reached.
     * -lz0- is what the probe accepts and nothing decodes — XADMaster's
     * recogniser takes it while its own parser has no case for it, and
     * this probe copies that recogniser deliberately
     * (unc_lzh_probe's comment). */
    n = lzh_make_entry(arc, 0, "old.txt", 0, body, sizeof body - 1);
    arc[4] = 'z';
    arc[5] = '0';
    arc[n++] = 0;
    test_make_memio(&io, &m, arc, n);
    cap_make(&sk, &cap);
    CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1);
    CHECK(cap.status[0] == UNC_ERR_UNSUPPORTED);
    CHECK(cap.dlen[0] == 0);
}

/* ------------------------------------------------------------------ */
/* StuffIt segments (multi-part sets)                                 */
/* ------------------------------------------------------------------ */

/* The CRC-16/ARC every part stores at 94 over its header's bytes 0..93,
 * which the probe requires (src/fmt_sitseg_probe.c). */
static void seg_head_crc(uint8_t *h)
{
    uint16_t c = unc_crc16_arc(0, h, 94);
    h[94] = (uint8_t)(c >> 8); h[95] = (uint8_t)c;
}

/* One part: 100-byte header + payload slice. See src/fmt_sitseg.c for
 * the layout and its source. */
static void seg_head(uint8_t *h, int part, const char *name,
                     uint32_t rsrclen, uint32_t datalen, uint32_t mtime)
{
    size_t nl = strlen(name);
    memset(h, 0, UNC_SEG_HEAD);
    h[0] = 0xB0; h[1] = 0x56; h[2] = 0x00; h[3] = (uint8_t)part;
    h[4] = (uint8_t)nl;
    memcpy(h + 5, name, nl);
    memcpy(h + 68, "SIT!SIT!", 8);                 /* type + creator */
    h[82] = (uint8_t)(mtime >> 24); h[83] = (uint8_t)(mtime >> 16);
    h[84] = (uint8_t)(mtime >> 8);  h[85] = (uint8_t)mtime;
    h[86] = (uint8_t)(rsrclen >> 24); h[87] = (uint8_t)(rsrclen >> 16);
    h[88] = (uint8_t)(rsrclen >> 8);  h[89] = (uint8_t)rsrclen;
    h[90] = (uint8_t)(datalen >> 24); h[91] = (uint8_t)(datalen >> 16);
    h[92] = (uint8_t)(datalen >> 8);  h[93] = (uint8_t)datalen;
    seg_head_crc(h);
}

/* A volume source over in-memory parts, with a hole the test can open
 * and close to check the missing-part path. */
typedef struct {
    const uint8_t *part[5];
    uint32_t       len[5];
    int            nparts;
    int            missing;      /* part number to refuse, 0 = none */
    int            ends;         /* past the last part: UNC_SEG_ENDS */
    MemIO          m;
    int            opens;
} SegParts;

static int segsrc_need(void *ctx, const UncSegmentDesc *desc, int part,
                       UncIO *io)
{
    SegParts *p = (SegParts *)ctx;
    (void)desc;
    if (p->ends && part > p->nparts) return UNC_SEG_ENDS;
    if (part < 1 || part > p->nparts || part == p->missing)
        return UNC_ERR_SEGMENTED;
    p->opens++;
    test_make_memio(io, &p->m, p->part[part - 1], p->len[part - 1]);
    return UNC_OK;
}

/* Big-endian, for the resource fork below. */
static void put16be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void test_sitseg(void)
{
    uint8_t whole[UNC_SEG_HEAD + 300];
    uint8_t p1[UNC_SEG_HEAD + 120], p2[UNC_SEG_HEAD + 100],
            p3[UNC_SEG_HEAD + 80];
    uint8_t payload[300];
    UncSegmentDesc desc;
    UncIO io;
    MemIO m;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    int i;

    for (i = 0; i < 300; i++) payload[i] = (uint8_t)(i * 7 + 1);

    /* --- describe ------------------------------------------------- */
    seg_head(whole, 1, "Thing.sit", 100, 200, 0x11223344u);
    memcpy(whole + UNC_SEG_HEAD, payload, 300);
    put16be(whole + 98, unc_crc16_arc(0, payload, 300));
    test_make_memio(&io, &m, whole, sizeof whole);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SITSEG);
    CHECK(unc_segment_describe(&io, &desc) == UNC_OK);
    CHECK(desc.part == 1);
    CHECK(desc.name_len == 9 && memcmp(desc.name, "Thing.sit", 9) == 0);
    CHECK(desc.rsrc_size == 100 && desc.data_size == 200);
    CHECK(desc.total == 300);
    CHECK(desc.type == 0x53495421u);      /* 'SIT!' */
    CHECK(desc.mod_date == 0x11223344u);

    /* --- match: content decides, never the name of the file ------- */
    {
        uint8_t other[UNC_SEG_HEAD];
        seg_head(other, 3, "Thing.sit", 100, 200, 0x11223344u);
        CHECK(unc_segment_match(&desc, other, UNC_SEG_HEAD) == 3);
        /* Same name, one different fingerprint byte: another set. */
        seg_head(other, 3, "Thing.sit", 100, 200, 0x11223345u);
        CHECK(unc_segment_match(&desc, other, UNC_SEG_HEAD) == 0);
        /* Same fingerprint, different name: another set. */
        seg_head(other, 3, "Other.sit", 100, 200, 0x11223344u);
        CHECK(unc_segment_match(&desc, other, UNC_SEG_HEAD) == 0);
        /* Too short to prove itself. */
        seg_head(other, 2, "Thing.sit", 100, 200, 0x11223344u);
        CHECK(unc_segment_match(&desc, other, UNC_SEG_HEAD - 1) == 0);
        /* Part 0 is not a part. */
        seg_head(other, 0, "Thing.sit", 100, 200, 0x11223344u);
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == 0);

        /* What StuffIt itself writes (2026-10-24): the first two bytes
         * a per-set value, not XADMaster's B0 56 — 41 A7 is what StuffIt
         * Lite 3.0.5 and InstallerMaker 2.0 wrote — the header's own CRC
         * at 94 and the running CRC at 98.
         * Refused until then; every B0 56 part here was our own. */
        seg_head(other, 2, "Thing.sit", 100, 200, 0x11223344u);
        other[0] = 0x41; other[1] = 0xA7;
        seg_head_crc(other);                    /* over the new bytes 0-1 */
        other[98] = 0x19; other[99] = 0x40;     /* the running CRC */
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == UNC_FORMAT_SITSEG);
        CHECK(unc_segment_match(&desc, other, UNC_SEG_HEAD) == 2);
        /* ...and what stands in for the two bytes: the header CRC at 94,
         * required since the evening of 2026-10-24 — one flipped bit of
         * it, and then one flipped byte it covers that nothing else reads
         * (the name buffer past the name), each refuse the part, as a
         * probe and as a match; the probe before it accepted both ... */
        other[95] ^= 0x01;
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == 0);
        CHECK(unc_segment_match(&desc, other, UNC_SEG_HEAD) == 0);
        other[95] ^= 0x01;
        other[40] ^= 0x01;
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == 0);
        CHECK(unc_segment_match(&desc, other, UNC_SEG_HEAD) == 0);
        other[40] ^= 0x01;
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == UNC_FORMAT_SITSEG);
        /* ...96 and 97, the resource fork's running CRC: anything on a
         * file with a resource fork, and zero on one without — the sum
         * of nothing. Required to be zero on every part until the
         * evening of 2026-10-24, which refused every part cut from a
         * file with a resource fork (DECISIONS.md 2026-10-24, *the two
         * bytes the writer drew*)... */
        other[96] = 0x01;
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == UNC_FORMAT_SITSEG);
        other[96] = 0x00; other[97] = 0x01;
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == UNC_FORMAT_SITSEG);
        other[97] = 0x00;
        seg_head(other, 2, "Thing.sit", 0, 200, 0x11223344u);
        other[96] = 0x01;
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == 0);
        other[96] = 0x00; other[97] = 0x01;
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == 0);
        other[97] = 0x00;
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == UNC_FORMAT_SITSEG);
        seg_head(other, 2, "Thing.sit", 100, 200, 0x11223344u);
        /* ...byte 2 zero, ... */
        other[2] = 0x01;
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == 0);
        other[2] = 0x00;
        /* ...and forks that are sizes: none at all, or past 2 GB. */
        seg_head(other, 2, "Thing.sit", 0, 0, 0x11223344u);
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == 0);
        seg_head(other, 2, "Thing.sit", 0x80000000u, 200, 0x11223344u);
        CHECK(unc_sitseg_probe(other, UNC_SEG_HEAD, NULL) == 0);
    }

    /* --- a part whose payload outgrows the whole it is part of ------ */
    {
        uint8_t big[UNC_SEG_HEAD + 400];
        MemIO bm;
        UncIO bio;
        memset(big, 0x5A, sizeof big);
        seg_head(big, 2, "Thing.sit", 100, 200, 0x11223344u);
        test_make_memio(&bio, &bm, big, sizeof big);     /* 400 > 300 */
        CHECK(unc_sitseg_probe(big, UNC_SEG_HEAD, &bio) == 0);
        test_make_memio(&bio, &bm, big, UNC_SEG_HEAD + 300);  /* exact */
        CHECK(unc_sitseg_probe(big, UNC_SEG_HEAD, &bio) == UNC_FORMAT_SITSEG);
        /* Part 1 is exempt: a fat installer's carries its PowerPC tail
         * too, which can outweigh every later disk. */
        seg_head(big, 1, "Thing.sit", 100, 200, 0x11223344u);
        test_make_memio(&bio, &bm, big, sizeof big);
        CHECK(unc_sitseg_probe(big, UNC_SEG_HEAD, &bio) == UNC_FORMAT_SITSEG);
    }

    /* --- a fat installer's part 1: its resource fork's 'endD' ------- */
    /* A fork of two types, 'ICN#' then 'endD', each with one ID-0
     * reference; the data area holds an 8-byte icon stand-in and the
     * four-byte 'endD' (Inside Macintosh: More Macintosh Toolbox,
     * "Resource File Format"). */
    {
        uint8_t rf[16 + 20 + 28 + 2 + 16 + 24];
        MemIO rm;
        UncIO rio;
        UncSegmentDesc other = desc;
        const uint32_t mapoff = 16 + 20, tl = mapoff + 28;
        memset(rf, 0, sizeof rf);
        unc_put_u32be(rf + 0, 16);                    /* data area */
        unc_put_u32be(rf + 4, mapoff);
        unc_put_u32be(rf + 8, 20);
        unc_put_u32be(rf + 12, (uint32_t)sizeof rf - mapoff);
        unc_put_u32be(rf + 16, 8);                    /* 'ICN#' 0, 8 B */
        unc_put_u32be(rf + 28, 4);                    /* 'endD' 0, 4 B */
        unc_put_u32be(rf + 32, 1132983);
        put16be(rf + mapoff + 24, 28);                /* type list */
        put16be(rf + tl, 1);                          /* two types */
        memcpy(rf + tl + 2, "ICN#", 4);
        put16be(rf + tl + 8, 18);                     /* refs at tl+18 */
        memcpy(rf + tl + 10, "endD", 4);
        put16be(rf + tl + 16, 30);                    /* refs at tl+30 */
        unc_put_u32be(rf + tl + 18 + 4, 0);           /* ICN# at data+0 */
        unc_put_u32be(rf + tl + 30 + 4, 12);          /* endD at data+12 */
        test_make_memio(&rio, &rm, rf, sizeof rf);
        CHECK(unc_segment_first_end(&desc, &rio, 1189189) == 1132983);
        /* No fork, a fork without it, or a value that is not inside
         * the data fork: the fork's own length. */
        CHECK(unc_segment_first_end(&desc, NULL, 1189189) == 1189189);
        CHECK(unc_segment_first_end(&desc, &rio, 1132983) == 1132983);
        CHECK(unc_segment_first_end(&desc, &rio, 1000) == 1000);
        memcpy(rf + tl + 10, "endd", 4);
        test_make_memio(&rio, &rm, rf, sizeof rf);
        CHECK(unc_segment_first_end(&desc, &rio, 1189189) == 1189189);
        memcpy(rf + tl + 10, "endD", 4);
        unc_put_u32be(rf + 28, 5);                    /* not four bytes */
        test_make_memio(&rio, &rm, rf, sizeof rf);
        CHECK(unc_segment_first_end(&desc, &rio, 1189189) == 1189189);
        unc_put_u32be(rf + 28, 4);
        unc_put_u32be(rf + 32, UNC_SEG_HEAD);         /* no payload */
        test_make_memio(&rio, &rm, rf, sizeof rf);
        CHECK(unc_segment_first_end(&desc, &rio, 1189189) == 1189189);
        unc_put_u32be(rf + 32, 1132983);
        put16be(rf + tl + 30, 1);                     /* ID 1, not 0 */
        test_make_memio(&rio, &rm, rf, sizeof rf);
        CHECK(unc_segment_first_end(&desc, &rio, 1189189) == 1189189);
        put16be(rf + tl + 30, 0);
        /* A truncated fork, and another scheme's set. */
        test_make_memio(&rio, &rm, rf, (uint32_t)sizeof rf - 12);
        CHECK(unc_segment_first_end(&desc, &rio, 1189189) == 1189189);
        other.scheme = UNC_FORMAT_SPLIT;
        test_make_memio(&rio, &rm, rf, sizeof rf);
        CHECK(unc_segment_first_end(&other, &rio, 1189189) == 1189189);
    }

    /* --- a set of one part needs no volume source ----------------- */
    test_make_memio(&io, &m, whole, sizeof whole);
    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SITSEG, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.rlen[0] == 100 && memcmp(cap.rsrc[0], payload, 100) == 0);
    CHECK(cap.dlen[0] == 200 && memcmp(cap.data[0], payload + 100, 200) == 0);

    /* --- three parts, joined through a volume source -------------- */
    seg_head(p1, 1, "Thing.sit", 100, 200, 0x11223344u);
    seg_head(p2, 2, "Thing.sit", 100, 200, 0x11223344u);
    seg_head(p3, 3, "Thing.sit", 100, 200, 0x11223344u);
    memcpy(p1 + UNC_SEG_HEAD, payload, 120);
    memcpy(p2 + UNC_SEG_HEAD, payload + 120, 100);
    memcpy(p3 + UNC_SEG_HEAD, payload + 220, 80);
    /* The two running CRC-16/ARCs each part stores, one per FORK: at 96
     * over the resource fork's bytes in parts 1..its own, at 98 the data
     * fork's (src/fmt_sitseg.c; StuffIt Deluxe 2.0.1's own code and
     * sets, DECISIONS.md 2026-10-24, *the two bytes the writer drew*).
     * The resource fork is payload[0..100), so part 1 completes it and
     * carries the data fork's first 20 bytes. */
    put16be(p1 + 96, unc_crc16_arc(0, payload, 100));
    put16be(p2 + 96, unc_crc16_arc(0, payload, 100));
    put16be(p3 + 96, unc_crc16_arc(0, payload, 100));
    put16be(p1 + 98, unc_crc16_arc(0, payload + 100, 20));
    put16be(p2 + 98, unc_crc16_arc(0, payload + 100, 120));
    put16be(p3 + 98, unc_crc16_arc(0, payload + 100, 200));
    {
        SegParts sp;
        UncVolumeSource vs;
        void *scratch;
        uint32_t opens = 0, back = 0;

        memset(&sp, 0, sizeof sp);
        sp.part[0] = p1; sp.len[0] = sizeof p1;
        sp.part[1] = p2; sp.len[1] = sizeof p2;
        sp.part[2] = p3; sp.len[2] = sizeof p3;
        sp.nparts = 3;
        memset(&vs, 0, sizeof vs);   /* optional members are NULL ones */
        vs.ctx = &sp; vs.need = segsrc_need; vs.release = NULL;

        scratch = malloc(unc_segment_scratch_size());
        CHECK(scratch != NULL);

        /* The fork boundary is inside part 1 and the parts are uneven,
         * so this fails on any off-by-one at a part edge. */
        cap_make(&sk, &cap);
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        CHECK(cap.rlen[0] == 100 && memcmp(cap.rsrc[0], payload, 100) == 0);
        CHECK(cap.dlen[0] == 200 && memcmp(cap.data[0], payload + 100, 200) == 0);
        CHECK(sp.opens == 3);
        unc_segment_stats(scratch, &opens, &back);
        CHECK(opens == 3);
        CHECK(back == 0);      /* the join is read strictly forward */

        /* A part the host cannot produce: the archive says so, and the
         * entry is reported truncated rather than silently short. */
        sp.missing = 2;
        sp.opens = 0;
        cap_make(&sk, &cap);
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
              == UNC_ERR_SEGMENTED);
        CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_TRUNCATED);
        CHECK(cap.rlen[0] == 100);          /* what part 1 held is kept */
        CHECK(cap.dlen[0] == 20);

        /* One flipped payload byte in part 2, then one flipped byte of
         * the CRC part 2 stores: each is a checksum mismatch on the
         * entry, found as part 2 ends and before part 3 is asked for,
         * never a quiet wrong file. */
        sp.missing = 0;
        p2[UNC_SEG_HEAD + 3] ^= 0x01;
        sp.opens = 0;
        cap_make(&sk, &cap);
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
              == UNC_ERR_CRC);
        CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
        CHECK(sp.opens == 2);               /* part 3 was never opened */
        p2[UNC_SEG_HEAD + 3] ^= 0x01;
        p2[99] ^= 0x80;
        sp.opens = 0;
        cap_make(&sk, &cap);
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
              == UNC_ERR_CRC);
        CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
        CHECK(sp.opens == 2);
        p2[99] ^= 0x80;
        /* And whole again, so the two above tested the flip. */
        cap_make(&sk, &cap);
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);

        /* The sum this joiner held parts to until the evening of
         * 2026-10-24 — one CRC over resource and data bytes together —
         * is what no StuffIt writes, and is refused as part 1 ends. */
        put16be(p1 + 98, unc_crc16_arc(0, payload, 120));
        sp.opens = 0;
        cap_make(&sk, &cap);
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
              == UNC_ERR_CRC);
        CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
        CHECK(sp.opens == 1);
        put16be(p1 + 98, unc_crc16_arc(0, payload + 100, 20));

        /* A part that ends INSIDE the resource fork is held to its
         * resource sum and stores 0 as its data sum; one that ends
         * exactly ON the fork boundary likewise; the data sum then
         * starts from 0. Cut 60 / 40 / 200 over the same forks. */
        {
            uint8_t q1[UNC_SEG_HEAD + 60], q2[UNC_SEG_HEAD + 40],
                    q3[UNC_SEG_HEAD + 200];
            seg_head(q1, 1, "Thing.sit", 100, 200, 0x11223344u);
            seg_head(q2, 2, "Thing.sit", 100, 200, 0x11223344u);
            seg_head(q3, 3, "Thing.sit", 100, 200, 0x11223344u);
            memcpy(q1 + UNC_SEG_HEAD, payload, 60);
            memcpy(q2 + UNC_SEG_HEAD, payload + 60, 40);
            memcpy(q3 + UNC_SEG_HEAD, payload + 100, 200);
            put16be(q1 + 96, unc_crc16_arc(0, payload, 60));
            put16be(q2 + 96, unc_crc16_arc(0, payload, 100));
            put16be(q3 + 96, unc_crc16_arc(0, payload, 100));
            put16be(q3 + 98, unc_crc16_arc(0, payload + 100, 200));
            sp.part[0] = q1; sp.len[0] = sizeof q1;
            sp.part[1] = q2; sp.len[1] = sizeof q2;
            sp.part[2] = q3; sp.len[2] = sizeof q3;
            sp.opens = 0;
            cap_make(&sk, &cap);
            CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al,
                                       NULL, NULL) == UNC_OK);
            CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
            CHECK(cap.rlen[0] == 100 &&
                  memcmp(cap.rsrc[0], payload, 100) == 0);
            CHECK(cap.dlen[0] == 200 &&
                  memcmp(cap.data[0], payload + 100, 200) == 0);
            CHECK(sp.opens == 3);
            /* Part 1's resource sum flipped: refused before part 2. */
            q1[97] ^= 0x01;
            sp.opens = 0;
            cap_make(&sk, &cap);
            CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al,
                                       NULL, NULL) == UNC_ERR_CRC);
            CHECK(sp.opens == 1);
            q1[97] ^= 0x01;
            /* Part 2 ends ON the boundary: held to its resource sum,
             * the whole fork's. Then part 3's data sum. */
            q2[97] ^= 0x01;
            sp.opens = 0;
            cap_make(&sk, &cap);
            CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al,
                                       NULL, NULL) == UNC_ERR_CRC);
            CHECK(sp.opens == 2);
            q2[97] ^= 0x01;
            q3[99] ^= 0x01;
            sp.opens = 0;
            cap_make(&sk, &cap);
            CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al,
                                       NULL, NULL) == UNC_ERR_CRC);
            CHECK(sp.opens == 3);
            q3[99] ^= 0x01;
            sp.part[0] = p1; sp.len[0] = sizeof p1;
            sp.part[1] = p2; sp.len[1] = sizeof p2;
            sp.part[2] = p3; sp.len[2] = sizeof p3;
        }
        free(scratch);
    }

    /* --- a middle part on its own cannot be extracted alone ------- */
    test_make_memio(&io, &m, p2, sizeof p2);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SITSEG, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_SEGMENTED);
    CHECK(cap.count == 0);
}

/* ------------------------------------------------------------------ */
/* M11: spanned ("split") zip                                         */
/*                                                                    */
/* Everything here is hand-built, because the properties that matter   */
/* are ones no generated fixture reaches: an end-of-central-directory  */
/* record pushed away from the end of the file by a comment (and, at   */
/* one specific length, straddling the backwards scanner's window      */
/* boundary), and a set whose declared part count disagrees with what  */
/* the host assembled. tools/run_segments.py covers real `zip -s`      */
/* output against the oracle.                                         */
/* ------------------------------------------------------------------ */

/* One stored entry called "f", its data at `dataoff` within part
 * `startdisk`, plus a central directory and an EOCD claiming `ndisks`
 * disks and a comment of `commentlen` bytes. Returns the total length.
 * `cdat` receives where the central directory was put. */
static uint32_t zs_build_tail(uint8_t *buf, uint32_t crc, uint32_t n,
                              uint32_t startdisk, uint32_t dataoff,
                              uint32_t ndisks, uint32_t cddisk,
                              uint32_t cdrel, uint32_t commentlen)
{
    uint32_t cd = 0, eocd;

    memcpy(buf + cd, "PK\x01\x02", 4);
    put32le(buf + cd + 16, crc);
    put32le(buf + cd + 20, n);
    put32le(buf + cd + 24, n);
    buf[cd + 28] = 1;                            /* name length */
    put16le(buf + cd + 34, startdisk);           /* "disk number start" */
    put32le(buf + cd + 42, dataoff);             /* relative to that disk */
    buf[cd + 46] = 'f';
    eocd = cd + 47;

    memcpy(buf + eocd, "PK\x05\x06", 4);
    put16le(buf + eocd + 4, ndisks - 1);         /* "number of this disk" */
    put16le(buf + eocd + 6, cddisk);
    /* Both entry counts, both bytes each. They were a single byte apiece
     * until 2026-10-05 and read as 1 only because two of the three
     * callers hand this a zeroed buffer; the third fills with 0xAA and
     * was declaring 43,521 entries in a 47-byte directory. */
    put16le(buf + eocd + 8, 1);                  /* entries on this disk */
    put16le(buf + eocd + 10, 1);                 /* entries altogether   */
    put32le(buf + eocd + 12, eocd - cd);         /* cd size */
    put32le(buf + eocd + 16, cdrel);             /* cd offset in cddisk */
    put16le(buf + eocd + 20, commentlen);
    return eocd + 22 + commentlen;
}

static void test_zipseg(void)
{
    static const char *payload = "spanned zip payload, split across parts";
    uint8_t p1[64], p2[1600], solo[1700];
    uint32_t n = (uint32_t)strlen(payload);
    uint32_t crc, p1len, p2len;
    UncSegmentDesc desc;
    UncIO io;
    MemIO m;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    uint32_t comment;

    crc = unc_crc32(0xFFFFFFFFu, (const uint8_t *)payload, (int32_t)n)
          ^ 0xFFFFFFFFu;
    test_make_alloc(&al);

    /* --- part 1: marker, local header, and the first 10 payload bytes.
     * The entry's data deliberately runs off the end of the part. --- */
    memset(p1, 0, sizeof p1);
    memcpy(p1, "PK\x07\x08", 4);                 /* what `zip -s` writes */
    memcpy(p1 + 4, "PK\x03\x04", 4);
    put32le(p1 + 4 + 14, crc);
    put32le(p1 + 4 + 18, n);
    put32le(p1 + 4 + 22, n);
    p1[4 + 26] = 1;                              /* name length */
    p1[4 + 30] = 'f';
    memcpy(p1 + 4 + 31, payload, 10);
    p1len = 4 + 31 + 10;

    /* --- part 2: the rest of the payload, then the directory ------- */
    memset(p2, 0, sizeof p2);
    memcpy(p2, payload + 10, n - 10);
    p2len = (n - 10) +
            zs_build_tail(p2 + (n - 10), crc, n, 0, 4, 2, 1, n - 10, 0);

    /* --- what each part says about itself -------------------------- */
    test_make_memio(&io, &m, p1, p1len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_ZIPSEG);   /* local header at 4 */
    CHECK(unc_segment_describe(&io, &desc) == UNC_ERR_FORMAT);  /* no EOCD */

    test_make_memio(&io, &m, p2, p2len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_ZIPSEG);
    CHECK(unc_segment_describe(&io, &desc) == UNC_OK);
    CHECK(desc.scheme == UNC_FORMAT_ZIPSEG);
    CHECK(desc.nparts == 2 && desc.part == 2);
    CHECK(desc.head_len == 0);                    /* the parts concatenate */
    CHECK(desc.total == UNC_SIZE_UNKNOWN);        /* measured, not declared */
    CHECK(desc.name_len == 0);                    /* the format stores none */

    /* A scheme that fingerprints nothing cannot answer this, and 0 here
     * means "cannot be asked" rather than "does not belong". */
    CHECK(unc_segment_match(&desc, p1, (int32_t)p1len) == 0);

    /* --- the last part alone is not the archive -------------------- */
    cap_make(&sk, &cap);
    test_make_memio(&io, &m, p2, p2len);
    CHECK(unc_extract_as(UNC_FORMAT_ZIPSEG, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_SEGMENTED);
    CHECK(cap.count == 0);

    /* --- joined ---------------------------------------------------- */
    {
        SegParts sp;
        UncVolumeSource vs;
        void *scratch;
        uint32_t opens = 0, back = 0;

        memset(&sp, 0, sizeof sp);
        sp.part[0] = p1; sp.len[0] = p1len;
        sp.part[1] = p2; sp.len[1] = p2len;
        sp.nparts = 2;
        memset(&vs, 0, sizeof vs);   /* optional members are NULL ones */
        vs.ctx = &sp; vs.need = segsrc_need; vs.release = NULL;

        scratch = malloc(unc_segment_scratch_size());
        CHECK(scratch != NULL);

        cap_make(&sk, &cap);
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        CHECK(cap.dlen[0] == n && memcmp(cap.data[0], payload, n) == 0);
        /* The floor, and it is exact rather than a bound: part 2 for the
         * directory, part 1 for the entry's data, then part 2 again
         * because this entry deliberately spans the cut. One backward
         * crossing is what the layout costs and all it costs — a reader
         * that opened every part to measure it first reports 5 here
         * (DECISIONS.md 2026-08-09). */
        unc_segment_stats(scratch, &opens, &back);
        CHECK(opens == 3);
        CHECK(back == 1);

        /* A part the host cannot produce. The entry fails, and the
         * archive's verdict outranks it. */
        sp.missing = 1;
        cap_make(&sk, &cap);
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
              == UNC_ERR_SEGMENTED);
        sp.missing = 0;

        /* The set assembled must be the set the archive describes. The
         * host ordered these by filename, so this is the only thing
         * standing between a wrong guess and a wrong extraction. Two
         * shapes of wrong, and they fail differently:
         *
         * a count that disagrees with the record — the real last part
         * is where it should be, but the set claims one more... */
        desc.nparts = 3;
        sp.nparts = 3;
        sp.part[2] = p2; sp.len[2] = p2len;
        cap_make(&sk, &cap);
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
              == UNC_ERR_CORRUPT);
        CHECK(cap.count == 0);

        /* ...and a last part that is not one, which is caught earlier
         * still, when no directory is found where the format puts it. */
        sp.part[2] = p1; sp.len[2] = p1len;
        cap_make(&sk, &cap);
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
              == UNC_ERR_FORMAT);
        CHECK(cap.count == 0);
        desc.nparts = 2;
        sp.nparts = 2;
        free(scratch);
    }

    /* --- a whole archive that merely LOOKS split ------------------- *
     * `zip -s` writes its marker even when the result fits in one file
     * (MEASURED). Such a file says "disk 0", needs no joining, and must
     * read as an ordinary zip rather than be refused as a fragment. */
    memset(solo, 0, sizeof solo);
    memcpy(solo, "PK\x07\x08", 4);
    memcpy(solo + 4, "PK\x03\x04", 4);
    put32le(solo + 4 + 14, crc);
    put32le(solo + 4 + 18, n);
    put32le(solo + 4 + 22, n);
    solo[4 + 26] = 1;
    solo[4 + 30] = 'f';
    memcpy(solo + 4 + 31, payload, n);
    {
        uint32_t cdat = 4 + 31 + n;
        uint32_t len = cdat + zs_build_tail(solo + cdat, crc, n, 0, 4,
                                            1, 0, cdat, 0);
        test_make_memio(&io, &m, solo, len);
        CHECK(unc_sniff(&io) == UNC_FORMAT_ZIP);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ZIP, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.dlen[0] == n);
        CHECK(memcmp(cap.data[0], payload, n) == 0);
    }

    /* --- the EOCD pushed away from the end by a comment ------------ *
     * The scanner walks backwards in 512-byte windows, so the lengths
     * that matter are the ones putting the signature 513, 514 and 515
     * bytes from the end: its four bytes then straddle a window edge
     * and a scanner that forgot to carry them would miss it entirely.
     * A whole spanned set would be needed to notice this any other way. */
    for (comment = 0; comment <= 1000; comment++) {
        uint32_t cdat = 0;
        uint32_t len;
        int interesting = (comment + 22 >= 511 && comment + 22 <= 517) ||
                          comment == 0 || comment == 1000;
        if (!interesting) continue;
        memset(p2, 0xAA, sizeof p2);   /* noise, not zeros, in the comment */
        len = cdat + zs_build_tail(p2 + cdat, crc, n, 0, 4, 4, 3, 0, comment);
        CHECK(len <= sizeof p2);
        test_make_memio(&io, &m, p2, len);
        CHECK(unc_sniff(&io) == UNC_FORMAT_ZIPSEG);
        CHECK(unc_segment_describe(&io, &desc) == UNC_OK);
        CHECK(desc.nparts == 4);
    }
}

/* ------------------------------------------------------------------ */
/* M11: a plain NAME.001 split                                        */
/*                                                                    */
/* Nothing to parse — the parts are anonymous slices and the whole     */
/* descriptor is the host's word. What is worth pinning is therefore   */
/* the contract, not a layout: where the joined LENGTH may come from,  */
/* and what happens when it can come from nowhere.                    */
/* ------------------------------------------------------------------ */

static uint32_t segsrc_size(void *ctx, const UncSegmentDesc *desc, int part)
{
    SegParts *p = (SegParts *)ctx;
    (void)desc;
    if (part < 1 || part > p->nparts) return UNC_SIZE_UNKNOWN;
    return p->len[part - 1];
}

/* unc_segment_name_part over C strings: the stem and name as given, with
 * the name copied into a buffer of exactly its length, so ASan sees any
 * read past `namelen`. */
static int seg_np(UncFormat scheme, const char *stem, const char *name)
{
    size_t nl = strlen(name);
    uint8_t *buf = (uint8_t *)malloc(nl ? nl : 1);
    int r;
    memcpy(buf, name, nl);
    r = unc_segment_name_part(scheme, (const uint8_t *)stem,
                              (uint32_t)strlen(stem), buf, (uint32_t)nl);
    free(buf);
    return r;
}

static void test_segment_names(void)
{
    const UncFormat Z = UNC_FORMAT_ZIPSEG, S = UNC_FORMAT_SPLIT;
    char stem[256], name[256];
    int b, c, bad;

    /* A spanned zip: .zNN, and .zip as the last part. */
    CHECK(seg_np(Z, "Archive", "Archive.zip") == UNC_SEG_NAME_LAST);
    CHECK(seg_np(Z, "Archive", "Archive.z01") == 1);
    CHECK(seg_np(Z, "Archive", "Archive.z99") == 99);
    /* Past 99, as Zip 3.0 numbers it (.z99, .z100), to the joiner's 255. */
    CHECK(seg_np(Z, "Archive", "Archive.z100") == 100);
    CHECK(seg_np(Z, "Archive", "Archive.z255") == 255);
    CHECK(seg_np(Z, "Archive", "Archive.z256") == 0);
    CHECK(seg_np(Z, "Archive", "Archive.z099") == 0);
    CHECK(seg_np(Z, "Archive", "Archive.z1000") == 0);
    CHECK(seg_np(S, "Archive", "Archive.0100") == 0);
    CHECK(seg_np(Z, "Archive", "Archive.z10") == 10);
    /* both cases, on either side */
    CHECK(seg_np(Z, "archive", "ARCHIVE.ZIP") == UNC_SEG_NAME_LAST);
    CHECK(seg_np(Z, "ARCHIVE", "archive.Z07") == 7);
    CHECK(seg_np(Z, "Archive", "Archive.zIp") == UNC_SEG_NAME_LAST);
    /* no part zero, and two digits exactly */
    CHECK(seg_np(Z, "Archive", "Archive.z00") == 0);
    CHECK(seg_np(Z, "Archive", "Archive.z1") == 0);
    CHECK(seg_np(Z, "Archive", "Archive.z001") == 0);
    CHECK(seg_np(Z, "Archive", "Archive.zipx") == 0);
    CHECK(seg_np(Z, "Archive", "Archive.zap") == 0);
    CHECK(seg_np(Z, "Archive", "Archive.zio") == 0);
    CHECK(seg_np(Z, "Archive", "Archive.a01") == 0);
    CHECK(seg_np(Z, "Archive", "Archive.z0:") == 0);   /* '9' + 1 */
    CHECK(seg_np(Z, "Archive", "Archive.z/1") == 0);   /* '0' - 1 */
    CHECK(seg_np(Z, "Archive", "Archive_z01") == 0);
    /* the other scheme's names are not this one's */
    CHECK(seg_np(Z, "Archive", "Archive.001") == 0);

    /* A plain split: .NNN, three digits exactly. */
    CHECK(seg_np(S, "Set", "Set.001") == 1);
    CHECK(seg_np(S, "Set", "Set.002") == 2);
    CHECK(seg_np(S, "Set", "Set.999") == 999);
    CHECK(seg_np(S, "Set", "Set.256") == 256);
    CHECK(seg_np(S, "SET", "set.010") == 10);
    CHECK(seg_np(S, "set", "SET.100") == 100);
    CHECK(seg_np(S, "Set", "Set.000") == 0);
    CHECK(seg_np(S, "Set", "Set.01") == 0);
    CHECK(seg_np(S, "Set", "Set.0001") == 0);
    CHECK(seg_np(S, "Set", "Set.00:") == 0);
    CHECK(seg_np(S, "Set", "Set./01") == 0);
    CHECK(seg_np(S, "Set", "Set.0a1") == 0);
    CHECK(seg_np(S, "Set", "Set-001") == 0);
    CHECK(seg_np(S, "Set", "Set.z01") == 0);
    CHECK(seg_np(S, "Set", "Set.zip") == 0);

    /* A stem that is a prefix of another names neither's family. */
    CHECK(seg_np(Z, "Arch", "Archive.z01") == 0);
    CHECK(seg_np(Z, "Archive", "Arch.z01") == 0);
    CHECK(seg_np(S, "Set", "Settle.001") == 0);
    CHECK(seg_np(S, "Settle", "Set.001") == 0);
    CHECK(seg_np(S, "Set", "Set.1.001") == 0);
    CHECK(seg_np(S, "Set.1", "Set.1.001") == 1);
    CHECK(seg_np(Z, "a.b", "a.b.zip") == UNC_SEG_NAME_LAST);
    CHECK(seg_np(S, "Set", "Sex.001") == 0);
    CHECK(seg_np(S, "Set", "Seu.001") == 0);

    /* A name that is all extension is no family's. */
    CHECK(seg_np(S, "", ".001") == 0);
    CHECK(seg_np(Z, "", ".zip") == 0);
    CHECK(seg_np(Z, "", ".z01") == 0);
    CHECK(seg_np(S, "", "001") == 0);
    CHECK(seg_np(S, "Set", "") == 0);

    /* Neither scheme's: nothing is named. */
    CHECK(seg_np(UNC_FORMAT_SITSEG, "Set", "Set.001") == 0);
    CHECK(seg_np(UNC_FORMAT_SITSEG, "Archive", "Archive.z01") == 0);

    /* 255-byte names, the longest either host has: 251 + ".NNN". */
    memset(stem, 'a', 251); stem[251] = 0;
    memcpy(name, stem, 251); memcpy(name + 251, ".007", 5);
    CHECK(strlen(name) == 255);
    CHECK(seg_np(S, stem, name) == 7);
    memcpy(name, stem, 251); memcpy(name + 251, ".z42", 5);
    CHECK(seg_np(Z, stem, name) == 42);
    memcpy(name, stem, 251); memcpy(name + 251, ".ZIP", 5);
    CHECK(seg_np(Z, stem, name) == UNC_SEG_NAME_LAST);
    stem[250] = 'A';                  /* the last stem byte, folded */
    CHECK(seg_np(S, stem, name) == 0);
    memcpy(name, stem, 251); memcpy(name + 251, ".z42", 5);
    stem[250] = 'a';
    CHECK(seg_np(Z, stem, name) == 42);
    stem[250] = 'b';
    CHECK(seg_np(Z, stem, name) == 0);
    stem[250] = 'a';
    stem[0] = 'B';                    /* and the first */
    CHECK(seg_np(Z, stem, name) == 0);

    /* Every byte pair: a stem byte matches a name byte when they are
     * equal or the same letter in A-Z/a-z, and in no other case. MacRoman
     * above 0x7F is compared exactly (0x83 E-acute, 0x8E e-acute). */
    bad = 0;
    for (b = 1; b < 256; b++)
        for (c = 1; c < 256; c++) {
            uint8_t st[1], nm[5];
            int want = b == c ||
                (b >= 'A' && b <= 'Z' && c == b + 32) ||
                (c >= 'A' && c <= 'Z' && b == c + 32);
            st[0] = (uint8_t)b;
            nm[0] = (uint8_t)c; nm[1] = '.'; nm[2] = '0'; nm[3] = '0'; nm[4] = '3';
            if ((unc_segment_name_part(S, st, 1, nm, 5) == 3) != want) bad++;
        }
    CHECK(bad == 0);
    CHECK(seg_np(S, "\x83", "\x8E.001") == 0);
    CHECK(seg_np(S, "\x8E", "\x8E.001") == 1);

    /* ship's, asked for by that scheme alone: four digits and no '.'. */
    CHECK(seg_np(UNC_FORMAT_SHIP, "part", "part0001") == 1);
    CHECK(seg_np(UNC_FORMAT_SHIP, "part", "PART0255") == 255);
    CHECK(seg_np(UNC_FORMAT_SHIP, "part", "part0256") == 0);
    CHECK(seg_np(UNC_FORMAT_SHIP, "part", "part0000") == 0);
    CHECK(seg_np(UNC_FORMAT_SHIP, "part", "part001") == 0);
    CHECK(seg_np(UNC_FORMAT_SHIP, "part", "part.001") == 0);
    CHECK(seg_np(UNC_FORMAT_SHIP, "part", "part00010") == 0);
    CHECK(seg_np(S, "part", "part0001") == 0);
}

static void split_desc(UncSegmentDesc *d, int nparts, uint32_t total)
{
    memset(d, 0, sizeof *d);
    d->scheme = UNC_FORMAT_SPLIT;
    d->part = 1;
    d->head_len = 0;
    d->nparts = (uint16_t)nparts;
    d->total = total;
    memcpy(d->name, "Thing.sit", 9);
    d->name_len = 9;
}

static void test_split(void)
{
    uint8_t p1[120], p2[100], p3[80];
    uint8_t payload[300];
    UncSegmentDesc desc;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    SegParts sp;
    UncVolumeSource vs;
    void *scratch;
    uint32_t opens = 0, back = 0;
    int i;

    for (i = 0; i < 300; i++) payload[i] = (uint8_t)(i * 11 + 3);
    memcpy(p1, payload, 120);
    memcpy(p2, payload + 120, 100);
    memcpy(p3, payload + 220, 80);

    test_make_alloc(&al);
    memset(&sp, 0, sizeof sp);
    sp.part[0] = p1; sp.len[0] = sizeof p1;
    sp.part[1] = p2; sp.len[1] = sizeof p2;
    sp.part[2] = p3; sp.len[2] = sizeof p3;
    sp.nparts = 3;
    memset(&vs, 0, sizeof vs);
    vs.ctx = &sp; vs.need = segsrc_need; vs.release = NULL;

    scratch = malloc(unc_segment_scratch_size());
    CHECK(scratch != NULL);

    /* --- the host counted the parts; the engine sums their lengths -- */
    split_desc(&desc, 3, UNC_SIZE_UNKNOWN);
    vs.size = segsrc_size;
    cap_make(&sk, &cap);
    CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == 9 &&
          memcmp(cap.info[0].name, "Thing.sit", 9) == 0);
    CHECK(cap.rlen[0] == 0);                 /* a split file has one fork */
    CHECK(cap.dlen[0] == 300 && memcmp(cap.data[0], payload, 300) == 0);
    CHECK(sp.opens == 3);
    unc_segment_stats(scratch, &opens, &back);
    CHECK(opens == 3 && back == 0);          /* read strictly forward */

    /* --- no length, from anywhere: refused rather than guessed ------ */
    split_desc(&desc, 3, UNC_SIZE_UNKNOWN);
    vs.size = NULL;
    sp.opens = 0;
    cap_make(&sk, &cap);
    CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
          == UNC_ERR_CORRUPT);
    CHECK(cap.count == 0);
    CHECK(sp.opens == 0);                    /* nothing was even opened */

    /* --- a host that knows the total needs no size callback -------- */
    split_desc(&desc, 3, 300);
    cap_make(&sk, &cap);
    CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 1 && cap.dlen[0] == 300);

    /* --- a part the host cannot produce, with the total already
     * known: the same verdict the other schemes give, and the only
     * shape in which this one can give it at all. */
    split_desc(&desc, 3, 300);
    sp.missing = 2;
    cap_make(&sk, &cap);
    CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
          == UNC_ERR_SEGMENTED);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_TRUNCATED);
    CHECK(cap.dlen[0] == 120);               /* what part 1 held is kept */
    sp.missing = 0;

    /* --- no count either: OPEN-ENDED (macextract.h, UNC_SEG_ENDS). The
     * host is asked for each next part as the walk reaches it and says
     * where the set ends, so neither a count nor a length is needed. */
    split_desc(&desc, 0, UNC_SIZE_UNKNOWN);
    sp.ends = 1;
    sp.opens = 0;
    cap_make(&sk, &cap);
    CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 300 && memcmp(cap.data[0], payload, 300) == 0);
    CHECK(sp.opens == 3);                    /* part 4 was asked, not opened */

    /* --- open-ended, and a part the host cannot produce: missing, not
     * the end. What came before it is kept, and the set says so. */
    sp.missing = 2;
    cap_make(&sk, &cap);
    CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
          == UNC_ERR_SEGMENTED);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_TRUNCATED);
    CHECK(cap.dlen[0] == 120);
    sp.missing = 0;
    sp.ends = 0;

    /* --- one part is a whole set, and a legitimate one -------------- */
    split_desc(&desc, 1, UNC_SIZE_UNKNOWN);
    vs.size = segsrc_size;
    sp.nparts = 1;
    cap_make(&sk, &cap);
    CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 1 && cap.dlen[0] == 120);
    CHECK(memcmp(cap.data[0], payload, 120) == 0);

    free(scratch);
}

/* ------------------------------------------------------------------ */
/* M2 follow-up: several BinHex documents in one file                 */
/* ------------------------------------------------------------------ */

/* Source: reference/XADMaster/XADBinHexParser.m (alphabet, header
 * layout, CRC-16/XMODEM per fork, 0x90 escape where count 0 means a
 * literal 0x90). This is the encoder side of fmt_binhex.c, so that the
 * multi-document loop is covered on a machine with no fixtures. */
static const char bh_alpha[65] =
    "!\"#$%&'()*+,-012345689@ABCDEFGHIJKLMNPQRSTUVXYZ[`abcdefhijklmpqr";

static const char bh_line[] = "(This file must be converted with BinHex 4.0)\n\n:";

/* Append one complete BinHex document; returns bytes written. */
static uint32_t bh_synth(uint8_t *out, const char *name,
                         const uint8_t *data, uint32_t dlen,
                         const uint8_t *rsrc, uint32_t rlen)
{
    uint8_t raw[1024], esc[1200];
    uint32_t n = 0, e = 0, i, off, bitbuf = 0, nbits = 0, col = 0;
    uint32_t nl = (uint32_t)strlen(name);
    uint16_t crc;

    raw[n++] = (uint8_t)nl;
    memcpy(raw + n, name, nl); n += nl;
    raw[n++] = 0;                                  /* version */
    memcpy(raw + n, "TEXT", 4); n += 4;
    memcpy(raw + n, "ttxt", 4); n += 4;
    raw[n++] = 0; raw[n++] = 0;                    /* finder flags */
    put32(raw + n, dlen); n += 4;
    put32(raw + n, rlen); n += 4;
    crc = unc_crc16_xmodem(0, raw, (int32_t)n);    /* header CRC */
    raw[n++] = (uint8_t)(crc >> 8); raw[n++] = (uint8_t)crc;
    memcpy(raw + n, data, dlen); n += dlen;
    crc = unc_crc16_xmodem(0, data, (int32_t)dlen);
    raw[n++] = (uint8_t)(crc >> 8); raw[n++] = (uint8_t)crc;
    memcpy(raw + n, rsrc, rlen); n += rlen;
    crc = unc_crc16_xmodem(0, rsrc, (int32_t)rlen);
    raw[n++] = (uint8_t)(crc >> 8); raw[n++] = (uint8_t)crc;

    /* RLE layer: escape 0x90, emit no runs. */
    for (i = 0; i < n; i++) {
        esc[e++] = raw[i];
        if (raw[i] == 0x90) esc[e++] = 0;
    }

    off = (uint32_t)strlen(bh_line);
    memcpy(out, bh_line, off);
    for (i = 0; i < e; i++) {
        bitbuf = (bitbuf << 8) | esc[i];
        nbits += 8;
        while (nbits >= 6) {
            nbits -= 6;
            out[off++] = (uint8_t)bh_alpha[(bitbuf >> nbits) & 0x3F];
            if (++col == 64) { out[off++] = '\n'; col = 0; }
        }
    }
    if (nbits) out[off++] = (uint8_t)bh_alpha[(bitbuf << (6 - nbits)) & 0x3F];
    out[off++] = ':';
    out[off++] = '\n';
    return off;
}

static uint32_t bh_text(uint8_t *out, const char *s)
{
    uint32_t n = (uint32_t)strlen(s);
    memcpy(out, s, n);
    return n;
}

static void test_binhex_multi(void)
{
    /* 0x90 in both payloads: the escape has to survive the round trip,
     * and it is the one byte that can desynchronise a document. */
    static const uint8_t d1[] = { 'h','i',0x90,0x90,'!' };
    static const uint8_t r1[] = { 'R','S','R','C' };
    static const uint8_t d2[] = { 's','e','c','o','n','d' };
    uint8_t arc[8192];
    uint32_t len, one;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_alloc(&al);

    /* --- one document: unchanged behaviour ------------------------- */
    one = bh_synth(arc, "first.txt", d1, sizeof d1, r1, sizeof r1);
    test_make_memio(&io, &m, arc, one);
    CHECK(unc_sniff(&io) == UNC_FORMAT_BINHEX);
    /* Before the banner, 8-bit mail is still mail and a NUL is binary:
     * the probe stops at a NUL (fmt_binhex_probe.c). */
    {
        static uint8_t pre[8192];
        static const char mail[] = "Subject: caf\xe9\n\n";
        uint32_t ml = (uint32_t)(sizeof mail - 1);
        memcpy(pre, mail, ml);
        memcpy(pre + ml, arc, one);
        test_make_memio(&io, &m, pre, ml + one);
        CHECK(unc_sniff(&io) == UNC_FORMAT_BINHEX);
        pre[3] = 0;
        test_make_memio(&io, &m, pre, ml + one);
        CHECK(unc_sniff(&io) != UNC_FORMAT_BINHEX);
        test_make_memio(&io, &m, arc, one);
    }
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_BINHEX, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == sizeof d1 && memcmp(cap.data[0], d1, sizeof d1) == 0);
    CHECK(cap.rlen[0] == sizeof r1 && memcmp(cap.rsrc[0], r1, sizeof r1) == 0);

    /* --- two documents, with a posting's worth of text between ----- */
    len = one;
    len += bh_text(arc + len, "\n--- next part of the digest ---\n"
                              "Content-Type: application/mac-binhex40\n\n");
    len += bh_synth(arc + len, "second.txt", d2, sizeof d2, r1, 0);
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_BINHEX, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2);
    CHECK(cap.status[0] == UNC_OK && cap.status[1] == UNC_OK);
    CHECK(cap.info[0].name_len == 9 && memcmp(cap.info[0].name, "first.txt", 9) == 0);
    CHECK(cap.info[1].name_len == 10 && memcmp(cap.info[1].name, "second.txt", 10) == 0);
    CHECK(cap.dlen[0] == sizeof d1 && memcmp(cap.data[0], d1, sizeof d1) == 0);
    CHECK(cap.dlen[1] == sizeof d2 && memcmp(cap.data[1], d2, sizeof d2) == 0);
    CHECK(cap.rlen[1] == 0);

    /* --- the second document is truncated: per-entry error, and the
     *     first one still arrives ---------------------------------- */
    test_make_memio(&io, &m, arc, len - 12);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_BINHEX, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2);
    CHECK(cap.status[0] == UNC_OK && cap.status[1] == UNC_ERR_TRUNCATED);

    /* --- a banner with no document after it is reported, not
     *     swallowed: taking the first document and exiting 0 is the
     *     defect this loop exists to fix -------------------------- */
    len = one;
    len += bh_text(arc + len, "\n(This file must be converted with BinHex 4.0)\n"
                              "and then the posting was cut off\n");
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_BINHEX, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_FORMAT);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);

    /* --- ONE document posted in several parts: the mail header of the
     *     second posting lands in the middle of the stream, and the
     *     line has to be stepped over. Source for the rule:
     *     reference/macutils/hexbin/hqx.c. Note "From:" — its colon is
     *     the terminator, which is exactly how this used to end the
     *     document early and report it truncated ------------------- */
    {
        uint32_t cut = one / 2, tail;
        uint8_t split[8192];
        uint32_t sl = 0;
        /* Cut the document at a line boundary. */
        while (cut < one && arc[cut] != '\n') cut++;
        cut++;
        memcpy(split, arc, cut);
        sl = cut;
        sl += bh_text(split + sl, "\nFrom: someone\n"
                                  "Subject: first.txt (2/2)\n\n"
                                  "[ append this to part 1 ]\n\n");
        tail = one - cut;
        memcpy(split + sl, arc + cut, tail);
        sl += tail;

        test_make_memio(&io, &m, split, sl);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_BINHEX, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        CHECK(cap.dlen[0] == sizeof d1 && memcmp(cap.data[0], d1, sizeof d1) == 0);
        CHECK(cap.rlen[0] == sizeof r1 && memcmp(cap.rsrc[0], r1, sizeof r1) == 0);
    }
}


/* ------------------------------------------------------------------ */
/* M12: DiskDoubler containers                                        */
/* ------------------------------------------------------------------ */

/* One 'DDAR' entry header, 124 bytes; the payload follows it.
 * Source: reference/XADMaster/XADDiskDoublerParser.m parseArchive. */
static uint32_t ddar_entry(uint8_t *p, const char *name, int isdir, int enddir,
                           uint32_t dlen, uint32_t rlen, int inlineflag)
{
    uint32_t nl = (uint32_t)strlen(name), i;
    for (i = 0; i < 124; i++) p[i] = 0;
    memcpy(p, "DDAR", 4);
    p[8] = (uint8_t)nl;
    memcpy(p + 9, name, nl);
    p[72] = (uint8_t)isdir;
    p[73] = (uint8_t)enddir;
    put32(p + 74, dlen);
    put32(p + 78, rlen);
    memcpy(p + 90, "TEXT", 4);
    memcpy(p + 94, "ttxt", 4);
    p[99] = (uint8_t)(inlineflag ? 0x20 : 0x00);   /* finder flags */
    return 124;
}

/* ------------------------------------------------------------------ */
/* Method 7 (Stac LZS): a written stream, because the two specimens in  */
/* the wild reach neither of the two things worth checking — a match    */
/* longer than the 2048-byte window, and a fork of ODD length, whose    */
/* checksum is NOT complemented.                                        */
/* ------------------------------------------------------------------ */

typedef struct StacBits {
    uint8_t *p;
    uint32_t len;
    int      nbits;
    uint32_t acc;
} StacBits;

/* The stream is stored complemented, so each finished byte is inverted
 * on the way out. Source: XADDiskDoublerParser.m, case 7. */
static void stac_put(StacBits *b, uint32_t v, int n)
{
    int i;
    for (i = n - 1; i >= 0; i--) {
        b->acc = (b->acc << 1) | ((v >> i) & 1u);
        if (++b->nbits == 8) {
            b->p[b->len++] = (uint8_t)(~b->acc & 0xFFu);
            b->nbits = 0;
            b->acc = 0;
        }
    }
}

static void stac_flush(StacBits *b)
{
    while (b->nbits) stac_put(b, 0, 1);
}

/* A match of `length` at `dist`, with the 7-bit distance form and the
 * 4-bit length extension the codec uses past 8. */
static void stac_match(StacBits *b, uint32_t dist, uint32_t length)
{
    uint32_t extra;
    stac_put(b, 1, 1);
    stac_put(b, 1, 1);
    stac_put(b, dist, 7);
    if (length <= 4) {
        stac_put(b, length - 2u, 2);
        return;
    }
    stac_put(b, 3, 2);
    if (length <= 7) {
        stac_put(b, length - 5u, 2);
        return;
    }
    stac_put(b, 3, 2);
    extra = length - 8u;
    while (extra >= 15u) { stac_put(b, 15, 4); extra -= 15u; }
    stac_put(b, extra, 4);
}

static void test_dd_stac(void)
{
    static const char lit[] = "unclassic";
    static const uint32_t NLIT = 9, MATCH = 2100;   /* 2109: odd, > window */
    uint8_t one[4096], want[2109];
    uint8_t sum = 0;
    uint32_t n, i;
    StacBits b;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    static const uint8_t hint[] = "Stac";

    for (i = 0; i < NLIT; i++) want[i] = (uint8_t)(~(uint8_t)lit[i]);
    for (i = NLIT; i < NLIT + MATCH; i++) want[i] = want[i - NLIT];
    for (i = 0; i < NLIT + MATCH; i++) sum ^= want[i];

    for (n = 0; n < 84; n++) one[n] = 0;
    one[0] = 0xAB; one[1] = 0xCD; one[2] = 0x00; one[3] = 0x54;
    put32(one + 4, NLIT + MATCH);              /* datasize  */
    one[20] = 7; one[21] = 0;                  /* data method 7, no rsrc */
    memcpy(one + 32, "TEXT", 4);
    memcpy(one + 36, "ttxt", 4);
    /* The fork is 2109 bytes — odd, so the stored checksum is the plain
     * XOR rather than its complement. */
    one[48] = 0; one[49] = sum;

    /* Six bytes, a chunk count of TWO, eight bytes, then one 16-bit
     * length per chunk: eighteen plus four bytes the codec steps over.
     * Multi-chunk forks are real — the 3.1.2 distribution disk has forks
     * of up to EIGHT chunks and 97,906 bytes, and they decode as one
     * continuous bit stream (DECISIONS.md 2026-08-21, the Salient disk). */
    n = 84;
    for (i = 0; i < 6; i++) one[n++] = 0x11;
    put32(one + n, 2); n += 4;
    for (i = 0; i < 8; i++) one[n++] = 0x22;
    for (i = 0; i < 4; i++) one[n++] = 0x33;

    b.p = one + n; b.len = 0; b.nbits = 0; b.acc = 0;
    for (i = 0; i < NLIT; i++) {
        stac_put(&b, 0, 1);
        stac_put(&b, (uint8_t)lit[i], 8);
    }
    stac_match(&b, NLIT, MATCH);
    /* The end marker is 110000000, a zero SEVEN-bit offset (RFC 1974
     * section 2.5.5). This wrote 1 0 0000000 until 2026-11-09: an
     * eleven-bit offset cut short, which DiskDoubler's own decoder reads
     * to the end of the input and refuses (tools/ddcode/run_ddcode.py). */
    stac_put(&b, 1, 1); stac_put(&b, 1, 1); stac_put(&b, 0, 7);  /* end */
    stac_flush(&b);
    n += b.len;
    put32(one + 8, n - 84u);                   /* datacomp */

    memset(&opt, 0, sizeof opt);   /* the whole struct: a field this list
                                     * does not name is stack garbage otherwise
                                     * (DECISIONS.md 2026-09-04) */
    opt.list_only = 0; opt.test_only = 0;
    opt.name_hint = hint;
    opt.name_hint_len = (uint16_t)(sizeof hint - 1);
    test_make_alloc(&al);
    test_make_memio(&io, &m, one, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_DISKDOUBLER);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == NLIT + MATCH);
    CHECK(memcmp(cap.data[0], want, NLIT + MATCH) == 0);

    /* The checksum is checked, and this is what proves it: one bit of it
     * changed must fail the fork rather than pass it. */
    one[49] ^= 0x01;
    test_make_memio(&io, &m, one, n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
    one[49] ^= 0x01;
}


/* ------------------------------------------------------------------ */
/* Method 2: splay-tree Huffman with one tree per preceding byte.      */
/* The only specimen reachable is 564 bytes on Salient's 3.1.2 disk    */
/* (tools/vmac/ndd.py --specimens), so what the fixtures cannot see is */
/* written by hand here: several contexts, and enough repetition that  */
/* the splay step actually shortens a code. The encoder below is OURS, */
/* so this grades the transcription against the reference rather than  */
/* against the format; the specimen is what grades it against the      */
/* format.                                                             */
/* ------------------------------------------------------------------ */

typedef struct M2Tree {
    uint16_t left[256], right[256];
    uint8_t  parent[512];
} M2Tree;

static void m2_init(M2Tree *t)
{
    int j;
    for (j = 0; j < 256; j++) {
        t->left[j]  = (uint16_t)(j * 2);
        t->right[j] = (uint16_t)(j * 2 + 1);
        t->parent[j * 2] = (uint8_t)j;
        t->parent[j * 2 + 1] = (uint8_t)j;
    }
}

/* The same rotation the decoder performs, so encoder and decoder stay
 * in step; if they did not, nothing would come back. */
static void m2_splay(M2Tree *t, int byte)
{
    int node = byte + 0x100;
    for (;;) {
        int parent = t->parent[node], grand, uncle;
        if (parent == 1) break;
        grand = t->parent[parent];
        uncle = t->left[grand];
        if (uncle == parent) { uncle = t->right[grand]; t->right[grand] = (uint16_t)node; }
        else                 { t->left[grand] = (uint16_t)node; }
        if (t->left[parent] != node) t->right[parent] = (uint16_t)uncle;
        else                         t->left[parent]  = (uint16_t)uncle;
        t->parent[node] = (uint8_t)grand;
        t->parent[uncle] = (uint8_t)parent;
        node = grand;
        if (node == 1) break;
    }
}

typedef struct M2Bits { uint8_t *p; uint32_t len; int nbits; uint32_t acc; } M2Bits;

static void m2_put(M2Bits *b, uint32_t v, int n)
{
    b->acc = (b->acc << n) | (v & ((1u << n) - 1u));
    b->nbits += n;
    while (b->nbits >= 8) {
        b->nbits -= 8;
        b->p[b->len++] = (uint8_t)(b->acc >> b->nbits);
    }
}

static void m2_flush(M2Bits *b)
{
    if (b->nbits) m2_put(b, 0, 8 - b->nbits);
}

/* Walk leaf -> root recording each step, then emit root -> leaf. */
static void m2_emit(M2Bits *b, M2Tree *t, int byte)
{
    uint8_t dir[32];
    int node = byte + 0x100, n = 0, i;
    while (node != 1) {
        int parent = t->parent[node];
        dir[n++] = (uint8_t)(t->right[parent] == node ? 1 : 0);
        node = parent;
    }
    for (i = n - 1; i >= 0; i--) m2_put(b, dir[i], 1);
}

static void test_dd_method2(void)
{
    /* Repeats so that a context is revisited after its tree has moved,
     * and distinct enough that several trees exist at once. */
    static const char text[] =
        "abracadabra abracadabra abracadabra banana bandana bandanna "
        "abracadabra abracadabra banana banana banana";
    const uint32_t NTEXT = (uint32_t)(sizeof text - 1);
    uint8_t one[4096], want[256];
    M2Tree *trees;
    M2Bits b;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    uint32_t n, i, sum = 0;
    int ctx = 0;
    static const uint8_t hint[] = "M2";

    CHECK(NTEXT <= sizeof want);
    /* info1 >= 0x2a with info2's high bit clear, so the DECODED bytes
     * are XORed with 0x5a — the same condition method 1 uses. */
    for (i = 0; i < NTEXT; i++) {
        want[i] = (uint8_t)(text[i] ^ 0x5A);
        sum = (sum + want[i]) & 0xFFFFu;
    }

    trees = (M2Tree *)malloc(256 * sizeof *trees);
    CHECK(trees != NULL);
    for (i = 0; i < 256; i++) m2_init(&trees[i]);

    for (n = 0; n < 84; n++) one[n] = 0;
    one[0] = 0xAB; one[1] = 0xCD; one[2] = 0x00; one[3] = 0x54;
    put32(one + 4, NTEXT);                     /* datasize */
    one[20] = 2; one[21] = 0;                  /* data method 2, no rsrc */
    one[22] = 0x2A;                            /* info1: the XOR applies */
    memcpy(one + 32, "TEXT", 4);
    memcpy(one + 36, "ttxt", 4);
    one[48] = (uint8_t)(sum >> 8); one[49] = (uint8_t)sum;
    one[52] = 0;                               /* info2 */

    b.p = one + 84; b.len = 0; b.nbits = 0; b.acc = 0;
    for (i = 0; i < NTEXT; i++) {
        int byte = (int)(uint8_t)text[i];      /* pre-XOR: what is coded */
        m2_emit(&b, &trees[ctx], byte);
        m2_splay(&trees[ctx], byte);
        ctx = byte;
    }
    m2_flush(&b);
    n = 84 + b.len;
    put32(one + 8, b.len);                     /* datacomp */
    free(trees);

    memset(&opt, 0, sizeof opt);   /* the whole struct: a field this list
                                     * does not name is stack garbage otherwise
                                     * (DECISIONS.md 2026-09-04) */
    opt.list_only = 0; opt.test_only = 0;
    opt.name_hint = hint;
    opt.name_hint_len = (uint16_t)(sizeof hint - 1);
    test_make_alloc(&al);
    test_make_memio(&io, &m, one, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_DISKDOUBLER);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == NTEXT);
    CHECK(memcmp(cap.data[0], want, NTEXT) == 0);

    /* It can fail: one bit of the stored sum must reject the fork. */
    one[49] ^= 0x01;
    test_make_memio(&io, &m, one, n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
    one[49] ^= 0x01;
}


/* ------------------------------------------------------------------ */
/* Methods 3, 4 and 5. No specimen of any of them exists; what grades  */
/* them against the FORMAT is Salient's own 1991 expander, which turned */
/* streams from these same encoders back into the bytes that went in    */
/* (tools/vmac/ddencode.py --expand; DECISIONS.md, methods 3, 4 and 5). */
/* These vectors are that encoder's output, frozen, so the C decoder    */
/* has a regression test the emulator does not have to be booted for.   */
/* ------------------------------------------------------------------ */

static const uint8_t m345_subject[] = {
    0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x61, 0x90, 0x90,
    0x62, 0x63, 0x64, 0x62, 0x63, 0x64, 0x62, 0x63, 0x64, 0x7A, 0x7A, 0x7A,
    0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x7A,
    0x7A, 0x7A, 0x7A, 0x7A, 0x7A, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06,
    0x07, 0x65, 0x6E, 0x64, 0x2E
};

/* RLE90 on 0x90: a run of ten, an escaped literal 0x90 twice, a run of
 * twenty, and bytes that must pass through untouched. No 0x5a XOR. */
static const uint8_t m3_stream[] = {
    0x61, 0x90, 0x0A, 0x90, 0x00, 0x90, 0x00, 0x62, 0x63, 0x64, 0x62, 0x63,
    0x64, 0x62, 0x63, 0x64, 0x7A, 0x90, 0x14, 0x00, 0x01, 0x02, 0x03, 0x04,
    0x05, 0x06, 0x07, 0x65, 0x6E, 0x64, 0x2E
};

/* StuffIt's bit-serialized Huffman tree, then the codes. No 0x5a XOR. */
static const uint8_t m4_stream[] = {
    0x5E, 0x85, 0x8A, 0xC6, 0x20, 0x50, 0x34, 0x12, 0x0A, 0x41, 0xA0, 0xE9,
    0x75, 0x94, 0xB2, 0x32, 0x0B, 0x72, 0x01, 0x01, 0xB0, 0xFF, 0xFF, 0xFF,
    0xFF, 0xAD, 0x44, 0xE4, 0x4E, 0x44, 0xE0, 0x00, 0x00, 0x6E, 0xDF, 0x45,
    0x35, 0x57, 0x65, 0xB7, 0xED, 0x97, 0x00
};

/* A leading tree count of 0, meaning 256 — the only value either
 * expander accepted — then method 2's splay stream. The 0x5a XOR DOES
 * apply here, which is the difference from 3 and 4 that cost a run to
 * find. */
static const uint8_t m5_stream[] = {
    0x00, 0x3B, 0x3B, 0x87, 0xF4, 0x95, 0x95, 0xB8, 0x39, 0x3E, 0x38, 0x98,
    0x95, 0xC0, 0x41, 0x67, 0xFF, 0xF8, 0xB4, 0xB6, 0xB0, 0xB2, 0xBC, 0xBE,
    0xB8, 0xBA, 0x7E, 0x68, 0x7D, 0xBA, 0x00
};

static void dd_one_method(int method, const uint8_t *stream, uint32_t slen)
{
    uint8_t one[256];
    uint32_t n, i, sum = 0;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    static const uint8_t hint[] = "M345";

    for (i = 0; i < sizeof m345_subject; i++)
        sum = (sum + m345_subject[i]) & 0xFFFFu;

    for (n = 0; n < 84; n++) one[n] = 0;
    one[0] = 0xAB; one[1] = 0xCD; one[2] = 0x00; one[3] = 0x54;
    put32(one + 4, (uint32_t)sizeof m345_subject);
    put32(one + 8, slen);
    one[20] = (uint8_t)method; one[21] = 0;
    one[22] = 0x2A;                            /* info1: the XOR rule fires */
    memcpy(one + 32, "TEXT", 4);
    memcpy(one + 36, "ttxt", 4);
    one[48] = (uint8_t)(sum >> 8); one[49] = (uint8_t)sum;
    memcpy(one + 84, stream, slen);
    n = 84 + slen;

    memset(&opt, 0, sizeof opt);   /* the whole struct: a field this list
                                     * does not name is stack garbage otherwise
                                     * (DECISIONS.md 2026-09-04) */
    opt.list_only = 0; opt.test_only = 0;
    opt.name_hint = hint;
    opt.name_hint_len = (uint16_t)(sizeof hint - 1);
    test_make_alloc(&al);
    test_make_memio(&io, &m, one, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_DISKDOUBLER);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == sizeof m345_subject);
    CHECK(memcmp(cap.data[0], m345_subject, sizeof m345_subject) == 0);

    /* It can fail: one bit of the stored sum must reject the fork. */
    one[49] ^= 0x01;
    test_make_memio(&io, &m, one, n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
}

static void test_dd_methods345(void)
{
    dd_one_method(3, m3_stream, (uint32_t)sizeof m3_stream);
    dd_one_method(4, m4_stream, (uint32_t)sizeof m4_stream);
    dd_one_method(5, m5_stream, (uint32_t)sizeof m5_stream);
}

/* Method 10 (DDn) with symbols its shifts cannot take. A code of up to
 * 256 symbols drives `(2 + (slot & 1)) << (slot / 2 - 1)` for an
 * offset slot and `1 << (code - 128)` for a literal run; slot 255 and
 * length code 200 shift by 126 and 72, which is undefined behaviour
 * the sanitizer build stops on. Each block is one symbol, coded as the
 * only length-1 entry of a zero-coded table (the code head is
 * docs/formats/diskdoubler-dd.md's; the block header's last byte is
 * the XOR of the 21 before it). */
static int dd_blk_status(int method, const uint8_t *stream, uint32_t slen)
{
    uint8_t one[160];
    uint32_t n;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    static const uint8_t hint[] = "DDN";

    for (n = 0; n < 84; n++) one[n] = 0;
    one[0] = 0xAB; one[1] = 0xCD; one[2] = 0x00; one[3] = 0x54;
    put32(one + 4, 1);                         /* one byte out */
    put32(one + 8, slen);
    one[20] = (uint8_t)method;
    memcpy(one + 32, "TEXT", 4);
    memcpy(one + 36, "ttxt", 4);
    memcpy(one + 84, stream, slen);
    n = 84 + slen;

    memset(&opt, 0, sizeof opt);
    opt.name_hint = hint;
    opt.name_hint_len = (uint16_t)(sizeof hint - 1);
    test_make_alloc(&al);
    test_make_memio(&io, &m, one, n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1);
    return cap.status[0];
}

static int dd_ddn_status(const uint8_t *stream, uint32_t slen)
{
    return dd_blk_status(10, stream, slen);
}

static void ddn_block_header(uint8_t *h, uint32_t nlit, uint32_t noff,
                             uint32_t lenc, uint32_t litc, uint32_t offc)
{
    int i;
    for (i = 0; i < 22; i++) h[i] = 0;
    put32(h, 1);                               /* uncompsize */
    put16be(h + 4, nlit);
    put16be(h + 6, noff);
    put16be(h + 8, lenc);
    put16be(h + 10, litc);
    put16be(h + 12, offc);
    for (i = 0; i < 21; i++) h[21] ^= h[i];
}

static void test_dd_ddn_shifts(void)
{
    uint8_t s[96];
    uint32_t i;

    /* Offset slot 255: 256 codes, zero-coded, 1-bit lengths; 255 absent
     * bits then present-and-1 for the last; then the symbol (bit 0) and
     * the 126 extra bits it asks for. */
    for (i = 0; i < sizeof s; i++) s[i] = 0;
    ddn_block_header(s, 0, 1, 0, 0, 4 + 33 + 16);
    put32(s + 22, 0xFF04210Cu);   /* 256 codes, 33 B, max 1, 1 bit, zero-coded */
    s[22 + 4 + 31] = 0x01;        /* bit 255: symbol 255 present */
    s[22 + 4 + 32] = 0x80;        /* bit 256: its length, 1 */
    CHECK(dd_ddn_status(s, 22 + 4 + 33 + 16) == UNC_ERR_CORRUPT);

    /* Length code 200, a literal run of 1 << 72. The offset code is one
     * symbol and is never used; one raw literal; then the length code,
     * 201 codes with only the last present. */
    for (i = 0; i < sizeof s; i++) s[i] = 0;
    ddn_block_header(s, 1, 0, 4 + 26 + 1, 1, 4 + 1);
    put32(s + 22, 0x00002108u);   /* 1 code, 1 B, max 1, 1 bit */
    s[26] = 0x80;                 /* its length, 1 */
    s[27] = 'A';                  /* the literal */
    put32(s + 28, 0xC803410Cu);   /* 201 codes, 26 B, max 1, 1 bit, zero-coded */
    s[28 + 4 + 25] = 0xC0;        /* bits 200, 201: symbol 200, length 1 */
    CHECK(dd_ddn_status(s, 22 + 5 + 1 + 31) == UNC_ERR_CORRUPT);

    /* Offset slot 31 with all fourteen extra bits set is 65,536, which
     * offs[] stores as 0; then a match (length code 1) that uses it. A
     * zero distance copied the window byte about to be written. */
    for (i = 0; i < sizeof s; i++) s[i] = 0;
    ddn_block_header(s, 0, 1, 4 + 1 + 1, 0, 4 + 5 + 2);
    put32(s + 22, 0x1F00A10Cu);   /* 32 codes, 5 B, max 1, 1 bit, zero-coded */
    s[26 + 3] = 0x01;             /* bit 31: symbol 31 present */
    s[26 + 4] = 0x80;             /* bit 32: its length, 1 */
    s[31] = 0x7F; s[32] = 0xFE;   /* symbol 31 (bit 0), then 14 ones */
    put32(s + 33, 0x0100210Cu);   /* 2 codes, 1 B, max 1, 1 bit, zero-coded */
    s[37] = 0x60;                 /* 0 absent; 1 present, length 1 */
    CHECK(dd_ddn_status(s, 22 + 11 + 6) == UNC_ERR_CORRUPT);

    /* A block of no literals and no offsets: nothing is allocated for
     * them, and the literals' start was taken as an offset of 0 from the
     * NULL that left — undefined, and stopped on by clang's UBSan
     * (tools/fuzz/ fz_ddn's find, minimised to these 22 zero bytes,
     * 2026-11-04). The header's XOR of nothing is 0, so it parses. */
    memset(s, 0, 22);
    CHECK(dd_ddn_status(s, 22) == UNC_ERR_TRUNCATED);   /* 1 byte declared */

    /* Byte 19 of the block header is the XOR of the block's decoded
     * bytes (fmt_dd.c, dd_ddn_run). One literal 'A' under a one-symbol
     * length code: byte 19 'A' decodes, 'B' is a checksum mismatch. The
     * binary before the check decoded both. */
    for (i = 0; i < sizeof s; i++) s[i] = 0;
    ddn_block_header(s, 1, 0, 4 + 1 + 1, 1, 4 + 1);
    put32(s + 22, 0x00002108u);   /* 1 code, 1 B, max 1, 1 bit */
    s[26] = 0x80;                 /* its length, 1 */
    s[27] = 'A';                  /* the literal */
    put32(s + 28, 0x00002108u);   /* the length code: the same */
    s[32] = 0x80;
    s[33] = 0x00;                 /* symbol 0, a literal, 1 bit */
    s[19] = 'A';
    for (s[21] = 0, i = 0; i < 21; i++) s[21] ^= s[i];
    CHECK(dd_ddn_status(s, 34) == UNC_OK);
    s[19] = 'B';
    for (s[21] = 0, i = 0; i < 21; i++) s[21] ^= s[i];
    CHECK(dd_ddn_status(s, 34) == UNC_ERR_CRC);
}

/* Methods 6 and 9 (ADn): byte 8 of the 12-byte block header is the XOR
 * of the block's compressed bytes (fmt_dd.c, dd_adn). One byte out, as a
 * stored block (the byte itself) and as a coded one (a 0 bit and the
 * eight bits of 'A', 0x20 0x80: XOR 0xA0, not the 'A' it decodes to);
 * the right XOR decodes, any other is UNC_ERR_CRC. The binary before the
 * check decoded both. */
static void test_dd_adn_xor(void)
{
    uint8_t s[14];
    uint32_t j, k, wrong;
    int method;

    for (method = 6; method <= 9; method += 3) {
        for (k = 0; k < 2; k++) {                 /* coded, stored */
            uint32_t n = k ? 1 : 2;
            for (wrong = 0; wrong < 2; wrong++) {
                uint8_t good = k ? 'A' : 0xA0, hx = 0;
                memset(s, 0, sizeof s);
                s[1] = (uint8_t)n;                /* compressed size */
                s[3] = 1;                         /* decoded size */
                s[9] = (uint8_t)k;                /* flags: bit 0 stored */
                s[8] = wrong ? (uint8_t)(good ^ 0x10) : good;
                if (k) s[12] = 'A'; else { s[12] = 0x20; s[13] = 0x80; }
                for (j = 0; j < 11; j++) hx ^= s[j];
                s[11] = hx;
                CHECK(dd_blk_status(method, s, 12 + n) ==
                      (wrong ? UNC_ERR_CRC : UNC_OK));
            }
        }
    }
}


/* ------------------------------------------------------------------ */
/* The 'DDA2' archive walk: a folder, a file with its own 0xABCD0054   */
/* header, and one stored in the archive with none — which is what     */
/* DiskDoubler Pro writes for a file it could not shrink, and what the */
/* reference raises on. Derived from ssokolow/diskdoubler-test-files   */
/* (DECISIONS.md 2026-08-21).                                          */
/* ------------------------------------------------------------------ */

/* The first 46 bytes of a record, common to all three kinds. */
static void dda2_rec(uint8_t *p, uint32_t reclen, uint16_t type,
                     const char *name, uint32_t dirlevel, uint32_t totalsize)
{
    uint32_t nl = (uint32_t)strlen(name), i;
    for (i = 0; i < reclen; i++) p[i] = 0;
    memcpy(p, "DDA2", 4);
    p[4] = (uint8_t)(type >> 8); p[5] = (uint8_t)type;
    p[6] = (uint8_t)nl;
    memcpy(p + 7, name, nl);
    put32(p + 38, dirlevel + 2u);
    put32(p + 42, totalsize);
}

static void test_dd_archive2(void)
{
    uint8_t arc[1024];
    uint32_t len, i, folder, stored;
    uint16_t crc;
    uint8_t dx = 0, rx = 0;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    static const char dat[] = "plain";
    static const char rsc[] = "RSC";

    for (i = 0; i < 5; i++) dx ^= (uint8_t)dat[i];
    for (i = 0; i < 3; i++) rx ^= (uint8_t)rsc[i];

    /* Archive header: 'DDA2' + 58 bytes, CRC-16/XMODEM over the first 60. */
    for (i = 0; i < 62; i++) arc[i] = 0;
    memcpy(arc, "DDA2", 4);
    crc = unc_crc16_xmodem(0, arc, 60);
    arc[60] = (uint8_t)(crc >> 8); arc[61] = (uint8_t)crc;
    len = 62;

    /* A folder at level 0, whose dates live at +54 and +58 — past the 46
     * bytes the walk reads first, so a walk that does not read them again
     * reports whatever was in its buffer. */
    folder = len;
    dda2_rec(arc + len, 88, 0x9000, "folder", 0, 88);
    put32(arc + len + 54, 0xE01AF53Eu);   /* creation     */
    put32(arc + len + 58, 0xE01AF54Eu);   /* modification */
    len += 88;

    /* A file at level 1 stored in the archive: 90-byte record header,
     * then the two raw forks. */
    stored = len;
    dda2_rec(arc + len, 90, 0x1000, "raw.bin", 1, 90 + 5 + 3);
    put32(arc + len + 62, 0x4A504547u);   /* 'JPEG' */
    put32(arc + len + 66, 0x474B4F4Eu);   /* 'GKON' */
    arc[len + 70] = 0x01;                 /* finder flags 0x0100 */
    put32(arc + len + 78, 5);             /* datasize */
    put32(arc + len + 82, 3);             /* rsrcsize */
    arc[len + 86] = dx;
    arc[len + 87] = rx;
    len += 90;
    memcpy(arc + len, dat, 5); len += 5;
    memcpy(arc + len, rsc, 3); len += 3;

    /* A file at level 1 with a header of its own at +56. */
    dda2_rec(arc + len, 56, 0x5000, "own.txt", 1, 56 + 84 + 5 + 3);
    len += 56;
    for (i = 0; i < 84; i++) arc[len + i] = 0;
    arc[len] = 0xAB; arc[len + 1] = 0xCD; arc[len + 2] = 0x00; arc[len + 3] = 0x54;
    put32(arc + len + 4, 5);              /* datasize */
    put32(arc + len + 8, 5);              /* datacomp */
    put32(arc + len + 12, 3);             /* rsrcsize */
    put32(arc + len + 16, 3);             /* rsrccomp */
    memcpy(arc + len + 32, "TEXT", 4);
    memcpy(arc + len + 36, "ttxt", 4);
    len += 84;
    memcpy(arc + len, dat, 5); len += 5;
    memcpy(arc + len, rsc, 3); len += 3;

    /* End of archive. */
    dda2_rec(arc + len, 46, 0xBBBB, "", 1, 46);
    len += 46;

    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_DISKDOUBLER);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 3);
    CHECK(cap.info[0].is_dir == 1);
    CHECK(cap.info[0].name_len == 6 && memcmp(cap.info[0].name, "folder", 6) == 0);
    CHECK(cap.info[0].create_date == 0xE01AF53Eu);
    CHECK(cap.info[0].mod_date == 0xE01AF54Eu);

    CHECK(cap.info[1].name_len == 14 &&
          memcmp(cap.info[1].name, "folder/raw.bin", 14) == 0);
    CHECK(cap.status[1] == UNC_OK);
    CHECK(cap.info[1].type == 0x4A504547u);
    CHECK(cap.info[1].creator == 0x474B4F4Eu);
    CHECK(cap.info[1].finder_flags == 0x0100);
    CHECK(cap.dlen[1] == 5 && memcmp(cap.data[1], dat, 5) == 0);
    CHECK(cap.rlen[1] == 3 && memcmp(cap.rsrc[1], rsc, 3) == 0);

    CHECK(cap.info[2].name_len == 14 &&
          memcmp(cap.info[2].name, "folder/own.txt", 14) == 0);
    CHECK(cap.status[2] == UNC_OK);
    CHECK(cap.info[2].type == 0x54455854u);   /* 'TEXT' */
    CHECK(cap.dlen[2] == 5 && memcmp(cap.data[2], dat, 5) == 0);

    /* The stored record's XOR of each fork is checked, and can fail:
     * one wrong bit in the data fork's is a per-entry CRC error, and the
     * entries around it still come out. */
    arc[stored + 86] ^= 0x01;
    test_make_memio(&io, &m, arc, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 3);
    CHECK(cap.status[1] == UNC_ERR_CRC);
    CHECK(cap.status[2] == UNC_OK);
    arc[stored + 86] ^= 0x01;
    (void)folder;
}


/* ------------------------------------------------------------------ */
/* DiskDoubler `SPLT`: the part header, and the set of one            */
/*                                                                    */
/* The joined sets live in tools/run_segments.py and the real          */
/* specimens in tools/run_ddtf.py. What is here is what neither can    */
/* reach cheaply: the four ways a header is refused, and the lone-part */
/* path, which is the only one that runs without a volume source.      */
/* ------------------------------------------------------------------ */

static uint32_t ddseg_head(uint8_t *p, uint32_t datalen, uint32_t rsrclen,
                           int index, int nparts, uint32_t paylen)
{
    uint32_t i;
    for (i = 0; i < UNC_DDSEG_HEAD; i++) p[i] = 0;
    memcpy(p, "SPLT", 4);
    put32(p + 4, 0x0009BE6u);              /* set identity */
    put32(p + 8, datalen);
    put32(p + 12, rsrclen);
    memcpy(p + 16, "DDA2", 4);
    memcpy(p + 20, "DDAP", 4);
    p[24] = 0x01;                          /* finder flags 0x0100 */
    put32(p + 32, 0xE0364FA6u);            /* modification */
    put32(p + 36, 0xE0364F79u);            /* creation     */
    p[41] = (uint8_t)nparts;
    p[43] = (uint8_t)index;
    put32(p + 44, paylen);
    memcpy(p + 90, "SPLT", 4);
    return UNC_DDSEG_HEAD;
}

/* The part's CRC-16/XMODEM over its payload, at 48. */
static void ddseg_set_crc(uint8_t *part, uint32_t len)
{
    uint16_t pc = unc_crc16_xmodem(0, part + UNC_DDSEG_HEAD,
                                   (int32_t)(len - UNC_DDSEG_HEAD));
    part[48] = (uint8_t)(pc >> 8);
    part[49] = (uint8_t)pc;
}

static void test_ddseg(void)
{
    uint8_t part[512];
    uint32_t len;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    static const char dat[] = "the data fork";
    static const char rsc[] = "RSRC!";

    len = ddseg_head(part, 13, 5, 0, 1, 18);
    memcpy(part + len, dat, 13); len += 13;
    memcpy(part + len, rsc, 5);  len += 5;
    ddseg_set_crc(part, len);

    test_make_memio(&io, &m, part, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_DDSEG);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DDSEG, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    /* The data fork comes FIRST in the stream, which is the opposite of
     * a StuffIt split and the one thing a set of one still proves. */
    CHECK(cap.dlen[0] == 13 && memcmp(cap.data[0], dat, 13) == 0);
    CHECK(cap.rlen[0] == 5 && memcmp(cap.rsrc[0], rsc, 5) == 0);
    CHECK(cap.info[0].type == 0x44444132u);      /* 'DDA2' */
    CHECK(cap.info[0].creator == 0x44444150u);   /* 'DDAP' */
    CHECK(cap.info[0].finder_flags == 0x0100);
    CHECK(cap.info[0].mod_date == 0xE0364FA6u);
    CHECK(cap.info[0].create_date == 0xE0364F79u);
    /* No name is stored anywhere in the format; with no hint from the
     * host there is nothing to call it but something. */
    CHECK(cap.info[0].name_len == 5 &&
          memcmp(cap.info[0].name, "split", 5) == 0);

    /* The stored CRC is held to when the part is read alone, as it is
     * when the part is joined: one flipped payload byte, the first or the
     * last, is a checksum error on the entry. Until 2026-12-25 a part read
     * alone extracted with status ok. */
    part[UNC_DDSEG_HEAD + 3] ^= 0x01;
    test_make_memio(&io, &m, part, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DDSEG, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_CRC);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
    part[UNC_DDSEG_HEAD + 3] ^= 0x01;
    part[UNC_DDSEG_HEAD + 17] ^= 0x01;
    test_make_memio(&io, &m, part, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DDSEG, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_CRC);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
    part[UNC_DDSEG_HEAD + 17] ^= 0x01;

    /* A payload length that is not the two forks' together: the part
     * says it holds 17 bytes of a file of 18, which a set of one cannot: the
     * joiner asks for a second part, so the entry is truncated, as for any
     * set that is short. */
    ddseg_head(part, 13, 5, 0, 1, 17);
    ddseg_set_crc(part, len - 1);
    test_make_memio(&io, &m, part, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DDSEG, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_SEGMENTED);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_TRUNCATED);
    ddseg_head(part, 13, 5, 0, 1, 18);
    ddseg_set_crc(part, len);

    /* Part 1 of TWO is not a file: the count is in the header, so this
     * is the one case in the engine that answers UNC_ERR_SEGMENTED. */
    ddseg_head(part, 13, 5, 0, 2, 18);
    test_make_memio(&io, &m, part, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DDSEG, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_SEGMENTED);
    CHECK(cap.count == 0);

    /* Four refusals. 'SPLT' at offset 0 is four bytes any file could
     * open with; what makes the header a shape is the second copy at
     * 90 and the three fields that have to agree with each other. */
    ddseg_head(part, 13, 5, 0, 1, 18);
    part[92] ^= 0xFF;                      /* the second mark */
    test_make_memio(&io, &m, part, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);

    ddseg_head(part, 13, 5, 0, 0, 18);     /* a set of no parts */
    test_make_memio(&io, &m, part, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);

    ddseg_head(part, 13, 5, 2, 2, 18);     /* part 3 of 2 */
    test_make_memio(&io, &m, part, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);

    ddseg_head(part, 13, 5, 0, 1, 99);     /* one part, holding more than
                                            * the whole file has forks */
    test_make_memio(&io, &m, part, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);

    /* A header that is legal and a FILE that is short: the refusal has
     * to come from the size, which is the only one of the five that
     * cannot be seen in the header alone. */
    ddseg_head(part, 13, 5, 0, 1, 18);
    test_make_memio(&io, &m, part, UNC_DDSEG_HEAD + 10);
    CHECK(unc_sniff(&io) == UNC_FORMAT_DDSEG);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DDSEG, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_SEGMENTED);
}

static void test_diskdoubler(void)
{
    uint8_t arc[1024];
    uint32_t len = 0, i;
    uint16_t crc;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    /* Archive header: 'DDAR' + 74 bytes, CRC-16/XMODEM over the first 76. */
    for (i = 0; i < 78; i++) arc[i] = 0;
    memcpy(arc, "DDAR", 4);
    crc = unc_crc16_xmodem(0, arc, 76);
    arc[76] = (uint8_t)(crc >> 8); arc[77] = (uint8_t)crc;
    len = 78;

    /* A folder, a file stored inline inside it, then the folder's end. */
    len += ddar_entry(arc + len, "folder", 1, 0, 0, 0, 0);
    len += ddar_entry(arc + len, "hello.txt", 0, 0, 11, 4, 1);
    memcpy(arc + len, "hello, fork", 11); len += 11;
    memcpy(arc + len, "RSRC", 4); len += 4;
    len += ddar_entry(arc + len, "", 0, 1, 0, 0, 0);

    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_DISKDOUBLER);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2);
    CHECK(cap.info[0].is_dir == 1);
    CHECK(cap.info[0].name_len == 6 && memcmp(cap.info[0].name, "folder", 6) == 0);
    /* The path is the folder's, joined — the walk tracks depth by the
     * end-of-directory marker, not by re-reading names. */
    CHECK(cap.info[1].name_len == 16 &&
          memcmp(cap.info[1].name, "folder/hello.txt", 16) == 0);
    CHECK(cap.status[1] == UNC_OK);
    CHECK(cap.dlen[1] == 11 && memcmp(cap.data[1], "hello, fork", 11) == 0);
    CHECK(cap.rlen[1] == 4 && memcmp(cap.rsrc[1], "RSRC", 4) == 0);
    CHECK(cap.info[1].type == 0x54455854u);   /* 'TEXT' */

    /* A single compressed file: magic, an 80-byte header, then the forks.
     * It carries no name of its own, so the host's supplies one and the
     * ".dd" suffix comes off. Source: XADDiskDoublerParser.m parse. */
    {
        UncOptions opt;
        static const uint8_t hint[] = "Report.txt.dd";
        uint8_t one[512];
        uint32_t n;
        for (n = 0; n < 84; n++) one[n] = 0;
        one[0] = 0xAB; one[1] = 0xCD; one[2] = 0x00; one[3] = 0x54;
        put32(one + 4, 5);           /* datasize   */
        put32(one + 8, 5);           /* datacomp   */
        put32(one + 12, 3);          /* rsrcsize   */
        put32(one + 16, 3);          /* rsrccomp   */
        one[20] = 0; one[21] = 0;    /* both methods: stored */
        memcpy(one + 32, "TEXT", 4);
        memcpy(one + 36, "ttxt", 4);
        n = 84;
        memcpy(one + n, "plain", 5); n += 5;
        memcpy(one + n, "RSC", 3);   n += 3;
        /* The probe accepts a zero CRC ("really old files"), which keeps
         * this synthetic file honest rather than needing one computed. */
        memset(&opt, 0, sizeof opt);   /* the whole struct: a field this list
                                         * does not name is stack garbage otherwise
                                         * (DECISIONS.md 2026-09-04) */
        opt.list_only = 0; opt.test_only = 0;
        opt.name_hint = hint;
        opt.name_hint_len = (uint16_t)(sizeof hint - 1);
        test_make_memio(&io, &m, one, n);
        CHECK(unc_sniff(&io) == UNC_FORMAT_DISKDOUBLER);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                             &opt) == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        CHECK(cap.info[0].name_len == 10 &&
              memcmp(cap.info[0].name, "Report.txt", 10) == 0);
        CHECK(cap.dlen[0] == 5 && memcmp(cap.data[0], "plain", 5) == 0);
        CHECK(cap.rlen[0] == 3 && memcmp(cap.rsrc[0], "RSC", 3) == 0);
    }

    /* The same file with the 1990 header: **48**, not 84. That long is
     * the magic word 0xABCD and the header's own SIZE, so a header can
     * be shorter than the one every corpus file has — it ends before
     * the checksums at +48 — and the forks begin where it says they do.
     * Stored forks, so this tests the container and no codec; what
     * grades the BYTES is a file DiskDoubler ß05 wrote under emulation,
     * against the bytes it was given (`diskdoubler.py --beta-verify`).
     * Source: docs/formats/diskdoubler-container.md, "The header size,
     * and the 1990 header". */
    {
        UncOptions opt;
        static const uint8_t hint[] = "Subject";
        uint8_t one[512];
        uint32_t n;
        for (n = 0; n < 48; n++) one[n] = 0;
        one[0] = 0xAB; one[1] = 0xCD; one[2] = 0x00; one[3] = 0x30;
        put32(one + 4, 5);           /* datasize   */
        put32(one + 8, 5);           /* datacomp   */
        put32(one + 12, 3);          /* rsrcsize   */
        put32(one + 16, 3);          /* rsrccomp   */
        one[20] = 0; one[21] = 0;    /* both methods: stored */
        one[22] = 0x1F;              /* info1, the 1990 version byte */
        memcpy(one + 32, "TEXT", 4);
        memcpy(one + 36, "ttxt", 4);
        n = 48;
        memcpy(one + n, "plain", 5); n += 5;
        memcpy(one + n, "RSC", 3);   n += 3;
        memset(&opt, 0, sizeof opt);
        opt.name_hint = hint;
        opt.name_hint_len = (uint16_t)(sizeof hint - 1);
        test_make_memio(&io, &m, one, n);
        /* There is no header CRC below +82 to check, so the sniffer's
         * test is the two length pairs — the rule ß05's own validator
         * applies. A fork claiming to compress to more than it started
         * as is not one of these files. */
        CHECK(unc_sniff(&io) == UNC_FORMAT_DISKDOUBLER);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                             &opt) == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
        /* No ".dd" to strip: that version compresses in place. */
        CHECK(cap.info[0].name_len == 7 &&
              memcmp(cap.info[0].name, "Subject", 7) == 0);
        CHECK(cap.dlen[0] == 5 && memcmp(cap.data[0], "plain", 5) == 0);
        CHECK(cap.rlen[0] == 3 && memcmp(cap.rsrc[0], "RSC", 3) == 0);
        CHECK(cap.info[0].type == 0x54455854u);   /* 'TEXT' */

        /* Two values, not a range, and these are the controls that say
         * so. 47 is below the floor that version's own validator
         * enforces; 60 is a size it WOULD accept and for which no
         * specimen exists, so nothing here guesses what would sit in
         * the twelve bytes between. Both are UNKNOWN. */
        one[3] = 0x2F;
        test_make_memio(&io, &m, one, n);
        CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
        one[3] = 0x3C;
        test_make_memio(&io, &m, one, n);
        CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
        one[3] = 0x30;
    }

    /* A corrupt header CRC is not a DiskDoubler archive at all. */
    arc[76] ^= 0xFF;
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    arc[76] ^= 0xFF;

    test_dd_stac();
    test_dd_method2();
    test_dd_methods345();
    test_dd_ddn_shifts();
    test_dd_adn_xor();
    test_dd_archive2();
    test_ddseg();
}


/* ------------------------------------------------------------------ */
/* SuperDisk!'s SINGLE-FILE container: no record stream, a fixed header */
/* and then the same block chains, data fork first. Built here with     */
/* STORED blocks so the header, the fork split and the metadata are     */
/* tested without a codec; the five specimens Alysis's own control      */
/* panel wrote are what grade the codec (DECISIONS.md 2026-08-22).      */
/* ------------------------------------------------------------------ */

static void test_superdisk_single(void)
{
    static const uint8_t want_d[20] = {
        'a','u','t','o','-','e','x','p','a','n','d','i','n','g',' ',
        'f','i','l','e','.'
    };
    static const uint8_t want_r[8] = { 1, 2, 3, 4, 250, 251, 252, 253 };
    uint8_t one[128];
    uint32_t n;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    static const uint8_t hint[] = "SD";

    for (n = 0; n < sizeof one; n++) one[n] = 0;
    put32(one + 0, 28);                        /* total = data + rsrc */
    put32(one + 4, 20);
    put32(one + 8, 8);
    memcpy(one + 12, "TEXT", 4);
    memcpy(one + 16, "ttxt", 4);
    one[20] = 0x12; one[21] = 0x34;            /* Finder flags */
    put32(one + 22, 0xA1C2FC80u);              /* creation */
    put32(one + 26, 0xABEACA80u);              /* modification */
    one[30] = 4;
    memcpy(one + 31, "Test", 4);
    one[35] = 0xAA;                            /* the pad to an even body */
    n = 36;
    /* A stored block: bit 15, and the low bits are the block's whole
     * length including these two, so ulen is that minus two. */
    one[n++] = 0x80; one[n++] = 20 + 2;
    memcpy(one + n, want_d, 20); n += 20;
    one[n++] = 0x80; one[n++] = 8 + 2;
    memcpy(one + n, want_r, 8); n += 8;

    memset(&opt, 0, sizeof opt);   /* the whole struct: a field this list
                                     * does not name is stack garbage otherwise
                                     * (DECISIONS.md 2026-09-04) */
    opt.list_only = 0; opt.test_only = 0;
    opt.name_hint = hint;
    opt.name_hint_len = (uint16_t)(sizeof hint - 1);
    test_make_alloc(&al);
    test_make_memio(&io, &m, one, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SUPERDISK);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SUPERDISK, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 20);
    CHECK(memcmp(cap.data[0], want_d, 20) == 0);
    CHECK(cap.rlen[0] == 8);
    CHECK(memcmp(cap.rsrc[0], want_r, 8) == 0);

    /* `total == data + rsrc` is what tells this container from an
     * archive whose first eight bytes nobody reads. Break it and the
     * sniffer must not claim the file. */
    put32(one + 0, 29);
    test_make_memio(&io, &m, one, n);
    CHECK(unc_sniff(&io) != UNC_FORMAT_SUPERDISK);
    put32(one + 0, 28);
}



/* ------------------------------------------------------------------ */
/* StuffIt SpaceSaver — the container, the stream ORDER, Alg 4 and     */
/* the preset dictionary.                                              */
/*                                                                     */
/* Built here rather than from a fixture: SpaceSaver has never been    */
/* made to compress anything on this machine, so there is no specimen  */
/* of any kind (OPEN_ITEMS.md). These test what the header says and    */
/* what the bit stream means; they cannot say that a real SpaceSaver   */
/* file is laid out this way. What they DO grade honestly is the       */
/* refusal: a stream that reaches into the preset dictionary without   */
/* one must fail rather than decode to something wrong.                */
/* ------------------------------------------------------------------ */

static void ss_head3(uint8_t *h, uint32_t dclen, uint32_t dulen,
                     uint32_t doff, uint8_t dmethod,
                     uint32_t rclen, uint32_t rulen,
                     uint32_t roff, uint8_t rmethod)
{
    memset(h, 0, 84);
    memcpy(h + 0, "SIT!", 4);
    memcpy(h + 4, "DFD3", 4);
    put32(h + 8, 3);
    put32(h + 12, 84);
    put32(h + 16, 0x41);
    put32(h + 20, dclen); put32(h + 24, dulen); put32(h + 28, doff);
    h[32] = 0; h[33] = dmethod;
    put32(h + 36, rclen); put32(h + 40, rulen); put32(h + 44, roff);
    h[48] = 0; h[49] = rmethod;
    memcpy(h + 52, "TEXT", 4);
    memcpy(h + 56, "ttxt", 4);
    h[60] = 0x40; h[61] = 0x00;              /* isInvisible, restored */
}

/* ------------------------------------------------------------------ */
/* SpaceSaver                                                          */
/* ------------------------------------------------------------------ */

static void test_spacesaver(void)
{
    static const uint8_t want_d[12] = "data fork!!";
    static const uint8_t want_r[6]  = { 9, 8, 7, 6, 5, 4 };
    static const uint8_t hint[] = "Report.txt";
    uint8_t f[128];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;

    /* mCompressFile @0x5538 gives offset 84 to the LARGER fork, so the
     * records stay data-then-resource while the streams do not. Here
     * the resource stream comes first, which only the offsets say. */
    memset(f, 0, sizeof f);
    ss_head3(f, 11, 11, 84 + 6, 0, 6, 6, 84, 0);
    memcpy(f + 84, want_r, 6);
    memcpy(f + 84 + 6, want_d, 11);

    memset(&opt, 0, sizeof opt);
    opt.name_hint = hint;
    opt.name_hint_len = (uint16_t)(sizeof hint - 1);
    test_make_alloc(&al);
    test_make_memio(&io, &m, f, 84 + 17);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SPACESAVER);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SPACESAVER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 11 && memcmp(cap.data[0], want_d, 11) == 0);
    CHECK(cap.rlen[0] == 6 && memcmp(cap.rsrc[0], want_r, 6) == 0);
    CHECK(cap.info[0].type == 0x54455854u);          /* 'TEXT' */
    CHECK(cap.info[0].creator == 0x74747874u);       /* 'ttxt' */
    CHECK(cap.info[0].finder_flags == 0x4000);
    /* The name is the host's, whole: SpaceSaver adds no extension, so
     * ".txt" is part of it. */
    CHECK(cap.info[0].name_len == 10);
    CHECK(memcmp(cap.info[0].name, "Report.txt", 10) == 0);

    /* Version 1 and 2 put the same things elsewhere; UpdateSSHeader
     * @0x6520 is the map, and the data fork's stream came first. */
    memset(f, 0, sizeof f);
    memcpy(f + 0, "SIT!", 4);
    memcpy(f + 4, "DFD3", 4);
    put32(f + 8, 2);
    put32(f + 16, 0x41);
    f[21] = 0;                                   /* the method, both forks */
    put32(f + 24, 11); put32(f + 32, 11);        /* data: clen, ulen */
    put32(f + 28, 6);  put32(f + 36, 6);         /* rsrc: clen, ulen */
    memcpy(f + 40, "TEXT", 4);
    memcpy(f + 44, "ttxt", 4);
    f[48] = 0x40;
    memcpy(f + 84, want_d, 11);
    memcpy(f + 84 + 11, want_r, 6);
    test_make_memio(&io, &m, f, 84 + 17);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SPACESAVER);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SPACESAVER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 11 && memcmp(cap.data[0], want_d, 11) == 0);
    CHECK(cap.rlen[0] == 6 && memcmp(cap.rsrc[0], want_r, 6) == 0);
    CHECK(cap.info[0].finder_flags == 0x4000);

    /* 'SIT!' alone is StuffIt's magic; it is the second long that makes
     * this format, and neither probe may claim the other's file. */
    memcpy(f + 4, "rLau", 4);
    test_make_memio(&io, &m, f, 84 + 17);
    CHECK(unc_sniff(&io) != UNC_FORMAT_SPACESAVER);
    memcpy(f + 4, "DFD3", 4);
}

/* One block, wbits 8: three literals, a match of 6 at distance 3, then
 * three more literals — "abcabcabcXYZ". Assembled bit by bit against
 * `CMod 21` @0x462: flag bit first, LSB of each byte first, a match's
 * length field biased by four. */
static const uint8_t ss_alg4_vec[] = {
    0x01, 0x00, 0x08,                    /* one block, 256-byte window */
    0x0f, 0x00, 0x00,                    /* clen, header included      */
    0x0c, 0x00, 0x00,                    /* ulen                       */
    0xc3, 0x8a, 0x1d, 0x23, 0x06, 0x62, 0xcd, 0xaa, 0x05
};

static void test_spacesaver_alg4(void)
{
    static const uint8_t want[12] = "abcabcabcXYZ";
    static const uint8_t hint[] = "Squeezed";
    uint8_t f[160];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    uint32_t n = (uint32_t)sizeof ss_alg4_vec;

    memset(f, 0, sizeof f);
    ss_head3(f, n, 12, 84, 4, 0, 0, 0, 0);
    memcpy(f + 84, ss_alg4_vec, n);

    memset(&opt, 0, sizeof opt);
    opt.name_hint = hint;
    opt.name_hint_len = (uint16_t)(sizeof hint - 1);
    test_make_alloc(&al);
    test_make_memio(&io, &m, f, 84 + n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SPACESAVER);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SPACESAVER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 12 && memcmp(cap.data[0], want, 12) == 0);

    /* bit 7 of the method byte only says WHICH BUILD of the module
     * wrote the stream (@0x578e masks it off); the bits are the same. */
    f[33] = 0x84;
    test_make_memio(&io, &m, f, 84 + n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SPACESAVER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 12 && memcmp(cap.data[0], want, 12) == 0);
    f[33] = 4;

    /* A method this engine has never heard of must still SNIFF as
     * SpaceSaver — naming the format is what saves the user from
     * *unknown* — and fail on the entry rather than on the file. */
    f[33] = 9;
    test_make_memio(&io, &m, f, 84 + n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SPACESAVER);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SPACESAVER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_UNSUPPORTED);
    CHECK(cap.dlen[0] == 0);

    /* A method no version of SpaceSaver ever wrote is declined per
     * ENTRY, not per archive: the entry is still named and its sizes
     * still reported. Methods 0..4 all decode as of 2026-08-25
     * (FORMATS.md), so this is method 5 — reserved, and refused. */
    f[33] = 5;
    test_make_memio(&io, &m, f, 84 + n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SPACESAVER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_UNSUPPORTED);
    CHECK(cap.info[0].data_size == 12);
    f[33] = 4;
}

/* The preset dictionary: which one, and who chooses it. @0x280 loads the
 * window from a 'PrAm' resource before the first output byte, and the
 * fork record's byte at +12 says which. Both tables are built in
 * (ss_dict.h), and a caller may override the choice.
 *
 * The stream here is one token: a match of 10 at distance 10, entirely
 * inside the dictionary, so its output IS the dictionary's last ten
 * bytes and nothing of the file's own. */
static void test_spacesaver_preset(void)
{
    static const uint8_t preset[10] = "0123456789";
    static const uint8_t hint[] = "Squeezed";
    static const uint8_t vec[] = {
        0x01, 0x00, 0x08,
        0x08, 0x00, 0x00,
        0x0a, 0x00, 0x00,
        0x8c, 0x02
    };
    uint8_t f[160], builtin[10];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    uint32_t n = (uint32_t)sizeof vec;

    memset(f, 0, sizeof f);
    ss_head3(f, n, 10, 84, 4, 0, 0, 0, 0);
    memcpy(f + 84, vec, n);

    memset(&opt, 0, sizeof opt);
    opt.name_hint = hint;
    opt.name_hint_len = (uint16_t)(sizeof hint - 1);
    test_make_alloc(&al);

    /* No caller table: the built-in one is used, and the ten bytes are
     * ITS tail — whatever they are, they are not the file's. */
    test_make_memio(&io, &m, f, 84 + n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SPACESAVER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 10);
    memcpy(builtin, cap.data[0], 10);

    /* A caller's table overrides it, and the same stream then decodes to
     * the caller's bytes instead. Both cannot be true of one decoder
     * that ignores one of them. */
    opt.preset = preset;
    opt.preset_len = (uint32_t)sizeof preset;
    test_make_memio(&io, &m, f, 84 + n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SPACESAVER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 10 && memcmp(cap.data[0], preset, 10) == 0);
    CHECK(memcmp(builtin, preset, 10) != 0);
    opt.preset = NULL;
    opt.preset_len = 0;

    /* Record byte +12 selects the table. Index 1 is the other 'PrAm'
     * and is four spaces, so the same stream cannot decode at all — it
     * reaches ten bytes back into a four-byte history. */
    f[32] = 1;
    test_make_memio(&io, &m, f, 84 + n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SPACESAVER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] != UNC_OK);
    CHECK(cap.dlen[0] == 0);

    /* And a table this build does not have is refused rather than
     * decoded with the wrong one. */
    f[32] = 7;
    test_make_memio(&io, &m, f, 84 + n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SPACESAVER, &io, &sk, &al, NULL,
                         &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_UNSUPPORTED);
    CHECK(cap.dlen[0] == 0);
    f[32] = 0;
}

/* ------------------------------------------------------------------ */
/* Compact Pro segments: the one field an indexless segment can be    */
/* held to (src/fmt_cptseg.c)                                          */
/*                                                                     */
/* A middle segment is a chunk of compressed data with an 8-byte hat,  */
/* so the probe is deliberately weak. It was weak enough to claim a    */
/* file from another format: `Read First.PKG`, a real AppleLink        */
/* package, is 01 01 00 00 with a zero index and sniffed as a first    */
/* segment until 2026-09-26. The header below is that file's, byte for */
/* byte; the specimen is fetched, not committed.                       */
/* ------------------------------------------------------------------ */
static void test_cptseg_probe(void)
{
    uint8_t seg[64];
    MemIO m;
    UncIO io;
    UncSegmentDesc desc;
    int i;

    /* A first segment as Compact Pro writes one: volume 1, no index,
     * and the identity edu3's real four-part set carries. */
    for (i = 0; i < (int)sizeof seg; i++) seg[i] = (uint8_t)(i * 7 + 3);
    seg[0] = 0x01; seg[1] = 0x01; seg[2] = 0xab; seg[3] = 0x78;
    seg[4] = seg[5] = seg[6] = seg[7] = 0x00;
    test_make_memio(&io, &m, seg, sizeof seg);
    CHECK(unc_cptseg_probe(seg, sizeof seg, &io) == UNC_FORMAT_CPTSEG);

    /* A middle segment of the same set. */
    seg[1] = 0x03;
    test_make_memio(&io, &m, seg, sizeof seg);
    CHECK(unc_cptseg_probe(seg, sizeof seg, &io) == UNC_FORMAT_CPTSEG);

    /* The AppleLink package. Zero identity and zero index: there is no
     * Compact Pro fact anywhere in the file, and the probe must not
     * invent one. */
    seg[1] = 0x01; seg[2] = 0x00; seg[3] = 0x00;
    test_make_memio(&io, &m, seg, sizeof seg);
    CHECK(unc_cptseg_probe(seg, sizeof seg, &io) == UNC_FORMAT_UNKNOWN);
    test_make_memio(&io, &m, seg, sizeof seg);
    CHECK(unc_cptseg_describe(&io, &desc) == UNC_ERR_FORMAT);

    /* Volume 0 does not exist, identity or no identity. */
    seg[1] = 0x00; seg[2] = 0xab; seg[3] = 0x78;
    test_make_memio(&io, &m, seg, sizeof seg);
    CHECK(unc_cptseg_probe(seg, sizeof seg, &io) == UNC_FORMAT_UNKNOWN);

    /* The describe walk agrees with the probe on the file it accepts,
     * and reports the identity as the set fingerprint. */
    seg[1] = 0x02;
    test_make_memio(&io, &m, seg, sizeof seg);
    CHECK(unc_cptseg_describe(&io, &desc) == UNC_OK);
    CHECK(desc.fp[0] == 0xab && desc.fp[1] == 0x78);
    CHECK(desc.part == 2 && desc.nparts == 0);
}

/* ------------------------------------------------------------------ */
/* Apple Backup: a set of disks read in addressed mode (src/fmt_abk.c) */
/*                                                                    */
/* Three small disks in the format's layout: a folder, a file, a file  */
/* whose resource fork runs from disk 1 into disk 2, one more on each   */
/* of disks 2 and 3. Then the set with a disk missing, with a damaged   */
/* item, and with a fork out of order. The real disks are graded by    */
/* tests/harness/run_abk.py; these pin what each verdict is.                   */
/* ------------------------------------------------------------------ */
#define ABKT_DISK 0x1000u
static void abkt_disk(uint8_t *d, int n, int tot, uint32_t stamp,
                      uint32_t used)
{
    memset(d, 0, ABKT_DISK);
    put16be(d, 0x0103);
    memcpy(d + 2, "CMWL", 4);
    put16be(d + 6, (uint32_t)n);
    put16be(d + 8, (uint32_t)tot);
    unc_put_u32be(d + 0x0A, stamp);
    unc_put_u32be(d + 0x0E, stamp);
    d[0x12] = 2; d[0x13] = 'H'; d[0x14] = 'D';
    unc_put_u32be(d + 0x32, ABKT_DISK);
    unc_put_u32be(d + 0x36, used);
}

/* An item at `off`; returns where its forks start. */
static uint32_t abkt_item(uint8_t *d, uint32_t off, int start, int part,
                          const char *path, int folder, uint32_t dl,
                          uint32_t rl, uint32_t dh, uint32_t rh,
                          uint32_t stamp)
{
    uint8_t *h = d + off;
    uint32_t plen = (uint32_t)strlen(path);
    put16be(h, 0x0103);
    memcpy(h + 2, "RLDW", 4);
    put16be(h + 6, (uint32_t)start);
    unc_put_u32be(h + 8, stamp);
    unc_put_u32be(h + 0x0C, off);
    put16be(h + 0x30, (uint32_t)part);
    h[0x32] = folder ? 0x80 : 0;
    h[0x33] = 1;
    if (!folder) { memcpy(h + 0x34, "TEXTttxt", 8); h[0x54] = 1; }
    unc_put_u32be(h + 0x56, 0xA0000001u);
    unc_put_u32be(h + 0x5A, 0xA0000002u);
    unc_put_u32be(h + 0x5E, dl);
    unc_put_u32be(h + 0x62, rl);
    unc_put_u32be(h + 0x66, dh);
    unc_put_u32be(h + 0x6A, rh);
    put16be(h + 0x6E, plen);
    memcpy(h + 0x70, path, plen);
    return off + 0x70 + plen;
}

static void abkt_fill(uint8_t *d, uint32_t at, uint32_t n, uint32_t from)
{
    uint32_t i;
    for (i = 0; i < n; i++) d[at + i] = (uint8_t)((from + i) * 7 + 1);
}

static int abkt_same(const uint8_t *p, uint32_t n, uint32_t from)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (p[i] != (uint8_t)((from + i) * 7 + 1)) return 0;
    return 1;
}

static uint8_t abkt_d[3][ABKT_DISK];

/* The set: disk 1 holds "F" (a folder), "F:a" (10 data, 5 rsrc) and the
 * first 100 of "F:b"'s 250 rsrc bytes after its 300 data bytes; disk 2
 * the other 150 and "c"; disk 3 "d". */
static void abkt_build(uint32_t stamp)
{
    uint32_t f;
    abkt_disk(abkt_d[0], 1, 3, stamp, 0xC00);
    abkt_item(abkt_d[0], 0x600, 1, 1, "F", 1, 0, 0, 0, 0, stamp);
    f = abkt_item(abkt_d[0], 0x800, 1, 1, "F:a", 0, 10, 5, 10, 5, stamp);
    abkt_fill(abkt_d[0], f, 15, 0);
    f = abkt_item(abkt_d[0], 0xA00, 1, 1, "F:b", 0, 300, 250, 300, 100,
                  stamp);
    /* Room for exactly what is put there: the disk ends at 0xC00 + 0x200. */
    abkt_fill(abkt_d[0], f, 400, 1000);
    unc_put_u32be(abkt_d[0] + 0x36, f + 400);
    abkt_disk(abkt_d[1], 2, 3, stamp, 0);
    f = abkt_item(abkt_d[1], 0x600, 1, 2, "F:b", 0, 300, 250, 0, 150, stamp);
    abkt_fill(abkt_d[1], f, 150, 1400);
    f = abkt_item(abkt_d[1], 0x800, 2, 1, "c", 0, 7, 0, 7, 0, stamp);
    abkt_fill(abkt_d[1], f, 7, 2000);
    unc_put_u32be(abkt_d[1] + 0x36, f + 7);
    abkt_disk(abkt_d[2], 3, 3, stamp, 0);
    f = abkt_item(abkt_d[2], 0x600, 3, 1, "d", 0, 4, 0, 4, 0, stamp);
    abkt_fill(abkt_d[2], f, 4, 3000);
    unc_put_u32be(abkt_d[2] + 0x36, f + 4);
}

static int abkt_run(int missing, CapSink *cap)
{
    SegParts sp;
    UncVolumeSource vs;
    UncSegmentDesc desc;
    UncSink sk = {0};
    UncAlloc al;
    MemIO m;
    UncIO io;
    void *scratch;
    int r, k;

    for (k = 0; k < 3; k++) {
        test_make_memio(&io, &m, abkt_d[k], ABKT_DISK);
        if (unc_segment_describe(&io, &desc) == UNC_OK) break;
    }
    memset(&sp, 0, sizeof sp);
    for (k = 0; k < 3; k++) { sp.part[k] = abkt_d[k]; sp.len[k] = ABKT_DISK; }
    sp.nparts = 3;
    sp.missing = missing;
    memset(&vs, 0, sizeof vs);
    vs.ctx = &sp; vs.need = segsrc_need;
    scratch = malloc(unc_segment_scratch_size());
    test_make_alloc(&al);
    cap_make(&sk, cap);
    r = unc_extract_segments(&desc, &vs, scratch, &sk, &al, NULL, NULL);
    free(scratch);
    return r;
}

static void test_abk(void)
{
    uint8_t head[512];
    MemIO m;
    UncIO io;
    UncSegmentDesc desc;
    CapSink cap;

    abkt_build(0x11223344u);

    /* --- the probe, the sniff and the set's identity ---------------- */
    test_make_memio(&io, &m, abkt_d[1], ABKT_DISK);
    CHECK(unc_abk_probe(abkt_d[1], 512, &io) == UNC_FORMAT_ABK);
    test_make_memio(&io, &m, abkt_d[1], ABKT_DISK);
    CHECK(unc_sniff(&io) == UNC_FORMAT_ABK);
    /* Compact Pro's describe would take this disk (byte 0 is 1, the
     * longword at 4 is not 0), so the order is the test. */
    test_make_memio(&io, &m, abkt_d[1], ABKT_DISK);
    CHECK(unc_segment_describe(&io, &desc) == UNC_OK);
    CHECK(desc.scheme == UNC_FORMAT_ABK);
    CHECK(desc.part == 2 && desc.nparts == 3);
    CHECK(desc.fp[0] == 0x11 && desc.fp[3] == 0x44 && desc.fp[4] == 0);
    CHECK(desc.name_len == 2 && desc.name[0] == 'H' && desc.name[2] == 0);
    CHECK(unc_segment_match(&desc, abkt_d[2], 512) == 3);
    memcpy(head, abkt_d[2], 512);
    head[0x0D] ^= 1;                                  /* another backup */
    CHECK(unc_segment_match(&desc, head, 512) == 0);
    memcpy(head, abkt_d[2], 512);
    put16be(head + 8, 4);                             /* another count */
    CHECK(unc_segment_match(&desc, head, 512) == 0);

    /* Refused: each of the probe's facts in turn. */
    memcpy(head, abkt_d[0], 512); head[3] = 'X';
    test_make_memio(&io, &m, head, 512);
    CHECK(unc_abk_probe(head, 512, &io) == UNC_FORMAT_UNKNOWN);
    memcpy(head, abkt_d[0], 512); put16be(head + 6, 0);
    CHECK(unc_abk_probe(head, 512, &io) == UNC_FORMAT_UNKNOWN);
    memcpy(head, abkt_d[0], 512); put16be(head + 6, 4);
    CHECK(unc_abk_probe(head, 512, &io) == UNC_FORMAT_UNKNOWN);
    memcpy(head, abkt_d[0], 512); unc_put_u32be(head + 0x36, ABKT_DISK + 1);
    CHECK(unc_abk_probe(head, 512, &io) == UNC_FORMAT_UNKNOWN);
    {
        static uint8_t d[ABKT_DISK];
        memcpy(d, abkt_d[0], ABKT_DISK);
        d[0x605] = 'X';                               /* no 'RLDW' at 0x600 */
        test_make_memio(&io, &m, d, ABKT_DISK);
        CHECK(unc_abk_probe(d, 512, &io) == UNC_FORMAT_UNKNOWN);
    }

    /* --- the whole set ------------------------------------------- */
    CHECK(abkt_run(0, &cap) == UNC_OK);
    CHECK(cap.count == 5);
    CHECK(cap.info[0].is_dir && cap.status[0] == UNC_OK);
    CHECK(cap.info[1].name_len == 3 && memcmp(cap.info[1].name, "F/a", 3) == 0);
    CHECK(cap.info[1].type == 0x54455854u && cap.info[1].locked == UNC_LOCK_YES);
    CHECK(cap.info[1].mod_date == 0xA0000002u);
    CHECK(cap.dlen[1] == 10 && abkt_same(cap.data[1], 10, 0));
    CHECK(cap.rlen[1] == 5 && abkt_same(cap.rsrc[1], 5, 10));
    /* The resource fork across the cut, in one entry. */
    CHECK(cap.status[2] == UNC_OK && cap.info[2].rsrc_size == 250);
    CHECK(cap.dlen[2] == 300 && abkt_same(cap.data[2], 300, 1000));
    CHECK(cap.rlen[2] == 250 && abkt_same(cap.rsrc[2], 250, 1300));
    CHECK(cap.status[3] == UNC_OK && abkt_same(cap.data[3], 7, 2000));
    CHECK(cap.status[4] == UNC_OK && abkt_same(cap.data[4], 4, 3000));

    /* --- disk 2 not to be had: "F:b" ends there, "c" with it; disk 3
     * still comes out, and the set says what it lacked ------------- */
    CHECK(abkt_run(2, &cap) == UNC_ERR_SEGMENTED);
    CHECK(cap.count == 4);
    CHECK(cap.status[2] == UNC_ERR_SEGMENTED && cap.rlen[2] == 100);
    CHECK(cap.status[3] == UNC_OK && cap.dlen[3] == 4);

    /* --- disk 1 not to be had: "F:b" is seen first at its part 2, said
     * once and passed over --------------------------------------- */
    CHECK(abkt_run(1, &cap) == UNC_ERR_SEGMENTED);
    CHECK(cap.count == 3);
    CHECK(cap.status[0] == UNC_ERR_SEGMENTED && cap.rlen[0] == 0 &&
          cap.dlen[0] == 0);
    CHECK(cap.status[1] == UNC_OK && cap.status[2] == UNC_OK);

    /* --- a damaged item: the rest of its disk cannot be placed; the
     * part on the next disk is reported, and the set goes on ------- */
    unc_put_u32be(abkt_d[0] + 0x800 + 0x0C, 0x900);
    CHECK(abkt_run(0, &cap) == UNC_ERR_CORRUPT);
    CHECK(cap.count == 4);
    CHECK(cap.info[0].is_dir);
    CHECK(cap.status[1] == UNC_ERR_CORRUPT);          /* "F:b", part 2 */
    CHECK(cap.status[2] == UNC_OK && cap.status[3] == UNC_OK);
    abkt_build(0x11223344u);

    /* --- a resource fork begun before the data fork is whole -------- */
    unc_put_u32be(abkt_d[0] + 0xA00 + 0x66, 299);
    CHECK(abkt_run(0, &cap) == UNC_OK);
    CHECK(cap.status[2] == UNC_ERR_CORRUPT);
    abkt_build(0x11223344u);

    /* --- a disk of another backup's date, and one on its own ------- */
    unc_put_u32be(abkt_d[2] + 0x0A, 0x55667788u);
    CHECK(abkt_run(0, &cap) == UNC_ERR_CORRUPT);
    CHECK(cap.count == 4 && cap.status[3] == UNC_OK);
    abkt_build(0x11223344u);
    {
        UncSink sk = {0};
        UncAlloc al;
        test_make_memio(&io, &m, abkt_d[0], ABKT_DISK);
        test_make_alloc(&al);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ABK, &io, &sk, &al, NULL, NULL)
              != UNC_OK);
        CHECK(cap.count == 0);
    }
}

/* ------------------------------------------------------------------ */
/* AppleLink package (`.pkg`) — NOT recognised, deliberately          */
/*                                                                    */
/* `unc_applelink_probe` shipped from 2026-08-23 to 2026-09-27 and    */
/* tested three tokens — `Decode <thing> to|into <place>` — read out  */
/* of `PKG Expand Translator`. That routine is the StuffIt translator */
/* COMMAND parser and not a file test: the CompactPro, UnZip, UUCode, */
/* BinHex4 and Unix Compress translators each carry the same routine  */
/* with the same `STR# 129` verbs, so a line it accepts is equally    */
/* every one of their commands and none of their formats. Removed;    */
/* these assert that it stays removed (FORMATS.md, *AppleLink         */
/* packages*; DECISIONS.md 2026-09-27).                               */
/* ------------------------------------------------------------------ */

static void ss_sniff_is(const char *text, UncFormat want)
{
    MemIO m;
    UncIO io;
    uint32_t n = 0;
    while (text[n]) n++;
    test_make_memio(&io, &m, (const uint8_t *)text, n);
    CHECK(unc_sniff(&io) == want);
}

/* ------------------------------------------------------------------ */
/* Formats this engine does not have: not an archive                  */
/*                                                                     */
/* Until 2026-10-18 sixteen PC-side and modern formats were NAMED      */
/* here and never extracted (DECISIONS.md 2026-10-18, *the formats it  */
/* only named*). Their probes ran ahead of MacBinary's CRC and every   */
/* weaker test, so nothing else was ever asked about one. Now nothing  */
/* claims them, and that has to be shown rather than assumed: each     */
/* magic the old probes accepted, in a file that is otherwise zeros    */
/* and in one that is otherwise 0xFF, sniffs as UNKNOWN                */
/* and extracts as UNC_ERR_FORMAT with nothing written.                */
/* tools/run_foreign.py puts real archives through the same question. */
/* ------------------------------------------------------------------ */
static void fgn_none(const uint8_t *data, int32_t len)
{
    UncIO io;
    MemIO m;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    test_make_memio(&io, &m, data, (uint32_t)len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    test_make_memio(&io, &m, data, (uint32_t)len);
    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract(&io, &sk, &al, NULL, NULL) == UNC_ERR_FORMAT);
    CHECK(cap.count == 0);
}

/* The signature at `off`, then filler to 128 bytes: zeros, which are
 * what MacBinary's constraints want, and then 0xFF, so that a test
 * wanting zeros is not the only thing that refuses it. */
static void fgn_sig_at(const char *sig, int32_t siglen, int32_t off)
{
    uint8_t buf[128];
    int32_t i, fill;
    for (fill = 0; fill < 2; fill++) {
        for (i = 0; i < (int32_t)sizeof buf; i++)
            buf[i] = fill ? 0xFF : 0;
        for (i = 0; i < siglen; i++) buf[off + i] = (uint8_t)sig[i];
        fgn_none(buf, (int32_t)sizeof buf);
    }
}

static void fgn_sig(const char *sig, int32_t siglen)
{
    fgn_sig_at(sig, siglen, 0);
}

/* One part of a yEnc post in a file of its own (src/fmt_yencseg_probe.c):
 * what the probe claims and what describe says. Every part states the
 * file's name and size, so two parts agree on the fingerprint; a file of
 * another name, another size or another cut does not. Source: the layout
 * is yEnc draft 1.3's (reference/notes/yenc_draft_1.3.txt). */
static int yseg_desc(const char *text, UncSegmentDesc *d, UncFormat *probed)
{
    MemIO m;
    UncIO io;
    uint32_t n = (uint32_t)strlen(text);
    test_make_memio(&io, &m, (const uint8_t *)text, n);
    *probed = unc_yencseg_probe((const uint8_t *)text, (int32_t)n, &io);
    return unc_segment_describe_as(&io, UNC_FORMAT_YENCSEG, d);
}

/* P2 with every `from` replaced by `to`, of the same length. */
static const char *yseg_with(const char *from, const char *to)
{
    static char t[512];
    static const char p2[] =
        "=ybegin part=2 total=3 line=128 size=300 name=ab.bin\r\n"
        "=ypart begin=101 end=200\r\nxxxx\r\n"
        "=yend size=100 part=2 pcrc32=00000000\r\n";
    char *w;
    memcpy(t, p2, sizeof p2);
    for (w = strstr(t, from); w && *from; w = strstr(w + 1, from))
        memcpy(w, to, strlen(to));
    return t;
}

static void test_yencseg(void)
{
    UncSegmentDesc a, b;
    UncFormat pr;

    CHECK(UNC_FORMAT_YENCSEG == UNC_FORMAT_YENC + 1);
    CHECK(!unc_format_is_envelope(UNC_FORMAT_YENCSEG));
    CHECK(yseg_desc(yseg_with("", ""), &a, &pr) == UNC_OK &&
          pr == UNC_FORMAT_YENCSEG);
    CHECK(a.scheme == UNC_FORMAT_YENCSEG && a.part == 2 && a.nparts == 3);
    CHECK(a.data_size == 300 && a.name_len == 6 &&
          memcmp(a.name, "ab.bin", 6) == 0);
    CHECK(a.total == UNC_SIZE_UNKNOWN && a.head_len == 0);

    /* Another part of the same post: the same fingerprint. */
    CHECK(yseg_desc(yseg_with("part=2", "part=1"), &b, &pr) == UNC_OK &&
          b.part == 1 && memcmp(a.fp, b.fp, UNC_SEG_FP_LEN) == 0);
    /* Another size, another name, another cut: another set. */
    CHECK(yseg_desc(yseg_with("size=300", "size=301"), &b, &pr) == UNC_OK &&
          memcmp(a.fp, b.fp, UNC_SEG_FP_LEN) != 0);
    CHECK(yseg_desc(yseg_with("ab.bin", "cb.bin"), &b, &pr) == UNC_OK &&
          memcmp(a.fp, b.fp, UNC_SEG_FP_LEN) != 0);
    CHECK(yseg_desc(yseg_with("total=3", "total=4"), &b, &pr) == UNC_OK &&
          memcmp(a.fp, b.fp, UNC_SEG_FP_LEN) != 0);

    /* Not a part of a set: the last =yend names another part (a post
     * held in one file), no total=, no part=, a part past the total. */
    CHECK(yseg_desc(yseg_with("size=100 part=2", "size=100 part=3"), &b,
                    &pr) != UNC_OK && pr == UNC_FORMAT_UNKNOWN);
    CHECK(yseg_desc(yseg_with("total=3", "totl=3 "), &b, &pr) != UNC_OK &&
          pr == UNC_FORMAT_UNKNOWN);
    CHECK(yseg_desc(yseg_with("part=2 total", "prt=2 total"), &b, &pr) !=
          UNC_OK && pr == UNC_FORMAT_UNKNOWN);
    CHECK(yseg_desc(yseg_with("part=2", "part=4"), &b,
                    &pr) != UNC_OK && pr == UNC_FORMAT_UNKNOWN);
    CHECK(yseg_desc("Subject: not a post\r\n\r\nhello, world, hello\r\n",
                    &b, &pr) != UNC_OK && pr == UNC_FORMAT_UNKNOWN);
}

static void test_foreign(void)
{
    uint8_t buf[128];
    int32_t i;

    /* The enumerators either side of the two retired gaps keep the
     * values they shipped with (include/macextract.h). */
    CHECK(UNC_FORMAT_TAR == 12);
    CHECK(UNC_FORMAT_SITX_RETIRED == 13);
    CHECK(UNC_FORMAT_DISKDOUBLER == 14);
    CHECK(UNC_FORMAT_MIME == 29);
    CHECK(UNC_FORMAT_MIMESEG == 45);
    CHECK(UNC_FORMAT_BINHEX_OLD == 48);
    CHECK(UNC_FORMAT_DL == 49);
    CHECK(UNC_FORMAT_MAR == 50);
    CHECK(UNC_FORMAT_LZ4 == 51);
    CHECK(UNC_FORMAT_ABK == 52);
    CHECK(UNC_FORMAT_TOME == 53);
    CHECK(!unc_format_extractable(UNC_FORMAT_SITX_RETIRED));
    for (i = 30; i <= 44; i++)
        CHECK(!unc_format_extractable((UncFormat)i));
    CHECK(unc_format_extractable(UNC_FORMAT_MIMESEG));

    /* StuffIt X. Source: reference/deark/modules/unsupported.c. */
    fgn_sig("StuffIt!", 8);
    fgn_sig("StuffIt?", 8);
    /* RAR, three generations. Source: reference/deark/modules/rar.c. */
    fgn_sig("Rar!\x1a\x07\x00", 7);
    fgn_sig("Rar!\x1a\x07\x01\x00", 8);
    fgn_sig("RE~^", 4);
    /* 7-Zip and xz. Source: deark's
     * unsupported.c. "\xfd7..." would eat the 7 as a hex digit. */
    fgn_sig("7z\xbc\xaf\x27\x1c\x00", 7);
    fgn_sig("\xfd" "7zXZ\x00", 6);
    /* Cabinet, ar, cpio's five shapes. Source: deark's cab.c, ar.c,
     * cpio.c. */
    fgn_sig("MSCF", 4);
    fgn_sig("!<arch>\x0a", 8);
    fgn_sig("070707", 6);
    fgn_sig("070701", 6);
    fgn_sig("070702", 6);
    fgn_sig("\xc7\x71", 2);
    fgn_sig("\x71\xc7", 2);
    /* Zoo, at 0x14. Source: deark's zoo.c. */
    fgn_sig_at("\xdc\xa7\xc4\xfd", 4, 0x14);
    /* Zstandard and its skippable frames. Source:
     * reference/notes/zstd_rfc8878.txt, 3.1.1 and 3.1.2. */
    fgn_sig("\x28\xb5\x2f\xfd", 4);
    fgn_sig("\x50\x2a\x4d\x18", 4);
    fgn_sig("\x5f\x2a\x4d\x18", 4);
    /* lzip, lrzip, WIM. Sources: deark's unsupported.c,
     * reference/lrzip/lrzip.c, reference/wimlib's header.h. */
    fgn_sig("LZIP", 4);
    fgn_sig("LRZI\x00\x06", 6);
    fgn_sig("MSWIM\0\0\0\xd0\0\0\0", 12);
    /* Apple Archive, raw and compressed. Source:
     * reference/libNeoAppleArchive; the lzma and lz4 letters from
     * reference/notes/Apple_Archive.md. */
    fgn_sig("AA01\x06\x00", 6);
    fgn_sig("YAA1\x06\x00", 6);
    fgn_sig("AA01\x0a\x00TYP1", 10);
    fgn_sig("pbze", 4);
    fgn_sig("pbzz", 4);
    fgn_sig("pbzb", 4);
    fgn_sig("pbzx", 4);
    fgn_sig("pbz4", 4);

    /* ARJ: its magic and a basic header whose CRC-32 checks out, which
     * is the whole of what the old probe asked. Source:
     * reference/deark/modules/arj.c. */
    {
        uint32_t crc;
        int32_t hlen = 34;
        for (i = 0; i < (int32_t)sizeof buf; i++) buf[i] = 0;
        buf[0] = 0x60; buf[1] = 0xea;
        buf[2] = (uint8_t)hlen; buf[3] = 0;          /* little-endian */
        buf[4] = 34; buf[5] = 11; buf[6] = 1; buf[7] = 1; buf[8] = 2;
        crc = ~unc_crc32(0xFFFFFFFFu, buf + 4, hlen);
        buf[4 + hlen + 0] = (uint8_t)crc;
        buf[4 + hlen + 1] = (uint8_t)(crc >> 8);
        buf[4 + hlen + 2] = (uint8_t)(crc >> 16);
        buf[4 + hlen + 3] = (uint8_t)(crc >> 24);
        fgn_none(buf, (int32_t)sizeof buf);
    }
}

static void test_applelink(void)
{
    /* A translator command line names nothing. Every one of these was
     * sniffed as "AppleLink package" until 2026-09-27, and the first is
     * also, word for word, what the CompactPro translator's own
     * recogniser accepts. The probe that replaced it on 2026-10-05 is a
     * file test and these stay here as the pin on the old one. */
    ss_sniff_is("Decode \"My File\" to \"Some Folder\"\r", UNC_FORMAT_UNKNOWN);
    ss_sniff_is("Decode Thing into Folder\r", UNC_FORMAT_UNKNOWN);
    ss_sniff_is("DECODE thing TO folder\r", UNC_FORMAT_UNKNOWN);
    ss_sniff_is("\r\n   Decode thing to folder\r", UNC_FORMAT_UNKNOWN);
    ss_sniff_is("Decode the message by hand, then send it to Bob.\r",
                UNC_FORMAT_UNKNOWN);
}

/* ------------------------------------------------------------------ */
/* AppleLink packages: SqueezePlay (src/fmt_sqp.c), M56               */
/*                                                                    */
/* The codec and the container are graded on real and synthesised      */
/* packages by tests/harness/run_sqp.py and the diff suite; what is here is    */
/* the version-1 container at its smallest, so that every test the     */
/* SNIFFER makes can be bent one at a time in a few bytes. The record  */
/* below is a STORED fork, because the probe does not decode and this  */
/* keeps the subject readable.                                        */
/* ------------------------------------------------------------------ */

/* One item, stored, four bytes of data fork. Returns the total length.
 * Source: as fmt_sqp.c. */
static uint32_t sqp_synth(uint8_t *buf)
{
    uint32_t i, start = 86u + 22u + 90u;   /* 198 */
    uint8_t *rec;

    for (i = 0; i < start + 4u; i++) buf[i] = 0;
    buf[0] = 1;                            /* one SQP record  */
    buf[1] = 1;                            /* version         */
    buf[10 + 86 + 3] = 1;                  /* one HFS record  */

    /* The HFS record: level 1, not a folder, then the same 86 bytes the
     * SQP directory carries. */
    rec = buf + 10 + 86 + 12;
    rec[1] = 1;                            /* level           */
    rec = rec + 4;
    unc_put_u32be(rec + 8, 4);             /* data, compressed */
    unc_put_u32be(rec + 12, start);        /* data, at         */
    memcpy(rec + 20, "TEXTttxt", 8);
    rec[36] = 1;
    rec[37] = 'T';
    unc_put_u32be(rec + 80, 4);            /* data, expanded   */
    rec[84] = (uint8_t)(0x80 | 0x02);      /* InitSqp's bit, and stored */
    memcpy(buf + 10, rec, 86);             /* the SQP copy of it */
    memcpy(buf + start, "ABCD", 4);
    return start + 4u;
}

static void test_sqp(void)
{
    uint8_t pkg[256], bent[256];
    uint32_t len = sqp_synth(pkg);
    uint32_t recat = 10u + 86u + 12u;      /* the HFS record   */
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_memio(&io, &m, pkg, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SQP);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    test_make_memio(&io, &m, pkg, len);
    CHECK(unc_extract_as(UNC_FORMAT_SQP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == 1 && cap.info[0].name[0] == 'T');
    CHECK(cap.info[0].type == 0x54455854u);     /* 'TEXT' */
    CHECK(cap.dlen[0] == 4 && memcmp(cap.data[0], "ABCD", 4) == 0);
    CHECK(cap.rlen[0] == 0);

    /* Every test the probe makes, bent one at a time. A probe with no
     * magic number is worth exactly what its negative controls are. */
#define SQP_BENT(what, at, to) do {                                      \
        memcpy(bent, pkg, len);                                          \
        bent[at] = (uint8_t)(to);                                        \
        test_make_memio(&io, &m, bent, len);                             \
        CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);                     \
    } while (0)
    SQP_BENT("the version byte", 1, 2);
    SQP_BENT("one of the eight zero bytes", 5, 1);
    SQP_BENT("the SQP count, which locates the HFS directory", 0, 2);
    SQP_BENT("the item count", 10 + 86 + 3, 2);
    SQP_BENT("the second header's zero bytes", 10 + 86 + 4, 1);
    SQP_BENT("the level", recat + 1, 2);
    SQP_BENT("the name length, past what a Str31 holds", recat + 4 + 36, 32);
    SQP_BENT("the name length, to zero, which no HFS name has",
             recat + 4 + 36, 0);
    SQP_BENT("the compressed length, so the members no longer tile",
             recat + 4 + 11, 5);
    SQP_BENT("the fork's offset", recat + 4 + 15, 199);
#undef SQP_BENT

    /* A file of ZEROS whose length is 10 + 86n for the n in its first
     * byte. Every length in it is 0, so the tiling test cannot fail on
     * it — `lo` stays at EOF, `hi` at the directory's end and the sum at
     * 0 == fsize - start — and the name's lower bound is the only test
     * left standing. This was sniffed as a package, and listed as one
     * 0-byte entry, until 2026-10-06 (DECISIONS.md, *the directory of
     * empty records*). */
    memset(bent, 0, sizeof bent);
    bent[0] = 1;                                /* one version-0 record */
    test_make_memio(&io, &m, bent, 96);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    /* The same 96 bytes with a NAME in the record is a package — one
     * member, an empty file — and the pair is what says the probe
     * refuses a nameless record rather than a forkless one. */
    bent[10 + 36] = 1;
    bent[10 + 37] = 'E';
    test_make_memio(&io, &m, bent, 96);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SQP);
    cap_make(&sk, &cap);
    test_make_memio(&io, &m, bent, 96);
    CHECK(unc_extract_as(UNC_FORMAT_SQP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].name_len == 1 && cap.info[0].name[0] == 'E');
    CHECK(cap.dlen[0] == 0 && cap.rlen[0] == 0);

    /* And one byte short of tiling, from the other end. */
    test_make_memio(&io, &m, pkg, len - 1);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);

    /* A version-0 package is the SQP directory alone, with every item
     * at level 1 (ReadFileAndBuildLinkedList @0x31be). */
    memcpy(bent, pkg, len);
    bent[1] = 0;
    unc_put_u32be(bent + 10 + 12, 96);     /* the member moves to 10+86 */
    unc_put_u32be(bent + 10 + 8, 4);
    memcpy(bent + 96, "WXYZ", 4);
    test_make_memio(&io, &m, bent, 100);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SQP);
    cap_make(&sk, &cap);
    test_make_memio(&io, &m, bent, 100);
    CHECK(unc_extract_as(UNC_FORMAT_SQP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 4 && memcmp(cap.data[0], "WXYZ", 4) == 0);

    /* A folder, whose own record carries no forks and must not be
     * asked for any: DoItemsReverse @0x1ecc never calls DoWork for one,
     * and the lengths in that record are the Finder's rather than the
     * format's. */
    memcpy(bent, pkg, len);
    bent[recat + 2] = 0;
    bent[recat + 3] = 1;                        /* it is a folder */
    unc_put_u32be(bent + recat + 4 + 8, 0);     /* no fork lengths */
    unc_put_u32be(bent + recat + 4 + 80, 0);
    test_make_memio(&io, &m, bent, 198);        /* nothing after it */
    CHECK(unc_sniff(&io) == UNC_FORMAT_SQP);
    cap_make(&sk, &cap);
    test_make_memio(&io, &m, bent, 198);
    CHECK(unc_extract_as(UNC_FORMAT_SQP, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.info[0].is_dir == 1);
    CHECK(cap.dlen[0] == 0 && cap.rlen[0] == 0);

    /* The version the reference implementation refuses, and it refuses
     * the whole file rather than one entry. */
    memcpy(bent, pkg, len);
    bent[1] = 2;
    test_make_memio(&io, &m, bent, len);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SQP, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_UNSUPPORTED);
    CHECK(cap.count == 0);
}

/* ------------------------------------------------------------------ */
/* M12: Now Compress — the container, which the one fixture cannot     */
/* reach (it holds a single file, one fork, no folders)                */
/* ------------------------------------------------------------------ */

/* One 110-byte entry. Its last 4 bytes are a sum of the first 106,
 * which is what unc_sniff checks on the first entry.
 * Source: reference/XADMaster/XADNowCompressParser.m. */
static void now_entry(uint8_t *p, const char *name, int isdir,
                      uint32_t numdir, uint32_t dlen, uint32_t rlen,
                      uint32_t datastart)
{
    uint32_t nl = (uint32_t)strlen(name), i, sum = 0;
    for (i = 0; i < 110; i++) p[i] = 0;
    p[0] = (uint8_t)nl;
    memcpy(p + 1, name, nl);
    p[37] = (uint8_t)(isdir ? 0x10 : 0x00);
    memcpy(p + 38, "TEXT", 4);
    memcpy(p + 42, "ttxt", 4);
    p[82] = (uint8_t)(numdir >> 8); p[83] = (uint8_t)numdir;
    put32(p + 86, dlen);
    put32(p + 90, rlen);
    put32(p + 98, datastart);
    for (i = 0; i < 106; i++) sum += p[i];
    put32(p + 106, sum);
}

/* A block table for one file: `n` stored blocks of the given lengths,
 * laid out immediately after it. The table is `firstoffset`, then one
 * 8-byte record per block, then four bytes and a 32-bit sum of
 * everything before them.
 * Source: parseAndCheckFileHeaderWithHeaderOffset. */
static uint32_t now_sum32_t(uint32_t v)
{
    return (v >> 24) + ((v >> 16) & 0xff) + ((v >> 8) & 0xff) + (v & 0xff);
}

static void now_table(uint8_t *arc, uint32_t at, const uint32_t *lens, int n)
{
    uint32_t first = at + 4 + 8 * (uint32_t)n + 8;
    uint32_t last = first, sum;
    int k;

    put32(arc + at, first);
    sum = now_sum32_t(first);
    for (k = 0; k < n; k++) {
        uint8_t *rec = arc + at + 4 + 8 * (uint32_t)k;
        uint32_t next = last + lens[k] + 4;      /* padding 0 */
        rec[0] = rec[1] = rec[2] = rec[3] = 0;   /* flags 0 = stored */
        put32(rec + 4, next);
        sum += now_sum32_t(next);
        last = next;
    }
    for (k = 0; k < 4; k++) arc[at + 4 + 8 * (uint32_t)n + (uint32_t)k] = 0;
    put32(arc + at + 4 + 8 * (uint32_t)n + 4, sum);
}

static void test_nowcompress(void)
{
    uint8_t arc[2048];
    uint32_t i, at, f1, f2;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    for (i = 0; i < sizeof arc; i++) arc[i] = 0;
    arc[0] = 0x00; arc[1] = 0x02;
    put32(arc + 8, 3);                    /* three entries */

    /* The two streams live after the three entry records. */
    f1 = 24 + 3 * 110;
    f2 = f1 + 200;

    now_entry(arc + 24,       "folder", 1, 1, 0, 0, 0);
    now_entry(arc + 24 + 110, "inside", 0, 0, 6, 5, f1);
    now_entry(arc + 24 + 220, "beside", 0, 0, 4, 0, f2);

    /* Stream 1: one stored block holding rsrc then data. */
    {
        uint32_t lens[1];
        lens[0] = 11;
        now_table(arc, f1, lens, 1);
        at = f1 + 4 + 8 + 8;
        memcpy(arc + at, "RSRCXdatadd", 11);   /* 5 rsrc + 6 data */
    }
    /* Stream 2: one stored block, data fork only. */
    {
        uint32_t lens[1];
        lens[0] = 4;
        now_table(arc, f2, lens, 1);
        at = f2 + 4 + 8 + 8;
        memcpy(arc + at, "tail", 4);
    }

    test_make_memio(&io, &m, arc, sizeof arc);
    CHECK(unc_sniff(&io) == UNC_FORMAT_NOWCOMPRESS);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_NOWCOMPRESS, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 3);
    CHECK(cap.info[0].is_dir == 1);
    CHECK(cap.info[1].name_len == 13 &&
          memcmp(cap.info[1].name, "folder/inside", 13) == 0);
    /* The folder held one entry, so the next one is a sibling again. */
    CHECK(cap.info[2].name_len == 6 &&
          memcmp(cap.info[2].name, "beside", 6) == 0);
    CHECK(cap.status[1] == UNC_OK);
    CHECK(cap.rlen[1] == 5 && memcmp(cap.rsrc[1], "RSRCX", 5) == 0);
    CHECK(cap.dlen[1] == 6 && memcmp(cap.data[1], "datadd", 6) == 0);
    CHECK(cap.status[2] == UNC_OK);
    CHECK(cap.dlen[2] == 4 && memcmp(cap.data[2], "tail", 4) == 0);
}

/* A shape-3 (new LZSS) block whose one match names distance symbol 0,
 * whose base and extra bits are both 0. Shape 1 has always refused a
 * zero distance; shape 3 copied dst[out] onto itself, and the file came
 * out "abcd" and eight bytes the block never wrote, with no error and
 * nothing to catch it (the format carries no CRC). Written by
 * tools/synth_now.py with find_matches patched to give every match
 * distance 0; the two bytes at 206 are the only difference from the
 * archive it writes unpatched, which the control below restores. */
static const uint8_t now_dist0[] = {
    0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x66, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x54, 0x45, 0x58, 0x54, 0x55, 0x4E, 0x43, 0x4C, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x9E, 0x7C, 0x00, 0x00, 0x9E, 0x7C,
    0x0E, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x86, 0x00, 0x00, 0x00, 0xDF, 0x00, 0x00,
    0x06, 0xA1, 0x00, 0x00, 0x00, 0x9A, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00,
    0x00, 0xDF, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xB9, 0x2F, 0x92,
    0x00, 0x05, 0x08, 0x10, 0x22, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x7D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x20,
    0x00, 0x00, 0x01, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xDC, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00
};

static void test_now_distance0(void)
{
    uint8_t arc[sizeof now_dist0];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    /* The control: the distances the encoder chose, 4 and 4. */
    memcpy(arc, now_dist0, sizeof arc);
    arc[206] = 0x00; arc[207] = 0x18;
    test_make_alloc(&al);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_NOWCOMPRESS, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 12 && memcmp(cap.data[0], "abcdabcdabcd", 12) == 0);

    memcpy(arc, now_dist0, sizeof arc);
    test_make_memio(&io, &m, arc, sizeof arc);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_NOWCOMPRESS, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CORRUPT);
}

/* Now Compress keeps one counter per open folder in an array of
 * UNC_PATH_DEPTH_MAX words, indexed by the path's depth. 300 folders
 * each inside the last wrote past it in the two shapes the path string
 * does not bound: empty names and no host buffer (the Macintosh shell),
 * and one-letter names in a 64 KB `long_name` (the CLI). A heap
 * overflow, so what fails here before the fix is the sanitizer build;
 * the file after the folders is the check that the counters still
 * close all 300, the 44 uncounted ones included. */
static int gNowDeepEntries;
static uint8_t gNowDeepLast[8];
static int now_deep_begin(void *ctx, const UncEntryInfo *info)
{
    (void)ctx;
    gNowDeepEntries++;
    memcpy(gNowDeepLast, info->name, sizeof gNowDeepLast);
    return 1;                                   /* skip: nothing to decode */
}

static void test_now_depth(void)
{
    enum { NDIR = 300 };
    static uint8_t arc[24 + (NDIR + 1) * 110];
    static uint8_t big[65536];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    UncOptions opt;
    int shape, i;

    test_make_alloc(&al);
    sk.begin_entry = now_deep_begin;
    for (shape = 0; shape < 2; shape++) {
        memset(arc, 0, sizeof arc);
        arc[1] = 0x02;
        put32(arc + 8, NDIR + 1);
        for (i = 0; i < NDIR; i++)
            now_entry(arc + 24 + (uint32_t)i * 110, shape ? "a" : "", 1,
                      i + 1 < NDIR ? 1u : 0u, 0, 0, 0);
        now_entry(arc + 24 + NDIR * 110, "tail", 0, 0, 0, 0, 0);
        memset(&opt, 0, sizeof opt);
        opt.list_only = 1;
        if (shape) {
            opt.long_name = big;
            opt.long_name_cap = (uint32_t)sizeof big;
        }
        test_make_memio(&io, &m, arc, (uint32_t)sizeof arc);
        gNowDeepEntries = 0;
        CHECK(unc_extract_as(UNC_FORMAT_NOWCOMPRESS, &io, &sk, &al, NULL,
                             &opt) == UNC_OK);
        CHECK(gNowDeepEntries == NDIR + 1);
        CHECK(memcmp(gNowDeepLast, "tail", 5) == 0);    /* at the root */
    }
}

/* ------------------------------------------------------------------ */
/* StuffIt and Compact Pro, folders nested past what a fixed array held */
/*                                                                    */
/* Both stopped at 32 levels and ended the WHOLE archive there          */
/* (UNC_ERR_CORRUPT from the 32nd folder; tools/run_depth.py could not  */
/* see them). The walk lists every entry now: the file at the bottom   */
/* and the one at the root after the tree are what show it ran on. The  */
/* generators are tools-side scripts of the review (mk_deep_sit.py,     */
/* mk_deep_cpt.py), written here for the list-only walk.                */
/* ------------------------------------------------------------------ */

static int gDeepEntries, gDeepBad;
static uint8_t gDeepLast[8];
static int deep_begin(void *ctx, const UncEntryInfo *info)
{
    (void)ctx;
    gDeepEntries++;
    memset(gDeepLast, 0, sizeof gDeepLast);
    memcpy(gDeepLast, info->name + (info->name_len > 7 ? info->name_len - 7 : 0),
           info->name_len > 7 ? 7u : info->name_len);
    return 0;
}
static int deep_end(void *ctx, int status)
{
    (void)ctx;
    if (status != UNC_OK) gDeepBad++;
    return 0;
}
static int deep_write(void *ctx, UncFork fork, const void *buf, int32_t len)
{
    (void)ctx; (void)fork; (void)buf; (void)len;
    return 0;
}

/* One StuffIt classic record: method bytes `m` for both forks, name, and
 * (for a file) the data fork's length and its CRC-16/ARC. */
static uint32_t sit_deep_rec(uint8_t *h, uint8_t m, const char *name,
                             uint32_t dlen, uint16_t dcrc)
{
    uint32_t n = (uint32_t)strlen(name);
    uint16_t c;

    memset(h, 0, 112);
    h[0] = h[1] = m;
    h[2] = (uint8_t)n;
    memcpy(h + 3, name, n);
    c = unc_crc16_arc(0, h + 2, 32);
    h[34] = (uint8_t)(c >> 8); h[35] = (uint8_t)c;
    put32(h + 88, dlen);
    put32(h + 96, dlen);
    h[102] = (uint8_t)(dcrc >> 8); h[103] = (uint8_t)dcrc;
    c = unc_crc16_arc(0, h, 110);
    h[110] = (uint8_t)(c >> 8); h[111] = (uint8_t)c;
    return 112;
}

static void test_sit_depth(void)
{
    static const int depths[] = { 31, 32, 40, 100, 300 };
    static uint8_t arc[22 + (2 * 300 + 2) * 112 + 16];
    static const uint8_t bottom[] = "bottom\n";
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    unsigned k;

    test_make_alloc(&al);
    sk.begin_entry = deep_begin;
    sk.end_entry = deep_end;
    sk.write = deep_write;
    for (k = 0; k < sizeof depths / sizeof depths[0]; k++) {
        int d = depths[k], i;
        uint32_t o = 22;

        memset(arc, 0, sizeof arc);
        for (i = 0; i < d; i++) {
            char nm[8];
            snprintf(nm, sizeof nm, "d%d", i % 10);
            o += sit_deep_rec(arc + o, 0x20, nm, 0, 0);
        }
        o += sit_deep_rec(arc + o, 0, "leaf", 7,
                          unc_crc16_arc(0, bottom, 7));
        memcpy(arc + o, bottom, 7); o += 7;
        for (i = 0; i < d; i++) o += sit_deep_rec(arc + o, 0x21, "", 0, 0);
        o += sit_deep_rec(arc + o, 0, "sentinel", 0, 0);
        memcpy(arc, "SIT!", 4);
        arc[5] = 2;
        put32(arc + 6, o);
        memcpy(arc + 10, "rLau", 4);
        arc[14] = 2;
        put32(arc + 16, 22);

        test_make_memio(&io, &m, arc, o);
        gDeepEntries = gDeepBad = 0;
        CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(gDeepEntries == d + 2);       /* folders, the leaf, the root file */
        CHECK(memcmp(gDeepLast, "entinel", 7) == 0);   /* the name's last 7 */
        /* Up to the 256 levels the path walker opens every entry is
         * whole; past them the entries are reported (cut), not lost. */
        if (d <= 100) CHECK(gDeepBad == 0);
    }
}

/* Compact Pro: the index is one flat list of records, a folder carrying
 * the count of entries under it. */
static void test_cpt_depth(void)
{
    static const int depths[] = { 31, 32, 40, 100, 300 };
    static uint8_t arc[8 + 4 + 3 + 300 * 4 + 2 * 47 + 16];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    UncOptions opt;
    unsigned k;

    test_make_alloc(&al);
    sk.begin_entry = deep_begin;
    sk.end_entry = deep_end;
    sk.write = deep_write;
    memset(&opt, 0, sizeof opt);
    opt.list_only = 1;
    for (k = 0; k < sizeof depths / sizeof depths[0]; k++) {
        int d = depths[k], i;
        uint8_t *ix = arc + 8;
        uint32_t o = 4;

        memset(arc, 0, sizeof arc);
        arc[0] = 1; arc[1] = 1;
        put32(arc + 4, 8);
        ix[o++] = (uint8_t)((d + 2) >> 8);
        ix[o++] = (uint8_t)(d + 2);
        ix[o++] = 0;                               /* no comment */
        for (i = 0; i < d; i++) {
            ix[o++] = 0x81; ix[o++] = 'd';
            ix[o++] = (uint8_t)((d - i) >> 8);
            ix[o++] = (uint8_t)(d - i);
        }
        ix[o++] = 1; ix[o++] = 'f'; o += 45;
        ix[o++] = 1; ix[o++] = 's'; o += 45;
        put32(ix, unc_crc32(0xFFFFFFFFu, ix + 4, (int32_t)(o - 4)));

        test_make_memio(&io, &m, arc, 8 + o);
        gDeepEntries = gDeepBad = 0;
        CHECK(unc_extract_as(UNC_FORMAT_COMPACTPRO, &io, &sk, &al, NULL, &opt)
              == UNC_OK);
        if (d <= 100) {
            CHECK(gDeepEntries == d + 2);
            CHECK(gDeepBad == 0);
        } else {
            /* The 256th folder is listed and not opened; what is under it
             * is the deeper folders, which hold nothing but the one file,
             * and that file is the entry reported as failed
             * (UNC_ERR_NESTED). The root's file after the tree is listed
             * all the same. */
            CHECK(gDeepEntries == 256 + 1 + 1);
            CHECK(gDeepBad == 1);
        }
        CHECK(gDeepLast[0] == 's' && gDeepLast[1] == 0);
    }
}

/* ------------------------------------------------------------------ */
/* Arsenic with neither inverse-BWT table affordable                  */
/* ------------------------------------------------------------------ */

/* A running total against a cap, as the Mac shell's allocator keeps. */
typedef struct { uint32_t cap, live; } ArsCapAlloc;
static void *ars_cap_alloc(void *ctx, uint32_t size)
{
    ArsCapAlloc *a = (ArsCapAlloc *)ctx;
    uint32_t *p;
    if (size > a->cap - a->live) return NULL;
    p = (uint32_t *)malloc((size_t)size + 8u);
    if (!p) return NULL;
    p[0] = size;
    a->live += size;
    return p + 2;
}
static void ars_cap_free(void *ctx, void *ptr)
{
    ArsCapAlloc *a = (ArsCapAlloc *)ctx;
    if (!ptr) return;
    a->live -= ((uint32_t *)ptr - 2)[0];
    free((uint32_t *)ptr - 2);
}

/* tools/fuzz/ fz_sit's first find, minimised (2026-11-04): a block of
 * 274 bytes under a 12 KB cap, so the 3-byte and the 2.5-byte tables are
 * both refused. ars_bwt_prepare then set the nibble pointer from the
 * NULL the second allocation returned — undefined behaviour, which the
 * sanitizer build stops on — before falling to the sampled index. */
static const uint8_t ars_both_refused[18] = {
    0x42, 0xc1, 0xd4, 0xde, 0x7e, 0x01, 0x00, 0x00, 0x11, 0x9e,
    0xf7, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00
};

static void test_arsenic_both_tables_refused(void)
{
    MemIO m;
    UncIO io;
    ArsCapAlloc ca;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncCtx c;
    static uint8_t iobuf[UNC_IOBUF], obuf[UNC_STAGE];
    int err;

    ca.cap = 3u << 12;
    ca.live = 0;
    al.ctx = &ca;
    al.alloc = ars_cap_alloc;
    al.free = ars_cap_free;
    test_make_memio(&io, &m, ars_both_refused, sizeof ars_both_refused);
    cap_make(&sk, &cap);
    memset(&c, 0, sizeof c);
    c.io = &io;
    c.sink = &sk;
    c.al = &al;
    c.ps.total = sizeof ars_both_refused;
    c.pwstate = UNC_PW_UNSET;
    err = unc_sit_decode_fork(&c, UNC_FORK_DATA, 0, sizeof ars_both_refused,
                              0x8f, 15, 0, 0, iobuf, UNC_IOBUF, obuf,
                              UNC_STAGE, NULL);
    CHECK(err != UNC_OK);          /* the stream is garbage past its header */
    CHECK(ca.live == 0);           /* and everything it took is back */
}

/* ------------------------------------------------------------------ */
/* Alysis SuperDisk! — the container, and the fork order no fixture    */
/* in the corpus can show (both of them have one fork per file)        */
/* ------------------------------------------------------------------ */

/* An 8-byte record prefix and a Pascal name padded to even.
 * Source: CODE 2 of super-disk-utility.hqx @0x2f6 and @0x336. */
static uint32_t sd_rec(uint8_t *p, uint32_t at, unsigned tag, const char *name)
{
    uint32_t nl = (uint32_t)strlen(name), i;
    for (i = 0; i < 8; i++) p[at + i] = 0;
    p[at] = (uint8_t)tag;
    at += 8;
    p[at++] = (uint8_t)nl;
    memcpy(p + at, name, nl);
    at += nl;
    if (at & 1u) p[at++] = 0;
    return at;
}

/* A stored block: the length word with bit 15 set counts itself and
 * the two bytes of the next block's length. Source: @0x614. */
static uint32_t sd_stored(uint8_t *p, uint32_t at, const char *bytes,
                          uint32_t n)
{
    p[at] = (uint8_t)(0x80 | ((n + 2) >> 8));
    p[at + 1] = (uint8_t)(n + 2);
    memcpy(p + at + 2, bytes, n);
    return at + 2 + n;
}

static void test_superdisk(void)
{
    uint8_t arc[1024];
    uint32_t i, at, len;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    for (i = 0; i < sizeof arc; i++) arc[i] = 0;
    /* The first eight bytes are read and thrown away (@0x110), so what
     * is in them is deliberately not zero here. */
    memcpy(arc, "\xe5\x80\xd0\xad\xf6\x7c\x42\x67", 8);
    at = 8;

    at = sd_rec(arc, at, 0x29, "folder");            /* open a folder */
    at += 20;                                        /* DInfo + scroll */

    at = sd_rec(arc, at, 0x28, "both");              /* a two-fork file */
    put32(arc + at, 6);                              /* data fork  */
    put32(arc + at + 4, 5);                          /* rsrc fork  */
    memcpy(arc + at + 8, "TEXT", 4);
    memcpy(arc + at + 12, "ttxt", 4);
    at += 30;
    at = sd_stored(arc, at, "DATAdd", 6);            /* data comes first */
    at = sd_stored(arc, at, "RSRCX", 5);

    at = sd_rec(arc, at, 0x28, "cannot");            /* an unknown method */
    put32(arc + at, 4);
    put32(arc + at + 4, 0);
    memcpy(arc + at + 8, "TEXT", 4);
    memcpy(arc + at + 12, "ttxt", 4);
    at += 30;
    arc[at] = 0; arc[at + 1] = 12;                   /* clen: 6 + 6 bytes */
    arc[at + 2] = 0; arc[at + 3] = 4;                /* ulen                */
    /* Method 13 (SlowFastC), which is declined per entry. This was
     * method 10 until 2026-08-25, when SlowFastA was implemented — the
     * test wants a method NOTHING here can read, so it has to move when
     * one lands. 13 and 20 are what is left (OPEN_ITEMS.md). */
    arc[at + 4] = 0; arc[at + 5] = 13;
    at += 12;

    at = sd_rec(arc, at, 0x2a, "");                  /* close the folder */
    at -= 2;                                         /* 0x2a carries no name */

    at = sd_rec(arc, at, 0x28, "after");             /* a sibling again */
    put32(arc + at, 4);
    put32(arc + at + 4, 0);
    memcpy(arc + at + 8, "TEXT", 4);
    memcpy(arc + at + 12, "ttxt", 4);
    at += 30;
    at = sd_stored(arc, at, "tail", 4);

    /* A fork names the highest method any of its coded blocks names, not
     * the first block's: a stored block, then a block of method 13 (4 B
     * of body, declined at extraction), reads 13 in the listing; a block
     * of method 200 reads 15. The shell keeps the LZSS methods' image for
     * 10 and up (src/unc_images.h, the SDLZ group), and a first block
     * that was stored, or a method 7 one, would have hidden them. */
    at = sd_rec(arc, at, 0x28, "late");
    put32(arc + at, 8);
    put32(arc + at + 4, 0);
    memcpy(arc + at + 8, "TEXT", 4);
    memcpy(arc + at + 12, "ttxt", 4);
    at += 30;
    at = sd_stored(arc, at, "head", 4);
    arc[at] = 0; arc[at + 1] = 12;
    arc[at + 2] = 0; arc[at + 3] = 4;
    arc[at + 4] = 0; arc[at + 5] = 13;
    at += 12;
    at = sd_rec(arc, at, 0x28, "huge");
    put32(arc + at, 4);
    put32(arc + at + 4, 0);
    memcpy(arc + at + 8, "TEXT", 4);
    memcpy(arc + at + 12, "ttxt", 4);
    at += 30;
    arc[at] = 0; arc[at + 1] = 12;
    arc[at + 2] = 0; arc[at + 3] = 4;
    arc[at + 4] = 0; arc[at + 5] = 200;
    at += 12;

    for (i = 0; i < 8; i++) arc[at + i] = 0;
    arc[at] = 0x27;                                  /* end of archive */
    len = at + 8;

    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SUPERDISK);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_SUPERDISK, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 6);
    CHECK(cap.info[0].is_dir == 1);
    CHECK(cap.info[1].name_len == 11 &&
          memcmp(cap.info[1].name, "folder/both", 11) == 0);
    CHECK(cap.status[1] == UNC_OK);
    CHECK(cap.dlen[1] == 6 && memcmp(cap.data[1], "DATAdd", 6) == 0);
    CHECK(cap.rlen[1] == 5 && memcmp(cap.rsrc[1], "RSRCX", 5) == 0);
    /* A method no reference here could be read from is a per-entry
     * error, and the entry after it still arrives: the block chain is
     * walked past it by length. */
    CHECK(cap.status[2] == UNC_ERR_UNSUPPORTED);
    CHECK(cap.info[3].name_len == 5 &&
          memcmp(cap.info[3].name, "after", 5) == 0);
    CHECK(cap.status[3] == UNC_OK);
    CHECK(cap.dlen[3] == 4 && memcmp(cap.data[3], "tail", 4) == 0);
    CHECK(cap.info[1].method_data == 0 && cap.info[1].method_rsrc == 0);
    CHECK(cap.info[2].method_data == 13);
    CHECK(cap.info[4].method_data == 13 && cap.status[4] == UNC_ERR_UNSUPPORTED);
    CHECK(cap.info[5].method_data == 15 && cap.status[5] == UNC_ERR_UNSUPPORTED);

    /* Without the 0x27 record the file is not claimed at all: byte 8
     * looking like a tag is far too weak on its own. */
    arc[len - 8] = 0x28;
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) != UNC_FORMAT_SUPERDISK);
    arc[len - 8] = 0x27;
    arc[8] = 0x11;
    test_make_memio(&io, &m, arc, len);
    CHECK(unc_sniff(&io) != UNC_FORMAT_SUPERDISK);
}

/* ------------------------------------------------------------------ */
/* M13: uuencode                                                      */
/* ------------------------------------------------------------------ */

/* Encode len bytes as one uu line, into buf. Mirror of mu_convert. */
static uint32_t uu_line(uint8_t *buf, const uint8_t *p, uint32_t len)
{
    uint32_t o = 0, i;
    buf[o++] = (uint8_t)(0x20 + len);
    for (i = 0; i < len; i += 3) {
        uint8_t a = p[i];
        uint8_t b = i + 1 < len ? p[i + 1] : 0;
        uint8_t c = i + 2 < len ? p[i + 2] : 0;
        buf[o++] = (uint8_t)(0x20 + ((a >> 2) & 0x3f));
        buf[o++] = (uint8_t)(0x20 + (((a << 4) | (b >> 4)) & 0x3f));
        buf[o++] = (uint8_t)(0x20 + (((b << 2) | (c >> 6)) & 0x3f));
        buf[o++] = (uint8_t)(0x20 + (c & 0x3f));
    }
    buf[o++] = '\n';
    return o;
}

static uint32_t uu_section_bytes(uint8_t *buf, const char *hdr,
                                 const uint8_t *p, uint32_t len)
{
    uint32_t o = 0, i;
    uint32_t hl = (uint32_t)strlen(hdr);
    memcpy(buf, hdr, hl); o += hl;
    buf[o++] = '\n';
    for (i = 0; i < len; i += 45) {
        uint32_t n = len - i > 45 ? 45 : len - i;
        o += uu_line(buf + o, p + i, n);
    }
    buf[o++] = '`'; buf[o++] = '\n';
    memcpy(buf + o, "end\n", 4); o += 4;
    return o;
}

static void test_uu(void)
{
    uint8_t buf[4096];
    uint8_t payload[300], rsrc[64], info[16];
    uint32_t i, o = 0;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    for (i = 0; i < sizeof payload; i++) payload[i] = (uint8_t)(i * 7 + 1);
    for (i = 0; i < sizeof rsrc; i++) rsrc[i] = (uint8_t)(0xF0 - i);
    memset(info, 0, sizeof info);
    memcpy(info, "APPLxxxx", 8);
    info[3] = 'L'; memcpy(info + 4, "MACS", 4);

    /* A mail banner first: the reason the scan exists at all. */
    memcpy(buf, "From: nobody\nSubject: a file\n\n", 29); o = 29;
    o += uu_section_bytes(buf + o, "begin 644 \"Mac File\"", payload,
                          sizeof payload);
    o += uu_section_bytes(buf + o, "begin 644  .rsrc", rsrc, sizeof rsrc);
    o += uu_section_bytes(buf + o, "begin 644  .finfo", info, sizeof info);

    test_make_memio(&io, &m, buf, o);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UU);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_UU, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1);
    CHECK(cap.info[0].name_len == 8 &&
          memcmp(cap.info[0].name, "Mac File", 8) == 0);
    CHECK(cap.dlen[0] == sizeof payload &&
          memcmp(cap.data[0], payload, sizeof payload) == 0);
    CHECK(cap.rlen[0] == sizeof rsrc &&
          memcmp(cap.rsrc[0], rsrc, sizeof rsrc) == 0);
    /* A host without set_info: the forks, but not the Finder info the
     * .finfo section brings after them (include/macextract.h). */
    CHECK(cap.info[0].type == 0);
    CHECK(cap.info[0].data_size == UNC_SIZE_UNKNOWN);
    CHECK(cap.comments == 0);

    /* A listing measures the document first: sizes and Finder info at
     * begin_entry, with or without set_info. */
    {
        UncOptions lo;
        memset(&lo, 0, sizeof lo);
        lo.list_only = 1;
        test_make_memio(&io, &m, buf, o);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_UU, &io, &sk, &al, NULL, &lo) == UNC_OK);
        CHECK(cap.count == 1);
        CHECK(cap.info[0].type == 0x4150504Cu);      /* 'APPL' */
        CHECK(cap.info[0].creator == 0x4D414353u);   /* 'MACS' */
        CHECK(cap.info[0].data_size == sizeof payload);
        CHECK(cap.info[0].rsrc_size == sizeof rsrc);
        CHECK(cap.dlen[0] == 0);
        test_make_memio(&io, &m, buf, o);
    }

    /* The same document in one pass, for a host that takes the Finder
     * info late: begin_entry offers no sizes, set_info brings the type
     * and creator, and the forks are the same bytes. */
    cap_make(&sk, &cap);
    sk.set_info = cap_set_info;
    CHECK(unc_extract_as(UNC_FORMAT_UU, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.comments == 100);                  /* set_info, once */
    CHECK(cap.info[0].data_size == UNC_SIZE_UNKNOWN);
    CHECK(cap.info[0].name_len == 8 &&
          memcmp(cap.info[0].name, "Mac File", 8) == 0);
    CHECK(cap.dlen[0] == sizeof payload &&
          memcmp(cap.data[0], payload, sizeof payload) == 0);
    CHECK(cap.rlen[0] == sizeof rsrc &&
          memcmp(cap.rsrc[0], rsrc, sizeof rsrc) == 0);
    CHECK(cap.info[0].type == 0x4150504Cu);      /* 'APPL' */
    CHECK(cap.info[0].creator == 0x4D414353u);   /* 'MACS' */
    sk.set_info = NULL;

    /* Two plain documents in one file, the newsgroup shape. Nothing
     * but the second document's offsets proves the base fix: with
     * relative offsets it decoded as corrupt. */
    o = 0;
    o += uu_section_bytes(buf + o, "begin 644 one.bin", payload, 60);
    memcpy(buf + o, "\n-- next --\n\n", 13); o += 13;
    o += uu_section_bytes(buf + o, "begin 600 two.bin", payload + 60, 120);

    test_make_memio(&io, &m, buf, o);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UU);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_UU, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2);
    CHECK(cap.info[0].name_len == 7 &&
          memcmp(cap.info[0].name, "one.bin", 7) == 0);
    CHECK(cap.dlen[0] == 60 && memcmp(cap.data[0], payload, 60) == 0);
    CHECK(cap.dlen[1] == 120 && memcmp(cap.data[1], payload + 60, 120) == 0);
    CHECK(cap.rlen[1] == 0);

    /* CR line endings: these files came off Macs. */
    for (i = 0; i < o; i++) if (buf[i] == '\n') buf[i] = '\r';
    test_make_memio(&io, &m, buf, o);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UU);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_UU, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2 && cap.dlen[1] == 120);

    /* One document posted in two parts: the second posting's header sits
     * between two data lines. A uu line's first character declares how
     * many bytes it encodes, so a line whose length disagrees cannot be
     * data — that is the test, and it is stronger than an alphabet. */
    {
        uint8_t split[4096];
        uint32_t o2 = 0, i2, cut;
        const char *hdr = "\nFrom: someone\nSubject: one.bin (2/2)\n\n"
                          "[ append this to part 1 ]\n\n";
        o2 += uu_section_bytes(split, "begin 644 one.bin", payload, 200);
        /* Re-cut it: header inserted after the third line. */
        cut = 0;
        for (i2 = 0, cut = 0; cut < 3 && i2 < o2; i2++)
            if (split[i2] == '\n') cut++;
        memmove(split + i2 + strlen(hdr), split + i2, o2 - i2);
        memcpy(split + i2, hdr, strlen(hdr));
        o2 += (uint32_t)strlen(hdr);

        test_make_memio(&io, &m, split, o2);
        CHECK(unc_sniff(&io) == UNC_FORMAT_UU);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_UU, &io, &sk, &al, NULL, NULL) == UNC_OK);
        CHECK(cap.count == 1);
        CHECK(cap.dlen[0] == 200 && memcmp(cap.data[0], payload, 200) == 0);
    }

    /* Prose that happens to contain "begin " is not a uu file. */
    {
        const char *prose = "To begin with, we should note\nthat nothing"
                            " here is encoded at all.\n";
        memcpy(buf, prose, strlen(prose));
        test_make_memio(&io, &m, buf, (uint32_t)strlen(prose));
        CHECK(unc_sniff(&io) != UNC_FORMAT_UU);
    }
}

/* ------------------------------------------------------------------ */
/* M13: ARC                                                           */
/* ------------------------------------------------------------------ */

static uint32_t arc_hdr(uint8_t *b, int method, const char *name,
                        uint32_t comp, uint32_t uncomp, uint16_t crc)
{
    uint32_t o = 0, i;
    b[o++] = 0x1A;
    b[o++] = (uint8_t)method;
    for (i = 0; i < 13; i++) b[o + i] = 0;
    memcpy(b + o, name, strlen(name) > 12 ? 12 : strlen(name));
    o += 13;
    b[o++] = (uint8_t)comp; b[o++] = (uint8_t)(comp >> 8);
    b[o++] = (uint8_t)(comp >> 16); b[o++] = (uint8_t)(comp >> 24);
    b[o++] = 0x21; b[o++] = 0x5B;            /* date */
    b[o++] = 0x00; b[o++] = 0x70;            /* time */
    b[o++] = (uint8_t)crc; b[o++] = (uint8_t)(crc >> 8);
    if (method != 1) {
        b[o++] = (uint8_t)uncomp; b[o++] = (uint8_t)(uncomp >> 8);
        b[o++] = (uint8_t)(uncomp >> 16); b[o++] = (uint8_t)(uncomp >> 24);
    }
    return o;
}

static void test_arc(void)
{
    uint8_t buf[2048];
    const uint8_t body[] = "ARCHIVE CONTENT, stored verbatim.";
    uint32_t blen = (uint32_t)sizeof body - 1;
    uint32_t o = 0;
    uint16_t crc;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    memset(buf, 0, sizeof buf);
    crc = unc_crc16_arc(0, body, (int32_t)blen);

    /* A directory, a stored file inside it, the directory end, then a
     * method-1 file (the older header, with no second size field) at
     * the top level. No fixture in the corpus has any of this. */
    o += arc_hdr(buf + o, 0x1e, "folder", 0, 0, 0);
    o += arc_hdr(buf + o, 0x02, "inside.txt", blen, blen, crc);
    memcpy(buf + o, body, blen); o += blen;
    buf[o++] = 0x1A; buf[o++] = 0x1f;              /* leave the folder */
    o += arc_hdr(buf + o, 0x01, "old.txt", blen, blen, crc);
    memcpy(buf + o, body, blen); o += blen;
    buf[o++] = 0x1A; buf[o++] = 0x00;              /* end of archive */

    test_make_memio(&io, &m, buf, o);
    CHECK(unc_sniff(&io) == UNC_FORMAT_ARC);

    test_make_alloc(&al);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_ARC, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2);
    CHECK(cap.info[0].name_len == 17 &&
          memcmp(cap.info[0].name, "folder/inside.txt", 17) == 0);
    CHECK(cap.status[0] == UNC_OK && cap.dlen[0] == blen);
    CHECK(memcmp(cap.data[0], body, blen) == 0);
    /* Out of the folder again: a sibling, not a child. */
    CHECK(cap.info[1].name_len == 7 &&
          memcmp(cap.info[1].name, "old.txt", 7) == 0);
    CHECK(cap.status[1] == UNC_OK && cap.dlen[1] == blen);

    /* A wrong CRC is a per-entry error, and the entry after it still
     * extracts. */
    {
        uint32_t at = 0;
        at += arc_hdr(buf, 0x02, "bad.txt", blen, blen, (uint16_t)(crc ^ 1));
        memcpy(buf + at, body, blen); at += blen;
        at += arc_hdr(buf + at, 0x02, "good.txt", blen, blen, crc);
        memcpy(buf + at, body, blen); at += blen;
        buf[at++] = 0x1A; buf[at++] = 0x00;
        test_make_memio(&io, &m, buf, at);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ARC, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 2);
        CHECK(cap.status[0] == UNC_ERR_CRC);
        CHECK(cap.status[1] == UNC_OK && cap.dlen[1] == blen);
    }

    /* A listing names each entry's method and decodes nothing. The shell
     * reads it to keep Crushed's and Distilled's image (mac/release_plan.inc.c,
     * ARCPAK group) only for an archive that names 10 or 11: a stored one, a
     * method 8 one (bodies that would fail to decode, which a listing must
     * not reach) and the two PAK methods. */
    {
        static const int meth[4] = { 0x02, 0x08, 0x0a, 0x0b };
        UncOptions lo;
        uint32_t at = 0;
        int k;
        for (k = 0; k < 4; k++) {
            at += arc_hdr(buf + at, meth[k], "e.bin", 4, 4, 0);
            memset(buf + at, 0xA5, 4); at += 4;
        }
        buf[at++] = 0x1A; buf[at++] = 0x00;
        memset(&lo, 0, sizeof lo);
        lo.list_only = 1;
        test_make_memio(&io, &m, buf, at);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ARC, &io, &sk, &al, NULL, &lo)
              == UNC_OK);
        CHECK(cap.count == 4);
        for (k = 0; k < 4 && k < cap.count; k++)
            CHECK(cap.info[k].method_data == meth[k] && cap.dlen[k] == 0);
    }

    /* ARC 7's Trimmed shares method number 10 with PAK's Crushed; a listing
     * reports it as 12 so that the shell keeps Crushed's image for one and
     * not the other. The informational item ARC 7 opens every archive with
     * (0x14, an empty name) is what says it is ARC 7's. */
    {
        UncOptions lo;
        uint32_t at = 0;
        at += arc_hdr(buf + at, 0x14, "", 0, 0, 0);
        at += arc_hdr(buf + at, 0x0a, "t.bin", 4, 4, 0);
        memset(buf + at, 0xA5, 4); at += 4;
        buf[at++] = 0x1A; buf[at++] = 0x00;
        memset(&lo, 0, sizeof lo);
        lo.list_only = 1;
        test_make_memio(&io, &m, buf, at);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ARC, &io, &sk, &al, NULL, &lo)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.info[0].method_data == 12);
    }

    /* Damage past the declared length is not read. A Crushed entry whose
     * stream goes on, inside the same 64-byte buffer the decoder fills, with
     * 0x90 0x01 (an RLE90 escape for a run of one, damage in a strict
     * reader) after the two bytes the header declares: the entry comes out
     * whole, as it did when the decoder was asked one byte at a time and
     * stopped at the length. Without ArcTrim.tail_ok it reads CORRUPT. */
    {
        static const uint8_t raw[4] = { 'A', 'B', 0x90, 0x01 };
        uint8_t st[16];
        uint32_t nbit = 0, at = 0, i, k;
        uint16_t c2 = unc_crc16_arc(0, raw, 2);
        memset(st, 0, sizeof st);
        /* Crushed, least significant bit first: while the table is young
         * each code has a flag bit (0, a byte in 8 bits), and the end code
         * is the flag 1 and a width of zeros. */
        for (i = 0; i < 4; i++) {
            nbit++;                                     /* flag 0 */
            for (k = 0; k < 8; k++, nbit++)
                if ((raw[i] >> k) & 1) st[nbit >> 3] |= (uint8_t)(1u << (nbit & 7));
        }
        st[nbit >> 3] |= (uint8_t)(1u << (nbit & 7));  /* flag 1, then zeros */
        nbit += 9;
        at += arc_hdr(buf + at, 0x0a, "c.bin", (nbit + 7) >> 3, 2, c2);
        memcpy(buf + at, st, (nbit + 7) >> 3); at += (nbit + 7) >> 3;
        buf[at++] = 0x1A; buf[at++] = 0x00;
        test_make_memio(&io, &m, buf, at);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ARC, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK && cap.dlen[0] == 2 &&
              memcmp(cap.data[0], "AB", 2) == 0);
    }

    /* A header can declare 0xFFFFFFFF, which is "unknown": the entry runs to
     * the end of its stream, with no length to stop at or to come short of.
     * The same for 0xFFFFFFFE, a length no entry reaches: truncated. */
    {
        static const uint8_t four[4] = { 'W', 'X', 'Y', 'Z' };
        uint32_t at = 0;
        at += arc_hdr(buf + at, 0x02, "u.bin", 4, 0xFFFFFFFFu,
                      unc_crc16_arc(0, four, 4));
        memcpy(buf + at, four, 4); at += 4;
        at += arc_hdr(buf + at, 0x02, "n.bin", 4, 0xFFFFFFFEu,
                      unc_crc16_arc(0, four, 4));
        memcpy(buf + at, four, 4); at += 4;
        buf[at++] = 0x1A; buf[at++] = 0x00;
        test_make_memio(&io, &m, buf, at);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ARC, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 2 && cap.status[0] == UNC_OK && cap.dlen[0] == 4 &&
              memcmp(cap.data[0], four, 4) == 0);
        CHECK(cap.status[1] == UNC_ERR_TRUNCATED);
    }

    /* ArcMac: one stream holds both forks, DATA FORK FIRST, and the fork
     * lengths are little-endian.
     *
     * The order is not asserted here — it is MEASURED, by having ArcMac
     * itself archive a two-fork file under the emulator
     * (tools/vmac/arcmac.py). This builds an entry the measured way and
     * guards the split, which is a different job: a generator that agrees
     * with the decoder is not evidence about the format (DECISIONS.md,
     * M13). Before 2026-08-16 both this test and the decoder read the
     * lengths big-endian, so the test could not see the bug. */
    {
        const uint8_t rsrc[] = "RESOURCE FORK BYTES";
        uint32_t rlen = (uint32_t)sizeof rsrc - 1;
        uint8_t mac[256];
        uint32_t at, total = blen + rlen;
        uint16_t mcrc;

        memset(mac, 0, sizeof mac);
        mac[0] = 0x1B;                 /* Mac magic          */
        mac[1] = 0x02;                 /* kind = stored      */
        memcpy(mac + 2, "Mac Entry", 9);
        memcpy(mac + 34, "TEXT", 4);
        memcpy(mac + 38, "ttxt", 4);
        mac[50] = (uint8_t)blen;       /* data fork length, little-endian */
        mac[54] = (uint8_t)rlen;       /* rsrc fork length, little-endian */
        mac[59] = 0x1A;                /* the PC header      */
        mac[60] = 0x02;
        memcpy(mac + 61, "MACENTRY.TXT", 12);
        mac[74] = (uint8_t)total;      /* compressed size    */
        mac[84] = (uint8_t)total;      /* uncompressed size  */
        at = 88;
        memcpy(mac + at, body, blen); at += blen;
        memcpy(mac + at, rsrc, rlen);  at += rlen;
        mcrc = unc_crc16_arc(0, mac + 88, (int32_t)total);
        mac[82] = (uint8_t)(mcrc & 0xFF);
        mac[83] = (uint8_t)(mcrc >> 8);
        mac[at++] = 0x1B; mac[at++] = 0x00;

        test_make_memio(&io, &m, mac, at);
        CHECK(unc_sniff(&io) == UNC_FORMAT_ARC);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ARC, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1);
        CHECK(cap.info[0].name_len == 9 &&
              memcmp(cap.info[0].name, "Mac Entry", 9) == 0);
        CHECK(cap.info[0].type == 0x54455854u);      /* 'TEXT' */
        CHECK(cap.status[0] == UNC_OK);
        CHECK(cap.dlen[0] == blen && memcmp(cap.data[0], body, blen) == 0);
        CHECK(cap.rlen[0] == rlen && memcmp(cap.rsrc[0], rsrc, rlen) == 0);

        /* The fork lengths are two 32-bit words and were summed
         * unchecked: 0xFFFFFFF0 + 19 wrapped to 3. The archive is
         * corrupt, and nothing is reported for the entry. */
        mac[50] = 0xF0; mac[51] = mac[52] = mac[53] = 0xFF;
        test_make_memio(&io, &m, mac, at);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ARC, &io, &sk, &al, NULL, NULL)
              == UNC_ERR_CORRUPT);
        CHECK(cap.count == 0);
    }
}


/* ------------------------------------------------------------------ */
/* Ciphers                                                            */
/*                                                                    */
/* The primitives are graded against implementations that are not     */
/* this one: the DES vectors below come from `openssl enc -des-ecb`   */
/* and the MD5 ones from python3's hashlib, both re-runnable —        */
/* tools/check_crypt.py regenerates every constant in this function.  */
/* ------------------------------------------------------------------ */

static void test_des(void)
{
    UncCrypt cr;
    UncAlloc al;
    /* Key 0123456789abcdef over "Now is t": the FIPS example, and what
     * `openssl enc -des-ecb -K 0123456789abcdef -nopad` produces. */
    static const uint8_t key[8] = { 0x01,0x23,0x45,0x67,0x89,0xab,0xcd,0xef };
    static const uint8_t plain[8] = { 'N','o','w',' ','i','s',' ','t' };
    static const uint8_t cipher[8] = { 0x3f,0xa4,0x0e,0x8a,0x98,0x4d,0x48,0x15 };
    uint8_t buf[8];
    int i;

    /* PackIt decodes by DES-DECRYPTING, which is the operation
     * unc_crypt_apply performs, so the ciphertext must come back as
     * the plaintext of the same key pair. */
    test_make_alloc(&al);
    unc_crypt_init(&cr);
    CHECK(unc_crypt_packit_des(&cr, &al, key, 8) == UNC_OK);
    memcpy(buf, cipher, 8);
    unc_crypt_apply(&cr, buf, 8, 0);
    CHECK(memcmp(buf, plain, 8) == 0);

    /* And a second block runs on the same schedule (ECB: no state). */
    CHECK(unc_crypt_packit_des(&cr, &al, key, 8) == UNC_OK);
    for (i = 0; i < 8; i++) buf[i] = cipher[i];
    unc_crypt_apply(&cr, buf, 8, 0);
    CHECK(memcmp(buf, plain, 8) == 0);
    unc_crypt_free(&cr, &al);
}

static void test_md5(void)
{
    static const uint8_t empty[16] = {
        0xd4,0x1d,0x8c,0xd9,0x8f,0x00,0xb2,0x04,
        0xe9,0x80,0x09,0x98,0xec,0xf8,0x42,0x7e };
    static const uint8_t abc[16] = {
        0x90,0x01,0x50,0x98,0x3c,0xd2,0x4f,0xb0,
        0xd6,0x96,0x3f,0x7d,0x28,0xe1,0x7f,0x72 };
    uint8_t out[16], msg[80];
    int i;

    unc_md5((const uint8_t *)"", 0, out);
    CHECK(memcmp(out, empty, 16) == 0);
    unc_md5((const uint8_t *)"abc", 3, out);
    CHECK(memcmp(out, abc, 16) == 0);
    /* "abcdefghij..." — 64 bytes is exactly one block, so the padding
     * needs a second one, and 80 exercises the ordinary tail. */
    for (i = 0; i < 80; i++) msg[i] = (uint8_t)('a' + (i % 26));
    unc_md5(msg, 64, out);
    CHECK(out[0] == 0xa2 && out[15] == 0x2b);
    unc_md5(msg, 80, out);
    CHECK(out[0] == 0xe2 && out[15] == 0x9e);
}

static void test_rc4(void)
{
    /* RC4 test vector: key "Key", plaintext "Plaintext" ->
     * BBF316E8D940AF0AD3 (RFC 6229 era, reproduced by python's
     * ARC4 in tools/check_crypt.py). */
    static const uint8_t want[9] = {
        0xBB,0xF3,0x16,0xE8,0xD9,0x40,0xAF,0x0A,0xD3 };
    UncCrypt cr;
    uint8_t buf[9];
    memcpy(buf, "Plaintext", 9);
    unc_crypt_rc4(&cr, (const uint8_t *)"Key", 3);
    unc_crypt_apply(&cr, buf, 9, 0);
    CHECK(memcmp(buf, want, 9) == 0);
    /* Symmetric, and the state carries across calls. */
    unc_crypt_rc4(&cr, (const uint8_t *)"Key", 3);
    unc_crypt_apply(&cr, buf, 4, 0);
    unc_crypt_apply(&cr, buf + 4, 5, 4);
    CHECK(memcmp(buf, "Plaintext", 9) == 0);
}

/* Compact Pro's cipher. These are NOT evidence about the format — no
 * second implementation of it exists to produce them, and the numbers
 * come from the same reading src/unc_crypt.c does (tools/synth_cpt.py,
 * which is what feeds tools/vmac/cptcrypt.py). They are a regression
 * guard: the day somebody changes a shift here, this says so. What
 * would make them evidence is in OPEN_ITEMS.md. */
static void test_cpt_cipher(void)
{
    static const uint8_t want[16] = {
        0xd8,0x79,0x03,0x74,0xb7,0x1e,0xa9,0xcb,
        0xc1,0x3d,0xc4,0x33,0x19,0x2f,0xee,0x3f };
    /* A password over eight characters folds by ADDITION into eight
     * accumulators, which is the one part of the key derivation a
     * shorter password cannot exercise. */
    static const uint8_t wantlong[8] = {
        0x67,0xe9,0x32,0x46,0xc6,0x8f,0x59,0x6a };
    UncCrypt cr;
    UncAlloc al;
    uint8_t buf[16];
    int i;

    test_make_alloc(&al);
    unc_crypt_init(&cr);
    for (i = 0; i < 16; i++) buf[i] = 0;
    CHECK(unc_crypt_cpt(&cr, &al, (const uint8_t *)"ohsecret", 8) == UNC_OK);
    unc_crypt_apply(&cr, buf, 16, 0);
    CHECK(memcmp(buf, want, 16) == 0);

    /* The state carries across calls: decrypting in two pieces gives
     * the same answer as decrypting in one. (It is not an involution —
     * the register steps on the PLAINTEXT byte, so encrypting and
     * decrypting are different walks; tools/synth_cpt.py has both.) */
    for (i = 0; i < 16; i++) buf[i] = 0;
    CHECK(unc_crypt_cpt(&cr, &al, (const uint8_t *)"ohsecret", 8) == UNC_OK);
    unc_crypt_apply(&cr, buf, 5, 0);
    unc_crypt_apply(&cr, buf + 5, 11, 5);
    CHECK(memcmp(buf, want, 16) == 0);

    for (i = 0; i < 8; i++) buf[i] = 0;
    CHECK(unc_crypt_cpt(&cr, &al, (const uint8_t *)"a-very-long-password-indeed", 27) == UNC_OK);
    unc_crypt_apply(&cr, buf, 8, 0);
    CHECK(memcmp(buf, wantlong, 8) == 0);
    unc_crypt_free(&cr, &al);
}

/* SHA-1, HMAC-SHA1, PBKDF2 and AES: the four WinZip's AES is built
 * from, each against something that is not this project — hashlib,
 * hmac, hashlib.pbkdf2_hmac and `openssl enc -aes-*-ecb`. Regenerate
 * with tools/check_crypt.py. */
static void test_winzip_aes_pieces(void)
{
    UncCrypt cr;
    UncHmac m;
    uint8_t out[20], buf[16];
    int i;

    /* SHA-1 is reached through HMAC here, which is how the engine uses
     * it; an all-zero key of 64 bytes makes the inner block a known
     * constant, so a broken SHA-1 cannot hide behind a broken HMAC. */
    unc_hmac_init_test(&m, (const uint8_t *)"key", 3);
    unc_hmac_update(&m, (const uint8_t *)
                    "The quick brown fox jumps over the lazy dog", 43);
    unc_hmac_final(&m, out);
    CHECK(out[0] == 0xde && out[1] == 0x7c && out[19] == 0xd9);

    /* AES-256 and AES-128, forward direction, FIPS-197 shape. */
    for (i = 0; i < 16; i++) buf[i] = (uint8_t)i;
    {
        uint8_t key[32];
        static const uint8_t want256[16] = {
            0x5a,0x6e,0x04,0x57,0x08,0xfb,0x71,0x96,
            0xf0,0x2e,0x55,0x3d,0x02,0xc3,0xa6,0x92 };
        static const uint8_t want128[16] = {
            0x0a,0x94,0x0b,0xb5,0x41,0x6e,0xf0,0x45,
            0xf1,0xc3,0x94,0x58,0xc6,0x53,0xea,0x5a };
        for (i = 0; i < 32; i++) key[i] = (uint8_t)i;
        unc_aes_encrypt_test(&cr, key, 32, buf);
        CHECK(memcmp(buf, want256, 16) == 0);
        for (i = 0; i < 16; i++) buf[i] = (uint8_t)i;
        unc_aes_encrypt_test(&cr, key, 16, buf);
        CHECK(memcmp(buf, want128, 16) == 0);
    }

    /* PBKDF2 with the iteration count WinZip uses, at the length an
     * AES-256 entry needs (two 32-byte keys and the verifier). */
    {
        uint8_t derived[66];
        unc_pbkdf2_test((const uint8_t *)"password", 8,
                        (const uint8_t *)"salt", 4, 1000, derived, 66);
        CHECK(derived[0] == 0x6e && derived[1] == 0x88 &&
              derived[64] == 0xa3 && derived[65] == 0x0b);
    }
}

/* btoa: both framings, on streams the reference encoder produced for
 * "Mac\n" (tests/harness/run_btoa.py grades the real thing against the real
 * encoder; these two are here so `ci.sh` covers the format on a clone
 * with no reference/ directory). The version 4 and version 5 lines
 * differ in more than the header: v5 carries a per-line checksum
 * character and sums the ENCODED characters, v4 sums the decoded
 * bytes, so the two End lines disagree on a four-byte file. */
/* MAR (src/fmt_mar.c): the CRC's check value, then a one-file archive built
 * here, and the three ways it must be refused. */
#include "fmt_mar_priv.h"

static void mar_put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}

static void test_mar(void)
{
    /* 128 header + 10 data, 4 CRC, 114 padding: 256 B. */
    uint8_t a[256];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    /* CRC-32 over 0x1EDC6F41, MSB first, from 0, not inverted: the check
     * value of "123456789" (tools/synth_mar.py's bitwise crc32 agrees). */
    CHECK(unc_mar_crc(0, (const uint8_t *)"123456789", 9) == 0xC052A8C8u);

    memset(a, 0, sizeof a);
    mar_put32(a, MAR_MAGIC);
    mar_put32(a + 4, MAR_FILE);
    a[8] = 4;
    memcpy(a + 9, "Note", 4);
    mar_put32(a + 72, 10);              /* data fork */
    memcpy(a + 96, "TEXTttxt", 8);
    a[104] = 0x01;                      /* inited: kept on the first item */
    a[105] = 0x01;                      /* on desk: cleared there */
    mar_put32(a + 124, unc_mar_crc(0, a, 124));
    memcpy(a + 128, "0123456789", 10);
    mar_put32(a + 138, unc_mar_crc(0, a + 128, 10));

    test_make_alloc(&al);
    test_make_memio(&io, &m, a, sizeof a);
    CHECK(unc_sniff(&io) == UNC_FORMAT_MAR);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 10 && memcmp(cap.data[0], "0123456789", 10) == 0);
    CHECK(cap.rlen[0] == 0);
    CHECK(cap.info[0].name_len == 4 && memcmp(cap.info[0].name, "Note", 4) == 0);
    CHECK(cap.info[0].type == 0x54455854u && cap.info[0].finder_flags == 0x0101);
    /* The flags as stored, on-desk included: the shell clears it. */
    CHECK((cap.info[0].meta & UNC_META_FINFO) &&
          cap.info[0].finder_info[8] == 0x01 &&
          cap.info[0].finder_info[9] == 0x01);
    CHECK(cap.info[0].locked == UNC_LOCK_NO);

    /* A data byte changed: the entry fails its CRC. */
    a[130] ^= 1;
    test_make_memio(&io, &m, a, sizeof a);
    cap_make(&sk, &cap);
    (void)unc_extract_as(UNC_FORMAT_MAR, &io, &sk, &al, NULL, NULL);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC);
    a[130] ^= 1;

    /* A header byte changed: not MAR. */
    a[20] ^= 1;
    test_make_memio(&io, &m, a, sizeof a);
    CHECK(unc_sniff(&io) != UNC_FORMAT_MAR);
    a[20] ^= 1;

    /* '----' as the first record: not MAR either. */
    mar_put32(a + 4, MAR_END);
    mar_put32(a + 124, unc_mar_crc(0, a, 124));
    test_make_memio(&io, &m, a, sizeof a);
    CHECK(unc_sniff(&io) != UNC_FORMAT_MAR);
}

/* A MAR entry's Get Info comment in a listing (DECISIONS.md 2026-11-05,
 * *the comment a listing read whole*): `l` reads what the entry carries,
 * 255 bytes, and judges no CRC; `t` reads it all and refuses a damaged one.
 * And the progress a listing reports (*the bytes a listing never
 * counted*): it reaches the end of the archive, forks and comment
 * included, though it reads neither. */
static uint32_t gMarRead;
static int32_t mar_count_read(void *ctx, void *buf, int32_t len)
{
    int32_t n = mio_read(ctx, buf, len);
    if (n > 0) gMarRead += (uint32_t)n;
    return n;
}
static uint32_t gMarTickDone, gMarTickTotal;
static int gMarEntries;     /* a listing's entries, CapSink holding eight */
static int mar_any_begin(void *ctx, const UncEntryInfo *info)
{
    (void)ctx; (void)info;
    gMarEntries++;
    return 0;
}
static int mar_any_end(void *ctx, int status)
{
    (void)ctx; (void)status;
    return 0;
}
static int mar_tick(void *ctx, uint32_t done, uint32_t total)
{
    (void)ctx;
    gMarTickDone = done;
    gMarTickTotal = total;
    return 1;
}

static void test_mar_comment_listing(void)
{
    enum { CLEN = 70000, DLEN = 10 };
    uint32_t cspan = (CLEN + 4 + 127) & ~127u, n = 128 + 128 + cspan, i;
    uint8_t *a = (uint8_t *)calloc(1, n);
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    UncProgress pr;

    if (!a) { CHECK(0); return; }
    mar_put32(a, MAR_MAGIC);
    mar_put32(a + 4, MAR_FILE);
    a[8] = 4;
    memcpy(a + 9, "Note", 4);
    mar_put32(a + 72, DLEN);
    mar_put32(a + 80, CLEN);
    memcpy(a + 96, "TEXTttxt", 8);
    mar_put32(a + 124, unc_mar_crc(0, a, 124));
    memcpy(a + 128, "0123456789", DLEN);
    mar_put32(a + 128 + DLEN, unc_mar_crc(0, a + 128, DLEN));
    for (i = 0; i < CLEN; i++) a[256 + i] = (uint8_t)('a' + i % 26);
    mar_put32(a + 256 + CLEN, unc_mar_crc(0, a + 256, CLEN));

    test_make_alloc(&al);
    memset(&opt, 0, sizeof opt);
    opt.list_only = 1;
    pr.ctx = NULL;
    pr.tick = mar_tick;

    /* Listed: the header and the 255 bytes the entry carries, no more. */
    test_make_memio(&io, &m, a, n);
    io.read = mar_count_read;
    gMarRead = gMarTickDone = gMarTickTotal = 0;
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MAR, &io, &sk, &al, &pr, &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].comment_len == 255 &&
          memcmp(cap.ecomment[0], a + 256, 255) == 0);
    CHECK(gMarRead <= 128 + 255);

    /* A comment byte past those 255 changed: the listing is the same, and
     * the test refuses the entry, as extraction does. */
    a[256 + 1000] ^= 1;
    test_make_memio(&io, &m, a, n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MAR, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK &&
          cap.info[0].comment_len == 255);
    opt.list_only = 0;
    opt.test_only = 1;
    test_make_memio(&io, &m, a, n);
    cap_make(&sk, &cap);
    (void)unc_extract_as(UNC_FORMAT_MAR, &io, &sk, &al, NULL, &opt);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CRC &&
          cap.info[0].comment_len == 0);
    free(a);

    /* The progress of a listing: a folder of 70 files of 1,000 B each.
     * Only headers are read, so a tick comes every UNC_PROGRESS_STEP / 128
     * of them; the last must say where its header ends in the file, forks
     * and padding included, not that many headers' worth. The headers are
     * the folder's, the 70 files' and the end's. */
    {
        enum { NF = 70 };
        uint32_t rec = 128 + 1024, at = 0, k;
        uint32_t per = UNC_PROGRESS_STEP / 128, last, want;
        n = 128 + NF * rec + 128;
        last = per ? (NF + 2) / per * per : 0;
        CHECK(last >= 2);               /* a step that ticks inside the walk */
        want = last == NF + 2 ? n : 128 + (last - 2) * rec + 128;
        a = (uint8_t *)calloc(1, n);
        if (!a) { CHECK(0); return; }
        mar_put32(a, MAR_MAGIC);
        mar_put32(a + 4, MAR_FOLDER);
        a[8] = 1; a[9] = 'D';
        mar_put32(a + 124, unc_mar_crc(0, a, 124));
        at = 128;
        for (k = 0; k < NF; k++, at += rec) {
            uint8_t *h = a + at;
            mar_put32(h, MAR_MAGIC);
            mar_put32(h + 4, MAR_FILE);
            h[8] = 2; h[9] = 'f'; h[10] = (uint8_t)('0' + k % 10);
            mar_put32(h + 72, 1000);
            mar_put32(h + 124, unc_mar_crc(0, h, 124));
            mar_put32(h + 128 + 1000, unc_mar_crc(0, h + 128, 1000));
        }
        mar_put32(a + at, MAR_MAGIC);
        mar_put32(a + at + 4, MAR_END);
        mar_put32(a + at + 124, unc_mar_crc(0, a + at, 124));
        opt.list_only = 1;
        opt.test_only = 0;
        test_make_memio(&io, &m, a, n);
        gMarTickDone = gMarTickTotal = 0;
        gMarEntries = 0;
        sk.ctx = NULL;
        sk.begin_entry = mar_any_begin;
        sk.write = NULL;
        sk.end_entry = mar_any_end;
        sk.comment = NULL;
        (void)unc_extract_as(UNC_FORMAT_MAR, &io, &sk, &al, &pr, &opt);
        CHECK(gMarTickTotal == n && gMarTickDone == want);
        CHECK(gMarEntries == 1 + NF);
        free(a);
    }
}


/* The Apple Installer Tome (src/fmt_tome.c): a Tome built here, one fork
 * per path a stream can take — stored, InstaCompOne, the text codec, a
 * fork the format fills with zeros, a copy reaching back into the block
 * before — then each way a stream or a header must be refused. The tokens
 * are written by hand from the tables in fmt_tome.c's header comment;
 * tests/harness/run_tome.py grades the real thing against deark and Apple's
 * Installer. */
#include "fmt_tome_priv.h"

typedef struct { uint8_t *p; uint32_t bits; } TomeBW;

static void tbw(TomeBW *w, uint32_t v, int n)
{
    while (n--) {
        if ((v >> n) & 1u) w->p[w->bits >> 3] |= (uint8_t)(0x80u >> (w->bits & 7));
        w->bits++;
    }
}

/* A record for `name`: data fork (len, at, clen), resource fork none. */
static void tome_rec(uint8_t *a, uint32_t i, const char *name, uint32_t len,
                     uint32_t at, uint32_t clen)
{
    uint8_t *r = a + TOME_HDR + i * TOME_REC;
    r[6] = (uint8_t)strlen(name);
    memcpy(r + 7, name, r[6]);
    memcpy(r + 0x26, "TEXTttxt", 8);
    r[0x36] = 0x01;
    mar_put32(r + 0x3c, len);
    mar_put32(r + 0x40, at);
    mar_put32(r + 0x44, clen);
}

/* The data fork's stored checksum for the output `want` (`n` bytes): the
 * rotate-by-8 XOR of the sign-extended bytes, NOTed (fmt_tome.c, header).
 * Written here from that description, not by calling the engine. */
static void tome_sum(uint8_t *a, uint32_t i, const uint8_t *want, uint32_t n)
{
    uint32_t cs = 0, k;
    for (k = 0; k < n; k++) {
        uint32_t b = want[k] & 0x80u ? (uint32_t)want[k] | 0xFFFFFF00u
                                     : (uint32_t)want[k];
        cs = ((cs << 8) | (cs >> 24)) ^ b;
    }
    mar_put32(a + TOME_HDR + i * TOME_REC + 0x48, ~cs);
}

/* The two-block Tome's checksum: its first block is (i * 7), then a
 * 3-byte copy from `back` bytes before. */
static void tome_big_sum(uint8_t *big, uint32_t back)
{
    static uint8_t want[65539];
    uint32_t i;
    for (i = 0; i < 65536; i++) want[i] = (uint8_t)(i * 7u);
    for (i = 65536; i < 65539; i++) want[i] = want[i - back];
    tome_sum(big, 0, want, 65539);
}

static void tome_hdr(uint8_t *a, uint32_t n)
{
    mar_put32(a, TOME_MAGIC);
    mar_put32(a + 0x16, TOME_HDR);
    a[0x1a] = (uint8_t)(n >> 8);
    a[0x1b] = (uint8_t)n;
}

/* A resource fork for the parts reader, built here: a growing data area,
 * then a map of up to eight types. */
typedef struct {
    uint8_t *f;
    uint32_t dlen;               /* data so far, after the 256-byte header */
    uint32_t type[8];
    uint16_t cnt[8];
    uint8_t  ref[8][4][12];
    uint8_t  names[64];
    uint32_t nlen, nt;
} TPFork;

static void tp_add(TPFork *k, uint32_t type, int16_t id, const char *name,
                   const uint8_t *data, uint32_t len)
{
    uint32_t t, at = k->dlen;
    uint8_t *r;
    for (t = 0; t < k->nt && k->type[t] != type; t++) ;
    if (t == k->nt) { k->type[t] = type; k->cnt[t] = 0; k->nt++; }
    r = k->ref[t][k->cnt[t]++];
    memset(r, 0, 12);
    r[0] = (uint8_t)((uint16_t)id >> 8);
    r[1] = (uint8_t)id;
    if (name) {
        r[2] = (uint8_t)(k->nlen >> 8);
        r[3] = (uint8_t)k->nlen;
        k->names[k->nlen] = (uint8_t)strlen(name);
        memcpy(k->names + k->nlen + 1, name, strlen(name));
        k->nlen += 1u + (uint32_t)strlen(name);
    } else {
        r[2] = r[3] = 0xFF;
    }
    r[5] = (uint8_t)(at >> 16);
    r[6] = (uint8_t)(at >> 8);
    r[7] = (uint8_t)at;
    mar_put32(k->f + 256 + at, len);
    memcpy(k->f + 256 + at + 4, data, len);
    k->dlen += 4u + len;
}

static uint32_t tp_finish(TPFork *k)
{
    uint8_t *m = k->f + 256 + k->dlen;
    uint32_t t, i, refs = 0, tl = 28, at;
    for (t = 0; t < k->nt; t++) refs += k->cnt[t];
    memset(m, 0, 30);
    m[24] = 0; m[25] = 28;
    at = 30u + 8u * k->nt + 12u * refs;
    m[26] = (uint8_t)(at >> 8); m[27] = (uint8_t)at;
    m[28] = (uint8_t)((k->nt - 1u) >> 8); m[29] = (uint8_t)(k->nt - 1u);
    at = 2u + 8u * k->nt;
    for (t = 0; t < k->nt; t++) {
        uint8_t *te = m + tl + 2 + 8 * t;
        mar_put32(te, k->type[t]);
        te[4] = 0; te[5] = (uint8_t)(k->cnt[t] - 1u);
        te[6] = (uint8_t)(at >> 8); te[7] = (uint8_t)at;
        for (i = 0; i < k->cnt[t]; i++)
            memcpy(m + tl + at + 12 * i, k->ref[t][i], 12);
        at += 12u * k->cnt[t];
    }
    memcpy(m + tl + at, k->names, k->nlen);
    at = tl + at + k->nlen;
    mar_put32(k->f, 256);
    mar_put32(k->f + 4, 256 + k->dlen);
    mar_put32(k->f + 8, k->dlen);
    mar_put32(k->f + 12, at);
    return 256u + k->dlen + at;
}

/* A part: a version-2 Tome of `n` records, each one stored block. */
static uint32_t tp_part(uint8_t *p, uint32_t n, const uint32_t *type,
                        const int16_t *id, const char *const *name,
                        const char *const *data)
{
    uint32_t i, at = 0x24 + n * 0x80;
    memset(p, 0, at);
    tome_hdr(p, n);
    p[0x10] = 0; p[0x11] = 2;
    for (i = 0; i < n; i++) {
        uint8_t *r = p + 0x24 + i * 0x80;
        uint32_t len = (uint32_t)strlen(data[i]);
        r[6] = (uint8_t)((uint16_t)id[i] >> 8);
        r[7] = (uint8_t)id[i];
        mar_put32(r + 8, type[i]);
        r[12] = (uint8_t)strlen(name[i]);
        memcpy(r + 13, name[i], strlen(name[i]));
        mar_put32(r + 0x4e, len);
        mar_put32(r + 0x52, at);
        mar_put32(r + 0x56, 4u + len);
        memcpy(p + at, "\x01\x00\x00\x00", 4);
        memcpy(p + at + 4, data[i], len);
        at += 4u + len;
    }
    return at;
}

static int tp_has(const CapSink *cap, int e, uint32_t type, int16_t id,
                  const char *want)
{
    uint32_t off, len;
    if (unc_resfork_find(cap->rsrc[e], cap->rlen[e], type, id, &off,
                         &len) != UNC_OK)
        return want == NULL;
    return want && len == strlen(want) &&
           memcmp(cap->rsrc[e] + off, want, len) == 0;
}

static void test_tome_parts(void)
{
    static uint8_t f[4096];
    uint8_t part[512], ifnd[60];
    static const uint32_t ty1[2] = { 0x73666E74u, 0x44525652u };
    static const int16_t id1[2] = { 300, 9 };
    static const char *const nm1[2] = { "Out", ".MPP" };
    static const char *const dt1[2] = { "OUTLINE", "DRV" };
    static const uint32_t ty2[1] = { 0x73666E74u };
    static const int16_t id2[1] = { 5466 };
    static const char *const nm2[1] = { "Times" };
    static const char *const dt2[1] = { "T5466" };
    TPFork k;
    uint32_t n, len;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;

    memset(f, 0, sizeof f);
    memset(&k, 0, sizeof k);
    k.f = f;
    tp_add(&k, 0x464F4E44u, 128, "Fam", (const uint8_t *)"FONDDATA", 8);
    len = tp_part(part, 2, ty1, id1, nm1, dt1);
    tp_add(&k, 0x70617274u, 129, NULL, part, len);
    /* An iFND of family 20 naming placeholder 5466, and part 20 holding
     * it: a suitcase of its own. */
    memset(ifnd, 0, sizeof ifnd);
    ifnd[57] = 0; ifnd[58] = 0x15; ifnd[59] = 0x5a;   /* (0, 0, 5466) */
    tp_add(&k, 0x69464E44u, 20, "Times", ifnd, 60);
    len = tp_part(part, 1, ty2, id2, nm2, dt2);
    tp_add(&k, 0x70617274u, 20, NULL, part, len);
    tp_add(&k, 0x53545220u, -16397, NULL, (const uint8_t *)"pkg", 3);
    tp_add(&k, 0x76657273u, 2, NULL, (const uint8_t *)"v", 1);
    n = tp_finish(&k);

    test_make_alloc(&al);
    test_make_memio(&io, &m, f, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_TOME);
    memset(&opt, 0, sizeof opt);
    opt.name_hint = (const uint8_t *)"Pkg";
    opt.name_hint_len = 3;
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TOME, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(cap.count == 2);
    /* The family's suitcase: the iFND as a FOND, its record at its id. */
    CHECK(cap.status[0] == UNC_OK && cap.info[0].name_len == 5 &&
          memcmp(cap.info[0].name, "Times", 5) == 0);
    CHECK(cap.info[0].type == 0x4646494Cu && cap.info[0].creator == 0x444D4F56u);
    CHECK(cap.dlen[0] == 0 && cap.rlen[0] == cap.info[0].rsrc_size);
    CHECK(tp_has(&cap, 0, 0x73666E74u, 5466, "T5466"));
    CHECK(unc_resfork_find(cap.rsrc[0], cap.rlen[0], 0x464F4E44u, 20, &n,
                           &len) == UNC_OK && len == 60 &&
          memcmp(cap.rsrc[0] + n, ifnd, 60) == 0);
    CHECK(tp_has(&cap, 0, 0x69464E44u, 20, NULL));
    /* The rest, under the archive's name: the FOND makes it a suitcase,
     * the records are at their stated ids, the package's two are gone. */
    CHECK(cap.status[1] == UNC_OK && cap.info[1].name_len == 3 &&
          memcmp(cap.info[1].name, "Pkg", 3) == 0);
    CHECK(cap.info[1].type == 0x4646494Cu && cap.rlen[1] == cap.info[1].rsrc_size);
    CHECK(tp_has(&cap, 1, 0x464F4E44u, 128, "FONDDATA"));
    CHECK(tp_has(&cap, 1, 0x73666E74u, 300, "OUTLINE"));
    CHECK(tp_has(&cap, 1, 0x44525652u, 9, "DRV"));
    CHECK(tp_has(&cap, 1, 0x53545220u, -16397, NULL));
    CHECK(tp_has(&cap, 1, 0x76657273u, 2, NULL));
    CHECK(tp_has(&cap, 1, 0x70617274u, 129, NULL));

    /* Listing announces the sizes extraction writes. */
    test_make_memio(&io, &m, f, tp_finish(&k));
    opt.list_only = 1;
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TOME, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(cap.count == 2 && cap.info[1].rsrc_size > 256u);

    /* No part: not this format, and not sniffed as it. */
    k.type[1] = 0x78617274u;   /* 'xart' */
    test_make_memio(&io, &m, f, tp_finish(&k));
    CHECK(unc_sniff(&io) != UNC_FORMAT_TOME);
    opt.list_only = 0;
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TOME, &io, &sk, &al, NULL, &opt) ==
          UNC_ERR_FORMAT);
}

static void test_tome(void)
{
    static uint8_t a[0x24 + 5 * 0x80 + 64];
    static uint8_t big[0x24 + 0x80 + 4 + 65536 + 8];
    uint32_t at = 0x24 + 5 * 0x80, s0, s1, s2, s3;
    TomeBW w;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;

    memset(a, 0, sizeof a);
    tome_hdr(a, 5);
    /* 0: stored. */
    s0 = at;
    memcpy(a + at, "\x01\x00\x00\x00" "plain", 9);
    tome_rec(a, 0, "Stored", 5, s0, 9);
    tome_sum(a, 0, (const uint8_t *)"plain", 5);
    at += 9;
    /* 1: InstaCompOne. c = 0 ('00') in mode 1, a run of n = 3 ('101'),
     * three 8-bit literals; the run was short, so a copy follows, c = 0
     * ('00') and one longer, 3, from distance 1 (level 0: '0' and no bits). */
    s1 = at;
    memcpy(a + at, "\x00\x01\x00\x00", 4);
    w.p = a + at + 4;
    w.bits = 0;
    tbw(&w, 0, 2); tbw(&w, 5, 3);
    tbw(&w, 'A', 8); tbw(&w, 'B', 8); tbw(&w, 'C', 8);
    tbw(&w, 0, 2); tbw(&w, 0, 1);
    CHECK(w.bits == 32);
    tome_rec(a, 1, "IC1", 6, s1, 8);
    tome_sum(a, 1, (const uint8_t *)"ABCCCC", 6);
    at += 8;
    /* 2: the text codec. Its c = 0 is '000', the run of 2 is '100', the
     * literals are 7 bits, then the same copy with its '000'. */
    s2 = at;
    memcpy(a + at, "\x00\x00\x00\x00", 4);
    w.p = a + at + 4;
    w.bits = 0;
    tbw(&w, 0, 3); tbw(&w, 4, 3);
    tbw(&w, 'h', 7); tbw(&w, 'i', 7);
    tbw(&w, 0, 3); tbw(&w, 0, 1);
    CHECK(w.bits == 24);
    tome_rec(a, 2, "Text", 5, s2, 7);
    tome_sum(a, 2, (const uint8_t *)"hiiii", 5);
    at += 7;
    /* 3: the InstaCompOne stream again under a length of 8: the input ends
     * first, and the fork's last two bytes are zeros. */
    s3 = s1;
    tome_rec(a, 3, "Padded", 8, s3, 8);
    tome_sum(a, 3, (const uint8_t *)"ABCCCC\0\0", 8);
    /* 4: no data fork at all. */
    tome_rec(a, 4, "Empty", 0, 0, 0);

    test_make_alloc(&al);
    test_make_memio(&io, &m, a, at);
    CHECK(unc_sniff(&io) == UNC_FORMAT_TOME);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TOME, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 5);
    CHECK(cap.status[0] == UNC_OK && cap.dlen[0] == 5 &&
          memcmp(cap.data[0], "plain", 5) == 0);
    CHECK(cap.info[0].name_len == 6 && memcmp(cap.info[0].name, "Stored", 6) == 0);
    CHECK(cap.info[0].type == 0x54455854u && cap.info[0].creator == 0x74747874u &&
          cap.info[0].finder_flags == 0x0100);
    CHECK(cap.status[1] == UNC_OK && cap.dlen[1] == 6 &&
          memcmp(cap.data[1], "ABCCCC", 6) == 0);
    CHECK(cap.status[2] == UNC_OK && cap.dlen[2] == 5 &&
          memcmp(cap.data[2], "hiiii", 5) == 0);
    CHECK(cap.status[3] == UNC_OK && cap.dlen[3] == 8 &&
          memcmp(cap.data[3], "ABCCCC\0\0", 8) == 0);
    CHECK(cap.status[4] == UNC_OK && cap.dlen[4] == 0 && cap.rlen[4] == 0);

    /* A stream longer than its tokens: the output is complete with a byte
     * of input left. Refused, and the walk goes on. */
    tome_rec(a, 1, "IC1", 6, s1, 9);
    test_make_memio(&io, &m, a, at);
    cap_make(&sk, &cap);
    (void)unc_extract_as(UNC_FORMAT_TOME, &io, &sk, &al, NULL, NULL);
    CHECK(cap.count == 5 && cap.status[1] == UNC_ERR_CORRUPT &&
          cap.status[2] == UNC_OK);
    tome_rec(a, 1, "IC1", 6, s1, 8);
    /* A codec the format does not have. */
    a[s2 + 1] = 2;
    test_make_memio(&io, &m, a, at);
    cap_make(&sk, &cap);
    (void)unc_extract_as(UNC_FORMAT_TOME, &io, &sk, &al, NULL, NULL);
    CHECK(cap.status[2] == UNC_ERR_UNSUPPORTED);
    a[s2 + 1] = 0;
    /* A copy before the start: the IC1 stream's first token made a copy
     * (c = 1, '01') at position 0. */
    a[s1 + 4] |= 0x40;
    test_make_memio(&io, &m, a, at);
    cap_make(&sk, &cap);
    (void)unc_extract_as(UNC_FORMAT_TOME, &io, &sk, &al, NULL, NULL);
    CHECK(cap.status[1] == UNC_ERR_CORRUPT);
    a[s1 + 4] &= (uint8_t)~0x40;
    /* A stream past the end of the file. */
    tome_rec(a, 2, "Text", 5, s2, 7 + 64);
    test_make_memio(&io, &m, a, at);
    cap_make(&sk, &cap);
    (void)unc_extract_as(UNC_FORMAT_TOME, &io, &sk, &al, NULL, NULL);
    CHECK(cap.status[2] == UNC_ERR_TRUNCATED);
    tome_rec(a, 2, "Text", 5, s2, 7);

    /* What the probe refuses: the magic, the records' offset, no record,
     * a table longer than the file. */
    a[1] ^= 1;
    test_make_memio(&io, &m, a, at);
    CHECK(unc_sniff(&io) != UNC_FORMAT_TOME);
    a[1] ^= 1;
    a[0x19] = 0x25;
    test_make_memio(&io, &m, a, at);
    CHECK(unc_sniff(&io) != UNC_FORMAT_TOME);
    a[0x19] = 0x24;
    a[0x1b] = 0;
    test_make_memio(&io, &m, a, at);
    CHECK(unc_sniff(&io) != UNC_FORMAT_TOME);
    a[0x1b] = 5;
    test_make_memio(&io, &m, a, 0x24 + 4 * 0x80);
    CHECK(unc_sniff(&io) != UNC_FORMAT_TOME);

    /* Two blocks: 64 KB stored, then InstaCompOne whose one copy (c = 1,
     * '01', 3 bytes) reaches 1,000 back into the first block — level 11
     * at that position, the short form: '0' and 11 bits of 999. The ring
     * has grown from 4 KB to 64 KB on the way. */
    memset(big, 0, sizeof big);
    tome_hdr(big, 1);
    at = 0x24 + 0x80;
    big[at] = 1;
    {
        uint32_t i;
        for (i = 0; i < 65536; i++) big[at + 4 + i] = (uint8_t)(i * 7u);
    }
    memcpy(big + at + 4 + 65536, "\x00\x01\x00\x00", 4);
    w.p = big + at + 4 + 65536 + 4;
    w.bits = 0;
    tbw(&w, 1, 2); tbw(&w, 0, 1); tbw(&w, 999, 11);
    tome_rec(big, 0, "Two blocks", 65539, at, 4 + 65536 + 4 + 2);
    tome_big_sum(big, 1000);
    memset(&opt, 0, sizeof opt);
    opt.test_only = 1;
    test_make_memio(&io, &m, big, sizeof big);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_TOME, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    /* The farthest a copy reaches: the long form ('11') at level 11, its
     * field 16 bits wide here and capped at 15, so 32,767 + 5 * 2^11 + 1
     * = 43,008 back, the window's whole reach. */
    w.p = big + at + 4 + 65536 + 4;
    memset(w.p, 0, 2);
    w.bits = 0;
    tbw(&w, 1, 2); tbw(&w, 1, 1); tbw(&w, 1, 1); tbw(&w, 0x7FFF, 15);
    tome_rec(big, 0, "Two blocks", 65539, at, 4 + 65536 + 4 + 3);
    tome_big_sum(big, 43008);
    test_make_memio(&io, &m, big, sizeof big);
    cap_make(&sk, &cap);
    (void)unc_extract_as(UNC_FORMAT_TOME, &io, &sk, &al, NULL, &opt);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
}

/* An LZ4 block whose sequences ask for more than the frame's block size
 * stops within that size: 4 KB of input whose one match is 255-runs long
 * would otherwise write about 1 MB before the block's end was checked
 * (DECISIONS.md 2026-11-05, *the match longer than its block*). */
typedef struct { uint32_t bytes; int status, entries; } Lz4Count;
static int lz4c_begin(void *ctx, const UncEntryInfo *info)
{
    (void)info;
    ((Lz4Count *)ctx)->entries++;
    return 0;
}
static int lz4c_write(void *ctx, UncFork fork, const void *buf, int32_t len)
{
    (void)fork; (void)buf;
    ((Lz4Count *)ctx)->bytes += (uint32_t)len;
    return 0;
}
static int lz4c_end(void *ctx, int status)
{
    ((Lz4Count *)ctx)->status = status;
    return 0;
}

static void test_lz4_block_bound(void)
{
    enum { RUNS = 4000 };
    static uint8_t f[7 + 4 + 5 + RUNS + 1 + 1 + 4];
    uint32_t n = 0, bn, i;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    Lz4Count c;

    /* Magic, FLG v01 with independent blocks, BD 64 KB, and the header
     * checksum: byte 1 of XXH32 of FLG and BD (the frame format's HC; 0x82
     * by a Python XXH32 that gives 0xA7 for lz4's own `64 40`). */
    f[n++] = 0x04; f[n++] = 0x22; f[n++] = 0x4D; f[n++] = 0x18;
    f[n++] = 0x60; f[n++] = 0x40; f[n++] = 0x82;
    n += 4;                                  /* the block size, below */
    bn = n;
    f[n++] = 0x1F;                           /* 1 literal, match 15 + more */
    f[n++] = 'A';
    f[n++] = 0x01; f[n++] = 0x00;            /* offset 1 */
    for (i = 0; i < RUNS; i++) f[n++] = 0xFF;
    f[n++] = 0x00;                           /* match 4 + 15 + 255 * RUNS */
    f[n++] = 0x00;                           /* the last sequence, empty */
    f[bn - 4] = (uint8_t)(n - bn);
    f[bn - 3] = (uint8_t)((n - bn) >> 8);
    n += 4;                                  /* the end mark, zero */

    memset(&c, 0, sizeof c);
    sk.ctx = &c;
    sk.begin_entry = lz4c_begin;
    sk.write = lz4c_write;
    sk.end_entry = lz4c_end;
    sk.comment = NULL;
    test_make_alloc(&al);
    test_make_memio(&io, &m, f, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_LZ4);
    (void)unc_extract_as(UNC_FORMAT_LZ4, &io, &sk, &al, NULL, NULL);
    CHECK(c.entries == 1 && c.status == UNC_ERR_CORRUPT);
    CHECK(c.bytes <= 65536u);
}

/* How far into a file the uuencode and btoa probes look. The sniffer hands
 * every probe 512 bytes; a posting saved with its news headers (703 bytes in
 * fixtures' news.uu's shape) has its "begin" line past them, and both
 * readers scan 8 KB (UNC_SNIFF_TEXT). Before 2026-12-25 the probes read the
 * 512 only, and such a file sniffed as unknown.
 *
 * What this cannot see: the cost on a file that is not an archive, which
 * is a time (the commit message has the instruction counts), and the
 * Macintosh's own reads, which are the shell's. */
static void test_text_probe_depth(void)
{
    static uint8_t buf[9000];
    static const char uu[] = "begin 644 x\n#0V%T\n`\nend\n";
    static const char bt[] = "xbtoa5 4 small.txt Begin\n9jqN=q\n"
                             "xbtoa End N 4 4 E 51 S 1a4 R 97d\n";
    static const char pr[] = "begin your day with a good breakfast, "
                             "and the rest will follow\nnext line of prose\n";
    static const struct { const char *doc; uint32_t dl; UncFormat f; } k[3] = {
        { uu, sizeof uu - 1, UNC_FORMAT_UU },
        { bt, sizeof bt - 1, UNC_FORMAT_BTOA },
        { pr, sizeof pr - 1, UNC_FORMAT_UNKNOWN }
    };
    /* header lengths: past the head, on its edge, deep, and past 8 KB */
    static const uint32_t hl[] = { 0, 300, 500, 511, 512, 703, 4000, 8000,
                                   8100, 8300 };
    uint32_t h, i, j;
    MemIO m;
    UncIO io;

    for (i = 0; i < 3; i++) {
        for (h = 0; h < sizeof hl / sizeof hl[0]; h++) {
            uint32_t n = hl[h];
            UncFormat want = k[i].f;
            /* news headers: 60-character lines, "X-Header: ..." */
            for (j = 0; j < n; j++)
                buf[j] = (j % 60 == 59 || j == n - 1) ? '\n' : 'h';
            memcpy(buf + n, k[i].doc, k[i].dl);
            /* The marker line must start within UNC_SNIFF_TEXT bytes, and
             * the data line after it must end within them: 8100 does,
             * 8300 does not. */
            if (n + k[i].dl > 8192 && want != UNC_FORMAT_UNKNOWN &&
                n + (i ? 0u : 13u) + 8u > 8192u)
                want = UNC_FORMAT_UNKNOWN;
            test_make_memio(&io, &m, buf, n + k[i].dl);
            CHECK(unc_sniff(&io) == want);
        }
    }
    /* A NUL in the head is a binary file's: it is read as it always was
     * (a marker before the NUL still counts) but not read past. */
    memset(buf, 'h', 700);
    for (j = 59; j < 700; j += 60) buf[j] = '\n';
    buf[699] = '\n';
    buf[100] = 0;
    memcpy(buf + 700, uu, sizeof uu - 1);
    test_make_memio(&io, &m, buf, 700 + (uint32_t)sizeof uu - 1);
    CHECK(unc_sniff(&io) != UNC_FORMAT_UU);
    memcpy(buf, uu, sizeof uu - 1);
    buf[sizeof uu - 1] = 0;
    test_make_memio(&io, &m, buf, 700 + (uint32_t)sizeof uu - 1);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UU);
    /* A NUL after the head ends the scan, before a marker behind it. */
    memset(buf, 'h', 700);
    for (j = 59; j < 700; j += 60) buf[j] = '\n';
    buf[699] = '\n';
    buf[600] = 0;
    memcpy(buf + 700, uu, sizeof uu - 1);
    test_make_memio(&io, &m, buf, 700 + (uint32_t)sizeof uu - 1);
    CHECK(unc_sniff(&io) != UNC_FORMAT_UU);
    memcpy(buf + 700, bt, sizeof bt - 1);
    test_make_memio(&io, &m, buf, 700 + (uint32_t)sizeof bt - 1);
    CHECK(unc_sniff(&io) != UNC_FORMAT_BTOA);
    /* A marker line that ends the file, with its terminator: the scan
     * asks a line when it ends, so one the file or the 8 KB cuts short is
     * not asked (what this cannot see: that case is not pinned). */
    memset(buf, 'h', 700);
    for (j = 59; j < 700; j += 60) buf[j] = '\n';
    buf[699] = '\n';
    memcpy(buf + 700, "xbtoa Begin\n", 12);
    test_make_memio(&io, &m, buf, 712);
    CHECK(unc_sniff(&io) == UNC_FORMAT_BTOA);
    /* ... and CR line ends, in a header past the head. */
    for (j = 0; j < 700; j++) if (buf[j] == '\n') buf[j] = '\r';
    memcpy(buf + 700, uu, sizeof uu - 1);
    for (j = 700; j < 700 + sizeof uu - 1; j++) if (buf[j] == '\n') buf[j] = '\r';
    test_make_memio(&io, &m, buf, 700 + (uint32_t)sizeof uu - 1);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UU);

    /* Two or three documents past the head: the first in the text wins,
     * which is the order's meaning for what the head does not hold (btoa,
     * uuencode, BinHex), and the first "begin" line is the only one asked.
     * Each document is preceded by 60-character header lines. */
    {
        static const char bh[] = "(This file must be converted with BinHex "
                                 "4.0)\n:#h#!\n";
        static const char *const d[3] = { bt, uu, bh };
        static const UncFormat df[3] = { UNC_FORMAT_BTOA, UNC_FORMAT_UU,
                                         UNC_FORMAT_BINHEX };
        static const uint32_t dl[3] = { sizeof bt - 1, sizeof uu - 1,
                                        sizeof bh - 1 };
        uint32_t a, b, at = 1000, n;
        for (a = 0; a < 3; a++) {
            for (b = 0; b < 3; b++) {
                if (a == b) continue;
                memset(buf, 'h', 3000);
                for (j = 59; j < 3000; j += 60) buf[j] = '\n';
                buf[at - 1] = '\n';
                memcpy(buf + at, d[a], dl[a]);
                n = at + dl[a];
                memset(buf + n, 'h', 1500);
                for (j = 59; j < 1500; j += 60) buf[n + j] = '\n';
                buf[n + 1499] = '\n';
                memcpy(buf + n + 1500, d[b], dl[b]);
                test_make_memio(&io, &m, buf, n + 1500 + dl[b]);
                CHECK(unc_sniff(&io) == df[a]);
            }
        }
        /* A "begin" line whose data line is mail ends the question: a
         * second one, a good one, is not looked at. */
        memset(buf, 'h', 1000);
        for (j = 59; j < 1000; j += 60) buf[j] = '\n';
        buf[999] = '\n';
        memcpy(buf + 1000, pr, sizeof pr - 1);
        n = 1000 + (uint32_t)sizeof pr - 1;
        memcpy(buf + n, uu, sizeof uu - 1);
        test_make_memio(&io, &m, buf, n + (uint32_t)sizeof uu - 1);
        CHECK(unc_sniff(&io) != UNC_FORMAT_UU);
        /* The probes' line tests are not loosened: btoa's marker line is
         * 11 bytes at least, and "begin" has its space. */
        memset(buf, 'h', 1000);
        for (j = 59; j < 1000; j += 60) buf[j] = '\n';
        buf[999] = '\n';
        memcpy(buf + 1000, "xbtoa5 abc\n", 11);
        test_make_memio(&io, &m, buf, 1011);
        CHECK(unc_sniff(&io) != UNC_FORMAT_BTOA);
        memcpy(buf + 1000, "begin644 x\n#0V%T\n`\n", 20);
        test_make_memio(&io, &m, buf, 1020);
        CHECK(unc_sniff(&io) != UNC_FORMAT_UU);
        /* After a BinHex banner the lines are BinHex's, whatever they
         * open with. */
        memset(buf, 'h', 700);
        for (j = 59; j < 700; j += 60) buf[j] = '\n';
        buf[699] = '\n';
        memcpy(buf + 700, bh, 46);
        memcpy(buf + 746, bt, sizeof bt - 1);
        test_make_memio(&io, &m, buf, 746 + (uint32_t)sizeof bt - 1);
        CHECK(unc_sniff(&io) == UNC_FORMAT_BINHEX);
        /* A BinHex banner behind a header still reads as BinHex. */
        memset(buf, 'h', 3000);
        for (j = 59; j < 3000; j += 60) buf[j] = '\n';
        buf[2999] = '\n';
        memcpy(buf + 3000, bh, sizeof bh - 1);
        test_make_memio(&io, &m, buf, 3000 + (uint32_t)sizeof bh - 1);
        CHECK(unc_sniff(&io) == UNC_FORMAT_BINHEX);
    }
}

static void test_btoa(void)
{
    static const char v5[] =
        "xbtoa5 78 small.txt Begin\n"
        "9jqN=q\n"
        "xbtoa End N 4 4 E 51 S 1a4 R 97d\n";
    static const char v4[] =
        "xbtoa Begin\n"
        "9jqN=\n"
        "xbtoa End N 4 4 E 45 S 11f R 4bc\n";
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_alloc(&al);

    test_make_memio(&io, &m, (const uint8_t *)v5, (uint32_t)sizeof v5 - 1);
    CHECK(unc_sniff(&io) == UNC_FORMAT_BTOA);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_BTOA, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 4 && memcmp(cap.data[0], "Mac\n", 4) == 0);
    /* Version 5 names the file; the entry takes that name. */
    CHECK(cap.info[0].name_len == 9 &&
          memcmp(cap.info[0].name, "small.txt", 9) == 0);

    test_make_memio(&io, &m, (const uint8_t *)v4, (uint32_t)sizeof v4 - 1);
    CHECK(unc_sniff(&io) == UNC_FORMAT_BTOA);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_BTOA, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 4 && memcmp(cap.data[0], "Mac\n", 4) == 0);

    /* A flipped body character must be a per-entry error. Establish
     * that this test CAN fail: the same stream with one character
     * changed has to come back wrong. */
    {
        char bad[sizeof v5];
        memcpy(bad, v5, sizeof v5);
        bad[27] = bad[27] == '!' ? '#' : '!';
        test_make_memio(&io, &m, (const uint8_t *)bad, (uint32_t)sizeof v5 - 1);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_BTOA, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] != UNC_OK);
    }

    /* Prose that merely contains the word is not an archive. */
    {
        static const char prose[] =
            "I used xbtoa Begin once, years ago, and it worked.\n";
        test_make_memio(&io, &m, (const uint8_t *)prose,
                        (uint32_t)sizeof prose - 1);
        CHECK(unc_sniff(&io) != UNC_FORMAT_BTOA);
    }

    /* A ten-field End line (one short of eleven) must be refused, not
     * read its eleventh field (the rot checksum) from off[10]/flen[10],
     * which `btoa_fields` leaves uninitialised. */
    {
        static const char short_end[] =
            "xbtoa Begin\n"
            "9jqN=\n"
            "xbtoa End N 4 4 E 45 S 11f R\n";
        test_make_memio(&io, &m, (const uint8_t *)short_end,
                        (uint32_t)sizeof short_end - 1);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_BTOA, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CORRUPT);
    }
}

/* base64 and MIME. tests/harness/run_mime.py grades both against munpack and
 * deark; these are here so `ci.sh` covers them on a clone with no
 * reference/ directory, and they are hand-built rather than generated:
 * "Mac\n" is `TWFjCg==`, which anyone can check by eye. */
static void test_base64_mime(void)
{
    static const char wrapped[] =
        "begin-base64 644 small.txt\n"
        "TWFjCg==\n"
        "====\n";
    /* An appledouble message: an application/applefile part carrying a
     * real name, the Finder info and a four-byte resource fork, then
     * the data fork. The applefile is 26 + 3*12 = 62 bytes of header
     * and table, then "small.txt", 32 bytes of Finder info, "RSRC". */
    static const char msg[] =
        "From: someone\r\n"
        "MIME-Version: 1.0\r\n"
        "Content-Type: multipart/appledouble; boundary=\"=b=\"\r\n"
        "\r\n"
        "--=b=\r\n"
        "Content-Type: application/applefile\r\n"
        "Content-Transfer-Encoding: base64\r\n"
        "\r\n"
        "AAUWBwACAAAAAAAAAAAAAAAAAAAAAAAAAAMAAAADAAAAPgAAAAkAAAAJAAAARwAA\r\n"
        "ACAAAAACAAAAZwAAAARzbWFsbC50eHRURVhUVFRYVAAAAAAAAAAAAAAAAAAAAAAA\r\n"
        "AAAAAAAAAFJTUkM=\r\n"
        "--=b=\r\n"
        "Content-Type: application/octet-stream\r\n"
        "Content-Transfer-Encoding: base64\r\n"
        "\r\n"
        "TWFjCg==\r\n"
        "--=b=--\r\n";
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_alloc(&al);

    /* The named base64 shape, which carries a filename. */
    test_make_memio(&io, &m, (const uint8_t *)wrapped, (uint32_t)sizeof wrapped - 1);
    CHECK(unc_sniff(&io) == UNC_FORMAT_BASE64);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_BASE64, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 4 && memcmp(cap.data[0], "Mac\n", 4) == 0);
    CHECK(cap.info[0].name_len == 9 &&
          memcmp(cap.info[0].name, "small.txt", 9) == 0);

    /* multipart/appledouble: one entry, both forks, and the type and
     * creator out of the applefile's Finder-info entry. */
    test_make_memio(&io, &m, (const uint8_t *)msg, (uint32_t)sizeof msg - 1);
    CHECK(unc_sniff(&io) == UNC_FORMAT_MIME);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MIME, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 4 && memcmp(cap.data[0], "Mac\n", 4) == 0);
    CHECK(cap.rlen[0] == 4 && memcmp(cap.rsrc[0], "RSRC", 4) == 0);
    CHECK(cap.info[0].type == 0x54455854u);         /* 'TEXT' */
    CHECK(cap.info[0].creator == 0x54545854u);      /* 'TTXT' */
    CHECK(cap.info[0].name_len == 9 &&
          memcmp(cap.info[0].name, "small.txt", 9) == 0);

    /* Neither probe may claim ordinary text: the message needs
     * something to extract, and a bare base64 body needs the shape of
     * one. Establish that these tests can fail — the two streams above
     * DO get claimed, three lines up each. */
    {
        static const char prose[] =
            "Subject: not a message\n"
            "This is a note about Content-Type: and base64, in prose.\n";
        test_make_memio(&io, &m, (const uint8_t *)prose,
                        (uint32_t)sizeof prose - 1);
        CHECK(unc_sniff(&io) != UNC_FORMAT_MIME);
        CHECK(unc_sniff(&io) != UNC_FORMAT_BASE64);
    }
}

static void test_resfork_find(void)
{
    /* A minimal resource fork holding 'MKey' 0 = eight bytes. */
    uint8_t fork[16 + 12 + 30 + 2 + 8 + 12 + 2];
    uint32_t off = 0, len = 0;
    uint32_t dataoff = 16, mapoff = 16 + 12, i;

    memset(fork, 0, sizeof fork);
    unc_put_u32be(fork + 0, dataoff);
    unc_put_u32be(fork + 4, mapoff);
    unc_put_u32be(fork + 8, 12);                    /* data length      */
    unc_put_u32be(fork + 12, (uint32_t)sizeof fork - mapoff);
    unc_put_u32be(fork + dataoff, 8);               /* resource length  */
    for (i = 0; i < 8; i++) fork[dataoff + 4 + i] = (uint8_t)(0x11 * i);
    fork[mapoff + 24] = 0; fork[mapoff + 25] = 28;  /* type list offset */
    {
        uint8_t *tl = fork + mapoff + 28;
        tl[0] = 0; tl[1] = 0;                       /* one type - 1     */
        memcpy(tl + 2, "MKey", 4);
        tl[6] = 0; tl[7] = 0;                       /* one ref - 1      */
        tl[8] = 0; tl[9] = 10;                      /* ref list offset  */
        tl[10] = 0; tl[11] = 0;                     /* id 0             */
        tl[12] = 0; tl[13] = 0;                     /* name offset -1   */
        tl[14] = 0;                                 /* attributes       */
        tl[15] = 0; tl[16] = 0; tl[17] = 0;         /* data offset 0    */
    }
    CHECK(unc_resfork_find(fork, (uint32_t)sizeof fork, 0x4D4B6579u, 0,
                           &off, &len) == UNC_OK);
    CHECK(len == 8 && off == dataoff + 4);
    CHECK(unc_resfork_find(fork, (uint32_t)sizeof fork, 0x4D4B6579u, 1,
                           &off, &len) == UNC_ERR_FORMAT);
    CHECK(unc_resfork_find(fork, (uint32_t)sizeof fork, 0x76657273u, 0,
                           &off, &len) == UNC_ERR_FORMAT);
    /* Truncation must be refused, not read past. */
    CHECK(unc_resfork_find(fork, 20, 0x4D4B6579u, 0, &off, &len)
          == UNC_ERR_FORMAT);
    /* An offset+length pair that wraps 32-bit must be refused, not let a
     * wild `mapoff` through to the `fork + mapoff + 24` read. */
    {
        uint8_t w[64];
        memset(w, 0, sizeof w);
        unc_put_u32be(w + 4, 0xFFFFFFF0u);      /* mapoff */
        unc_put_u32be(w + 12, 0x20u);           /* maplen: mapoff+maplen wraps */
        CHECK(unc_resfork_find(w, (uint32_t)sizeof w, 0x4D4B6579u, 0,
                               &off, &len) == UNC_ERR_FORMAT);
    }
}

/* ------------------------------------------------------------------ */
/* The path walker, which has no chosen depth limit                   */
/*                                                                    */
/* It had one until 2026-10-07 — UNC_PATH_MAXDEPTH, 24, sized two     */
/* fixed arrays, and was measured against nothing. A Macintosh takes  */
/* 250 levels (FORMATS.md, *What the DESTINATION actually allows*).   */
/* The limit now is the path STRING, and UNC_PATH_DEPTH_MAX where the */
/* string does not bind (8 and 9 below); these assert that.           */
/* ------------------------------------------------------------------ */

static void test_path_depth(void)
{
    UncPath p;
    UncEntryInfo e;
    uint8_t nm[40];
    int i;

    /* 1. Depth far past the old limit, with the path exactly right at
     *    the bottom. One character a level, so 100 levels is 199 bytes
     *    and the string never fills. */
    unc_path_init(&p, NULL);
    for (i = 0; i < 100; i++) {
        nm[0] = (uint8_t)('a' + (i % 26));
        CHECK(unc_path_push(&p, nm, 1) == UNC_OK);
    }
    CHECK(p.depth == 100);
    CHECK(p.len == 199);                      /* 100 names + 99 separators */
    CHECK(p.w == p.buf);                      /* no host buffer offered */
    CHECK(p.lost == 0);
    CHECK(p.truncdepth == 0);
    CHECK(p.buf[0] == 'a' && p.buf[1] == '/' && p.buf[2] == 'b');

    /* 2. Popping back up by SCANNING, which is what replaced the arrays.
     *    Every level has to come back exactly. */
    for (i = 99; i >= 0; i--) {
        unc_path_pop(&p);
        CHECK(p.depth == i);
        CHECK(p.len == (i ? (uint16_t)(2 * i - 1) : 0));
    }
    CHECK(p.len == 0 && p.depth == 0);

    /* 3. A '/' inside a component becomes ':' on the way in, which is
     *    what makes the scan exact rather than a guess: pop must land on
     *    the separator this walker wrote and not on one from a name. */
    unc_path_init(&p, NULL);
    CHECK(unc_path_push(&p, (const uint8_t *)"a", 1) == UNC_OK);
    CHECK(unc_path_push(&p, (const uint8_t *)"x/y", 3) == UNC_OK);
    CHECK(p.len == 5 && p.buf[1] == '/' && p.buf[3] == ':');
    unc_path_pop(&p);
    CHECK(p.len == 1 && p.depth == 1);        /* back to "a", not to "a/x" */

    /* 4. The string filling is the ONE failure, and it is counted so the
     *    pops stay balanced — four of the five walks pop by a count, and
     *    an uncounted omission misfiles every entry after it (BLOCKERS.md). */
    unc_path_init(&p, NULL);
    for (i = 0; i < 40; i++) nm[i] = (uint8_t)'w';
    for (i = 0; i < 8; i++)
        CHECK(unc_path_push(&p, nm, 31) == UNC_OK);
    CHECK(p.len == UNC_NAME_MAX);             /* 8 x 31 + 7 = 255 exactly */
    CHECK(p.truncdepth == 0);                 /* exactly full is not cut */
    CHECK(unc_path_push(&p, nm, 31) == UNC_ERR_TRUNCATED);
    CHECK(p.lost == 1);
    CHECK(p.depth == 8);                      /* the path did not move */
    CHECK(unc_path_askdepth(&p) == 9);        /* but the archive's did */
    CHECK(unc_path_push(&p, nm, 31) == UNC_ERR_TRUNCATED);
    CHECK(p.lost == 2);

    /* 5. With no host buffer the path stopped at UNC_NAME_MAX and what
     *    did not fit was never counted, so the length is 0 — the
     *    documented "the format cannot say" (macextract.h) rather than a
     *    number for a path nothing here holds. A host that offers a
     *    buffer gets the whole thing instead; `run_names.py` grades THAT
     *    on a real archive, through the CLI's 64 KB. */
    unc_entry_clear(&e);
    unc_path_leaf(&p, &e, (const uint8_t *)"leaf.txt", 8);
    CHECK(e.name_truncated == 1);
    CHECK(e.name_full_len == 0);

    /* 6. The omissions unwind before the real levels do. */
    unc_path_pop(&p);
    CHECK(p.lost == 1 && p.depth == 8);
    unc_path_pop(&p);
    CHECK(p.lost == 0 && p.depth == 8);
    unc_path_pop(&p);
    CHECK(p.depth == 7);

    /* 7. A component that PARTLY fits is a cut, not an omission: the
     *    separator is there, so the scan still finds it and the pop is
     *    exact — only the name is short. `truncdepth` marks it and comes
     *    back up with it. */
    unc_path_init(&p, NULL);
    for (i = 0; i < 7; i++)
        CHECK(unc_path_push(&p, nm, 31) == UNC_OK);
    CHECK(p.len == 223 && p.truncdepth == 0);
    CHECK(unc_path_push(&p, nm, 40) == UNC_OK);   /* 31 of 40 fit */
    CHECK(p.len == UNC_NAME_MAX);
    CHECK(p.truncdepth == 8);
    CHECK(p.lost == 0);                           /* cut, not omitted */
    unc_path_pop(&p);
    CHECK(p.depth == 7 && p.len == 223);          /* the scan still works */
    CHECK(p.truncdepth == 0);                     /* and the cut came back */

    /* 8. The string is not what bounds `depth`: an EMPTY name on an
     *    empty path writes no byte, so the string never fills. The
     *    walker's own test stops it at UNC_PATH_DEPTH_MAX, counts the
     *    rest, and the pops still balance. Until 2026-12-24 this went
     *    to 300 and Now Compress indexed a 256-word array by it. */
    unc_path_init(&p, NULL);
    for (i = 0; i < 300; i++) (void)unc_path_push(&p, nm, 0);
    CHECK(p.depth == UNC_PATH_DEPTH_MAX);
    CHECK(p.len == 0);
    CHECK(unc_path_askdepth(&p) == 300);
    for (i = 0; i < 300; i++) unc_path_pop(&p);
    CHECK(p.depth == 0 && p.lost == 0 && p.truncdepth == 0);

    /* 9. Nor does it where the host offered a buffer longer than ours:
     *    64 KB holds 300 one-letter levels in 599 bytes. */
    {
        static uint8_t big[65536];
        UncCtx cx;
        memset(&cx, 0, sizeof cx);
        cx.opt.long_name = big;
        cx.opt.long_name_cap = (uint32_t)sizeof big;
        unc_path_init(&p, &cx);
        CHECK(p.w == big);
        for (i = 0; i < 300; i++) (void)unc_path_push(&p, nm, 1);
        CHECK(p.depth == UNC_PATH_DEPTH_MAX);
        CHECK(p.len == 2 * UNC_PATH_DEPTH_MAX - 1);
        CHECK(p.lost == 300 - UNC_PATH_DEPTH_MAX);
        unc_entry_clear(&e);
        unc_path_leaf(&p, &e, (const uint8_t *)"leaf", 4);
        CHECK(e.name_truncated == 1);             /* cut, and said so */
        for (i = 0; i < 300; i++) unc_path_pop(&p);
        CHECK(p.depth == 0 && p.lost == 0 && p.len == 0);
    }
}

/* ------------------------------------------------------------------ */
/* Crafted-malformed regressions: each input tripped a memory error or  */
/* an infinite loop before the fix beside it (verified under ASan/UBSan */
/* by ci's sanitizer build).                                            */
/* ------------------------------------------------------------------ */
/* A host that stops answering: a walk that makes no sink call while it
 * loops has nothing else to be caught by. */
static uint32_t gLoopReads;
static int32_t loop_read(void *ctx, void *buf, int32_t len)
{
    if (++gLoopReads >= 4096) return -1;
    return mio_read(ctx, buf, len);
}

/* A StuffIt archive of one `JPEG Lossy` entry (Optimizer id 3): a 40 x 8
 * grey TIFF of five blocks, every quantiser `q`, every block's DC
 * difference an `n`-bit word `dc` and nothing else (the AC table's one
 * code is the end of block). tools-free twin of the review's mk_ccube.py. */
static uint32_t ccube_synth(uint8_t *out, uint16_t q, uint32_t n, uint32_t dc)
{
    uint8_t tiff[400], pay[480], plain[40 * 8];
    uint8_t scan[64];
    uint32_t t = 0, o, i, k, nbits = 0, tl, ifd = 8, body, qat, dcat, acat,
             segat, dataat, sl;
    uint16_t crc;
    static const uint16_t tg[8][3] = {
        { 256, 3, 40 }, { 257, 3, 8 }, { 259, 3, 32865 }, { 277, 3, 1 },
        { 324, 4, 0 }, { 33606, 4, 0 }, { 33607, 4, 0 }, { 33608, 4, 0 }
    };

    memset(tiff, 0, sizeof tiff);
    memset(scan, 0, sizeof scan);
    body = ifd + 2 + 8 * 12 + 4;
    qat = body; dcat = qat + 128; acat = dcat + 17; segat = acat + 17;
    dataat = segat + 4;
    /* five blocks: the DC code '0', n bits of `dc`, the AC code '0' */
    for (k = 0; k < 5; k++) {
        nbits++;
        for (i = 0; i < n; i++, nbits++)
            if ((dc >> (n - 1 - i)) & 1u) scan[nbits >> 3] |= (uint8_t)(0x80u >> (nbits & 7));
        nbits++;
    }
    sl = (nbits + 7) / 8;
    scan[sl] = 0xFF; scan[sl + 1] = 0xD0; scan[sl + 2] = 0;
    sl += 3;
    tiff[t++] = 'M'; tiff[t++] = 'M'; tiff[t++] = 0; tiff[t++] = 42;
    put32(tiff + 4, ifd);
    tiff[8] = 0; tiff[9] = 8;
    for (i = 0; i < 8; i++) {
        uint8_t *e = tiff + 10 + i * 12;
        e[0] = (uint8_t)(tg[i][0] >> 8); e[1] = (uint8_t)tg[i][0];
        e[3] = (uint8_t)tg[i][1];
        e[7] = 1;
        if (tg[i][1] == 3) { e[8] = (uint8_t)(tg[i][2] >> 8); e[9] = (uint8_t)tg[i][2]; }
    }
    put32(tiff + 10 + 4 * 12 + 8, segat);
    put32(tiff + 10 + 5 * 12 + 8, qat);
    put32(tiff + 10 + 6 * 12 + 8, dcat);
    put32(tiff + 10 + 7 * 12 + 8, acat);
    for (i = 0; i < 64; i++) { tiff[qat + 2 * i] = (uint8_t)(q >> 8); tiff[qat + 2 * i + 1] = (uint8_t)q; }
    tiff[dcat] = 1; tiff[dcat + 16] = (uint8_t)n;     /* one 1-bit code: size n */
    tiff[acat] = 1; tiff[acat + 16] = 0;              /* one 1-bit code: EOB */
    put32(tiff + segat, dataat);
    memcpy(tiff + dataat, scan, sl);
    tl = dataat + sl;
    memset(pay, 0, 80);
    pay[3] = 1; pay[5] = 40; pay[7] = 8;
    put32(pay + 10, tl); put32(pay + 14, 80); put32(pay + 18, 0xFFFFFFFFu);
    memcpy(pay + 80, tiff, tl);
    memset(plain, 0, sizeof plain);
    o = sit_synth(out, "j", 0x40, pay, 80 + tl, plain, sizeof plain);
    out[22 + 106] = 3;
    crc = unc_crc16_arc(0, out + 22, 110);
    out[22 + 110] = (uint8_t)(crc >> 8); out[22 + 111] = (uint8_t)crc;
    return o;
}

/* ShrinkIt: a master header (version 0, `n` records) and then `n`
 * records, each one data thread of `fmt`, `eof` bytes declared, `clen`
 * bytes stored. Version 0 records carry no thread CRC to grade. */
static uint32_t nufx_master(uint8_t *p, uint32_t nrec)
{
    uint16_t crc;
    memset(p, 0, 48);
    p[0] = 0x4e; p[1] = 0xf5; p[2] = 0x46; p[3] = 0xe9; p[4] = 0x6c; p[5] = 0xe5;
    put32le(p + 8, nrec);
    crc = unc_crc16_xmodem(0, p + 8, 40);
    put16le(p + 6, crc);
    return 48;
}

static uint32_t nufx_record(uint8_t *p, uint32_t fmt, uint32_t eof,
                            const uint8_t *data, uint32_t clen)
{
    uint16_t crc;
    memset(p, 0, 74);
    p[0] = 0x4e; p[1] = 0xf5; p[2] = 0x46; p[3] = 0xd8;
    put16le(p + 6, 58);                        /* attributes: the fixed part */
    put32le(p + 10, 1);                        /* one thread */
    put16le(p + 58, 2);                        /* class: data */
    put16le(p + 60, fmt);
    put16le(p + 62, 0);                        /* kind: the data fork */
    put32le(p + 66, eof);
    put32le(p + 70, clen);
    crc = unc_crc16_xmodem(0, p + 6, 74 - 6);
    put16le(p + 4, crc);
    memcpy(p + 74, data, clen);
    return 74 + clen;
}

#include <time.h>
static void test_malformed_regressions(void)
{
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    test_make_alloc(&al);

    /* MIME multipart/appledouble: an applefile NAME entry whose offset
     * (0xFFFFFFF0) wrapped the `off + elen <= got` bounds check and was
     * read far past the decoded prefix. It must be ignored, not chased.
     * The assertion that matters is that extraction RETURNS — ASan would
     * trap the out-of-bounds read otherwise. */
    {
        static const char msg[] =
            "MIME-Version: 1.0\r\n"
            "Content-Type: multipart/appledouble; boundary=\"=b=\"\r\n"
            "\r\n"
            "--=b=\r\n"
            "Content-Type: application/applefile\r\n"
            "Content-Transfer-Encoding: base64\r\n"
            "\r\n"
            "AAUWBwACAAAAAAAAAAAAAAAAAAAAAAAAAAEAAAAD////8AAAACA=\r\n"
            "--=b=\r\n"
            "Content-Type: application/octet-stream\r\n"
            "Content-Transfer-Encoding: base64\r\n"
            "\r\n"
            "TWFjCg==\r\n"
            "--=b=--\r\n";
        test_make_memio(&io, &m, (const uint8_t *)msg, (uint32_t)sizeof msg - 1);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_MIME, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1);
    }

    /* Compact Pro: a large commentlen with a host that sets no comment
     * callback advanced the index cursor past the cached index, and the
     * wrapped bounds check in cpt_index_read then read off its end. */
    {
        uint8_t cpt[108];
        memset(cpt, 0, sizeof cpt);
        cpt[0] = 1;
        unc_put_u32be(cpt + 4, 8);           /* index offset */
        cpt[13] = 1;                         /* nentries (u16be) */
        cpt[14] = 255;                       /* commentlen */
        test_make_memio(&io, &m, cpt, (uint32_t)sizeof cpt);
        cap_make(&sk, &cap);
        sk.comment = NULL;                   /* the documented no-comment host */
        CHECK(unc_extract_as(UNC_FORMAT_COMPACTPRO, &io, &sk, &al, NULL, NULL)
              != UNC_OK);                    /* an error, not an OOB read */
    }

    /* Compact Pro: an ENCRYPTED entry whose forks fall past EOF must be
     * rejected as corrupt — before, only the plain path checked the extent,
     * so the encrypted one reached the cipher and the password prompt on
     * forks that cannot be in the file. */
    {
        uint8_t cpt[62];
        memset(cpt, 0, sizeof cpt);
        cpt[0] = 1;
        unc_put_u32be(cpt + 4, 8);           /* index offset */
        cpt[13] = 1;                         /* nentries (u16be) */
        /* cpt[14] commentlen = 0 */
        cpt[15] = 0x01;                      /* entry: name length 1, a file */
        cpt[16] = 'A';                       /* name */
        cpt[17] = 1;                         /* meta[0]  filevol */
        /* meta: fileoffs 0, flags bit0 = encrypted, rcomp/dcomp past EOF */
        cpt[17 + 28] = 0x01;                 /* meta[27..28] flags = 1 */
        unc_put_u32be(cpt + 17 + 37, 0x10000000u);  /* meta[37] rcomp */
        unc_put_u32be(cpt + 17 + 41, 0x10000000u);  /* meta[41] dcomp */
        test_make_memio(&io, &m, cpt, (uint32_t)sizeof cpt);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_COMPACTPRO, &io, &sk, &al, NULL, NULL)
              == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_CORRUPT);
    }

    /* DiskDoubler DDAR: a record whose data size (-124) wraps the step
     * `start + datasize + rsrcsize` back onto itself. Listing it printed
     * the same entry for ever; the walk must refuse to step backward. */
    {
        uint8_t d[78 + 124];
        uint16_t crc;
        UncOptions opt;
        memset(d, 0, 78);
        memcpy(d, "DDAR", 4);
        crc = unc_crc16_xmodem(0, d, 76);
        d[76] = (uint8_t)(crc >> 8); d[77] = (uint8_t)crc;
        ddar_entry(d + 78, "a", 0, 0, 0xFFFFFF84u, 0, 0);
        memset(&opt, 0, sizeof opt);
        opt.list_only = 1;
        test_make_memio(&io, &m, d, (uint32_t)sizeof d);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                             &opt) == UNC_ERR_CORRUPT);
        CHECK(cap.count == 1);
    }

    /* DiskDoubler DDA2: the second record's total (-46) steps back to
     * the first, and the two then alternated for ever. */
    {
        uint8_t d[62 + 46 + 46];
        uint16_t crc;
        memset(d, 0, 62);
        memcpy(d, "DDA2", 4);
        crc = unc_crc16_xmodem(0, d, 60);
        d[60] = (uint8_t)(crc >> 8); d[61] = (uint8_t)crc;
        dda2_rec(d + 62, 46, 0, "a", (uint32_t)-2, 46);   /* level -2: skipped */
        dda2_rec(d + 108, 46, 0, "b", (uint32_t)-2, (uint32_t)-46);
        test_make_memio(&io, &m, d, (uint32_t)sizeof d);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                             NULL) == UNC_ERR_CORRUPT);
    }

    /* DiskDoubler DDA2: a folder at level 0x1FFFFFFD, then one at level
     * 0. The level is a word off the record, and the walk popped the
     * path once per level of difference, with nothing to pop and no
     * progress call: seconds here, 37 at 0x7FFFFFFD. Nothing in the
     * walk reports it, so the clock is what is read (3.5 s under ASan
     * before the fix, microseconds after). A record at level word
     * 0x80000000 rides along: (int)word - 2 overflowed there. */
    {
        uint8_t d[62 + 88 + 88 + 46 + 46];
        uint16_t crc;
        clock_t t0;
        UncOptions opt;
        memset(d, 0, 62);
        memcpy(d, "DDA2", 4);
        crc = unc_crc16_xmodem(0, d, 60);
        d[60] = (uint8_t)(crc >> 8); d[61] = (uint8_t)crc;
        dda2_rec(d + 62, 88, 0x8000, "a", 0x1FFFFFFDu, 88);
        dda2_rec(d + 150, 88, 0x8000, "b", 0, 88);
        dda2_rec(d + 238, 46, 0x1000, "c", 0x7FFFFFFEu, 46);
        dda2_rec(d + 284, 46, 0xBBBB, "", 0, 46);
        memset(&opt, 0, sizeof opt);
        opt.list_only = 1;
        test_make_memio(&io, &m, d, (uint32_t)sizeof d);
        cap_make(&sk, &cap);
        t0 = clock();
        CHECK(unc_extract_as(UNC_FORMAT_DISKDOUBLER, &io, &sk, &al, NULL,
                             &opt) == UNC_OK);
        CHECK(clock() - t0 < CLOCKS_PER_SEC / 2);
        CHECK(cap.count == 2);
    }

    /* C-Cube JPEG: a DC difference of 16384 under a quantiser of 65535
     * is a coefficient of 1,073,725,440, and the transform's first
     * `* 8` overflowed (UBSan trap); two of 32767 under 1 sum past
     * what a predictor means. Both blocks are refused per entry, where
     * 5 blocks of 1,024 under 1 (the largest coefficient in any of the
     * 69 specimens is 1,053) decode. */
    {
        uint8_t cc[1024];
        uint32_t cl, i;
        static const struct { uint16_t q; uint32_t n, dc, ok; } cs[] = {
            { 65535, 15, 16384, 0 }, { 1, 15, 32767, 0 }, { 1, 11, 1024, 1 }
        };
        for (i = 0; i < 3; i++) {
            cl = ccube_synth(cc, cs[i].q, cs[i].n, cs[i].dc);
            test_make_memio(&io, &m, cc, cl);
            cap_make(&sk, &cap);
            CHECK(unc_extract_as(UNC_FORMAT_SIT, &io, &sk, &al, NULL, NULL)
                  == UNC_OK);
            CHECK(cap.count == 1);
            CHECK(cs[i].ok ? cap.status[0] == UNC_OK
                           : cap.status[0] == UNC_ERR_CORRUPT);
        }
    }

    /* ShrinkIt: the master header says two records and the file ends
     * first. It is a cut archive wherever the cut falls (NufxLib reads
     * mhTotalRecords headers and fails on a short one): between the
     * records, inside the second's header, inside its data. All three
     * ended "ok" before 2026-12-24 (the first two with the one entry
     * before the cut, the third with the second reported truncated). */
    {
        uint8_t a[512];
        uint32_t o = nufx_master(a, 2), cutat[4], k, whole;
        static const uint8_t d3[3] = { 'a', 'b', 'c' };
        UncOptions opt;
        memset(&opt, 0, sizeof opt);
        opt.list_only = 1;
        o += nufx_record(a + o, 0, 3, d3, 3);
        cutat[0] = o;                               /* between the records */
        o += nufx_record(a + o, 0, 3, d3, 3);
        whole = o;
        cutat[1] = cutat[0] + 30;                   /* inside the header */
        cutat[2] = whole - 1;                       /* inside the data */
        cutat[3] = whole;
        for (k = 0; k < 4; k++) {
            test_make_memio(&io, &m, a, cutat[k]);
            cap_make(&sk, &cap);
            CHECK(unc_extract_as(UNC_FORMAT_NUFX, &io, &sk, &al, NULL,
                                 k == 2 ? NULL : &opt)
                  == (k == 3 ? UNC_OK : UNC_ERR_TRUNCATED));
        }
    }

    /* ShrinkIt: a squeezed thread is as long as its header says. The
     * stream here is one node, `1` for 'a' and `0` for the stop symbol:
     * "aaa" and the stop. A header declaring 4 bytes (it decoded 0 on
     * the review's 2-record file) or 2 was accepted: SQ has no length
     * of its own and a version 0 record no thread CRC. */
    {
        uint8_t a[256];
        static const uint8_t sq[7] = { 1, 0, 0xFF, 0xFE, 0x9E, 0xFF, 0x07 };
        static const uint32_t declared[3] = { 3, 4, 2 };
        uint32_t k, o;
        for (k = 0; k < 3; k++) {
            o = nufx_master(a, 1);
            o += nufx_record(a + o, 1, declared[k], sq, sizeof sq);
            test_make_memio(&io, &m, a, o);
            cap_make(&sk, &cap);
            CHECK(unc_extract_as(UNC_FORMAT_NUFX, &io, &sk, &al, NULL, NULL)
                  == UNC_OK);
            CHECK(cap.count == 1);
            CHECK(cap.status[0] == (k == 0 ? UNC_OK : UNC_ERR_CORRUPT));
            if (k == 0) CHECK(cap.dlen[0] == 3 && cap.data[0][0] == 'a');
        }
    }

    /* StuffIt 5: a directory marker with a zero header size left `pos`
     * unchanged, so the walk looped forever while numentries grew. (The
     * forced extractor still runs the probe, so the banner is genuine;
     * the four year digits are wildcards.) */
    {
        static const unsigned char banner[] =
            "StuffIt (c)1997-2000 Aladdin Systems, Inc., "
            "http://www.aladdinsys.com/StuffIt/\r\n";
        uint8_t s[184];
        memset(s, 0, sizeof s);
        memcpy(s, banner, 80);
        s[82] = 5;                           /* archive version */
        s[93] = 1;                           /* numfiles (u16be) */
        unc_put_u32be(s + 94, 100);          /* first entry offset */
        unc_put_u32be(s + 100, 0xA5A5A5A5u); /* SIT5_ID */
        s[104] = 1;                          /* entry version */
        /* header size (s+106..107) stays 0 -> marker makes no progress */
        s[109] = 0x40;                       /* SIT5_DIRECTORY */
        unc_put_u32be(s + 134, 0xFFFFFFFFu); /* datalen = marker */
        test_make_memio(&io, &m, s, (uint32_t)sizeof s);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_SIT5, &io, &sk, &al, NULL, NULL)
              == UNC_ERR_CORRUPT);
    }

    /* The step of a walk, which ARC and ShrinkIt now take through one
     * function: past this header, inside the container, never wrapped. */
    {
        static const uint8_t none[1] = { 0 };
        uint32_t pos;
        test_make_memio(&io, &m, none, 1000);    /* only its size is asked */
        pos = 100; CHECK(unc_walk_next(&io, &pos, 29, 71) == UNC_OK && pos == 200);
        pos = 100; CHECK(unc_walk_next(&io, &pos, 29, 871) == UNC_OK && pos == 1000);
        pos = 100; CHECK(unc_walk_next(&io, &pos, 29, 872) == UNC_ERR_TRUNCATED
                         && pos == 100);
        pos = 100; CHECK(unc_walk_next(&io, &pos, 29, 0xFFFFFFE3u)
                         == UNC_ERR_TRUNCATED);  /* 29 + this is 0 */
        pos = 100; CHECK(unc_walk_next(&io, &pos, 29, 0xFFFFFF7Fu)
                         == UNC_ERR_TRUNCATED);  /* pos + all of it is 0 */
        pos = 100; CHECK(unc_walk_next(&io, &pos, 0, 0) == UNC_ERR_CORRUPT);
        pos = 1001; CHECK(unc_walk_next(&io, &pos, 1, 0) == UNC_ERR_TRUNCATED);
        /* A size the host cannot state leaves the 32 bits themselves. */
        test_make_memio(&io, &m, none, UNC_SIZE_UNKNOWN);
        pos = 0xFFFFFF00u;
        CHECK(unc_walk_next(&io, &pos, 0x80, 0x7F) == UNC_OK && pos == 0xFFFFFFFFu);
        pos = 0xFFFFFF00u;
        CHECK(unc_walk_next(&io, &pos, 0x80, 0x80) == UNC_ERR_TRUNCATED);
    }

    /* ARC: a member whose compressed size (-29) is its own header's
     * length the other way steps the walk back onto it. Listing printed
     * B.TXT for ever; here the sink holds eight entries and refuses the
     * ninth, so the loop was UNC_ERR_SINK. */
    {
        uint8_t a[64];
        uint32_t o = 0;
        UncOptions opt;
        memset(&opt, 0, sizeof opt);
        opt.list_only = 1;
        o += arc_hdr(a + o, 0x02, "A.TXT", 1, 1, 0);
        a[o++] = 'x';
        o += arc_hdr(a + o, 0x02, "B.TXT", 0xFFFFFFE3u, 1, 0);
        a[o++] = 0x1A; a[o++] = 0x00;
        test_make_memio(&io, &m, a, o);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ARC, &io, &sk, &al, NULL, &opt)
              == UNC_ERR_TRUNCATED);
        CHECK(cap.count == 2);
    }

    /* ARC: the same from a DIRECTORY record, which reaches no sink at
     * all — a silent loop, so the reads are what is counted here: the
     * host stops answering after 4,096 and the walk used to end "ok". */
    {
        uint8_t a[64];
        uint32_t o = 0;
        UncOptions opt;
        memset(&opt, 0, sizeof opt);
        opt.list_only = 1;
        o += arc_hdr(a + o, 0x02, "A.TXT", 1, 1, 0);
        a[o++] = 'x';
        o += arc_hdr(a + o, 0x1e, "D", 0xFFFFFFE3u, 0, 0);
        a[o++] = 0x1A; a[o++] = 0x00;
        test_make_memio(&io, &m, a, o);
        io.read = loop_read;
        gLoopReads = 0;
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_ARC, &io, &sk, &al, NULL, &opt)
              == UNC_ERR_TRUNCATED);
        CHECK(gLoopReads < 4096);
    }

    /* ShrinkIt: a master header claiming 0xFFFFFFFF records, and a
     * second record whose one thread is 0xFFFFFF6A long: `at` plus the
     * record's length wrapped back onto the first record, listed again
     * each time round: the sink's ninth entry again. */
    {
        static const uint8_t shk[] = {
            0x4E, 0xF5, 0x46, 0xE9, 0x6C, 0xE5, 0x86, 0xCB, 0xFF, 0xFF, 0xFF, 0xFF,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x4E, 0xF5, 0x46, 0xD8, 0x68, 0x4D, 0x3A, 0x00, 0x00, 0x00, 0x01, 0x00,
            0x00, 0x00, 0x01, 0x00, 0x2F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x42, 0x02,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01,
            0x00, 0x00, 0x00, 0x79, 0x4E, 0xF5, 0x46, 0xD8, 0x2D, 0x73, 0x3A, 0x00,
            0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x2F, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x6A, 0xFF, 0xFF, 0xFF
        };
        UncOptions opt;
        int rc;
        memset(&opt, 0, sizeof opt);
        opt.list_only = 1;
        test_make_memio(&io, &m, shk, (uint32_t)sizeof shk);
        cap_make(&sk, &cap);
        rc = unc_extract_as(UNC_FORMAT_NUFX, &io, &sk, &al, NULL, &opt);
        CHECK(rc != UNC_ERR_SINK);
        CHECK(cap.count == 1);
    }
}

/* ------------------------------------------------------------------ */
/* The two splitters: Split & Join (src/fmt_asdgseg_probe.c) and        */
/* SplitIt! (src/fmt_fragseg_probe.c). Pieces laid out here from the     */
/* two file comments; what the programs themselves wrote is             */
/* tests/harness/run_splitters.py's.                                    */
/* ------------------------------------------------------------------ */

/* One piece: `d` and `r` bytes of the two forks, from `doff` and `roff`. */
static uint32_t asdg_piece(uint8_t *p, int part, int last, const uint8_t *data,
                           uint32_t dlen, uint32_t doff, uint32_t d,
                           uint32_t rlen, uint32_t roff, uint32_t r)
{
    uint32_t n = 118 + 6, i, sum = 0;
    memset(p, 0, n);
    memcpy(p, "FORM", 4);      memcpy(p + 8, "SPLTINFO", 8);
    p[19] = 28;                put32(p + 20, dlen);
    put32(p + 28, doff);       p[35] = (uint8_t)(part - 1);
    put32(p + 36, 0x100u);     memcpy(p + 48, "EOF ", 4);
    p[55] = 4;                 p[59] = (uint8_t)last;
    memcpy(p + 60, "CHKS", 4); p[67] = 4;
    memcpy(p + 72, "TYPE", 4); p[79] = 30;
    memcpy(p + 80, "TESTmine", 8);
    p[88] = 0x21;              put32(p + 94, rlen);
    put32(p + 98, roff);       put32(p + 106, 0x99u);
    memcpy(p + 110, "NAME", 4); p[117] = 5;
    memcpy(p + 118, "Piece", 5);
    memcpy(p + n, "BODY", 4);  put32(p + n + 4, d);
    n += 8;
    for (i = 0; i < d; i++) sum += p[n + i] = data[doff + i];
    put32(p + 68, sum);
    n += d;
    if (d & 1) p[n++] = 0xEE;  /* a pad byte, in neither fork nor sum */
    memcpy(p + n, "RSRC", 4);  put32(p + n + 4, r);
    n += 8;
    for (i = 0, sum = 0; i < r; i++) sum += p[n + i] = data[dlen + roff + i];
    put32(p + 102, sum);
    put32(p + 4, n + r - 12);
    return n + r;
}

static int join_parts(SegParts *sp, const UncSegmentDesc *d, UncSink *sk,
                      UncAlloc *al)
{
    UncVolumeSource vs;
    void *scratch = malloc(unc_segment_scratch_size());
    int r;
    memset(&vs, 0, sizeof vs);
    vs.ctx = sp;
    vs.need = segsrc_need;
    sp->opens = 0;
    r = unc_extract_segments(d, &vs, scratch, sk, al, NULL, NULL);
    free(scratch);
    return r;
}

static void test_splitters(void)
{
    uint8_t all[600], p[4][400];
    uint32_t n[4], i;
    UncSegmentDesc d, e;
    SegParts sp;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    CHECK(UNC_FORMAT_ASDGSEG == 60 && UNC_FORMAT_FRAGSEG == 61);
    test_make_alloc(&al);
    for (i = 0; i < sizeof all; i++) all[i] = (uint8_t)(i * 31 + (i >> 3));
    memset(&sp, 0, sizeof sp);
    for (i = 0; i < 4; i++) sp.part[i] = p[i];

    /* 201 bytes of data and 150 of resource fork in three pieces; the data
     * fork ends in the second, at an odd length. */
    n[0] = asdg_piece(p[0], 1, 0, all, 201, 0, 120, 150, 0, 0);
    n[1] = asdg_piece(p[1], 2, 0, all, 201, 120, 81, 150, 0, 30);
    n[2] = asdg_piece(p[2], 3, 1, all, 201, 201, 0, 150, 30, 120);
    for (i = 0; i < 3; i++) sp.len[i] = n[i];
    sp.nparts = 3;
    test_make_memio(&io, &m, p[1], n[1]);
    CHECK(unc_sniff(&io) == UNC_FORMAT_ASDGSEG);
    CHECK(unc_segment_describe(&io, &d) == UNC_OK);
    CHECK(d.scheme == UNC_FORMAT_ASDGSEG && d.part == 2 && d.nparts == 0 &&
          d.total == 351 && d.data_size == 201 && d.name_len == 5 &&
          memcmp(d.name, "Piece", 6) == 0);
    /* No Macintosh date where the program stored none, and its own 1970. */
    CHECK(d.create_date == 0 && d.mod_date == 0x7C255C20u + 0x100u);
    CHECK(unc_extract_as(UNC_FORMAT_ASDGSEG, &io, &sk, &al, NULL, NULL) ==
          UNC_ERR_UNSUPPORTED);
    test_make_memio(&io, &m, p[2], n[2]);
    CHECK(unc_segment_describe(&io, &e) == UNC_OK && e.nparts == 3 &&
          memcmp(e.fp, d.fp, UNC_SEG_FP_LEN) == 0);
    cap_make(&sk, &cap);
    CHECK(join_parts(&sp, &d, &sk, &al) == UNC_OK && sp.opens == 3);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == 201 && memcmp(cap.data[0], all, 201) == 0);
    CHECK(cap.rlen[0] == 150 && memcmp(cap.rsrc[0], all + 201, 150) == 0);
    CHECK(cap.info[0].finder_flags == 0x2100);
    /* The same without IFF's byte after the odd BODY, as the program itself
     * writes it: the byte left over is at the end. */
    {
        uint32_t at = 118 + 6 + 8 + 81;
        uint8_t was[400];
        memcpy(was, p[1], sizeof was);
        CHECK(memcmp(p[1] + at + 1, "RSRC", 4) == 0);
        memmove(p[1] + at, p[1] + at + 1, n[1] - at - 1);
        cap_make(&sk, &cap);
        CHECK(join_parts(&sp, &d, &sk, &al) == UNC_OK);
        CHECK(cap.dlen[0] == 201 && memcmp(cap.data[0], all, 201) == 0);
        CHECK(cap.rlen[0] == 150 && memcmp(cap.rsrc[0], all + 201, 150) == 0);
        memcpy(p[1], was, sizeof was);
    }
    /* Each fork's sum, in the piece that holds both. */
    for (i = 0; i < 2; i++) {
        uint32_t at = i ? n[1] - 1 : 118 + 6 + 8;
        p[1][at] ^= 1;
        cap_make(&sk, &cap);
        CHECK(join_parts(&sp, &d, &sk, &al) == UNC_ERR_CRC);
        CHECK(cap.status[0] == UNC_ERR_CRC);
        p[1][at] ^= 1;
    }
    /* The wrong piece, a piece of another cut, a missing one. */
    sp.part[1] = p[2]; sp.len[1] = n[2];
    cap_make(&sk, &cap);
    CHECK(join_parts(&sp, &d, &sk, &al) == UNC_ERR_CORRUPT);
    sp.part[1] = p[1]; sp.len[1] = n[1];
    p[1][109] ^= 1;
    CHECK(join_parts(&sp, &d, &sk, &al) == UNC_ERR_CORRUPT);
    p[1][109] ^= 1;
    sp.missing = 3;
    cap_make(&sk, &cap);
    CHECK(join_parts(&sp, &d, &sk, &al) == UNC_ERR_SEGMENTED);
    CHECK(cap.status[0] == UNC_ERR_TRUNCATED);
    sp.missing = 0;

    /* SplitIt!: 51 of data and 40 of resource fork, in pieces of 50: 32, 48
     * and 11 bytes of them. */
    memset(p, 0, sizeof p);
    p[0][1] = 1; p[1][1] = 2; p[2][1] = 3;
    p[0][5] = 51; p[0][9] = 40;
    memcpy(p[0] + 10, "mineTEST", 8);
    memcpy(p[0] + 18, all, 32);
    memcpy(p[1] + 2, all + 32, 48);
    memcpy(p[2] + 2, all + 80, 11);
    sp.len[0] = sp.len[1] = 50; sp.len[2] = 13;
    test_make_memio(&io, &m, p[0], 50);
    CHECK(unc_sniff(&io) == UNC_FORMAT_FRAGSEG);
    CHECK(unc_segment_describe(&io, &d) == UNC_OK);
    CHECK(d.part == 1 && d.nparts == 3 && d.total == 91 && d.name_len == 0 &&
          d.type == 0x54455354u);
    cap_make(&sk, &cap);
    CHECK(join_parts(&sp, &d, &sk, &al) == UNC_OK);
    CHECK(cap.dlen[0] == 51 && memcmp(cap.data[0], all, 51) == 0);
    CHECK(cap.rlen[0] == 40 && memcmp(cap.rsrc[0], all + 51, 40) == 0);
    /* A piece is its number and its length. */
    CHECK(unc_segment_match(&d, p[0], 50) == 1);
    CHECK(unc_segment_match(&d, p[1], 50) == 2);
    CHECK(unc_segment_match(&d, p[2], 13) == 3);
    CHECK(unc_segment_match(&d, p[1], 49) == 0);
    CHECK(unc_segment_match(&d, p[2], 50) == 0);
    CHECK(unc_segment_match(&d, (const uint8_t *)"\0\4", 50) == 0);
    CHECK(unc_segment_match(&d, (const uint8_t *)"\0", 1) == 0);
    p[0][12] ^= 1;
    CHECK(unc_segment_match(&d, p[0], 50) == 0);
    p[0][12] ^= 1;
    sp.len[2] = 14;
    CHECK(join_parts(&sp, &d, &sk, &al) == UNC_ERR_CORRUPT);
    sp.len[2] = 13;
    p[0][5] = 88;                                /* three full pieces */
    test_make_memio(&io, &m, p[0], 50);
    CHECK(unc_segment_describe(&io, &d) == UNC_OK && d.nparts == 3);
    /* A later piece alone, and a first one that is not that long. */
    test_make_memio(&io, &m, p[1], 50);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    p[0][5] = 1; p[0][9] = 1;
    test_make_memio(&io, &m, p[0], 50);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
}

/* SplitsVille (src/fmt_svseg_probe.c), laid out from the file comment. */
static void test_splitsville(void)
{
    uint8_t p[3][400], all[351];
    uint32_t i, k;
    UncSegmentDesc d, e;
    SegParts sp;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    CHECK(UNC_FORMAT_SVSEG == 63);
    test_make_alloc(&al);
    for (i = 0; i < sizeof all; i++) all[i] = (uint8_t)(i * 31 + (i >> 3));
    memset(&sp, 0, sizeof sp);
    memset(p, 0, sizeof p);
    /* 250 bytes of data and 101 of resource fork: 90 in the piece that has
     * the application, 200, and what is left. The size asked for is never
     * under 64,000, and the joiner goes by the files' lengths. */
    for (k = 0; k < 3; k++) {
        uint8_t *h = p[k];
        h[0] = 1; h[2] = 1;
        memcpy(h + 3, "Piece", 5);
        h[35] = 2;                       /* wrong, as the program has it */
        h[37] = (uint8_t)(k + 1);
        put32(h + 40, 64000); put32(h + 44, 250); put32(h + 48, 101);
        put32(h + 52, 0xA8123456u); put32(h + 56, 0xA0000000u);
        memcpy(h + 64, "mineTEST", 8);
        h[72] = 76;
        sp.part[k] = h;
    }
    memcpy(p[0] + 76, all, 90);
    memcpy(p[1] + 76, all + 90, 200);
    memcpy(p[2] + 76, all + 290, 61);
    sp.len[0] = 166; sp.len[1] = 276; sp.len[2] = 137;
    sp.nparts = 3;
    for (k = 0; k < 3; k++) {
        test_make_memio(&io, &m, p[k], sp.len[k]);
        CHECK(unc_sniff(&io) == UNC_FORMAT_SVSEG);
        CHECK(unc_segment_describe(&io, &d) == UNC_OK);
        CHECK(d.scheme == UNC_FORMAT_SVSEG && d.part == k + 1);
        CHECK(unc_segment_match(&d, p[2], UNC_SEG_HEAD) == 3);
        cap_make(&sk, &cap);
        CHECK(join_parts(&sp, &d, &sk, &al) == UNC_OK && sp.opens == 3);
        CHECK(cap.dlen[0] == 250 && memcmp(cap.data[0], all, 250) == 0);
        CHECK(cap.rlen[0] == 101 && memcmp(cap.rsrc[0], all + 250, 101) == 0);
    }
    CHECK(d.nparts == 0 && d.total == 351 && d.name_len == 5 &&
          memcmp(d.name, "Piece", 6) == 0 && d.type == 0x54455354u &&
          d.creator == 0x6D696E65u && d.mod_date == 0xA8123456u &&
          d.create_date == 0xA0000000u);
    CHECK(unc_extract_as(UNC_FORMAT_SVSEG, &io, &sk, &al, NULL, NULL) ==
          UNC_ERR_UNSUPPORTED);
    /* A piece is known by 76 bytes, no fewer; a last one can have no more. */
    CHECK(unc_segment_match(&d, p[1], 76) == 2);
    CHECK(unc_segment_match(&d, p[1], 75) == 0);
    /* Every field the set repeats, one bit of each. */
    {
        static const uint8_t same[] = { 5, 8, 35, 43, 47, 51, 55, 59, 71 };
        for (i = 0; i < sizeof same; i++) {
            p[1][same[i]] ^= 1;
            CHECK(unc_segment_match(&d, p[1], UNC_SEG_HEAD) == 0);
            p[1][same[i]] ^= 1;
        }
    }
    /* What says that it is a piece at all. */
    {
        static const uint8_t mark[] = { 0, 1, 38, 39, 61, 62, 63,
                                        72, 73, 74, 75 };
        for (i = 0; i < sizeof mark; i++) {
            p[1][mark[i]] ^= 2;
            test_make_memio(&io, &m, p[1], sp.len[1]);
            CHECK(unc_sniff(&io) != UNC_FORMAT_SVSEG);
            CHECK(unc_segment_describe_as(&io, UNC_FORMAT_SVSEG, &e) !=
                  UNC_OK);
            p[1][mark[i]] ^= 2;
        }
    }
    test_make_memio(&io, &m, p[1], sp.len[1]);
    put32(p[1] + 40, 63999);                     /* no smaller piece */
    CHECK(unc_sniff(&io) != UNC_FORMAT_SVSEG);
    put32(p[1] + 40, 64000);
    p[1][37] = 0;                                /* and none before the first */
    CHECK(unc_sniff(&io) != UNC_FORMAT_SVSEG);
    p[1][37] = 2;
    put32(p[1] + 44, 63924u * 256);              /* 257 pieces, or more */
    CHECK(unc_sniff(&io) != UNC_FORMAT_SVSEG);
    put32(p[1] + 44, 63924u * 256 - 102);
    CHECK(unc_sniff(&io) == UNC_FORMAT_SVSEG);
    put32(p[1] + 44, 250);
    /* A name of 31 has no zero of its own. */
    memset(p[1] + 3, 'n', 31);
    test_make_memio(&io, &m, p[1], sp.len[1]);
    CHECK(unc_segment_describe(&io, &e) == UNC_OK && e.name_len == 31 &&
          e.name[31] == 0);
    memset(p[1] + 3, 0, 31);
    memcpy(p[1] + 3, "Piece", 5);
    /* A byte too many in any piece, or one too few, or a piece missing. */
    for (k = 0; k < 3; k++) {
        sp.len[k]++;
        cap_make(&sk, &cap);
        CHECK(join_parts(&sp, &d, &sk, &al) == UNC_ERR_CORRUPT);
        sp.len[k] -= 2;
        cap_make(&sk, &cap);
        CHECK(join_parts(&sp, &d, &sk, &al) == UNC_ERR_SEGMENTED);
        sp.len[k]++;
        sp.missing = (int)k + 1;
        cap_make(&sk, &cap);
        CHECK(join_parts(&sp, &d, &sk, &al) == UNC_ERR_SEGMENTED);
        sp.missing = 0;
    }
}

/* ------------------------------------------------------------------ */
/* The Parer (src/fmt_parer.c)                                        */
/*                                                                    */
/* One pared file, its data fork a literal, two runs and a literal:   */
/* the ranks and the code stream are tools/synth_parer.py's, the      */
/* second reading of the program's code, which The Parer's own files  */
/* grade (tests/harness/run_parer.py).                                */
/* ------------------------------------------------------------------ */

#define PARER_LEN (660u + (uint32_t)sizeof stream)

static void test_parer(void)
{
    /* The byte values that occur, in rank order. */
    static const uint8_t order[] = {
        0x00, 0x04, 0x52, 0x7A, 0x01, 0x03, 0x21, 0x43, 0x53, 0x61, 0x62, 0x63,
        0xC9, 0xCC, 0xFF,
    };
    static const uint8_t stream[] = {
        0x92, 0x3A, 0x49, 0x96, 0xAA, 0xBA, 0xE9, 0x43, 0x1B, 0x62, 0x36, 0x2F,
        0xBD, 0x00,
    };
    static const char mark[] =
        "This file must be converted with The Parer Version 1.5";
    uint8_t f[4 + 3 * (4 + 660 + sizeof stream)], *p;
    uint32_t i, one = PARER_LEN, k;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;

    CHECK(UNC_FORMAT_PARER == 62);
    test_make_alloc(&al);
    memset(f, 0, sizeof f);
    memcpy(f, mark, 54);
    memcpy(f + 64, "\001a", 2);
    memcpy(f + 128, "TEXTttxt\x21", 9);
    for (i = 0; i < sizeof order; i++) f[144 + 2 * order[i] + 1] = (uint8_t)(i + 1);
    f[659] = 23;
    memcpy(f + 660, stream, sizeof stream);

    test_make_memio(&io, &m, f, one);
    CHECK(unc_sniff(&io) == UNC_FORMAT_PARER);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_PARER, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(strcmp((char *)cap.info[0].name, "a") == 0);
    CHECK(cap.info[0].type == 0x54455854u && cap.info[0].creator == 0x74747874u);
    CHECK(cap.info[0].finder_flags == 0x2100);
    CHECK(cap.info[0].data_size == 204 && cap.info[0].rsrc_size == 4);
    CHECK(cap.dlen[0] == 204 && memcmp(cap.data[0], "abczz", 5) == 0 &&
          cap.data[0][202] == 'z' && cap.data[0][203] == '!');
    CHECK(cap.rlen[0] == 4 && memcmp(cap.rsrc[0], "RSRC", 4) == 0);

    /* Cut anywhere, it does not finish as if whole. */
    for (i = 0; i < one; i++) {
        test_make_memio(&io, &m, f, i);
        cap_make(&sk, &cap);
        k = unc_extract_as(UNC_FORMAT_PARER, &io, &sk, &al, NULL, NULL) != UNC_OK;
        CHECK(k || (cap.count == 1 && cap.status[0] != UNC_OK));
    }
    /* A symbol too few and one too many; a rank given twice; one skipped. */
    for (i = 0; i < 4; i++) {
        uint32_t at = i < 2 ? 659u : 144u + 2u * order[0] + 1u;
        uint8_t was = f[at];
        f[at] = i == 0 ? was - 1 : i == 1 ? was + 1 : i == 2 ? 2 : 200;
        test_make_memio(&io, &m, f, one);
        cap_make(&sk, &cap);
        (void)unc_extract_as(UNC_FORMAT_PARER, &io, &sk, &al, NULL, NULL);
        CHECK(cap.count == 1 && cap.status[0] != UNC_OK);
        f[at] = was;
    }

    /* A library of three, the second a file of the version before: named
     * from 12 bytes nearer, refused, and the third still read. */
    for (i = 3; i-- > 0;) {
        p = f + 4 + i * (4 + one);
        memmove(p + 4, f, one);
        put32(p, one);
    }
    put32(f, 3);
    p = f + 4 + (4 + one) + 4;
    memset(p, ' ', 52);
    p[37] = 'E';
    memcpy(p + 52, "\003old", 4);
    test_make_memio(&io, &m, f, sizeof f);
    CHECK(unc_sniff(&io) == UNC_FORMAT_PARER);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_PARER, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 3 && cap.status[0] == UNC_OK &&
          cap.status[1] == UNC_ERR_UNSUPPORTED && cap.status[2] == UNC_OK);
    CHECK(strcmp((char *)cap.info[1].name, "old") == 0);
    CHECK(cap.dlen[2] == 204);
    /* A count past the end is a cut library. */
    put32(f, 4);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_PARER, &io, &sk, &al, NULL, NULL) != UNC_OK);
}
#undef PARER_LEN

/* ------------------------------------------------------------------ */
/* RAR (src/fmt_rar.c)                                                 */
/*                                                                    */
/* Two members packed by the programs themselves, one line of text     */
/* sixty times over: `m20` by MacRAR 2.5.1, `m15` by RAR 1.51, out of  */
/* the archives tests/harness/run_rar.py grades whole.                 */
/* ------------------------------------------------------------------ */

static void rar_put16le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void rar_put32le(uint8_t *p, uint32_t v)
{
    rar_put16le(p, v);
    rar_put16le(p + 2, v >> 16);
}

/* A 1.5 member at p -> its length. */
static uint32_t rar_member_at(uint8_t *p, const char *name, int ver, int method,
                              int flags, int host, const uint8_t *b,
                              uint32_t n, uint32_t size, uint32_t crc)
{
    uint32_t nl = (uint32_t)strlen(name);
    memset(p, 0, 32);
    p[2] = 0x74;
    p[3] = (uint8_t)flags;
    p[4] = 0x80;
    rar_put16le(p + 5, 32 + nl);
    rar_put32le(p + 7, n);
    rar_put32le(p + 11, size);
    p[15] = (uint8_t)host;
    rar_put32le(p + 16, crc);
    p[24] = (uint8_t)ver;
    p[25] = (uint8_t)method;
    rar_put16le(p + 26, nl);
    memcpy(p + 32, name, nl);
    memcpy(p + 32 + nl, b, n);
    rar_put16le(p, unc_crc32(UNC_CRC32_INIT, p + 2, (int32_t)(30 + nl)) ^ 0xFFFFu);
    return 32 + nl + n;
}

static uint32_t rar_head_at(uint8_t *p, int flags)
{
    static const uint8_t h[20] = { 'R', 'a', 'r', '!', 0x1A, 7, 0,
                                   0, 0, 0x73, 0, 0, 13 };
    memcpy(p, h, 20);
    p[10] = (uint8_t)flags;
    return 20;
}

/* A split set of stored RARs, in memory: what the ticks give as the total. */
static struct { const uint8_t *p[3]; uint32_t n[3]; int have, hide; MemIO m;
                uint32_t first, last, parts, out; } rs;
static int rs_need(void *ctx, const UncSegmentDesc *d, int part, UncIO *io)
{
    (void)ctx; (void)d;
    if (part > rs.have) return UNC_SEG_ENDS;
    test_make_memio(io, &rs.m, (uint8_t *)rs.p[part - 1], rs.n[part - 1]);
    return UNC_OK;
}
static void rs_release(void *ctx, UncIO *io) { (void)ctx; (void)io; }
static uint32_t rs_size(void *ctx, const UncSegmentDesc *d, int part)
{
    (void)ctx; (void)d;
    return part <= rs.have - rs.hide ? rs.n[part - 1] : UNC_SIZE_UNKNOWN;
}
static int rs_tick(void *ctx, uint32_t done, uint32_t total)
{
    (void)ctx; (void)done;
    if (!rs.first) rs.first = total;
    rs.last = total;
    if (total - UNC_PROGRESS_OPEN <= 256)
        rs.parts |= 1u << (total - UNC_PROGRESS_OPEN);
    return 1;
}

static int rs_write(void *ctx, UncFork fork, const void *b, int32_t n)
{
    (void)ctx; (void)fork; (void)b;
    rs.out += (uint32_t)n;
    return 0;
}

static void test_open_total(void)
{
    static uint8_t part[3][9000], text[24000], scratch[4096];
    uint32_t i, crc, at = 0;
    UncVolumeSource vs = {0};
    UncSegmentDesc desc;
    UncProgress pg;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    int hide;

    for (i = 0; i < sizeof text; i++) text[i] = (uint8_t)(i * 7 >> 3);
    crc = unc_crc32(UNC_CRC32_INIT, text, sizeof text) ^ 0xFFFFFFFFu;
    for (i = 0; i < 3; i++) {
        uint32_t k = i < 2 ? 8900 : (uint32_t)sizeof text - at, n;
        n = rar_head_at(part[i], 1);
        n += rar_member_at(part[i] + n, "A", 20, 0x30, (i ? 1 : 0) | (i < 2 ? 2 : 0), 2,
                           text + at, k, (uint32_t)sizeof text, i < 2 ? 0 : crc);
        at += k;
        rs.p[i] = part[i];
        rs.n[i] = n;
    }
    CHECK(unc_segment_scratch_size() <= sizeof scratch);
    test_make_alloc(&al);
    pg.ctx = NULL;
    pg.tick = rs_tick;
    vs.need = rs_need;
    vs.release = rs_release;
    vs.size = rs_size;
    for (hide = 0; hide < 2; hide++) {
        /* All there: the last is shorter, so their sum. The last not seen
         * until it is asked for: the part's number, then the sum. */
        rs.have = 3;
        rs.hide = hide;
        rs.first = rs.last = rs.parts = 0;
        memset(&desc, 0, sizeof desc);
        desc.scheme = UNC_FORMAT_RARSEG;
        desc.part = 1;
        desc.total = UNC_SIZE_UNKNOWN;
        cap_make(&sk, &cap);
        sk.write = rs_write;        /* more than a CapSink holds */
        rs.out = 0;
        CHECK(unc_extract_segments(&desc, &vs, scratch, &sk, &al, &pg, NULL) == UNC_OK);
        CHECK(cap.count == 1 && cap.status[0] == UNC_OK && rs.out == sizeof text);
        if (!hide) {
            CHECK(rs.first == rs.n[0] + rs.n[1] + rs.n[2] && rs.last == rs.first);
            CHECK(rs.parts == 0);
        } else {
            CHECK(rs.parts == (1u << 1 | 1u << 2 | 1u << 3));
        }
    }
}

/* A decoder's 4 KB buffer is handed out a slice at a time, with progress at
 * each; a stored copy's larger one whole. The bytes and the position are the
 * same either way, and so is where a Cancel stops. */
static struct { uint32_t n, last, gap, stop; } sl;
static int sl_tick(void *ctx, uint32_t done, uint32_t total)
{
    (void)ctx; (void)total;
    sl.n++;
    if (done - sl.last > sl.gap) sl.gap = done - sl.last;
    sl.last = done;
    return sl.n != sl.stop;
}

static void test_input_slices(void)
{
    static uint8_t text[20000], buf[UNC_COPY_BUF];
    static const uint32_t caps[2] = { UNC_IOBUF, UNC_COPY_BUF };
    uint32_t i, k;
    UncProgressState ps;
    UncProgress pg;
    MemIO m;
    UncIO io;
    UncBufIn in;
    for (i = 0; i < sizeof text; i++) text[i] = (uint8_t)(i * 31 >> 5);
    pg.ctx = NULL;
    pg.tick = sl_tick;
    for (k = 0; k < 3; k++) {
        int same = 1;
        memset(&ps, 0, sizeof ps);
        memset(&sl, 0, sizeof sl);
        sl.stop = k == 2 ? 3 : 0;
        ps.prog = &pg;
        ps.total = sizeof text;
        test_make_memio(&io, &m, text, sizeof text);
        unc_bufin_init(&in, &io, &ps, buf, caps[k & 1]);
        for (i = 0; i < sizeof text; i++) {
            int c = unc_bufin_next(&in);
            if (c < 0) break;
            same &= c == text[i] && unc_bufin_tell(&in) == i + 1;
        }
        CHECK(same);
        if (k == 2) {
            CHECK(i == 2 * UNC_PROGRESS_STEP && in.err == UNC_ERR_ABORTED);
            continue;
        }
        CHECK(i == sizeof text && unc_bufin_next(&in) < 0 &&
              in.err == UNC_ERR_TRUNCATED);
        CHECK(sl.gap == (k ? UNC_COPY_BUF : UNC_PROGRESS_STEP));
    }
}

static struct { uint32_t n, last, stop; int back; } rar_kt;
static int rar_key_ticked(void *ctx, uint32_t done, uint32_t total)
{
    (void)ctx;
    if (total != UNC_PROGRESS_KEY) return 1;
    if (done < rar_kt.last || done > 100) rar_kt.back = 1;
    rar_kt.last = done;
    return ++rar_kt.n != rar_kt.stop;
}

/* A key of RAR 3's and of 5's, under "secret" (RAR 3.93 and 6.24): it says how
 * far it is, and can be stopped. */
static void test_rar_key(void)
{
    static const uint8_t three[91] = {
        0x52, 0x61, 0x72, 0x21, 0x1A, 0x07, 0x00, 0xCF, 0x90, 0x73, 0x00, 0x00,
        0x0D, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xD9, 0xAC, 0x74, 0x24,
        0x84, 0x30, 0x00, 0x10, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x03,
        0xF0, 0x2A, 0x54, 0x4D, 0x00, 0x60, 0xE4, 0x24, 0x1D, 0x33, 0x08, 0x00,
        0xA4, 0x81, 0x00, 0x00, 0x74, 0x69, 0x6E, 0x79, 0x2E, 0x74, 0x78, 0x74,
        0x08, 0xF7, 0x93, 0x07, 0xB6, 0x5D, 0x8D, 0x3E, 0x7D, 0x4D, 0xDF, 0xF5,
        0x80, 0x83, 0x2D, 0xFA, 0x11, 0x1F, 0xA0, 0x4A, 0xBC, 0x6B, 0xC7, 0x69,
        0xC4, 0x3D, 0x7B, 0x00, 0x40, 0x07, 0x00,
    };
    static const uint8_t five[132] = {
        0x52, 0x61, 0x72, 0x21, 0x1A, 0x07, 0x01, 0x00, 0x33, 0x92, 0xB5, 0xE5,
        0x0A, 0x01, 0x05, 0x06, 0x00, 0x05, 0x01, 0x01, 0x80, 0x80, 0x00, 0xB9,
        0x58, 0x8F, 0x44, 0x50, 0x02, 0x03, 0x31, 0x90, 0x00, 0x06, 0x84, 0x00,
        0xA4, 0x83, 0x02, 0x40, 0x19, 0x9E, 0x35, 0x91, 0x42, 0x20, 0x0C, 0x80,
        0x03, 0x01, 0x08, 0x74, 0x69, 0x6E, 0x79, 0x2E, 0x74, 0x78, 0x74, 0x30,
        0x01, 0x00, 0x03, 0x0F, 0xF5, 0xF1, 0x53, 0x2D, 0x3A, 0x2B, 0x84, 0x81,
        0x3C, 0xAB, 0x46, 0x8C, 0x59, 0xDB, 0xA2, 0x7A, 0x77, 0x00, 0xDB, 0x2F,
        0x3A, 0x1D, 0xE0, 0x61, 0x5B, 0xA5, 0xC5, 0xDC, 0x86, 0x48, 0x88, 0x0E,
        0xA2, 0x35, 0x69, 0xC2, 0x0B, 0x6C, 0xE2, 0xEF, 0xE0, 0xB5, 0x75, 0xA4,
        0xCE, 0x7E, 0x14, 0xA8, 0xA6, 0x14, 0x3C, 0xFF, 0xCA, 0x38, 0x95, 0x59,
        0x78, 0x78, 0xE2, 0xD0, 0x1D, 0x77, 0x56, 0x51, 0x03, 0x05, 0x04, 0x00,
    };
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncProgress pg;
    UncOptions opt;
    int i;

    test_make_alloc(&al);
    pg.ctx = NULL;
    pg.tick = rar_key_ticked;
    memset(&opt, 0, sizeof opt);
    opt.password = (const uint8_t *)"secret";
    opt.password_len = 6;
    for (i = 0; i < 4; i++) {
        memset(&rar_kt, 0, sizeof rar_kt);
        rar_kt.stop = i & 2 ? 50 : 0;
        test_make_memio(&io, &m, (uint8_t *)(i & 1 ? five : three),
                        i & 1 ? (uint32_t)sizeof five : (uint32_t)sizeof three);
        cap_make(&sk, &cap);
        if (i & 2) {
            CHECK(unc_extract_as(UNC_FORMAT_RAR, &io, &sk, &al, &pg, &opt) ==
                  UNC_ERR_ABORTED);
            CHECK(rar_kt.n == 50);
        } else {
            CHECK(unc_extract_as(UNC_FORMAT_RAR, &io, &sk, &al, &pg, &opt) == UNC_OK);
            CHECK(cap.count == 1 && cap.status[0] == UNC_OK && cap.dlen[0] == 4 &&
                  memcmp(cap.data[0], "Hi.\r", 4) == 0);
            CHECK(rar_kt.n > 1000 && rar_kt.last == 99);
        }
        CHECK(!rar_kt.back);
    }
}

static void test_rar(void)
{
    static const uint8_t m20[66] = {
        0x0D, 0x41, 0x50, 0x8C, 0x00, 0x00, 0x00, 0x00, 0x00, 0xC9, 0x05, 0x50,
        0xFF, 0x41, 0x08, 0x7A, 0x80, 0xB8, 0x93, 0x90, 0x3D, 0x78, 0x08, 0x42,
        0xE0, 0x49, 0x6F, 0x57, 0xFF, 0xF0, 0x24, 0x32, 0x12, 0x07, 0xB6, 0xF2,
        0x6B, 0xD9, 0x79, 0x14, 0x95, 0x98, 0x92, 0xBA, 0x8A, 0x5F, 0xDF, 0x05,
        0xE8, 0x32, 0x7A, 0x56, 0x8F, 0x31, 0x1F, 0x7F, 0xDD, 0xA6, 0xCF, 0x0E,
        0x13, 0x7E, 0x91, 0x24, 0x92, 0x71,
    };
    static const uint8_t m15[54] = {
        0x0F, 0x94, 0xF5, 0x1E, 0x96, 0x4F, 0x49, 0xE8, 0x7D, 0xA0, 0xE0, 0x1F,
        0xA6, 0xF5, 0xF7, 0xB6, 0xC1, 0x26, 0x4A, 0xB0, 0x02, 0x9E, 0x10, 0xFA,
        0x3F, 0x25, 0xCA, 0x04, 0x41, 0xEC, 0xFD, 0xAD, 0x6D, 0xA9, 0x32, 0xE8,
        0xCB, 0xE2, 0xF2, 0x40, 0x1E, 0x60, 0x8F, 0x2B, 0x33, 0xFF, 0x1A, 0x3C,
        0x22, 0x4A, 0x2E, 0x2D, 0x76, 0x18,
    };
    /* The same text by RAR 3.93, as LZ and as PPMd (order 8, 1 MB), and a
     * whole archive by RAR 6.24 (tools/rar_subjects.py). */
    static const uint8_t m29[64] = {
        0x0D, 0x01, 0x10, 0x8F, 0xE5, 0x09, 0x05, 0x50, 0xFA, 0x82, 0x10, 0xF5,
        0x01, 0x7C, 0x93, 0x90, 0x3D, 0x78, 0x08, 0x42, 0xF8, 0x24, 0xB7, 0xAB,
        0xFC, 0x9A, 0x7A, 0x12, 0xA6, 0x7E, 0xC5, 0x36, 0x4C, 0x41, 0xE7, 0xAC,
        0x45, 0x25, 0x66, 0x24, 0xAE, 0xA2, 0x97, 0xF7, 0xC1, 0x7A, 0x0D, 0x1E,
        0x95, 0xA3, 0xCC, 0x47, 0xDF, 0xF7, 0x69, 0xB3, 0xC3, 0x84, 0xDF, 0xB2,
        0x49, 0x24, 0xE7, 0x84,
    };
    static const uint8_t ppm[80] = {
        0xA7, 0x00, 0x54, 0x16, 0x3B, 0x8B, 0x54, 0x9F, 0x4E, 0x41, 0x34, 0x9A,
        0xEA, 0x01, 0x61, 0x3B, 0x81, 0x00, 0x4B, 0x3D, 0xD2, 0xC0, 0x33, 0xC2,
        0xDA, 0xD3, 0x23, 0xEB, 0x34, 0xC7, 0x49, 0x3B, 0x2F, 0x31, 0xA5, 0xC0,
        0xEF, 0x29, 0x24, 0xF1, 0xB3, 0xE7, 0x6B, 0x57, 0xBE, 0xBA, 0x94, 0x87,
        0x0D, 0xA4, 0x41, 0x69, 0x7D, 0x80, 0xEB, 0xF4, 0x52, 0x79, 0x6B, 0xF2,
        0xF9, 0xE9, 0x4A, 0xF6, 0x00, 0x00, 0x00, 0x1D, 0x94, 0x06, 0x2A, 0x9A,
        0x00, 0xBF, 0x88, 0x67, 0xF6, 0xA9, 0xFF, 0xD4,
    };
    static const uint8_t five[114] = {
        0x52, 0x61, 0x72, 0x21, 0x1A, 0x07, 0x01, 0x00, 0xF3, 0xE1, 0x82, 0xEB,
        0x0B, 0x01, 0x05, 0x07, 0x00, 0x06, 0x01, 0x01, 0x80, 0x80, 0x80, 0x00,
        0xDF, 0xCF, 0x02, 0x48, 0x17, 0x02, 0x02, 0xB6, 0x00, 0x06, 0xB4, 0x10,
        0xA4, 0x83, 0x02, 0x40, 0x19, 0x9E, 0x35, 0x5A, 0xEE, 0xBD, 0x84, 0x80,
        0x05, 0x01, 0x01, 0x41, 0xC3, 0xAA, 0x33, 0x34, 0x04, 0x32, 0xFA, 0x32,
        0x41, 0x08, 0x7F, 0x41, 0x08, 0x71, 0x00, 0x63, 0x60, 0x81, 0xA5, 0x2D,
        0x84, 0x0C, 0x2C, 0x81, 0x47, 0xFA, 0x8C, 0xC3, 0xB6, 0xE5, 0x57, 0x4E,
        0x57, 0x5B, 0x2A, 0x30, 0x70, 0x61, 0x9F, 0x9B, 0x0E, 0xC0, 0xC5, 0x4D,
        0x0A, 0x84, 0x3B, 0xEB, 0xE9, 0x52, 0x27, 0x2F, 0x83, 0xF0, 0x1D, 0x77,
        0x56, 0x51, 0x03, 0x05, 0x04, 0x00,
    };
    static const char line[] = "The data fork of a MacRAR subject.\r";
    uint8_t text[2100], f[700];
    uint32_t i, n, crc, two;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncSegmentDesc desc;

    CHECK(UNC_FORMAT_RAR == 64 && UNC_FORMAT_RARSEG == 65);
    CHECK(unc_format_extractable(UNC_FORMAT_RAR));
    CHECK(!unc_format_is_envelope(UNC_FORMAT_RAR));
    test_make_alloc(&al);
    for (i = 0; i < sizeof text; i++) text[i] = (uint8_t)line[i % 35];
    crc = unc_crc32(UNC_CRC32_INIT, text, sizeof text) ^ 0xFFFFFFFFu;

    /* Both methods, and a resource fork beside its file. */
    n = rar_head_at(f, 0);
    n += rar_member_at(f + n, "A.TXT", 15, 0x34, 0, 0, m15, sizeof m15, 2100, crc);
    n += rar_member_at(f + n, "d\\b", 20, 0x33, 0x40, 4, m20, sizeof m20, 2100, crc);
    two = n;
    n += rar_member_at(f + n, "d\\Resource.FRK\\b", 20, 0x30, 0, 4,
                       (const uint8_t *)"RSRC", 4, 4,
                       unc_crc32(UNC_CRC32_INIT, (const uint8_t *)"RSRC", 4) ^
                       0xFFFFFFFFu);
    test_make_memio(&io, &m, f, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_RAR);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_RAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 2 && cap.status[0] == UNC_OK && cap.status[1] == UNC_OK);
    CHECK(cap.dlen[0] == 2100 && memcmp(cap.data[0], text, 2100) == 0);
    CHECK(cap.dlen[1] == 2100 && memcmp(cap.data[1], text, 2100) == 0);
    CHECK(strcmp((char *)cap.info[1].name, "d/b") == 0);
    CHECK(cap.rlen[1] == 4 && memcmp(cap.rsrc[1], "RSRC", 4) == 0);

    /* Cut anywhere in the last two members, something is missing or says so. */
    for (i = two - 1; i > 20; i--) {
        test_make_memio(&io, &m, f, i);
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_RAR, &io, &sk, &al, NULL, NULL) != UNC_OK ||
              cap.count < 2 || cap.status[cap.count - 1] != UNC_OK);
    }

    /* One part of a set is described, and never read alone. */
    f[10] = 1;
    test_make_memio(&io, &m, f, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_RARSEG);
    CHECK(unc_segment_describe(&io, &desc) == UNC_OK);
    CHECK(desc.scheme == UNC_FORMAT_RARSEG && desc.nparts == 0 &&
          desc.total == UNC_SIZE_UNKNOWN);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_RARSEG, &io, &sk, &al, NULL, NULL) ==
          UNC_ERR_UNSUPPORTED);

    /* RAR 3's two coders behind the same marker, and RAR 5. */
    n = rar_head_at(f, 0);
    n += rar_member_at(f + n, "A", 29, 0x35, 0, 0, m29, sizeof m29, 2100, crc);
    n += rar_member_at(f + n, "B", 29, 0x35, 0, 0, ppm, sizeof ppm, 2100, crc);
    n += rar_member_at(f + n, "C", 37, 0x35, 0, 0, ppm, sizeof ppm, 2100, crc);
    test_make_memio(&io, &m, f, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_RAR);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_RAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 3 && cap.status[0] == UNC_OK && cap.status[1] == UNC_OK &&
          cap.status[2] == UNC_ERR_UNSUPPORTED);
    CHECK(cap.dlen[0] == 2100 && memcmp(cap.data[0], text, 2100) == 0);
    CHECK(cap.dlen[1] == 2100 && memcmp(cap.data[1], text, 2100) == 0);
    test_make_memio(&io, &m, (uint8_t *)five, sizeof five);
    CHECK(unc_sniff(&io) == UNC_FORMAT_RAR);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_RAR, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK && cap.dlen[0] == 2100 &&
          memcmp(cap.data[0], text, 2100) == 0);
    for (i = sizeof five - 1; i > 20; i--) {
        test_make_memio(&io, &m, (uint8_t *)five, i);
        cap_make(&sk, &cap);
        if (unc_extract_as(UNC_FORMAT_RAR, &io, &sk, &al, NULL, NULL) == UNC_OK &&
            cap.count == 1 && cap.status[0] == UNC_OK)
            CHECK(cap.dlen[0] == 2100 && i >= sizeof five - 8);
    }

    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc.part1", "ARC.PART1.RAR") == 1);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc.part07", "Arc.part12.rar") == 12);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc.part2", "Arc.part1.exe") == 1);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc.part2", "Arc.part3.exe") == 0);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc.part2", "Arc.part0.rar") == 0);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc.part2", "Arc.rar") == 0);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc.part2", "Bar.part3.rar") == 0);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc.part2", "Arc.part.rar") == 0);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc.part", "Arc.part.rar") == 1);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc", "ARC.RAR") == 1);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc", "arc.exe") == 1);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc", "Arc.r00") == 2);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc", "Arc.R99") == 101);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc", "Arc.s00") == 0);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc", "Arc.r0") == 0);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc", "Arc.r000") == 0);
    CHECK(seg_np(UNC_FORMAT_RARSEG, "Arc", "Arc.rtf") == 0);

    /* A comment RAR 3 packed, behind a stored file or before them all: the
     * listing names the method's image though no file needs it, or the
     * Macintosh gives it back and the comment is lost (2026-12-31). */
    {
        uint32_t k, t, at;
        UncOptions lo;
        memset(&lo, 0, sizeof lo);
        lo.list_only = 1;
        for (k = 0; k < 3; k++) {
            n = rar_head_at(f, 0);
            at = 0;
            for (t = 0; t < 2; t++) {
                if (t == (k == 0 ? 1u : 0u) && k < 2) {
                    at = n;
                    n += rar_member_at(f + n, "CMT", 29, 0x33, 0, 3, m29,
                                       sizeof m29, (uint32_t)sizeof text, crc);
                    f[at + 2] = 0x7A;
                    rar_put16le(f + at, unc_crc32(UNC_CRC32_INIT, f + at + 2, 33)
                                          ^ 0xFFFFu);
                }
                if (t == 0)
                    n += rar_member_at(f + n, "A", 20, 0x30, 0, 3, text, 9, 9,
                                       unc_crc32(UNC_CRC32_INIT, text, 9) ^ 0xFFFFFFFFu);
            }
            test_make_memio(&io, &m, f, n);
            cap_make(&sk, &cap);
            if (k == 1) sk.comment = NULL;      /* as the release plan lists */
            CHECK(unc_extract_as(UNC_FORMAT_RAR, &io, &sk, &al, NULL, &lo) == UNC_OK);
            CHECK(cap.count == 1);
            CHECK(cap.info[0].method_data == (k < 2 ? 7 : 0));
            CHECK(cap.info[0].comment_len == (k == 0 ? 255 : 0));
        }
    }

}

/* ------------------------------------------------------------------ */
/* Diamond (src/fmt_diamond.c)                                        */
/*                                                                    */
/* A folder "In" holding `a`, one packed block of three matches and a  */
/* stored resource fork, and `b` stored beside it: made by             */
/* tools/synth_diamond.py, the second reading of the format, which     */
/* Diamond's own files grade (tests/harness/run_diamond.py). What this */
/* cannot see is anything Diamond writes that its reading has wrong.   */
/* ------------------------------------------------------------------ */

typedef struct DiaAsk { const char *say[3]; int n; } DiaAsk;

static int dia_ask(void *ctx, uint8_t *buf, uint16_t cap, uint16_t *len,
                   int attempt)
{
    DiaAsk *a = (DiaAsk *)ctx;
    (void)attempt;
    if (a->n == 3 || !a->say[a->n]) return 0;
    *len = (uint16_t)strlen(a->say[a->n]);
    if (*len > cap) return 0;
    memcpy(buf, a->say[a->n++], *len);
    return 1;
}

static void test_diamond(void)
{
    static const uint8_t arc[] = {
        0x80, 0xFF, 0xE7, 0x22, 0x49, 0x6E, 0x0F, 0x01, 0x61, 0x54, 0x45, 0x58,
        0x54, 0x74, 0x74, 0x78, 0x74, 0x8A, 0x01, 0x62, 0x54, 0x45, 0x58, 0x54,
        0x74, 0x74, 0x78, 0x74, 0x00, 0x12, 0x61, 0x62, 0x63, 0x78, 0x79, 0x7A,
        0x21, 0x65, 0x6E, 0x64, 0x02, 0x22, 0x40, 0x21, 0x07, 0x30, 0x00, 0x14,
        0xFF, 0xFB, 0x52, 0x53, 0x52, 0x43, 0x21, 0xFF, 0xF4, 0x68, 0x65, 0x6C,
        0x6C, 0x6F, 0x2C, 0x20, 0x77, 0x6F, 0x72, 0x6C, 0x64,
    };
    static const char plain[] = "abcabccxyz!bcabccxyzend";
    UncSegmentDesc desc;
    uint8_t f[sizeof arc];
    uint32_t n = (uint32_t)sizeof arc, i, k;
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    UncOptions opt;
    UncPasswordSource src;
    DiaAsk ask = { { "abc", "wxyz", "abcd" }, 0 };

    CHECK(UNC_FORMAT_DIAMOND == 58);
    CHECK(UNC_FORMAT_DIASEG == 59);
    test_make_alloc(&al);
    memset(&opt, 0, sizeof opt);
    /* Diamond's own suffix comes off the archive's name. */
    opt.name_hint = (const uint8_t *)"Top \xBA";
    opt.name_hint_len = 5;

    test_make_memio(&io, &m, arc, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_DIAMOND);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DIAMOND, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(cap.count == 4);
    CHECK(cap.info[0].is_dir && strcmp((char *)cap.info[0].name, "Top") == 0);
    CHECK(cap.info[1].is_dir && strcmp((char *)cap.info[1].name, "Top/In") == 0);
    CHECK(strcmp((char *)cap.info[2].name, "Top/In/a") == 0);
    CHECK(strcmp((char *)cap.info[3].name, "Top/b") == 0);
    CHECK(cap.dlen[2] == 23 && memcmp(cap.data[2], plain, 23) == 0);
    CHECK(cap.rlen[2] == 5 && memcmp(cap.rsrc[2], "RSRC!", 5) == 0);
    CHECK(cap.dlen[3] == 12 && memcmp(cap.data[3], "hello, world", 12) == 0);
    /* A packed last block does not say what it holds; a stored one does. */
    CHECK(cap.info[2].data_size == UNC_SIZE_UNKNOWN);
    CHECK(cap.info[2].rsrc_size == 5 && cap.info[3].data_size == 12);
    CHECK(cap.info[2].type == 0x54455854u && cap.info[2].creator == 0x74747874u);

    /* No name to go by: the entries at the top. */
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DIAMOND, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 3 && strcmp((char *)cap.info[2].name, "b") == 0);

    /* Cut anywhere: never finished as if whole, and claimed only where the
     * cut is between two blocks, of which there are three. */
    for (i = 0, k = 0; i < n; i++) {
        test_make_memio(&io, &m, arc, i);
        k += unc_sniff(&io) == UNC_FORMAT_DIAMOND;
        cap_make(&sk, &cap);
        CHECK(unc_extract_as(UNC_FORMAT_DIAMOND, &io, &sk, &al, NULL, &opt) != UNC_OK);
    }
    CHECK(k == 3);

    /* The first disk of a set: what lies on it, then "segments". */
    memcpy(f, arc, n);
    f[0] |= 0x30;
    test_make_memio(&io, &m, f, n - 14);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DIAMOND, &io, &sk, &al, NULL, &opt) ==
          UNC_ERR_SEGMENTED);
    CHECK(cap.count == 4 && cap.status[2] == UNC_OK &&
          cap.status[3] == UNC_ERR_SEGMENTED);
    /* Which disk of which set: by the shape of the first, two bytes of a
     * later one, and all of a short one. */
    test_make_memio(&io, &m, f, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_DIASEG);
    CHECK(unc_archive_encrypted(UNC_FORMAT_DIASEG, &io) == UNC_ENC_NO);
    CHECK(unc_extract_as(UNC_FORMAT_DIASEG, &io, &sk, &al, NULL, NULL)
          == UNC_ERR_UNSUPPORTED);
    CHECK(unc_segment_describe(&io, &desc) == UNC_OK);
    CHECK(desc.scheme == UNC_FORMAT_DIASEG && desc.part == 1 &&
          desc.nparts == 0 && desc.head_len == 2 && desc.name_len == 0);
    CHECK(unc_segment_match(&desc, f, (int32_t)n) == 1);
    CHECK(unc_segment_match(&desc, (const uint8_t *)"\x90\0", 2) == 2);
    CHECK(unc_segment_match(&desc, (const uint8_t *)"\x90\7", 2) == 9);
    CHECK(unc_segment_match(&desc, (const uint8_t *)"\x90", 1) == 0);
    CHECK(unc_segment_match(&desc, (const uint8_t *)"\x98\0", 2) == 0);
    f[20] ^= 1;                                  /* another set's first */
    CHECK(unc_segment_match(&desc, f, (int32_t)n) == 0);
    f[20] ^= 1;
    f[0] = 0x90;                                 /* a later disk */
    test_make_memio(&io, &m, f, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_UNKNOWN);
    CHECK(unc_segment_describe(&io, &desc) == UNC_ERR_FORMAT);
    CHECK(unc_extract_as(UNC_FORMAT_DIAMOND, &io, &sk, &al, NULL, &opt) ==
          UNC_ERR_FORMAT);

    /* Under "abcd": whole longs of each file block. `a`'s packed block is
     * 18 bytes that end 21 before the end, its resource fork 5, `b` 12. */
    memcpy(f, arc, n);
    f[0] |= 0x08;
    for (i = 0; i < 16; i++) f[n - 39 + i] ^= (uint8_t)"abcd"[i & 3];
    for (i = 0; i < 4; i++) f[n - 19 + i] ^= (uint8_t)"abcd"[i & 3];
    for (i = 0; i < 12; i++) f[n - 12 + i] ^= (uint8_t)"abcd"[i & 3];
    test_make_memio(&io, &m, f, n);
    CHECK(unc_sniff(&io) == UNC_FORMAT_DIAMOND);
    CHECK(unc_archive_encrypted(UNC_FORMAT_DIAMOND, &io) == UNC_ENC_YES);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DIAMOND, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(cap.status[2] == UNC_ERR_PASSWORD && cap.dlen[2] == 0);
    CHECK(cap.status[3] == UNC_ERR_PASSWORD && cap.dlen[3] == 0);
    /* Three characters, four wrong ones, then the right ones; asked once
     * for the archive. */
    src.ctx = &ask;
    src.ask = dia_ask;
    opt.ask = &src;
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_DIAMOND, &io, &sk, &al, NULL, &opt) == UNC_OK);
    CHECK(ask.n == 3);
    CHECK(cap.status[2] == UNC_OK && cap.dlen[2] == 23 &&
          memcmp(cap.data[2], plain, 23) == 0);
    CHECK(cap.status[3] == UNC_OK && memcmp(cap.data[3], "hello, world", 12) == 0);
}

/* ------------------------------------------------------------------ */
/* The text walks and the three statuses that end a walk              */
/*                                                                    */
/* A sink that fails, a reader that fails and a Cancel are not an     */
/* entry's own trouble: the walk stops and the host is told why (as   */
/* BinHex, .hcx, MIME and AppleSingle did). Until 2026-12-24 uuencode */
/* and base64 went on to the next document, btoa read a failed write  */
/* as "corrupt" and a failed read as "truncated", and yEnc returned   */
/* with no end_entry; a walk that reports UNC_OK is a run that looks  */
/* finished to the host. What this CANNOT see: a failure inside a     */
/* document longer than one buffer (the harness host, W4/host.c, did  */
/* that by hand), and any format the walks do not share.              */
/* ------------------------------------------------------------------ */

typedef struct FatalSink {
    int writes, fail_at;        /* the write that fails: 1-based, 0 none */
    int begins, ends, last_end;
    int ticks, cancel_at;       /* the tick that answers Cancel: 0 none */
} FatalSink;

static int fs_begin(void *ctx, const UncEntryInfo *e)
{
    (void)e;
    ((FatalSink *)ctx)->begins++;
    return 0;
}

static int fs_write(void *ctx, UncFork fork, const void *buf, int32_t len)
{
    FatalSink *s = (FatalSink *)ctx;
    (void)fork; (void)buf; (void)len;
    return ++s->writes == s->fail_at ? -1 : 0;
}

static int fs_end(void *ctx, int status)
{
    FatalSink *s = (FatalSink *)ctx;
    s->ends++;
    s->last_end = status;
    return 0;
}

/* The bytes in memory, every read from the `fail_from`th on failing. */
typedef struct FailIO {
    const uint8_t *data;
    uint32_t size, pos;
    int reads, fail_from;
} FailIO;

static int32_t fio_read(void *ctx, void *buf, int32_t len)
{
    FailIO *f = (FailIO *)ctx;
    if (++f->reads >= f->fail_from) return -1;
    if (len > (int32_t)(f->size - f->pos)) len = (int32_t)(f->size - f->pos);
    memcpy(buf, f->data + f->pos, (size_t)len);
    f->pos += (uint32_t)len;
    return len;
}
static int fio_seek(void *ctx, unc_off_t pos)
{
    FailIO *f = (FailIO *)ctx;
    if ((uint64_t)pos > f->size) return -1;
    f->pos = (uint32_t)pos;
    return 0;
}
static unc_off_t fio_tell(void *ctx) { return ((FailIO *)ctx)->pos; }
static unc_off_t fio_size(void *ctx) { return ((FailIO *)ctx)->size; }

static int fs_abort(void *ctx, uint32_t done, uint32_t total)
{
    FatalSink *s = (FatalSink *)ctx;
    (void)done; (void)total;
    return ++s->ticks != s->cancel_at;
}

static int fatal_run(UncFormat f, const uint8_t *doc, uint32_t n,
                     int fail_write, int fail_read, int cancel_at,
                     FatalSink *fs)
{
    FailIO fio;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    UncProgress pg;

    fio.data = doc; fio.size = n; fio.pos = 0; fio.reads = 0;
    fio.fail_from = fail_read ? fail_read : 0x7FFFFFFF;
    io.ctx = &fio; io.read = fio_read; io.seek = fio_seek;
    io.tell = fio_tell; io.size = fio_size;
    memset(fs, 0, sizeof *fs);
    fs->fail_at = fail_write;
    sk.ctx = fs; sk.begin_entry = fs_begin; sk.write = fs_write;
    sk.end_entry = fs_end; sk.comment = NULL;
    fs->cancel_at = cancel_at;
    pg.ctx = fs; pg.tick = fs_abort;
    test_make_alloc(&al);
    return unc_extract_as(f, &io, &sk, &al, cancel_at ? &pg : NULL, NULL);
}

static void fatal_doc(UncFormat f, const uint8_t *doc, uint32_t n,
                      int ndocs)
{
    FatalSink fs;
    int total, last;

    /* The run that fails nothing: how many writes there are, so that the
     * last of them is known to belong to the last document. */
    CHECK(fatal_run(f, doc, n, 0, 0, 0, &fs) == UNC_OK);
    CHECK(fs.begins == ndocs && fs.ends == ndocs && fs.last_end == UNC_OK);
    total = fs.writes;
    CHECK(total >= ndocs);

    /* A sink that fails: the status is the walk's, the entry it failed in
     * has its end_entry, and no later document is begun. */
    CHECK(fatal_run(f, doc, n, 1, 0, 0, &fs) == UNC_ERR_SINK);
    CHECK(fs.begins == 1 && fs.ends == 1 && fs.last_end == UNC_ERR_SINK);
    last = fatal_run(f, doc, n, total, 0, 0, &fs);
    CHECK(last == UNC_ERR_SINK);
    CHECK(fs.begins == ndocs && fs.ends == ndocs &&
          fs.last_end == UNC_ERR_SINK);

    /* A reader that fails from its first read on: nothing to report but
     * that; from its second on, where the walk goes back for the next
     * document (uuencode, base64), the first has been delivered. */
    CHECK(fatal_run(f, doc, n, 0, 1, 0, &fs) == UNC_ERR_IO);
    if (ndocs > 1) {
        CHECK(fatal_run(f, doc, n, 0, 2, 0, &fs) == UNC_ERR_IO);
        CHECK(fs.begins == fs.ends && fs.last_end != UNC_ERR_SINK);
    }
}

static void test_text_walks_fatal(void)
{
    static const uint8_t b64two[] =
        "begin-base64 644 a.bin\nTWFjCg==\n====\n"
        "begin-base64 644 b.bin\nTWFjCg==\n====\n";
    static const uint8_t btoa5[] =
        "xbtoa5 78 small.txt Begin\n"
        "9jqN=q\n"
        "xbtoa End N 4 4 E 51 S 1a4 R 97d\n";
    /* "Mac\n" yEnc-encoded (each byte + 42), twice under two names;
     * crc32 af2a2f91 is zlib's, by hand. */
    static const uint8_t yenc2[] =
        "=ybegin line=128 size=4 name=a.bin\r\nw\x8b\x8d" "4\r\n"
        "=yend size=4 crc32=af2a2f91\r\n"
        "=ybegin line=128 size=4 name=b.bin\r\nw\x8b\x8d" "4\r\n"
        "=yend size=4 crc32=af2a2f91\r\n";
    static const uint8_t shar2[] =
        "#!/bin/sh\n# This is a shell archive.\n"
        "sed 's/^X//' > a.bin << 'E'\nXMac\nE\n"
        "sed 's/^X//' > b.bin << 'E'\nXMac\nE\nexit 0\n";
    static const uint8_t ship2[] =
        "$\n"
        "ship a.bin\n"
        "hO\"pKaZ%&\n"
        "$\n"
        "end\n"
        "$\n"
        "ship b.bin\n"
        "hO\"pKaZ%&\n"
        "$\n"
        "end\n";
    uint8_t uu2[1024], big[9000];
    uint8_t payload[100];
    uint32_t i, o = 0;
    FatalSink fs;

    for (i = 0; i < sizeof payload; i++) payload[i] = (uint8_t)(i * 7 + 1);
    o += uu_section_bytes(uu2 + o, "begin 644 a.bin", payload, sizeof payload);
    uu2[o++] = '\n';
    o += uu_section_bytes(uu2 + o, "begin 644 b.bin", payload, sizeof payload);

    fatal_doc(UNC_FORMAT_UU, uu2, o, 2);
    fatal_doc(UNC_FORMAT_BASE64, b64two, (uint32_t)sizeof b64two - 1, 2);
    fatal_doc(UNC_FORMAT_BTOA, btoa5, (uint32_t)sizeof btoa5 - 1, 1);
    fatal_doc(UNC_FORMAT_YENC, yenc2, (uint32_t)sizeof yenc2 - 1, 2);
    fatal_doc(UNC_FORMAT_SHAR, shar2, (uint32_t)sizeof shar2 - 1, 2);
    fatal_doc(UNC_FORMAT_SHIP, ship2, (uint32_t)sizeof ship2 - 1, 2);

    /* A Cancel, which needs a document longer than the interval the
     * progress call comes at: a first document of 6000 bytes, then a
     * second that the Cancel must keep from being begun. Whichever tick
     * it answers at (the scan for the begin line, the measuring pass,
     * the writing pass) the walk ends ABORTED, with every entry begun
     * ended. */
    for (i = 0; i < 6000; i++) big[i] = (uint8_t)(i * 13 + 5);
    o = uu_section_bytes(uu2, "begin 644 a.bin", payload, sizeof payload);
    {
        static uint8_t huge[12000];
        uint32_t h = uu_section_bytes(huge, "begin 644 big.bin", big, 6000);
        int at;
        memcpy(huge + h, uu2, o);
        CHECK(fatal_run(UNC_FORMAT_UU, huge, h + o, 0, 0, 1000, &fs) == UNC_OK);
        CHECK(fs.ticks >= 2);
        for (at = 1; at <= 2; at++) {
            CHECK(fatal_run(UNC_FORMAT_UU, huge, h + o, 0, 0, at, &fs)
                  == UNC_ERR_ABORTED);
            CHECK(fs.begins == fs.ends && fs.begins <= 1);
            CHECK(fs.begins == 0 || fs.last_end == UNC_ERR_ABORTED);
        }
    }
}

/* uuencode: a begin line longer than the walk's line buffer, with the
 * host's `long_name` buffer to take it, and a document cut short. Three
 * things this checked wrong until 2026-12-24: a buffer smaller than the
 * line (2..95 bytes) was written past, the second document's long name was
 * the first's (the buffer was not given up between them), and a cut
 * document listed with no entry while an extraction and a test reported
 * it as one that failed. What this CANNOT see: a name cut by the host's
 * own cap AND a cut line at once (one case here each). */
typedef struct LongSink {
    const UncOptions *opt;
    int count, status[2];
    uint8_t seen[2][300];       /* long_name as begin_entry finds it */
    uint8_t flag[2];            /* name_truncated */
} LongSink;

static int ls_begin(void *ctx, const UncEntryInfo *e)
{
    LongSink *s = (LongSink *)ctx;
    if (s->count < 2) {
        uint32_t i;
        s->flag[s->count] = e->name_truncated;
        if (s->opt->long_name && e->name_truncated == 2)
            for (i = 0; i < s->opt->long_name_cap && i < 300; i++)
                s->seen[s->count][i] = s->opt->long_name[i];
    }
    return 0;
}
static int ls_write(void *ctx, UncFork f, const void *b, int32_t n)
{
    (void)ctx; (void)f; (void)b; (void)n;
    return 0;
}
static int ls_end(void *ctx, int st)
{
    LongSink *s = (LongSink *)ctx;
    if (s->count < 2) s->status[s->count] = st;
    s->count++;
    return 0;
}

static int long_run(const uint8_t *doc, uint32_t n, uint32_t cap, int list,
                    LongSink *ls)
{
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    UncOptions o;
    int r;

    memset(&o, 0, sizeof o);
    o.list_only = (uint8_t)list;
    o.long_name = cap ? (uint8_t *)malloc(cap) : NULL;     /* exactly cap */
    o.long_name_cap = cap;
    memset(ls, 0, sizeof *ls);
    ls->opt = &o;
    sk.ctx = ls; sk.begin_entry = ls_begin; sk.write = ls_write;
    sk.end_entry = ls_end; sk.comment = NULL;
    test_make_alloc(&al);
    test_make_memio(&io, &m, doc, n);
    r = unc_extract_as(UNC_FORMAT_UU, &io, &sk, &al, NULL, &o);
    free(o.long_name);
    return r;
}

static void test_uu_long_and_cut(void)
{
    static uint8_t two[4096], cut[2048];
    uint8_t payload[60];
    char n1[160], n2[160], hdr[200];
    LongSink ls;
    uint32_t i, o = 0, o1;
    uint32_t cap;

    for (i = 0; i < sizeof payload; i++) payload[i] = (uint8_t)(i + 33);
    memset(n1, 'A', 120); strcpy(n1 + 120, ".first");
    memset(n2, 'B', 130); strcpy(n2 + 130, ".second");
    snprintf(hdr, sizeof hdr, "begin 644 %s", n1);
    o += uu_section_bytes(two + o, hdr, payload, sizeof payload);
    o1 = o;
    snprintf(hdr, sizeof hdr, "begin 644 %s", n2);
    o += uu_section_bytes(two + o, hdr, payload, sizeof payload);

    /* Every buffer size the host can offer, the line being 126 bytes
     * plus "begin 644 ": none is written past (the buffer is exactly
     * `cap` bytes under ASan). */
    for (cap = 2; cap <= 160; cap += (cap < 100 ? 7 : 31))
        CHECK(long_run(two, o1, cap, 0, &ls) == UNC_OK && ls.count == 1);

    /* The second document's name is its own. */
    CHECK(long_run(two, o, 300, 0, &ls) == UNC_OK && ls.count == 2);
    CHECK(ls.flag[0] == 2 && ls.flag[1] == 2);
    CHECK(strcmp((const char *)ls.seen[0], n1) == 0);
    CHECK(strcmp((const char *)ls.seen[1], n2) == 0);
    CHECK(long_run(two, o, 300, 1, &ls) == UNC_OK && ls.count == 2);
    CHECK(strcmp((const char *)ls.seen[1], n2) == 0);

    /* A document cut in its data: the same entry, with the same status,
     * in a listing, a test and an extraction. */
    o = uu_section_bytes(cut, "begin 644 cut.bin", payload, sizeof payload);
    o -= 20;                        /* the last lines and "end" gone */
    for (i = 0; i < 2; i++) {
        CHECK(long_run(cut, o, 0, (int)i, &ls) == UNC_OK);
        CHECK(ls.count == 1 && ls.status[0] == UNC_ERR_TRUNCATED);
    }
}

/* .hex/.hcx: begin_entry offers the sizes the first pass counted, and
 * until 2026-12-24 a fork the document ended inside was not counted at
 * all: begin_entry said 0 bytes, then the writing pass handed over what
 * it had and end_entry said truncated. A cut .hex of two full lines now
 * states the 64 bytes those lines hold. What this CANNOT see: the .dl
 * and Davis shapes' own counts, which run_hecx.py grades by exit status
 * only. */
static void test_hex_cut_sizes(void)
{
    static const char doc[] =
        "#TEXTttxt$0000\n"
        "***DATA FORK\n"
        "000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F\n"
        "202122232425262728292A2B2C2D2E2F303132333435363738393A3B3C3D3E3F\n";
    static const char whole[] =
        "***END OF DATA\n"
        "***CHECKSUM:E0\n";
    static uint8_t buf[512];
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    uint32_t n = (uint32_t)strlen(doc);

    memcpy(buf, doc, n);
    test_make_alloc(&al);
    test_make_memio(&io, &m, buf, n);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_BINHEX_OLD, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_ERR_TRUNCATED);
    CHECK(cap.info[0].data_size == 64);

    /* The control, so that the 64 is the count and not a default: the
     * document whole (its sum is the 64 bytes', 0xE0 by hand: the low
     * byte of 0 + 1 + ... + 63 = 2016) states the same, and succeeds. */
    memcpy(buf + n, whole, strlen(whole));
    test_make_memio(&io, &m, buf, n + (uint32_t)strlen(whole));
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_BINHEX_OLD, &io, &sk, &al, NULL, NULL)
          == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.info[0].data_size == 64 && cap.dlen[0] == 64);
}

/* quoted-printable: an "=" that no two hex digits follow is data and
 * stays as it is, with the two characters after it, which may start an
 * escape of their own. They were dropped (and the "=" stood alone):
 * "abc=ZZdef" came out "abc=def" until 2026-12-24. And
 * unc_mime_ctype_of writes up to MIME_CTYPE_MAX characters and a NUL, so
 * a buffer of 63 was written one past its end. */
static void test_mime_qp_invalid(void)
{
    static const char msg[] =
        "From: someone\r\n"
        "MIME-Version: 1.0\r\n"
        "Content-Type: application/octet-stream; name=\"q.bin\"\r\n"
        "Content-Transfer-Encoding: quoted-printable\r\n"
        "\r\n"
        "abc=ZZdef a=Z=41b ==41 =4Q =3D=\r\n=41";
    static const char want[] = "abc=ZZdef a=ZAb =A =4Q =A";
    MemIO m;
    UncIO io;
    UncAlloc al;
    UncSink sk = {0};
    CapSink cap;
    uint8_t *out;
    static const char hdr[] =
        "Content-Type: text/plain-with-a-name-that-goes-on-and-on-past-"
        "what-a-buffer-of-sixty-three-holds\r\n";

    test_make_alloc(&al);
    test_make_memio(&io, &m, (const uint8_t *)msg, (uint32_t)sizeof msg - 1);
    cap_make(&sk, &cap);
    CHECK(unc_extract_as(UNC_FORMAT_MIME, &io, &sk, &al, NULL, NULL) == UNC_OK);
    CHECK(cap.count == 1 && cap.status[0] == UNC_OK);
    CHECK(cap.dlen[0] == sizeof want - 1 &&
          memcmp(cap.data[0], want, sizeof want - 1) == 0);

    /* A buffer too small for the longest type and its NUL is refused
     * whole, not written into; 64 holds it. */
    out = (uint8_t *)malloc(63);
    unc_mime_ctype_of((const uint8_t *)hdr + 14, (int32_t)sizeof hdr - 15,
                      out, 63);
    CHECK(out[0] == 0);
    free(out);
    out = (uint8_t *)malloc(64);
    unc_mime_ctype_of((const uint8_t *)hdr + 14, (int32_t)sizeof hdr - 15,
                      out, 64);
    CHECK(out[0] == 't' && strlen((const char *)out) == 63);
    free(out);
}

/* zip sidecar pairing, every sidecar after every file: each file finds
 * its sidecar and each sidecar its file, and a Cancel in the middle of the
 * long walk it takes is answered (there was no progress call in it until
 * 2026-12-24: 11 s for 4000 pairs on a sanitizer build, deaf to Cancel).
 * What this CANNOT see: the time itself, which is quadratic still
 * (BLOCKERS / DECISIONS 2026-10-17: "a walk per pair"); only that it
 * ticks. */
static int sz_ticks, sz_cancel_at;
static int sz_tick(void *ctx, uint32_t d, uint32_t t)
{
    (void)ctx; (void)d; (void)t;
    return ++sz_ticks != sz_cancel_at;
}

static void test_side_zip_trailing(void)
{
    enum { N = 300 };
    static uint8_t cd[2 * N * 80 + 80];
    uint32_t at = 0, recs[2 * N + 1], i, bad = 0, nrec = 0;
    char nm[48];
    UncAlloc al;
    UncProgressState ps;
    UncProgress pg;
    UncSideZip *z;
    int cancel;

    for (i = 0; i < 2 * N + 1; i++) {
        uint32_t nl;
        if (i < N) snprintf(nm, sizeof nm, "Folder/file%05u.txt", i);
        else if (i == N) snprintf(nm, sizeof nm, "__MACOSX/");
        else snprintf(nm, sizeof nm, "__MACOSX/Folder/._file%05u.txt", i - N - 1);
        nl = (uint32_t)strlen(nm);
        memset(cd + at, 0, 46);
        memcpy(cd + at, "PK\x01\x02", 4);
        put16le(cd + at + 28, nl);
        memcpy(cd + at + 46, nm, nl);
        recs[nrec++] = at;
        at += 46 + nl;
    }
    test_make_alloc(&al);
    for (cancel = 0; cancel < 2; cancel++) {
        int side;
        memset(&ps, 0, sizeof ps);
        pg.ctx = NULL; pg.tick = sz_tick;
        ps.prog = &pg;
        sz_ticks = 0;
        sz_cancel_at = cancel ? 3 : 0;
        z = unc_side_zip_open(&al, cd, at, nrec, &ps);
        CHECK(z != NULL);
        if (!z) return;
        for (i = 0; i < nrec && !z->abort; i++) {
            uint32_t t = unc_side_zip_pair(z, recs[i], &side);
            if (cancel) continue;
            if (i < N) bad += !(t == recs[N + 1 + i] && !side);
            else if (i > N) bad += !(t == recs[i - N - 1] && side);
            else bad += t != UNC_SIZE_UNKNOWN;
        }
        if (cancel) {
            CHECK(z->abort && sz_ticks == 3);
        } else {
            CHECK(bad == 0 && !z->abort && sz_ticks > 3);
        }
        free(z);
    }
}

/* A block cipher's refill at the end of a substream whose length is not
 * a whole number of blocks (a DES fork of 13 bytes, block 8): it read a
 * full block, which is past `limit`, and then `limit - lenfed` wrapped, so
 * the reader went on through whatever followed the fork. The cipher is
 * the null one: only the refill is under test. What this CANNOT see: a
 * DES archive reaching it (tools/synth_crypt.py's forks are whole blocks). */
static void test_bufin_block_limit(void)
{
    static uint8_t src[256], iobuf[64];
    MemIO m;
    UncIO io;
    UncBufIn b;
    UncCrypt cr;
    uint32_t n = 0, i;

    for (i = 0; i < sizeof src; i++) src[i] = (uint8_t)(i + 1);
    memset(&cr, 0, sizeof cr);
    unc_crypt_clear(&cr, UNC_CRYPT_NONE, 8);
    test_make_memio(&io, &m, src, sizeof src);
    unc_bufin_init(&b, &io, NULL, iobuf, sizeof iobuf);
    b.limit = 13;
    b.crypt = &cr;
    while (unc_bufin_next(&b) >= 0 && n < sizeof src) n++;
    CHECK(n == 16);                 /* 13 bytes and the pad of the block */
    CHECK(m.pos <= 13);             /* nothing read beyond the substream */
    CHECK(b.err == UNC_ERR_TRUNCATED);
}

void run_format_tests(void)
{
    test_malformed_regressions();
    test_macbinary();
    test_macbinary_unpadded();
    test_macbinary_meta();
    test_own_record();
    test_easy_note();
    test_sit5_lock();
    test_applesingle();
    test_sidecar();
    test_comment_cut();
    test_appledouble_noname();
    test_bitin();
    test_huffman_tree();
    test_packit();
    test_canon();
    test_cpt();
    test_cpt_comment();
    test_sit();
    test_gzip();
    test_tar();
    test_tar_gnu_magic();
    test_tar_long_names();
    test_zip();
    test_sidecar_comment_held();
    test_sidecar_no_fork();
    test_zip_comment();
    test_zip_behind_a_stub();
    test_zip_shrink_ticks();
    test_zip_reduce_rules();
    test_lzh_probe();
    test_cptseg_probe();
    test_abk();
    test_lzh_extract();
    test_lzh_macbinary_wrap();
    test_sitseg();
    test_zipseg();
    test_split();
    test_segment_names();
    test_binhex_multi();
    test_diskdoubler();
    test_nowcompress();
    test_now_distance0();
    test_now_depth();
    test_sit_depth();
    test_cpt_depth();
    test_arsenic_both_tables_refused();
    test_applelink();
    test_sqp();
    test_foreign();
    test_yencseg();
    test_spacesaver();
    test_spacesaver_alg4();
    test_path_depth();
    test_spacesaver_preset();
    test_superdisk();
    test_superdisk_single();
    test_uu();
    test_arc();
    test_des();
    test_md5();
    test_rc4();
    test_cpt_cipher();
    test_winzip_aes_pieces();
    test_btoa();
    test_text_probe_depth();
    test_mar();
    test_tome();
    test_diamond();
    test_parer();
    test_open_total();
    test_input_slices();
    test_rar_key();
    test_rar();
    test_splitters();
    test_splitsville();
    test_tome_parts();
    test_lz4_block_bound();
    test_mar_comment_listing();
    test_base64_mime();
    test_text_walks_fatal();
    test_uu_long_and_cut();
    test_hex_cut_sizes();
    test_mime_qp_invalid();
    test_side_zip_trailing();
    test_bufin_block_limit();
    test_resfork_find();
}
