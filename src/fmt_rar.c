/*
 * fmt_rar.c — RAR, 1.3 to 7 (Eugene Roshal, from 1993): the walk.
 *
 * Three containers over four methods (fmt_rar_lz.c, fmt_rar3.c with
 * fmt_rar_ppm.c, fmt_rar5.c) and five ciphers (fmt_rar_crypt.c,
 * fmt_rar_aes.c); docs/formats/rar.md describes them all. What the walk has
 * to know beyond a header a member:
 *
 *   - a SOLID archive's members share one window and one set of codes, so
 *     one that is not wanted is decoded all the same, written nowhere, and
 *     one that is damaged takes those after it along;
 *   - a SPLIT archive cuts a member's packed bytes anywhere, and every part
 *     opens with headers of its own (rar_turn). The checksum of the whole is
 *     in the last piece's header, each other holding its own piece's;
 *   - a file from a MACINTOSH (host 4) is stored in one of three ways, as
 *     MacRAR's user chose: the data fork alone; two members, the second
 *     named for the first in a folder `Resource.FRK`; or a MacBinary
 *     stream, NAME.bin. Its type and creator follow in a block of their own.
 *
 * The window is the smaller of the dictionary the member names and what the
 * member, or its solid chain, comes to: most files need far less than 1 MB.
 *
 * Harness: tests/harness/run_rar.py
 * Harness: tests/harness/run_rar3.py
 * Harness: tests/harness/run_rarmeta.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"
#include "unc_date.h"

#define RAR_HDR_MAX 1024u       /* a header's part that is read: its fields
                                 * and a name */
#define RAR_WIN_MIN 4096u

typedef struct RarFile {        /* one file: a member or two */
    RarMember a, b;
    uint32_t  next;             /* what follows the last of them */
    int       two;
    uint8_t   mb[128];          /* a MacBinary member's first bytes */
} RarFile;

/* BLAKE2sp over what is written: the caller's context, but for a sink that
 * hashes and passes on. */
typedef struct RarHash {
    RarBlake b;
    UncCtx   c;
    UncSink  s;
    uint8_t  wanted;            /* what it unpacks to is written */
} RarHash;

/* The file a link is the same as. */
typedef struct RarTwin {
    RarMember    was;
    UncEntryInfo of;
    uint16_t     len;
    uint8_t      name[RAR_HDR_MAX - 32u];
} RarTwin;

typedef struct Rar {
    UncCtx  *c;
    RarTwin *twin;
    const UncSegMap *seg;
    int      part;
    uint32_t before;            /* bytes in the parts before it */
    uint32_t size;              /* of the file, or of this part */
    uint32_t at;                /* the next header */
    RarMain  m;
    UncIO    pio;               /* the packed bytes, whole and in clear */
    uint32_t left;              /* ...of this piece, not read yet */
    uint32_t stop;              /* ...and where it ends */
    uint32_t spared;            /* rar_spare's answer, and that it was asked */
    uint8_t  asked;
    uint8_t  more;              /* ...and the next part has another */
    uint8_t  keyed;             /* 1: a password; 2: and it was right */
    uint8_t  chain;             /* a solid chain has begun */
    int      broken;            /* and why it cannot go on */
    int      lost;              /* why the walk cannot go on */
    uint32_t sum;               /* the member's checksum */
    uint8_t  hash[32];          /* ...or this */
    RarKey  *key;
    RarAes  *aes;               /* 3.0's and 5.0's */
    uint8_t  crypt;             /* this member is under it: RARC_* */
    RarSeal  seal;              /* 5.0's encrypted headers */
    struct RarHash *hash2;      /* this member's checksum, where it is not a
                                 * CRC-32 */
    RarLz    z;
    UncForkOut out;
    uint8_t *iobuf;
    uint8_t  h[RAR_HDR_MAX];    /* the header last read; its name at `name` */
    uint8_t  keep[RAR_HDR_MAX - 32u];   /* the name of the member in hand */
    uint8_t  stage[UNC_STAGE];
    uint8_t  pass[RAR_PASS_MAX];
    uint8_t  note[UNC_ENTRY_COMMENT_MAX];       /* its comment */
    uint16_t noted;             /* ...how long, and UNC_META_CMT_* */
    uint8_t  nmeta;
    uint8_t  also;              /* what a comment met so far needs, as
                                 * rar_images says it */
    RarFile  file;              /* the one in hand, off a 68000's stack */
    RarMember ahead;            /* looked at past it */
} Rar;

enum { RARC_NONE, RARC_OLD, RARC_AES };
/* The slots of RarAes. */
enum { RAR_HEAD, RAR_DATA };

/* Which method unpacks it: 15, 20, 29, 50, or 0 for none here. */
static int rar_method(const RarMember *e)
{
    return e->ver < 20 ? 15 : e->ver <= 26 ? 20 : e->ver == 29 || e->ver == 36
           ? 29 : e->ver == 50 ? 50 : 0;
}

/* ------------------------------------------------------------------ */
/* Reading                                                             */
/* ------------------------------------------------------------------ */

static int rar_seek(Rar *r, uint32_t at)
{
    const UncSegMap *m = r->seg;
    if (at > r->size) return UNC_ERR_TRUNCATED;
    /* A set's joiner would open the next part for it. */
    if (at == r->size) return UNC_OK;
    return (m ? m->seek_part(m->ctx, r->part, at) != UNC_OK
              : r->c->io->seek(r->c->io->ctx, at) < 0) ? UNC_ERR_IO : UNC_OK;
}

static int rar_get(void *ctx, uint32_t at, void *p, int32_t n)
{
    Rar *r = (Rar *)ctx;
    int err;
    if (at > r->size || (uint32_t)n > r->size - at) return UNC_ERR_TRUNCATED;
    err = rar_seek(r, at);
    return err != UNC_OK ? err : unc_read_full(r->c->io, p, n);
}

/* 1.3's checksum: each byte added, then the sum turned left one bit. */
static uint32_t rar_sum13(uint32_t sum, const uint8_t *p, int32_t n)
{
    uint16_t v = (uint16_t)sum;
    while (n-- > 0) {
        v = (uint16_t)(v + *p++);
        v = (uint16_t)(v << 1 | v >> 15);
    }
    return v;
}

static const uint8_t rar_dos[128];

/* A password for an AES key, asked for again while the archive can tell it is
 * wrong. */
static int rar_unlock(Rar *r, int slot, const RarSeal *seal, int five,
                      int salted, int again)
{
    UncCtx *c = r->c;
    uint32_t i;
    int err;

    if (!r->aes) {
        r->aes = (RarAes *)unc_alloc(c->al, (uint32_t)sizeof *r->aes);
        if (!r->aes) return UNC_ERR_MEM;
        for (i = 0; i < sizeof *r->aes; i++) ((uint8_t *)r->aes)[i] = 0;
    }
    for (;;) {
        if ((err = unc_password(c, again)) != UNC_OK) return err;
        if (again) r->aes->s[0].set = r->aes->s[1].set = 0;
        i = unc_rar_pass(c->pw, c->pwlen, five ? RAR_PASS_UTF8 : RAR_PASS_WIDE,
                         rar_dos, r->pass);
        err = five ? unc_rar5_key(r->aes, slot, r->pass, i, seal, &c->ps)
                   : unc_rar3_key(r->aes, slot, r->pass, i, seal, salted,
                                  &c->ps);
        if (err == UNC_OK && r->keyed == 0) r->keyed = 1;
        if (err == UNC_OK && five && (seal->how & RAR_CHECKED)) r->keyed = 2;
        if (err != UNC_ERR_PASSWORD) return err;
        again = 1;
    }
}

/* The header at `at` into r->h, in clear: `*k` bytes of it are there, it is
 * `*size` long, and `*disk` in the file. */
static int rar_load(Rar *r, uint32_t at, uint32_t *k, uint32_t *size,
                    uint32_t *disk)
{
    uint8_t *h = r->h;
    uint32_t left = r->size - at, pre = 0, n, m;
    RarSpan v;
    int err, i, again = 0;

    if (r->m.sealed) pre = r->m.five ? 16 : 8;
    if (left < pre + 7) return UNC_ERR_TRUNCATED;
retry:
    if (pre) {
        RarSeal t;
        uint8_t iv[16];
        RarSlot *s;
        if (left < pre + 16) return UNC_ERR_TRUNCATED;
        if ((err = rar_get(r, at, iv, (int32_t)pre)) != UNC_OK) return err;
        if (!r->m.five) for (i = 0; i < 16; i++) t.salt[i] = i < 8 ? iv[i] : 0;
        err = rar_unlock(r, RAR_HEAD, r->m.five ? &r->seal : &t, r->m.five, 1,
                         again);
        if (err != UNC_OK) return err;
        s = &r->aes->s[RAR_HEAD];
        for (i = 0; i < 16; i++) s->iv[i] = r->m.five ? iv[i] : s->iv0[i];
        if ((err = rar_get(r, at + pre, h, 16)) != UNC_OK) return err;
        unc_rar_aes(r->aes, RAR_HEAD, h, 16);
        m = 16;
    } else {
        m = left < RAR_HDR_MAX ? left : RAR_HDR_MAX;
        if ((err = rar_get(r, at, h, (int32_t)m)) != UNC_OK) return err;
    }
    if (r->m.old) {
        *k = m;
        *size = *disk = m >= 12 ? unc_get_u16le(h + 10) : 0;
        return UNC_OK;
    }
    if (r->m.five) {
        v.p = h + 4;
        v.end = h + 7;
        v.big = v.bad = 0;
        n = unc_rar_vint(&v);
        if (v.bad || n == 0) { err = UNC_ERR_CORRUPT; goto wrong; }
        n += (uint32_t)(v.p - h);
    } else {
        n = unc_get_u16le(h + 5);
        if (n < 7) { err = UNC_ERR_CORRUPT; goto wrong; }
    }
    if (pre) {
        uint32_t whole = (n + 15) & ~15u;
        if (whole > left - pre) { err = UNC_ERR_TRUNCATED; goto wrong; }
        *disk = pre + whole;
        m = whole < RAR_HDR_MAX ? whole : RAR_HDR_MAX;
        if (m > 16) {
            err = rar_get(r, at + pre + 16, h + 16, (int32_t)m - 16);
            if (err != UNC_OK) return err;
            unc_rar_aes(r->aes, RAR_HEAD, h + 16, m - 16);
        }
        /* The header's own checksum is what tells 3.0's password, so one too
         * long to check is a wrong password's until one has been right. */
        if (n > m) { err = UNC_ERR_UNSUPPORTED; goto wrong; }
        if (!(r->m.five
                ? (unc_crc32(UNC_CRC32_INIT, h + 4, (int32_t)n - 4) ^
                   0xFFFFFFFFu) == unc_get_u32le(h)
                : ((unc_crc32(UNC_CRC32_INIT, h + 2, (int32_t)n - 2) ^
                    0xFFFFu) & 0xFFFFu) == unc_get_u16le(h))) {
            err = UNC_ERR_CORRUPT;
            goto wrong;
        }
        r->keyed = 2;
    } else {
        if (n > left) return UNC_ERR_TRUNCATED;
        *disk = n;
    }
    *k = m < n ? m : n;
    /* What MacRAR adds lies behind its header, in clear. */
    if (!pre && !r->m.five) *k = m;
    *size = n;
    return UNC_OK;
wrong:
    if (!pre || r->keyed == 2) return err;
    again = 1;
    goto retry;
}

static void rar_blank(RarMember *e)
{
    uint8_t *p = (uint8_t *)e;
    uint32_t i;
    for (i = 0; i < sizeof *e; i++) p[i] = 0;
}

/* A member of the 1.5 container, whose `k` bytes are at `h`. */
static int rar_member15(const uint8_t *h, uint32_t k, uint32_t n, RarMember *e)
{
    uint32_t ck, at = 32, i;

    if (n < 32 || k < 32) return UNC_ERR_CORRUPT;
    e->pack = unc_get_u32le(h + 7);
    e->size = unc_get_u32le(h + 11);
    e->host = h[15];
    e->sum = unc_get_u32le(h + 16);
    e->sums = RAR_CRC;
    i = unc_get_u32le(h + 20);
    e->date = unc_dos_to_mac(i >> 16, i & 0xFFFFu);
    e->ver = h[24];
    e->method = (uint8_t)(h[25] - 0x30);
    e->nlen = unc_get_u16le(h + 26);
    e->attr = h[28];
    e->mode = unc_get_u16le(h + 28);
    e->flags = h[3];
    e->dict = 0x10000u << ((h[3] >> 5) & 7u);
    /* 2.0 has a dictionary size that says folder; 1.5 went by the DOS
     * attribute. */
    e->dir = (h[3] & 0xE0u) == 0xE0u ||
             (e->ver < 20 && e->host == 0 && (e->attr & 0x10u));
    if (e->ver < 20) e->dict = 0x10000u;
    if (h[4] & 0x01u) {                 /* the lengths' high halves */
        at = 40;
        if (n < 40 || k < 40) return UNC_ERR_CORRUPT;
        e->huge = unc_get_u32le(h + 32) || unc_get_u32le(h + 36);
    }
    e->name = h + at;
    if (at + e->nlen > n) return UNC_ERR_CORRUPT;
    if (at + e->nlen > k) return UNC_ERR_UNSUPPORTED;
    /* The header's own sum, 16 bits of a CRC-32, stops short of a
     * comment. */
    ck = (e->flags & RAR_COMMENT) || n > k ? at + e->nlen : n;
    if (((unc_crc32(UNC_CRC32_INIT, h + 2, (int32_t)ck - 2) ^ 0xFFFFu) &
         0xFFFFu) != unc_get_u16le(h))
        return UNC_ERR_CORRUPT;
    at += e->nlen;
    if ((h[4] & 0x04u) && at + 8 <= n && at + 8 <= k) {
        for (i = 0; i < 8; i++) e->seal.salt[i] = h[at + i];
        e->salted = 1;
        at += 8;
    }
    if ((h[4] & 0x10u) && at < n && n <= k) unc_rar3_times(h + at, n - at, e);
    if ((e->flags & RAR_COMMENT) && at < n) e->note = (uint16_t)(n - at);
    if (h[4] & 0x02u) {
        for (i = 0; i < e->nlen && e->name[i]; i++) ;
        if (i == e->nlen) e->utf8 = 1;
        else e->wide = 1;
    }
    return UNC_OK;
}

/* The member at `at`, passing over the blocks that are none, the one with
 * a Macintosh file's type excepted: that is the member's before it, `last`.
 * With `cmt`, the archive's comment will do too, if no member comes first.
 * UNC_ERR_FORMAT at the end of the archive. *next is what follows it. */
static int rar_find(Rar *r, uint32_t at, RarMember *e, RarMember *last,
                    uint32_t *next, int cmt)
{
    uint8_t *h = r->h;
    uint32_t left, n, k, disk, add;
    int err, i;

    for (;;) {
        if (at >= r->size) return UNC_ERR_FORMAT;
        left = r->size - at;
        if ((err = rar_load(r, at, &k, &n, &disk)) != UNC_OK) return err;
        rar_blank(e);
        if (r->m.old) {
            if (k < 21) return UNC_ERR_TRUNCATED;
            e->pack = unc_get_u32le(h);
            e->size = unc_get_u32le(h + 4);
            e->sum = unc_get_u16le(h + 8);
            e->sums = RAR_CRC;
            add = unc_get_u32le(h + 12);
            e->date = unc_dos_to_mac(add >> 16, add & 0xFFFFu);
            e->attr = h[16];
            e->flags = h[17];
            e->ver = 13;
            e->nlen = h[19];
            e->method = h[20];
            e->dict = 0x10000u;
            e->dir = (e->attr & 0x10u) != 0;
            e->name = h + 21;
            if (n < 21u + e->nlen || 21u + e->nlen > k || e->method > 5)
                return n > left ? UNC_ERR_TRUNCATED : UNC_ERR_CORRUPT;
            if (n > left) return UNC_ERR_TRUNCATED;
            if (e->flags & RAR_COMMENT) e->note = (uint16_t)(n - 21u - e->nlen);
            break;
        }
        add = 0;
        if (r->m.five) {
            uint32_t type, flags, extra = 0;
            RarSpan v;
            v.p = h + 4;
            v.end = h + k;
            v.big = v.bad = 0;
            (void)unc_rar_vint(&v);
            type = unc_rar_vint(&v);
            flags = unc_rar_vint(&v);
            if (flags & 1) extra = unc_rar_vint(&v);
            if (flags & 2) add = unc_rar_vint(&v);
            if (v.bad) return UNC_ERR_CORRUPT;
            if (type == 5) return UNC_ERR_FORMAT;
            if (type == 2 || (type == 3 && cmt)) {
                if (n > k) return UNC_ERR_UNSUPPORTED;
                if ((unc_crc32(UNC_CRC32_INIT, h + 4, (int32_t)n - 4) ^
                     0xFFFFFFFFu) != unc_get_u32le(h)) return UNC_ERR_CORRUPT;
                err = unc_rar5_member(&v, flags, extra, e);
                if (err != UNC_OK) return err;
                e->pack = add;
                if (add == 0xFFFFFFFFu) e->huge = 1;
                if (type == 2 || (e->nlen == 3 && e->name[0] == 'C' &&
                                  e->name[1] == 'M' && e->name[2] == 'T')) {
                    n = disk;
                    e->meta = (uint8_t)(type == 3);
                    break;
                }
            }
        } else {
            if (h[2] == 0x7B) return UNC_ERR_FORMAT;
            if ((h[4] & 0x80u) || h[2] == 0x74) {
                if (n < 11) return UNC_ERR_CORRUPT;
                add = unc_get_u32le(h + 7);
            }
            if (h[2] == 0x74 || (h[2] == 0x7A && cmt && n >= 35 &&
                                 h[32] == 'C' && h[33] == 'M' && h[34] == 'T')) {
                if ((err = rar_member15(h, k, n, e)) != UNC_OK) return err;
                e->meta = (uint8_t)(h[2] == 0x7A);
                n = disk;
                break;
            }
            /* MacRAR's: type and creator, low byte first, or a folder's window
             * where they would be; behind them, for the last member of a file,
             * 19 bytes: at 2 the Finder flags, place, and a folder's view; at
             * 12 when it was made, and three bytes of when it was changed. */
            if (h[2] == 0x77 && last && n >= 22 && k >= 22 &&
                unc_get_u16le(h + 11) == 0x0102) {
                for (i = 0; i < 4; i++) {
                    last->type[i] = h[17 - i];
                    last->creator[i] = h[21 - i];
                }
                last->meta = 1;
                if (add >= 16 && n + 16 <= k) {
                    for (i = 0; i < 8; i++) last->finfo[i] = h[n + 2 + (uint32_t)i];
                    last->made = unc_get_u32be(h + n + 12);
                    last->meta = 2;
                }
            }
        }
        if (add > left - disk) return UNC_ERR_TRUNCATED;
        at += disk + add;
    }
    e->at = at + n;
    *next = e->pack > left - n ? r->size : e->at + e->pack;
    return UNC_OK;
}

static int rar_member(Rar *r, uint32_t at, RarMember *e, RarMember *last,
                      uint32_t *next)
{
    return rar_find(r, at, e, last, next, 0);
}

/* The container of the file or part in hand. RAR 5's encrypted headers come
 * behind a block that says so, and only then is the archive's own there. */
static int rar_open(Rar *r)
{
    uint32_t k, n, disk, type, flags;
    RarSpan v;
    int err = unc_rar_main(rar_get, r, r->size, &r->m);

    if (err != UNC_OK || !r->m.five || !r->m.sealed) return err;
    r->m.sealed = 0;
    if ((err = rar_load(r, r->m.next, &k, &n, &disk)) != UNC_OK) return err;
    v.p = r->h + 4;
    v.end = r->h + k;
    v.big = v.bad = 0;
    for (n = 0; n < 3; n++) (void)unc_rar_vint(&v);
    if ((err = unc_rar_seal(&v, &r->seal, 0)) != UNC_OK) return err;
    r->m.next += disk;
    r->m.sealed = 1;
    if ((err = rar_load(r, r->m.next, &k, &n, &disk)) != UNC_OK) return err;
    v.p = r->h + 4;
    v.end = r->h + k;
    (void)unc_rar_vint(&v);
    type = unc_rar_vint(&v);
    flags = unc_rar_vint(&v);
    if (type != 1) return UNC_ERR_CORRUPT;
    if (flags & 1) (void)unc_rar_vint(&v);
    if (flags & 2) (void)unc_rar_vint(&v);
    r->m.flags = unc_rar5_flags(unc_rar_vint(&v));
    if (v.bad) return UNC_ERR_CORRUPT;
    r->m.next += disk;
    return UNC_OK;
}

/* On to the next part, and the rest of the member there. */
static int rar_turn(Rar *r)
{
    const UncSegMap *m = r->seg;
    RarMain old = r->m;
    RarMember *e = &r->ahead;
    uint32_t next;
    int err, i;

    r->more = 0;
    r->lost = UNC_ERR_SEGMENTED;
    if (!m) return r->lost;
    if ((err = m->seek_part(m->ctx, r->part + 1, 0)) != UNC_OK)
        return r->lost = err;
    r->before += r->size;
    r->size = m->part_size(m->ctx, ++r->part);
    err = rar_open(r);
    if (err == UNC_OK && (r->m.old != old.old || r->m.five != old.five))
        err = UNC_ERR_CORRUPT;
    if (err == UNC_OK) err = rar_member(r, r->m.next, e, NULL, &next);
    if (err == UNC_OK && !(e->flags & RAR_BEFORE)) err = UNC_ERR_CORRUPT;
    if (err != UNC_OK)
        return r->lost = err == UNC_ERR_IO ? err : UNC_ERR_CORRUPT;
    r->left = e->pack;
    r->stop = e->at + e->pack;
    r->more = e->flags & RAR_AFTER;
    r->sum = e->sum;
    for (i = 0; i < 32; i++) r->hash[i] = e->hash[i];
    r->at = next;
    r->lost = UNC_OK;
    return rar_seek(r, e->at);
}

/* UncIO.read over the packed bytes. Fills what it is given, across parts,
 * so that the block cipher always has whole blocks but at the very end. */
static int32_t rar_pull(void *ctx, void *buf, int32_t len)
{
    Rar *r = (Rar *)ctx;
    uint8_t *p = (uint8_t *)buf;
    int32_t got = 0, n;

    while (got < len) {
        if (r->left == 0) {
            if (!r->more) break;
            if (rar_turn(r) != UNC_OK) return got ? got : -1;
            continue;
        }
        n = len - got;
        if ((uint32_t)n > r->left) n = (int32_t)r->left;
        n = r->c->io->read(r->c->io->ctx, p + got, n);
        if (n < 0) return -1;
        if (n == 0) { r->left = 0; r->more = 0; break; }
        got += n;
        r->left -= (uint32_t)n;
    }
    if (r->crypt == RARC_OLD) unc_rar_decrypt(r->key, p, (uint32_t)got);
    else if (r->crypt) unc_rar_aes(r->aes, RAR_DATA, p, (uint32_t)got);
    return got;
}

/* ------------------------------------------------------------------ */
/* A member's bytes                                                    */
/* ------------------------------------------------------------------ */

static void rar_free3(RarLz *z)
{
    if (!z->m3) return;
    unc_free(z->al, z->m3->arena);
    unc_free(z->al, z->m3->model);
    unc_free(z->al, z->m3);
    z->m3 = NULL;
}

/* A window of at least `need` bytes and the state `e` is decoded with. */
static int rar_room(Rar *r, const RarMember *e, uint32_t need)
{
    RarLz *z = &r->z;
    UncAlloc *al = r->c->al;
    int m = rar_method(e);

    if (m != 15) { unc_free(al, z->m15); z->m15 = NULL; }
    if (m != 20) { unc_free(al, z->m20); z->m20 = NULL; }
    if (m != 29) rar_free3(z);
    if (m != 50) { unc_free(al, z->m5); z->m5 = NULL; }
    if (m == 15 && !z->m15) z->m15 = (Rar15 *)unc_alloc(al, (uint32_t)sizeof *z->m15);
    if (m == 20 && !z->m20) z->m20 = (Rar20 *)unc_alloc(al, (uint32_t)sizeof *z->m20);
    if (m == 50 && !z->m5) z->m5 = (Rar5 *)unc_alloc(al, (uint32_t)sizeof *z->m5);
    if (m == 29 && !z->m3) {
        z->m3 = (Rar3 *)unc_alloc(al, (uint32_t)sizeof *z->m3);
        if (z->m3) { z->m3->model = NULL; z->m3->arena = NULL; }
    }
    if (m >= 29 && !z->f)
        z->f = (RarFilter *)unc_alloc(al, RAR_FILTERS * (uint32_t)sizeof *z->f);
    if (!(z->m15 || z->m20 || z->m3 || z->m5) || (m >= 29 && !z->f))
        return UNC_ERR_MEM;
    if (z->cap < need) {
        unc_free(al, z->win);
        z->cap = 0;
        if (!(z->win = (uint8_t *)unc_alloc(al, need))) return UNC_ERR_MEM;
        z->cap = need;
        z->mask = need - 1;
    }
    return UNC_OK;
}

static int rar_chained(const Rar *r, const RarMember *e)
{
    if (!(r->m.flags & RAR_SOLID) || !r->chain) return 0;
    return e->ver < 20 || (e->flags & RAR_CHAIN);
}

/* The window for `e` where it opens a chain: what the members that lean on
 * it come to, as far as this file shows them, or the dictionary. */
static uint32_t rar_window(Rar *r, const RarMember *e, uint32_t next)
{
    uint32_t sum = e->size, need = RAR_WIN_MIN;
    RarMember *f = &r->ahead;

    if (r->m.flags & RAR_SOLID) {
        if (r->seg) sum = e->dict;
        while (sum < e->dict &&
               rar_member(r, next, f, NULL, &next) == UNC_OK) {
            if (f->ver >= 20 && !(f->flags & RAR_CHAIN)) break;
            sum = f->size > e->dict ? e->dict : sum + f->size;
        }
    }
    if (sum > e->dict) sum = e->dict;
    while (need < sum) need <<= 1;
    return need;
}

/* Point the reader at the member's first byte, its codes as they were. */
static int rar_start(Rar *r, const RarMember *e)
{
    RarLz *z = &r->z;
    int i;

    r->left = e->pack;
    r->more = e->flags & RAR_AFTER;
    r->sum = e->sum;
    if (e->pack > r->size - e->at) {
        r->left = r->size - e->at;      /* cut short, and in no other part */
        r->more = 0;
    }
    r->stop = e->at + r->left;
    for (i = 0; i < 32; i++) r->hash[i] = e->hash[i];
    r->crypt = !(e->flags & RAR_CRYPT) ? RARC_NONE
               : rar_method(e) < 29 ? RARC_OLD : RARC_AES;
    if (r->crypt == RARC_OLD) {
        unc_rar_key_member(r->key);
    } else if (r->crypt) {
        RarSlot *s = &r->aes->s[RAR_DATA];
        for (i = 0; i < 16; i++)
            s->iv[i] = e->ver == 50 ? e->seal.iv[i] : s->iv0[i];
    }
    unc_bufin_init(&z->in, &r->pio, &r->c->ps, r->iobuf, UNC_IOBUF);
    unc_bitin_init(&z->bi, &z->in);
    z->out = &r->out;
    z->begin = z->flushed = z->pos;
    z->end = z->pos + e->size;
    z->solid = r->m.flags & RAR_SOLID;
    if (e->ver < 20 && z->m15) unc_rar15_member(z->m15);
    return rar_seek(r, e->at);
}

/* A chain of its own begins. */
static void rar_fresh(Rar *r)
{
    RarLz *z = &r->z;
    uint8_t *p;
    uint32_t i;
    z->pos = z->back = z->run = z->oi = 0;
    for (i = 0; i < 4; i++) z->old[i] = 0;
    z->tables = 0;
    r->chain = 1;
    r->broken = UNC_OK;
    if (z->m15) {
        unc_rar15_reset(z->m15);
    } else if (z->m3) {
        for (i = 0; i < sizeof z->m3->len; i++) z->m3->len[i] = 0;
        z->m3->escape = 2;
        z->m3->progs = z->m3->prog = z->m3->ppm = z->m3->begun = 0;
    } else if (z->m20) {
        p = (uint8_t *)z->m20;
        for (i = 0; i < sizeof *z->m20; i++) p[i] = 0;
    }
}

static int rar_run(Rar *r, const RarMember *e, uint32_t goal)
{
    int m = rar_method(e);
    int err = m == 15 ? unc_rar15_run(&r->z, goal)
              : m == 20 ? unc_rar20_run(&r->z, goal)
              : m == 29 ? unc_rar3_run(&r->z) : unc_rar5_run(&r->z);
    return r->lost != UNC_OK ? r->lost : err;
}

static int rar_stored(Rar *r, uint32_t n)
{
    while (n) {
        const uint8_t *p;
        uint32_t k;
        int err;
        if (unc_bufin_peek(&r->z.in) < 0)
            return r->lost != UNC_OK ? r->lost : r->z.in.err;
        k = unc_bufin_span(&r->z.in, &p);
        if (k > n) k = n;
        err = unc_fork_write(&r->out, p, k);
        if (err != UNC_OK) return err;
        unc_bufin_drop(&r->z.in, k);
        n -= k;
    }
    return UNC_OK;
}

static uint32_t rar_sum0(const Rar *r) { return r->m.old ? 0 : UNC_CRC32_INIT; }

/* A sink that hashes what goes by: `write` in `out` is set whatever the
 * caller wants, and `wanted` keeps that. */
static int rar_hashed(void *ctx, UncFork fork, const void *p, int32_t n)
{
    Rar *r = (Rar *)ctx;
    const UncSink *s = r->c->sink;
    unc_rar_blake_add(&r->hash2->b, (const uint8_t *)p, (uint32_t)n);
    return r->hash2->wanted ? s->write(s->ctx, fork, p, n) : 0;
}

static int rar_out(Rar *r, const RarMember *e, UncFork fork, int write)
{
    UncCtx *c = r->c;
    write = write && !c->opt.test_only;
    if (e->sums == RAR_BLAKE) {
        RarHash *h = r->hash2;
        if (!h) h = r->hash2 = (RarHash *)unc_alloc(c->al, (uint32_t)sizeof *h);
        if (!h) return UNC_ERR_MEM;
        unc_rar_blake_init(&h->b);
        h->c = *c;
        h->s = *c->sink;
        h->s.ctx = r;
        h->s.write = rar_hashed;
        h->c.sink = &h->s;
        h->wanted = (uint8_t)write;
        c = &h->c;
        write = 1;
    }
    unc_fork_out(&r->out, c, fork, write,
                 r->m.old ? rar_sum13 : UNC_CK_CRC32, r->stage, UNC_STAGE);
    r->out.crc32 = rar_sum0(r);
    return UNC_OK;
}

static int rar_checks(Rar *r, const RarMember *e)
{
    uint8_t sum[32];
    uint32_t v = r->out.crc32 ^ 0xFFFFFFFFu;
    int i, tweak = r->crypt == RARC_AES && e->ver == 50 &&
                   (e->seal.how & RAR_TWEAKED);

    if (r->m.old) return r->out.crc32 == r->sum;
    if (e->sums & RAR_CRC) {
        if (tweak) {
            for (i = 0; i < 4; i++) sum[i] = (uint8_t)(v >> (8 * i));
            unc_rar5_sum(r->aes, RAR_DATA, sum, 4);
            v = unc_get_u32le(sum);
        }
        return v == r->sum;
    }
    /* None at all: a folder's or an empty file's. */
    if (!(e->sums & RAR_BLAKE)) return e->size == 0;
    unc_rar_blake_end(&r->hash2->b, sum);
    if (tweak) unc_rar5_sum(r->aes, RAR_DATA, sum, 32);
    for (i = 0; i < 32 && sum[i] == r->hash[i]; i++) ;
    return i == 32;
}

/* A key that has never been right is what is wrong first. */
static int rar_blame(const Rar *r, int err)
{
    return r->crypt && r->keyed < 2 &&
           (err == UNC_ERR_CORRUPT || err == UNC_ERR_CRC ||
            err == UNC_ERR_TRUNCATED) ? UNC_ERR_PASSWORD : err;
}

/* The rest of a member that has been started, and its checksum. */
static int rar_finish(Rar *r, const RarMember *e)
{
    int err;
    if (e->method == 0) {
        err = rar_stored(r, e->size);
    } else {
        int m = rar_method(e);
        err = e->size || (m >= 29 && e->pack) ? rar_run(r, e, r->z.end) : UNC_OK;
        if (err == UNC_OK && m < 29) err = unc_rar_flush(&r->z);
        /* A 2.0 chain's codes may be renewed after a member's last byte.
         * Seven bytes at least say there is more than the end's padding. */
        if (err == UNC_OK && m == 20 && (r->m.flags & RAR_SOLID) &&
            !r->crypt && r->z.in.len - r->z.in.pos >= 7) {
            Rar20 *s = r->z.m20;
            int32_t v = unc_canon_decode(&s->code[s->sound ? s->ch : 0],
                                         &r->z.bi);
            if (v == (s->sound ? 256 : 269)) err = unc_rar20_tables(&r->z);
        }
        r->broken = err = rar_blame(r, err);
    }
    if (err == UNC_OK) err = unc_fork_flush(&r->out);
    if (err != UNC_OK) return err;
    /* The last piece's header is where the sum is. */
    while (r->more) if ((err = rar_turn(r)) != UNC_OK) return err;
    if (rar_checks(r, e)) {
        if (r->crypt) r->keyed = 2;
        return UNC_OK;
    }
    err = rar_blame(r, UNC_ERR_CRC);
    if (e->method) r->broken = err;
    return err;
}

/* The password, tried on the member at hand. Nothing in the format judges
 * one but the checksum, so a member of moderate size that needs no other
 * before it is decoded to the end; a longer one of 2.0's by its first codes,
 * which a wrong key all but never makes. */
static int rar_password(Rar *r, const RarMember *e)
{
    UncCtx *c = r->c;
    int kind = e->ver < 15 ? 13 : e->ver < 20 ? 15 : 20, err, again = 0;
    int m = rar_method(e);

    /* 5.0 nearly always says itself whether a password is right. */
    if (m == 50) {
        err = rar_unlock(r, RAR_DATA, &e->seal, 1, 1, 0);
        if (err != UNC_OK || r->keyed == 2) return err;
    }
    if (m < 29 && !r->key && !(r->key = (RarKey *)unc_alloc(c->al, (uint32_t)sizeof *r->key)))
        return UNC_ERR_MEM;
    for (;;) {
        if (m >= 29) {
            err = rar_unlock(r, RAR_DATA, &e->seal, m == 50, e->salted, again);
            if (err != UNC_OK || r->keyed == 2) return err;
        } else {
            if ((err = unc_password(c, again)) != UNC_OK) return err;
            unc_rar_key(r->key, kind, r->pass,
                        unc_rar_pass(c->pw, c->pwlen, e->host == 4 ? RAR_PASS_MAC
                                                                   : RAR_PASS_DOS,
                                     rar_dos, r->pass));
        }
        again = 1;
        r->keyed = 1;
        if ((e->flags & (RAR_BEFORE | RAR_AFTER)) || rar_chained(r, e) ||
            e->pack > r->size - e->at)
            return UNC_OK;
        if (e->pack > 0x8000u && (e->method == 0 || e->ver < 20))
            return UNC_OK;
        if (e->sums == RAR_BLAKE) return UNC_OK;
        if ((err = rar_out(r, e, UNC_FORK_DATA, 0)) != UNC_OK) return err;
        if (e->method) rar_fresh(r);
        if ((err = rar_start(r, e)) != UNC_OK) return err;
        unc_trial(&c->ps, e->pack);
        err = e->pack <= 0x8000u ? rar_finish(r, e)
              : m == 20 ? unc_rar20_tables(&r->z)
              : m == 29 ? unc_rar3_tables(&r->z) : UNC_OK;
        unc_trial_end(&c->ps);
        r->chain = 0;
        if (err == UNC_OK) return UNC_OK;
        if (unc_fatal(err) || err == UNC_ERR_MEM) return err;
    }
}

/* Everything before a member's first byte comes out. */
static int rar_ready(Rar *r, const RarMember *e, uint32_t next)
{
    int err, chained = rar_chained(r, e);

    if (e->method > 5 || (e->method && !rar_method(e)) || e->huge || e->link ||
        (!e->method && (e->flags & RAR_CRYPT) && !rar_method(e)) ||
        (e->flags & RAR_BEFORE))
        return e->flags & RAR_BEFORE ? UNC_ERR_SEGMENTED : UNC_ERR_UNSUPPORTED;
    if (e->method) {
        if (chained && r->broken != UNC_OK) return r->broken;
        if (!chained) {
            err = rar_room(r, e, rar_window(r, e, next));
            if (err != UNC_OK) {
                r->chain = 1;           /* what leans on it fails with it */
                return r->broken = err;
            }
        } else {
            const RarLz *z = &r->z;
            int m = rar_method(e);
            if (!(m == 15 ? z->m15 != NULL : m == 20 ? z->m20 != NULL
                  : m == 29 ? z->m3 != NULL : z->m5 != NULL))
                return UNC_ERR_CORRUPT;
        }
    }
    if (e->flags & RAR_CRYPT) {
        err = !r->keyed ? rar_password(r, e)
              : rar_method(e) >= 29
              ? rar_unlock(r, RAR_DATA, &e->seal, e->ver == 50, e->salted, 0)
              : UNC_OK;
        if (err != UNC_OK) {
            r->chain = 1;
            return r->broken = err;
        }
    }
    if (e->method && !chained) rar_fresh(r);
    return rar_start(r, e);
}

/* A member nobody wants, or that failed: past it, part by part. */
static int rar_past(Rar *r)
{
    int err;
    while (r->more && r->lost == UNC_OK)
        if ((err = rar_turn(r)) != UNC_OK) return err;
    return r->lost;
}

/* ------------------------------------------------------------------ */
/* Names                                                               */
/* ------------------------------------------------------------------ */

/* 0x80 up as a DOS code page has it, in MacRoman: page 850's character,
 * where 437's differs, because a letter is likelier in a name than a piece
 * of a box. '_' for what MacRoman has not.
 * Source: generated from Python's cp850, cp437 and mac_roman codecs
 * (tests/harness/run_rar.py builds it again and compares). */
static const uint8_t rar_dos[128] = {
    0x82, 0x9F, 0x8E, 0x89, 0x8A, 0x88, 0x8C, 0x8D, 0x90, 0x91, 0x8F, 0x95,
    0x94, 0x93, 0x80, 0x81, 0x83, 0xBE, 0xAE, 0x99, 0x9A, 0x98, 0x9E, 0x9D,
    0xD8, 0x85, 0x86, 0xBF, 0xA3, 0xAF, 0x5F, 0xC4, 0x87, 0x92, 0x97, 0x9C,
    0x96, 0x84, 0xBB, 0xBC, 0xC0, 0xA8, 0xC2, 0x5F, 0x5F, 0xC1, 0xC7, 0xC8,
    0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0xE7, 0xE5, 0xCB, 0xA9, 0x5F, 0x5F, 0x5F,
    0x5F, 0xA2, 0xB4, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x8B, 0xCC,
    0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0xE6, 0xE8,
    0xE9, 0xF5, 0xEA, 0xEB, 0xEC, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0xED, 0x5F,
    0xEE, 0xA7, 0xEF, 0xF1, 0x9B, 0xCD, 0xB5, 0x5F, 0x5F, 0xF2, 0xF3, 0xF4,
    0xB0, 0x5F, 0xF8, 0xAB, 0x5F, 0xB1, 0xB3, 0xB2, 0xA6, 0xA4, 0xD6, 0xFC,
    0xA1, 0xAC, 0xE1, 0xC3, 0x5F, 0x5F, 0x5F, 0xCA
};

/* The path of the member in hand, its last component only with `leaf`. A
 * '\' cuts it, and, in a name no Macintosh gave, a '/'. */
static void rar_path(const Rar *r, const RarMember *e, UncEntryInfo *info,
                     int leaf)
{
    uint8_t part[256];
    uint32_t i, n = 0;

    for (i = 0; i <= e->nlen; i++) {
        uint8_t b = i < e->nlen ? r->keep[i] : 0;
        if (i == e->nlen || (b == '\\' && e->ver != 50) ||
            (b == '/' && e->host != 4)) {
            if (i == e->nlen && !leaf) return;
            if (n) unc_entry_path_append(info, part, n);
            n = 0;
            continue;
        }
        if (b >= 0x80 && e->host < 3 && !e->utf8) b = rar_dos[b - 0x80];
        if (n < sizeof part) part[n++] = b;
    }
}

/* Is `h`, just read, the resource fork of the member in hand, whose name is
 * `nlen` bytes: the same path but for a folder `Resource.FRK` on the way? */
static int rar_is_fork(const Rar *r, const RarMember *h, uint32_t nlen)
{
    static const char frk[14] = "Resource.FRK\\";
    const uint8_t *p = h->name, *name = r->keep;
    uint32_t i, k, at;
    if (h->host != 4 || h->nlen != nlen + 13u) return 0;
    for (i = 0; i < nlen && p[i] == name[i]; i++) ;
    /* The folder opens at the last '\' the two share, or at the start. */
    for (at = i; ; at--) {
        if (at == 0 || p[at - 1] == '\\') {
            for (k = 0; k < 13 && p[at + k] == (uint8_t)frk[k]; k++) ;
            if (k == 13) {
                for (k = at; k < nlen && p[k + 13] == name[k]; k++) ;
                if (k == nlen) return 1;
            }
        }
        if (at == 0) return 0;
    }
}

/* ------------------------------------------------------------------ */
/* The walk                                                            */
/* ------------------------------------------------------------------ */

/* Is the member a MacBinary stream? Its first 128 bytes say, which are left
 * in the window, or in the reader's buffer, as if not looked at. */
static int rar_peek(Rar *r, const RarMember *e, RarFile *f)
{
    uint32_t i, from = r->z.pos;
    int err;
    if (e->method == 0) {
        for (i = 0; i < 128; i++) {
            int b = unc_bufin_next(&r->z.in);
            if (b < 0) return r->z.in.err;
            f->mb[i] = (uint8_t)b;
        }
        r->z.in.pos -= 128;
    } else {
        if ((err = rar_run(r, e, from + 128)) != UNC_OK) return err;
        for (i = 0; i < 128; i++) f->mb[i] = r->z.win[(from + i) & r->z.mask];
    }
    return UNC_OK;
}

/* 0 to 5 is 1.x's and 2.x's, and what is stored; 6 on, the images of
 * RARMETH, in pairs: 6 and 7 RAR 3's, 8 and 9 encrypted; 10 to 13 RAR 5's.
 * The odd one calls the method's image. */
static uint8_t rar_images(const RarMember *a)
{
    int m = rar_method(a), crypt = (a->flags & RAR_CRYPT) != 0;
    if (m < 29) return a->method;
    /* What reads a link's file back is in the method's image too. */
    return (uint8_t)((m == 50 ? 10 : 6) +
                     (a->method || a->sums == RAR_BLAKE || a->link) +
                     2 * crypt);
}

/* And a comment's: packed though every file is stored, it needs an image
 * none of them names. */
static void rar_also(Rar *r, const RarMember *e)
{
    if (e->method && rar_method(e) >= 29) r->also = rar_images(e);
}

static void rar_info(Rar *r, const RarFile *f, UncEntryInfo *e)
{
    const RarMember *a = &f->a;
    const RarMember *m = (f->two && f->b.meta) ? &f->b : a;
    int i;

    unc_entry_clear(e);
    rar_path(r, a, e, 1);
    e->is_dir = a->dir;
    e->name_utf8 = a->utf8;
    e->mod_date = a->date;
    e->create_date = m->made;
    if (a->utc && e->mod_date) e->meta |= UNC_META_MD_UTC;
    if (a->utc && e->create_date) e->meta |= UNC_META_CR_UTC;
    /* A Unix file its owner cannot write, as tar's. */
    if (a->host < 3)
        e->locked = (a->attr & 1u) ? UNC_LOCK_YES : UNC_LOCK_NO;
    else if (a->host == 3 && a->mode && !a->dir)
        e->locked = (a->mode & 0200u) ? UNC_LOCK_NO : UNC_LOCK_YES;
    /* What the release reads to keep the images an archive needs
     * (src/unc_images.h, RARMETH). */
    e->method_data = rar_images(a);
    if (r->also) e->method_data = e->method_data < 6 ? r->also
                                  : (uint8_t)(e->method_data | 1u);
    if (a->dir) {
        if (m->meta < 2) return;
        for (i = 0; i < 4; i++) {       /* the window: top, left; bottom... */
            e->finder_info[i] = m->type[i];
            e->finder_info[4 + i] = m->creator[i];
        }
        for (i = 0; i < 8; i++) e->finder_info[8 + i] = m->finfo[i];
        e->finder_flags = unc_get_u16be(m->finfo);
        e->meta |= UNC_META_FINFO;
        return;
    }
    e->data_size = a->size;
    e->comp_data_size = a->flags & (RAR_BEFORE | RAR_AFTER)
                        ? UNC_SIZE_UNKNOWN : a->pack;
    e->rsrc_size = f->two ? f->b.size : 0;
    e->comp_rsrc_size = f->two ? f->b.pack : 0;
    if (!m->meta) return;
    e->type = unc_get_u32be(m->type);
    e->creator = unc_get_u32be(m->creator);
    for (i = 0; i < 4; i++) {
        e->finder_info[i] = m->type[i];
        e->finder_info[4 + i] = m->creator[i];
    }
    if (m->meta > 1) {
        /* The flags' high byte first here, where all else is turned round. */
        e->finder_flags = unc_get_u16be(m->finfo);
        for (i = 0; i < 6; i++) e->finder_info[8 + i] = m->finfo[i];
        e->meta |= UNC_META_FINFO;
    }
}

/* The comment read for the member in hand, if its own stream has none. */
static void rar_noted(const Rar *r, UncEntryInfo *e)
{
    if (e->comment_len) return;
    e->meta |= r->nmeta;                /* cut to nothing: it was not read */
    if (!r->noted) return;
    e->comment = r->note;
    e->comment_len = r->noted;
}

/* What a MacBinary member's own header says over what the archive did. */
static int rar_macbinary(Rar *r, RarFile *f, UncEntryInfo *e)
{
    uint32_t ds, rs, dlen = unc_get_u32be(f->mb + 83);
    uint32_t rlen = unc_get_u32be(f->mb + 87), len = f->a.size, date;
    UncIO io;

    unc_len_io(&io, &len);
    if (!unc_macbinary_probe(f->mb, 128, &io) ||
        !unc_macbinary_layout(f->mb, f->a.size, &ds, &rs))
        return 0;
    unc_fork_split(&r->out, ds, ds + dlen, rs, rs + rlen);
    date = e->mod_date;
    unc_entry_clear(e);
    rar_path(r, &f->a, e, 0);
    unc_entry_path_append(e, f->mb + 2, f->mb[1]);
    e->data_size = dlen;
    e->rsrc_size = rlen;
    e->comp_data_size = f->a.pack;
    e->comp_rsrc_size = 0;
    (void)unc_macbinary_meta(e, f->mb);
    if (!e->mod_date) e->mod_date = date;
    rar_noted(r, e);
    return 1;
}

/* Copy what the host reads back, `write` or only sum it. */
static int rar_copy(Rar *r, const RarMember *e, UncIO *io, int write)
{
    UncProgressState *ps = &r->c->ps;
    uint32_t left = e->size, n;
    int err = rar_out(r, e, UNC_FORK_DATA, write);
    if (err == UNC_OK && io->seek(io->ctx, 0) < 0) err = UNC_ERR_IO;
    while (err == UNC_OK && left) {
        n = left < UNC_IOBUF ? left : UNC_IOBUF;
        err = unc_read_full(io, r->iobuf, (int32_t)n);
        if (err == UNC_OK) err = unc_fork_write(&r->out, r->iobuf, n);
        left -= n;
        ps->since_tick = UNC_PROGRESS_STEP;     /* a click, and no progress */
        if (err == UNC_OK) err = unc_progress_add(ps, 0);
    }
    return err == UNC_OK ? unc_fork_flush(&r->out) : err;
}

/* A hard link, or a file kept once for two: a copy of the one it names, which
 * is always before it. The host's own, where it is still what the archive's
 * checksum says; or unpacked again, but not out of a solid chain, which would
 * have to begin again. */
static int rar_twin(Rar *r)
{
    const UncSink *s = r->c->sink;
    RarTwin *w = r->twin;
    RarMember *e = &w->was;
    RarMain m = r->m;
    uint32_t at, next, i, size = r->size, before = r->before;
    int part = r->part, p, err = UNC_ERR_FORMAT, found = 0;
    UncIO io;

    if (r->c->opt.test_only) return UNC_OK;     /* tested as itself */
    for (p = 1; p <= part && !found; p++) {
        if (r->seg) {
            r->part = p;
            r->size = r->seg->part_size(r->seg->ctx, p);
            if (r->size == UNC_SIZE_UNKNOWN || (err = rar_open(r)) != UNC_OK) break;
        }
        for (at = r->m.next; !found; at = next) {
            if ((err = rar_member(r, at, e, NULL, &next)) != UNC_OK) break;
            if (e->nlen != w->len || e->link || (e->flags & RAR_AFTER)) continue;
            for (i = 0; i < w->len && e->name[i] == w->name[i]; i++) ;
            found = i == w->len;
        }
        if (err != UNC_OK && err != UNC_ERR_FORMAT) break;
    }
    if (found) {
        err = UNC_OK;
        r->crypt = RARC_NONE;
        if (e->flags & RAR_CRYPT) {     /* its checksum may go through the key */
            err = rar_unlock(r, RAR_DATA, &e->seal, 1, 1, 0);
            r->crypt = RARC_AES;
        }
        r->sum = e->sum;
        for (i = 0; i < 32; i++) r->hash[i] = e->hash[i];
        found = 0;
        if (err == UNC_OK && s->reopen && s->reopen(s->ctx, &w->of, &io) == 0) {
            if (io.size(io.ctx) == (unc_off_t)e->size) {
                err = rar_copy(r, e, &io, 0);
                if (err == UNC_OK && rar_checks(r, e)) {
                    err = rar_copy(r, e, &io, 1);
                    found = 1;
                }
            }
            (void)s->reopen(s->ctx, NULL, NULL);
            if (!found && !unc_fatal(err)) err = UNC_OK;
        }
        if (err == UNC_OK && !found) {
            if ((r->m.flags & RAR_SOLID) || (e->flags & RAR_BEFORE)) {
                err = UNC_ERR_UNSUPPORTED;
            } else {
                err = rar_ready(r, e, next);
                if (err == UNC_OK) err = rar_out(r, e, UNC_FORK_DATA, 1);
                if (err == UNC_OK) err = rar_finish(r, e);
            }
        }
    } else if (err == UNC_ERR_FORMAT) {
        err = UNC_ERR_UNSUPPORTED;
    }
    r->part = part;
    r->size = size;
    r->before = before;
    r->m = m;
    r->more = 0;
    return err;
}

static int rar_file(Rar *r, RarFile *f)
{
    UncCtx *c = r->c;
    UncEntryInfo e;
    const RarMember *a = &f->a, *last = f->two ? &f->b : a, *begun = NULL;
    int est = UNC_OK, ret, want, bin = 0, look;

    rar_info(r, f, &e);
    rar_noted(r, &e);
    if (e.name_len == 0) return UNC_ERR_CORRUPT;
    if (a->host == 4 && a->nlen > 4 && a->size >= 128 && !f->two && !a->dir) {
        const uint8_t *p = r->keep + a->nlen - 4;
        bin = p[0] == '.' && (p[1] | 32) == 'b' && (p[2] | 32) == 'i' &&
              (p[3] | 32) == 'n';
    }
    /* A listing decodes only to tell a MacBinary member, which in a solid
     * archive takes every member before it, and asks for no password. */
    look = c->opt.list_only
           ? (bin || ((r->m.flags & RAR_SOLID) && a->host == 4)) &&
             !(a->flags & (RAR_CRYPT | RAR_AFTER))
           : 1;
    if (a->dir || a->link) look = 0;
    if (a->link) {
        e.linked = a->link == 4;
        for (est = 0; est < r->twin->len; est++) r->keep[est] = r->twin->name[est];
        est = UNC_OK;
        unc_entry_clear(&r->twin->of);
        r->twin->was = *a;
        r->twin->was.nlen = r->twin->len;
        rar_path(r, &r->twin->was, &r->twin->of, 1);
        r->twin->of.name_utf8 = a->utf8;
        r->twin->of.data_size = a->size;
    }
    if (look) {
        est = rar_ready(r, a, f->next);
        begun = a;
        if (est == UNC_OK) est = rar_out(r, a, UNC_FORK_DATA, 1);
        if (est == UNC_OK && bin && (est = rar_peek(r, a, f)) == UNC_OK)
            (void)rar_macbinary(r, f, &e);
    }

    ret = c->sink->begin_entry(c->sink->ctx, &e);
    if (ret < 0) return UNC_ERR_SINK;
    want = ret == 0 && !c->opt.list_only;
    if (!want) {
        if (a->sums == RAR_BLAKE && r->hash2) r->hash2->wanted = 0;
        else r->out.write = 0;
    }
    if (look && est == UNC_OK && (want || (r->m.flags & RAR_SOLID))) {
        est = rar_finish(r, a);
        if (f->two && est == UNC_OK) {
            begun = &f->b;
            est = rar_ready(r, &f->b, f->next);
            if (est == UNC_OK) est = rar_out(r, &f->b, UNC_FORK_RSRC, want);
            if (est == UNC_OK) est = rar_finish(r, &f->b);
        }
    }
    if (a->link && want) est = rar_twin(r);
    /* What was not read of a member that goes on is still passed over. */
    if (begun != last) r->more = last->flags & RAR_AFTER;
    if (!unc_fatal(est)) (void)rar_past(r);
    if (est == UNC_OK) est = r->lost;
    if (ret == 0 &&
        c->sink->end_entry(c->sink->ctx, c->opt.list_only ? UNC_OK : est) < 0)
        return UNC_ERR_SINK;
    return unc_fatal(est) ? est : r->lost;
}

/* ------------------------------------------------------------------ */
/* Comments                                                            */
/* ------------------------------------------------------------------ */

/* A comment that cannot be read costs its file nothing, and is told of. */
#define RAR_DROPPED 1

/* The block a comment is in up to 2.x, at `at` inside a header that ends at
 * `end`: how long, the version and method, 16 bits of its CRC-32, and it,
 * packed like a member. */
static int rar_block75(Rar *r, uint32_t at, uint32_t end, RarMember *e)
{
    uint8_t *h = r->h;
    uint32_t n;
    if (at + 13 > end || rar_get(r, at, h, 13) != UNC_OK) return RAR_DROPPED;
    n = unc_get_u16le(h + 5);
    if (h[2] != 0x75 || n < 13 || n > end - at) return RAR_DROPPED;
    e->at = at + 13;
    e->pack = n - 13;
    e->size = unc_get_u16le(h + 7);
    e->ver = h[9];
    e->method = (uint8_t)(h[10] - 0x30);
    e->sum = unc_get_u16le(h + 11);
    return e->ver <= 20 ? UNC_OK : RAR_DROPPED;
}

/* The comment `e` unpacked into the window, from nothing before it. Of its
 * checksum `bits` are there. One is encrypted only with the headers, so the
 * password is known; its key may still be another than its member's. */
static int rar_text(Rar *r, const RarMember *e, uint32_t bits)
{
    RarLz *z = &r->z;
    uint32_t need = RAR_WIN_MIN;
    int err;

    if (e->size == 0 || e->size > 0xFFFFu || e->method > 5 || !rar_method(e) ||
        (e->method == 0 && e->pack != e->size))
        return RAR_DROPPED;
    while (need < e->size) need <<= 1;
    if (rar_room(r, e, need) != UNC_OK) return RAR_DROPPED;
    if (rar_out(r, e, UNC_FORK_DATA, 0) != UNC_OK) return RAR_DROPPED;
    rar_fresh(r);
    err = !(e->flags & RAR_CRYPT) || rar_method(e) < 29 ? UNC_OK
          : !r->m.sealed ? RAR_DROPPED
          : rar_unlock(r, RAR_DATA, &e->seal, e->ver == 50, e->salted, 0);
    if (err == UNC_OK) err = rar_start(r, e);
    if (err == UNC_OK)
        err = e->method ? rar_run(r, e, z->end)
                        : unc_read_full(&r->pio, z->win, (int32_t)e->size);
    r->chain = 0;
    r->lost = UNC_OK;
    if (err != UNC_OK) return unc_fatal(err) ? err : RAR_DROPPED;
    r->out.crc32 = unc_crc32(UNC_CRC32_INIT, z->win, (int32_t)e->size);
    if (e->ver == 50) return e->sums != RAR_CRC || rar_checks(r, e)
                             ? UNC_OK : RAR_DROPPED;
    return ((r->out.crc32 ^ 0xFFFFFFFFu ^ e->sum) & bits) ? RAR_DROPPED : UNC_OK;
}

/* What a decoder holds. */
static void rar_empty(RarLz *z)
{
    unc_free(z->al, z->m15);
    unc_free(z->al, z->m20);
    unc_free(z->al, z->m5);
    rar_free3(z);
    unc_free(z->al, z->f);
    unc_free(z->al, z->win);
    z->m15 = NULL;
    z->m20 = NULL;
    z->m5 = NULL;
    z->f = NULL;
    z->win = NULL;
    z->cap = 0;
}

/* What the comments behind the member in hand need of memory, one at a time:
 * the largest one's window and RAR 3's tables. Called in the middle of a
 * member, whose place is taken again. Only a solid chain is held meanwhile. */
static uint32_t rar_spare(void *host)
{
    Rar *r = (Rar *)host;
    RarMember *e = &r->ahead;
    uint32_t at = r->at, next, need = RAR_WIN_MIN, any = 0;

    if (r->asked || !(r->m.flags & RAR_SOLID))
        return r->spared;
    r->asked = 1;
    while (rar_find(r, at, e, NULL, &next, 1) == UNC_OK) {
        if (e->meta && !e->huge && e->size && e->size <= 0xFFFFu) {
            any = 1;
            while (need < e->size) need <<= 1;
        }
        at = next;
    }
    if (any)
        r->spared = need + (uint32_t)(sizeof(RarLz) + sizeof(Rar3)) +
                    RAR_FILTERS * (uint32_t)sizeof(RarFilter) + 256u;
    (void)rar_seek(r, r->stop - r->left);
    return r->spared;
}

/* The comment of the member in hand, for its Get Info: bare text behind the
 * name (1.4), a block there (up to 2.x), or a member of its own behind it (3
 * and 4). A solid chain's decoder is put aside for it, and memory for a
 * second one that is not there costs the comment: `nmeta` then says it was
 * cut, and there is none of it. */
static int rar_note(Rar *r, const RarFile *f)
{
    const RarMember *a = &f->a;
    RarMember *e = &r->ahead;
    RarLz *z = &r->z, *was = NULL;
    uint32_t n, i, next, bits = 0xFFFFu;
    const uint8_t *p = r->z.win;
    int err = UNC_OK, chain = r->chain, broken = r->broken, cut = 0;

    r->noted = r->nmeta = 0;
    if (r->m.five || (a->flags & RAR_BEFORE)) return UNC_OK;
    if (a->note) r->nmeta = UNC_META_CMT_CUT;
    if (a->note && r->m.old) {
        if (a->note < 2 || rar_get(r, a->at - a->note, r->h, 2) != UNC_OK)
            return UNC_OK;
        n = unc_get_u16le(r->h);
        if (n > a->note - 2u) return UNC_OK;
        if (n > sizeof r->note) n = sizeof r->note;
        if (rar_get(r, a->at - a->note + 2, r->h, (int32_t)n) != UNC_OK)
            return UNC_OK;
        p = r->h;
        rar_blank(e);
        r->nmeta = 0;
        goto copy;
    }
    if (a->note) {
        rar_blank(e);
        if (rar_block75(r, a->at - a->note, a->at, e) != UNC_OK) return UNC_OK;
    } else {
        /* Of a file cut across parts, behind the first piece. A stored one
         * says version 20 in a RAR 3 archive too. */
        if (r->m.old || (a->ver < 29 && a->method)) return UNC_OK;
        err = rar_find(r, f->next, e, NULL, &next, 1);
        if (err != UNC_OK || !e->meta || e->huge)
            return err != UNC_OK && unc_fatal(err) ? err : UNC_OK;
        rar_also(r, e);
        r->nmeta = UNC_META_CMT_CUT;
        bits = 0xFFFFFFFFu;
    }
    if (e->size == 0) { r->nmeta = 0; return UNC_OK; }
    if (chain && (r->m.flags & RAR_SOLID)) {
        was = (RarLz *)unc_alloc(z->al, (uint32_t)sizeof *was);
        if (!was) return UNC_OK;
        *was = *z;
        z->m15 = NULL;
        z->m20 = NULL;
        z->m3 = NULL;
        z->m5 = NULL;
        z->f = NULL;
        z->win = NULL;
        z->cap = 0;
    }
    err = rar_text(r, e, bits);
    p = z->win;
    n = err == UNC_OK ? e->size : 0;
    if (n) r->nmeta = 0;
    if (n && e->meta && (e->attr & 1u)) {
        r->noted = (uint16_t)unc_rar_utf16(p, n, r->note, sizeof r->note, &cut);
        r->nmeta = (uint8_t)(UNC_META_CMT_UTF8 | (cut ? UNC_META_CMT_CUT : 0));
        n = 0;
    }
copy:
    for (i = 0; i < n && r->noted < sizeof r->note; i++) {
        uint8_t b = p[i];
        if (b == 0) break;
        if (b >= 0x80 && (r->m.old || a->host < 3)) b = rar_dos[b - 0x80];
        r->note[r->noted++] = b;
    }
    /* Lines end as a Macintosh's do. */
    for (i = n = 0; i < r->noted; i++) {
        uint8_t b = r->note[i];
        if (b == '\n') {
            if (i && r->note[i - 1] == '\r') continue;
            b = '\r';
        }
        r->note[n++] = b;
    }
    r->noted = (uint16_t)n;
    if (a->note && r->m.old) return UNC_OK;
    if (was) {
        rar_empty(z);
        *z = *was;
        unc_free(z->al, was);
        r->chain = (uint8_t)chain;
        r->broken = broken;
    }
    return err == RAR_DROPPED ? UNC_OK : err;
}

/* The archive's comment. RAR 1.4's is packed like a member, under its own
 * cipher with a key that is always the same, and has no checksum; what came
 * before 1.4 wrote bare text. Since RAR 3 it is a member of its own before the
 * first one. */
static int rar_comment(Rar *r)
{
    UncSink *s = r->c->sink;
    RarLz *z = &r->z;
    uint8_t *h = r->h, *text;
    RarMember e;
    uint32_t at = r->m.base + (r->m.old ? 7u : 20u), n, bits = 0xFFFFu, next;
    int err, cut;

    rar_blank(&e);
    if (!r->m.old && !(r->m.flags & 0x02u)) {
        err = rar_find(r, r->m.next, &e, NULL, &next, 1);
        if (err != UNC_OK || !e.meta || e.huge)
            return err == UNC_ERR_PASSWORD || unc_fatal(err) ? err : UNC_OK;
        rar_also(r, &e);            /* for a host that only lists, too */
        bits = 0xFFFFFFFFu;
    } else if (!(r->m.flags & 0x02u) || !s->comment) {
        return UNC_OK;
    } else if (r->m.old) {
        if (at + 4 > r->m.next || rar_get(r, at, h, 4) != UNC_OK) return UNC_OK;
        n = unc_get_u16le(h);
        if (n > r->m.next - at - 2u) return UNC_OK;
        e.ver = 13;
        bits = 0;
        e.at = at + 2;
        e.size = e.pack = n;
        if (r->m.flags & 0x10u) {
            if (n < 2) return UNC_OK;
            e.at = at + 4;
            e.pack = n - 2;
            e.size = unc_get_u16le(h + 2);
            e.method = 3;
            e.flags = RAR_CRYPT;
            if (!r->key) r->key = (RarKey *)unc_alloc(r->c->al, (uint32_t)sizeof *r->key);
            if (!r->key) return UNC_OK;
            unc_rar_key(r->key, 13, h, 0);
            r->key->k0[1] = 7;
            r->key->k0[2] = 77;
        }
    } else if (rar_block75(r, at, r->m.next, &e) != UNC_OK) {
        return UNC_OK;
    }
    if (!s->comment || e.size == 0) return UNC_OK;
    err = rar_text(r, &e, bits);
    if (err == RAR_DROPPED)             /* there is one, and it is lost */
        return s->comment(s->ctx, h, 0) < 0 ? UNC_ERR_SINK : UNC_OK;
    if (err != UNC_OK) return err;
    /* RAR 7's encrypted one counts the zeros that fill its last block. */
    if (r->m.five) while (e.size && z->win[e.size - 1] == 0) e.size--;
    if (e.size == 0) return UNC_OK;
    /* UTF-8, or 16 bits a character since RAR 3: told with the mark a host
     * knows it by, where there is more than ASCII. */
    for (n = 0; n < e.size && z->win[n] < 0x80; n++) ;
    if (r->m.five ? n < e.size : e.meta && (e.attr & 1u)) {
        next = 3 + e.size + (r->m.five ? 0 : e.size / 2);
        text = (uint8_t *)unc_alloc(r->c->al, next);
        if (!text) return UNC_OK;
        text[0] = 0xEF;
        text[1] = 0xBB;
        text[2] = 0xBF;
        if (r->m.five) for (n = 0; n < e.size; n++) text[3 + n] = z->win[n];
        else n = unc_rar_utf16(z->win, e.size, text + 3, next - 3, &cut);
        if (n <= 0xFFFFu - 3u && s->comment(s->ctx, text, (uint16_t)(n + 3)) < 0)
            err = UNC_ERR_SINK;
        unc_free(r->c->al, text);
        return err;
    }
    return s->comment(s->ctx, z->win, (uint16_t)e.size) < 0 ? UNC_ERR_SINK
                                                            : UNC_OK;
}

static int rar_walk(Rar *r)
{
    UncCtx *c = r->c;
    RarFile *f = &r->file;
    uint32_t i, next;
    int err;

    r->size = r->seg ? r->seg->part_size(r->seg->ctx, 1) : unc_io_size32(c->io);
    if (r->size == UNC_SIZE_UNKNOWN) return UNC_ERR_IO;
    err = rar_open(r);
    if (err != UNC_OK) return err;
    /* A RAR 5 whose headers were encrypted was only taken for a set. */
    if (r->seg && !(r->m.flags & RAR_VOLUME)) c->ps.total = r->size;
    r->at = r->m.next;
    if ((err = rar_comment(r)) != UNC_OK) return err;
    for (;;) {
        err = rar_member(r, r->at, &f->a, NULL, &f->next);
        if (err == UNC_ERR_FORMAT) return UNC_OK;
        if (err != UNC_OK) return err;
        i = 0;
        if (f->a.wide) {
            /* The plain name, a zero, and what makes it Unicode. */
            uint32_t n;
            for (n = 0; f->a.name[n]; n++) ;
            i = unc_rar_wide(f->a.name, n, f->a.nlen, r->keep, sizeof r->keep);
            f->a.nlen = (uint16_t)(i ? i : n);
            f->a.utf8 = i != 0;
        }
        /* RAR 3 for Unix wrote UTF-8 and did not say so. */
        if (!f->a.utf8 && f->a.host == 3 && rar_method(&f->a) >= 29)
            f->a.utf8 = unc_rar_utf8_is(f->a.name, f->a.nlen);
        if (f->a.nlen > sizeof r->keep) return UNC_ERR_UNSUPPORTED;
        if (!i) for (; i < f->a.nlen; i++) r->keep[i] = f->a.name[i];
        /* A Unix link is a name in place of a file: passed over, as tar's
         * are. */
        if ((f->a.host == 3 && (f->a.mode & 0xF000u) == 0xA000u) ||
            (f->a.link && f->a.link < 4)) {
            r->at = f->next;
            r->more = f->a.flags & RAR_AFTER;
            if ((err = rar_past(r)) != UNC_OK) return err;
            continue;
        }
        if (f->a.link) {
            if (!r->twin)
                r->twin = (RarTwin *)unc_alloc(c->al, (uint32_t)sizeof *r->twin);
            if (!r->twin) return UNC_ERR_MEM;
            if (f->a.tolen > sizeof r->twin->name) return UNC_ERR_UNSUPPORTED;
            r->twin->len = f->a.tolen;
            for (i = 0; i < f->a.tolen; i++) r->twin->name[i] = f->a.to[i];
        }
        f->two = 0;
        if (f->a.host == 4 && !(f->a.flags & RAR_AFTER)) {
            err = rar_member(r, f->next, &f->b, &f->a, &next);
            if (err == UNC_OK && !f->a.dir && !(f->b.flags & RAR_BEFORE) &&
                rar_is_fork(r, &f->b, f->a.nlen)) {
                f->two = 1;
                f->next = next;
                if (!(f->b.flags & RAR_AFTER))
                    (void)rar_member(r, next, &r->ahead, &f->b, &next);
            }
        }
        if ((err = rar_note(r, f)) != UNC_OK) return err;
        r->at = f->next;
        err = rar_file(r, f);
        if (err != UNC_OK) return err;
        /* A listed or refused member's bytes count too, a buffer at a time
         * as if read: the host is promised no longer step. */
        while (c->ps.done < r->before + r->at) {
            uint32_t k = r->before + r->at - c->ps.done;
            err = unc_progress_add(&c->ps, k < UNC_IOBUF ? k : UNC_IOBUF);
            if (err != UNC_OK) return err;
        }
    }
}

int unc_rar_extract(UncCtx *c)
{
    Rar *r = (Rar *)unc_alloc(c->al, (uint32_t)sizeof *r);
    uint8_t *p = (uint8_t *)r;
    uint32_t i;
    int err;

    if (!r) return UNC_ERR_MEM;
    for (i = 0; i < sizeof *r; i++) p[i] = 0;
    r->c = c;
    r->seg = c->segmap;
    r->part = 1;
    r->pio.ctx = r;
    r->pio.read = rar_pull;
    r->z.al = c->al;
    r->z.spare = rar_spare;
    r->z.host = r;
    r->iobuf = (uint8_t *)unc_alloc(c->al, UNC_IOBUF);
    err = r->iobuf ? rar_walk(r) : UNC_ERR_MEM;
    rar_empty(&r->z);
    unc_free(c->al, r->key);
    unc_free(c->al, r->aes);
    unc_free(c->al, r->hash2);
    unc_free(c->al, r->twin);
    unc_free(c->al, r->iobuf);
    unc_free(c->al, r);
    return err;
}
