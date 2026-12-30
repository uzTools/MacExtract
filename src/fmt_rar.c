/*
 * fmt_rar.c — RAR 1.3 to 2.x (Eugene Roshal, 1993 to 2002): the walk.
 *
 * Two containers over two methods (fmt_rar_lz.c) and three ciphers
 * (fmt_rar_crypt.c); docs/formats/rar.md describes them all. What the walk
 * has to know beyond a header a member:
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
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"
#include "unc_date.h"

#define RAR_HDR_MAX 512u        /* a header's part that is read: 32 bytes and
                                 * a name */
#define RAR_WIN_MIN 4096u

/* A member's header, from either container. */
typedef struct RarMember {
    uint32_t at;                /* its first packed byte, in its part */
    uint32_t pack, size, sum, date;
    uint32_t dict;
    uint16_t nlen;
    uint8_t  flags, ver, method, host, attr, dir;
    uint8_t  type[4], creator[4], finfo[6];
    uint8_t  meta;              /* 1: type and creator; 2: flags, place too */
} RarMember;

typedef struct Rar {
    UncCtx  *c;
    const UncSegMap *seg;
    int      part;
    uint32_t before;            /* bytes in the parts before it */
    uint32_t size;              /* of the file, or of this part */
    uint32_t at;                /* the next header */
    RarMain  m;
    UncIO    pio;               /* the packed bytes, whole and in clear */
    uint32_t left;              /* ...of this piece, not read yet */
    uint8_t  more;              /* ...and the next part has another */
    uint8_t  keyed;             /* 1: a password; 2: and it was right */
    uint8_t  chain;             /* a solid chain has begun */
    int      broken;            /* and why it cannot go on */
    int      lost;              /* why the walk cannot go on */
    uint32_t sum;               /* the member's checksum */
    RarKey  *key;
    uint8_t  crypt;             /* this member is under it */
    RarLz    z;
    UncForkOut out;
    uint8_t *iobuf;
    uint8_t  h[RAR_HDR_MAX];    /* the header last read; its name at `name` */
    uint8_t *name;
    uint8_t  keep[RAR_HDR_MAX - 32u];   /* the name of the member in hand */
    uint8_t  stage[UNC_STAGE];
} Rar;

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

/* The member at `at`, passing over the blocks that are none, the one with
 * a Macintosh file's type excepted: that is the member's before it, `last`.
 * UNC_ERR_FORMAT at the end of the archive. *next is what follows it. */
static int rar_member(Rar *r, uint32_t at, RarMember *e, RarMember *last,
                      uint32_t *next)
{
    uint8_t *h = r->h;
    uint32_t left, n, k, add;
    int err, i;

    for (;;) {
        if (at >= r->size) return UNC_ERR_FORMAT;
        left = r->size - at;
        k = left < RAR_HDR_MAX ? left : RAR_HDR_MAX;
        if (left < 7) return UNC_ERR_TRUNCATED;
        if ((err = rar_get(r, at, h, (int32_t)k)) != UNC_OK) return err;
        e->meta = 0;
        if (r->m.old) {
            if (k < 21) return UNC_ERR_TRUNCATED;
            n = unc_get_u16le(h + 10);
            e->pack = unc_get_u32le(h);
            e->size = unc_get_u32le(h + 4);
            e->sum = unc_get_u16le(h + 8);
            e->date = unc_get_u32le(h + 12);
            e->attr = h[16];
            e->flags = h[17];
            e->ver = 13;
            e->nlen = h[19];
            e->method = h[20];
            e->host = 0;
            e->dict = 0x10000u;
            e->dir = (e->attr & 0x10u) != 0;
            r->name = h + 21;
            if (n < 21u + e->nlen || 21u + e->nlen > k || e->method > 5)
                return n > left ? UNC_ERR_TRUNCATED : UNC_ERR_CORRUPT;
            if (n > left) return UNC_ERR_TRUNCATED;
            break;
        }
        n = unc_get_u16le(h + 5);
        if (n < 7) return UNC_ERR_CORRUPT;
        if (n > left) return UNC_ERR_TRUNCATED;
        if (h[2] == 0x7B) return UNC_ERR_FORMAT;
        add = 0;
        if ((h[4] & 0x80u) || h[2] == 0x74) {
            if (n < 11) return UNC_ERR_CORRUPT;
            add = unc_get_u32le(h + 7);
        }
        if (h[2] == 0x74) {
            uint32_t ck;
            if (n < 32) return UNC_ERR_CORRUPT;
            e->pack = add;
            e->size = unc_get_u32le(h + 11);
            e->host = h[15];
            e->sum = unc_get_u32le(h + 16);
            e->date = unc_get_u32le(h + 20);
            e->ver = h[24];
            e->method = (uint8_t)(h[25] - 0x30);
            e->nlen = unc_get_u16le(h + 26);
            e->attr = h[28];
            e->flags = h[3];
            e->dict = 0x10000u << ((h[3] >> 5) & 7u);
            /* 2.0 has a dictionary size that says folder; 1.5 went by the
             * DOS attribute. */
            e->dir = (h[3] & 0xE0u) == 0xE0u ||
                     (e->ver < 20 && e->host == 0 && (e->attr & 0x10u));
            if (e->ver < 20) e->dict = 0x10000u;
            r->name = h + 32;
            if (32u + e->nlen > n) return UNC_ERR_CORRUPT;
            if (32u + e->nlen > k) return UNC_ERR_UNSUPPORTED;
            /* The header's own sum, 16 bits of a CRC-32, stops short of a
             * comment. */
            ck = (e->flags & RAR_COMMENT) || n > k ? 32u + e->nlen : n;
            if (((unc_crc32(UNC_CRC32_INIT, h + 2, (int32_t)ck - 2) ^
                  0xFFFFu) & 0xFFFFu) != unc_get_u16le(h))
                return UNC_ERR_CORRUPT;
            break;
        }
        /* MacRAR's: type and creator, low byte first; behind them, for the
         * last member of a file, Finder flags and place among 19 bytes. */
        if (h[2] == 0x77 && last && n >= 22 && unc_get_u16le(h + 11) == 0x0102) {
            for (i = 0; i < 4; i++) {
                last->type[i] = h[17 - i];
                last->creator[i] = h[21 - i];
            }
            last->meta = 1;
            if (add >= 8 && n + 8 <= k) {
                for (i = 0; i < 6; i++) last->finfo[i] = h[n + 2 + (uint32_t)i];
                last->meta = 2;
            }
        }
        if (add > left - n) return UNC_ERR_TRUNCATED;
        at += n + add;
    }
    e->at = at + n;
    *next = e->pack > left - n ? r->size : e->at + e->pack;
    return UNC_OK;
}

/* On to the next part, and the rest of the member there. */
static int rar_turn(Rar *r)
{
    const UncSegMap *m = r->seg;
    RarMain old = r->m;
    RarMember e;
    uint32_t next;
    int err;

    r->more = 0;
    r->lost = UNC_ERR_SEGMENTED;
    if (!m) return r->lost;
    if ((err = m->seek_part(m->ctx, r->part + 1, 0)) != UNC_OK)
        return r->lost = err;
    r->before += r->size;
    r->size = m->part_size(m->ctx, ++r->part);
    err = unc_rar_main(rar_get, r, r->size, &r->m);
    if (err == UNC_OK && r->m.old != old.old) err = UNC_ERR_CORRUPT;
    if (err == UNC_OK) err = rar_member(r, r->m.next, &e, NULL, &next);
    if (err == UNC_OK && !(e.flags & RAR_BEFORE)) err = UNC_ERR_CORRUPT;
    if (err != UNC_OK)
        return r->lost = err == UNC_ERR_IO ? err : UNC_ERR_CORRUPT;
    r->left = e.pack;
    r->more = e.flags & RAR_AFTER;
    r->sum = e.sum;
    r->at = next;
    r->lost = UNC_OK;
    return rar_seek(r, e.at);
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
    if (r->crypt) unc_rar_decrypt(r->key, p, (uint32_t)got);
    return got;
}

/* ------------------------------------------------------------------ */
/* A member's bytes                                                    */
/* ------------------------------------------------------------------ */

/* A window of at least `need` bytes and the state `ver` decodes with. */
static int rar_room(Rar *r, const RarMember *e, uint32_t need)
{
    RarLz *z = &r->z;
    UncAlloc *al = r->c->al;

    if (e->ver < 20 && !z->m15) {
        unc_free(al, z->m20);
        z->m20 = NULL;
        if (!(z->m15 = (Rar15 *)unc_alloc(al, (uint32_t)sizeof *z->m15)))
            return UNC_ERR_MEM;
    } else if (e->ver >= 20 && !z->m20) {
        unc_free(al, z->m15);
        z->m15 = NULL;
        if (!(z->m20 = (Rar20 *)unc_alloc(al, (uint32_t)sizeof *z->m20)))
            return UNC_ERR_MEM;
    }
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
    RarMember f;

    if (r->m.flags & RAR_SOLID) {
        if (r->seg) sum = e->dict;
        while (sum < e->dict &&
               rar_member(r, next, &f, NULL, &next) == UNC_OK) {
            if (f.ver >= 20 && !(f.flags & RAR_CHAIN)) break;
            sum = f.size > e->dict ? e->dict : sum + f.size;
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

    r->left = e->pack;
    r->more = e->flags & RAR_AFTER;
    r->sum = e->sum;
    if (e->pack > r->size - e->at) {
        r->left = r->size - e->at;      /* cut short, and in no other part */
        r->more = 0;
    }
    r->crypt = e->flags & RAR_CRYPT;
    if (r->crypt) unc_rar_key_member(r->key);
    unc_bufin_init(&z->in, &r->pio, &r->c->ps, r->iobuf, UNC_IOBUF);
    unc_bitin_init(&z->bi, &z->in);
    z->out = &r->out;
    z->flushed = z->pos;
    z->end = z->pos + e->size;
    if (e->ver < 20 && z->m15) unc_rar15_member(z->m15);
    return rar_seek(r, e->at);
}

/* A chain of its own begins. */
static void rar_fresh(Rar *r, const RarMember *e)
{
    RarLz *z = &r->z;
    uint8_t *p;
    uint32_t i;
    z->pos = z->back = z->run = z->oi = 0;
    for (i = 0; i < 4; i++) z->old[i] = 0;
    z->tables = 0;
    r->chain = 1;
    r->broken = UNC_OK;
    if (e->ver < 20) {
        unc_rar15_reset(z->m15);
    } else {
        p = (uint8_t *)z->m20;
        for (i = 0; i < sizeof *z->m20; i++) p[i] = 0;
    }
}

static int rar_run(Rar *r, const RarMember *e, uint32_t goal)
{
    int err = e->ver < 20 ? unc_rar15_run(&r->z, goal)
                          : unc_rar20_run(&r->z, goal);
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

static void rar_out(Rar *r, UncFork fork, int write)
{
    unc_fork_out(&r->out, r->c, fork, write && !r->c->opt.test_only,
                 r->m.old ? rar_sum13 : UNC_CK_CRC32, r->stage, UNC_STAGE);
    r->out.crc32 = rar_sum0(r);
}

static int rar_checks(const Rar *r)
{
    return r->m.old ? r->out.crc32 == r->sum
                    : (r->out.crc32 ^ 0xFFFFFFFFu) == r->sum;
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
        err = rar_run(r, e, r->z.end);
        if (err == UNC_OK) err = unc_rar_flush(&r->z);
        /* A 2.0 chain's codes may be renewed after a member's last byte.
         * Seven bytes at least say there is more than the end's padding. */
        if (err == UNC_OK && e->ver >= 20 && (r->m.flags & RAR_SOLID) &&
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
    if (rar_checks(r)) {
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
    uint32_t hold = c->ps.done;
    int kind = e->ver < 15 ? 13 : e->ver < 20 ? 15 : 20, err, again = 0;

    if (!r->key && !(r->key = (RarKey *)unc_alloc(c->al, (uint32_t)sizeof *r->key)))
        return UNC_ERR_MEM;
    for (;;) {
        if ((err = unc_password(c, again)) != UNC_OK) return err;
        again = 1;
        unc_rar_key(r->key, kind, c->pw, c->pwlen);
        r->keyed = 1;
        if ((e->flags & (RAR_BEFORE | RAR_AFTER)) || rar_chained(r, e) ||
            e->pack > r->size - e->at)
            return UNC_OK;
        if (e->pack > 0x8000u && (e->method == 0 || e->ver < 20))
            return UNC_OK;
        rar_out(r, UNC_FORK_DATA, 0);
        if (e->method) rar_fresh(r, e);
        if ((err = rar_start(r, e)) != UNC_OK) return err;
        c->ps.hold++;
        err = e->pack > 0x8000u ? unc_rar20_tables(&r->z) : rar_finish(r, e);
        c->ps.hold--;
        c->ps.done = hold;
        r->chain = 0;
        if (err == UNC_OK) return UNC_OK;
        if (unc_fatal(err) || err == UNC_ERR_MEM) return err;
    }
}

/* Everything before a member's first byte comes out. */
static int rar_ready(Rar *r, const RarMember *e, uint32_t next)
{
    int err, chained = rar_chained(r, e);

    if (e->method > 5 || (e->method && e->ver > 20 && e->ver != 26) ||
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
        } else if (e->ver < 20 ? !r->z.m15 : !r->z.m20) {
            return UNC_ERR_CORRUPT;
        }
    }
    if ((e->flags & RAR_CRYPT) && !r->keyed &&
        (err = rar_password(r, e)) != UNC_OK) {
        r->chain = 1;
        return r->broken = err;
    }
    if (e->method && !chained) rar_fresh(r, e);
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
        if (i == e->nlen || b == '\\' || (b == '/' && e->host != 4)) {
            if (i == e->nlen && !leaf) return;
            if (n) unc_entry_path_append(info, part, n);
            n = 0;
            continue;
        }
        if (b >= 0x80 && e->host < 3) b = rar_dos[b - 0x80];
        if (n < sizeof part) part[n++] = b;
    }
}

/* Is `h`, just read, the resource fork of the member in hand, whose name is
 * `nlen` bytes: the same path but for a folder `Resource.FRK` on the way? */
static int rar_is_fork(const Rar *r, const RarMember *h, uint32_t nlen)
{
    static const char frk[14] = "Resource.FRK\\";
    const uint8_t *p = r->name, *name = r->keep;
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

typedef struct RarFile {        /* one file: a member or two */
    RarMember a, b;
    uint32_t  next;             /* what follows the last of them */
    int       two;
    uint8_t   mb[128];          /* a MacBinary member's first bytes */
} RarFile;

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

static void rar_info(Rar *r, const RarFile *f, UncEntryInfo *e)
{
    const RarMember *a = &f->a, *m = f->two && f->b.meta ? &f->b : a;
    int i;

    unc_entry_clear(e);
    rar_path(r, a, e, 1);
    e->is_dir = a->dir;
    e->mod_date = unc_dos_to_mac(a->date >> 16, a->date & 0xFFFFu);
    if (a->host < 3)
        e->locked = (a->attr & 1u) ? UNC_LOCK_YES : UNC_LOCK_NO;
    e->method_data = a->method;
    if (a->dir) return;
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
        e->finder_flags = (uint16_t)(m->finfo[0] << 8 | m->finfo[1]);
        for (i = 0; i < 6; i++) e->finder_info[8 + i] = m->finfo[i];
        e->meta = UNC_META_FINFO;
    }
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
    return 1;
}

static int rar_file(Rar *r, RarFile *f)
{
    UncCtx *c = r->c;
    UncEntryInfo e;
    const RarMember *a = &f->a, *last = f->two ? &f->b : a, *begun = NULL;
    int est = UNC_OK, ret, want, bin = 0, look;

    rar_info(r, f, &e);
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
    if (a->dir) look = 0;
    if (look) {
        est = rar_ready(r, a, f->next);
        begun = a;
        rar_out(r, UNC_FORK_DATA, 1);
        if (est == UNC_OK && bin && (est = rar_peek(r, a, f)) == UNC_OK)
            (void)rar_macbinary(r, f, &e);
    }

    ret = c->sink->begin_entry(c->sink->ctx, &e);
    if (ret < 0) return UNC_ERR_SINK;
    want = ret == 0 && !c->opt.list_only;
    if (!want) r->out.write = 0;
    if (look && est == UNC_OK && (want || (r->m.flags & RAR_SOLID))) {
        est = rar_finish(r, a);
        if (f->two && est == UNC_OK) {
            begun = &f->b;
            est = rar_ready(r, &f->b, f->next);
            rar_out(r, UNC_FORK_RSRC, want);
            if (est == UNC_OK) est = rar_finish(r, &f->b);
        }
    }
    /* What was not read of a member that goes on is still passed over. */
    if (begun != last) r->more = last->flags & RAR_AFTER;
    if (!unc_fatal(est)) (void)rar_past(r);
    if (est == UNC_OK) est = r->lost;
    if (ret == 0 &&
        c->sink->end_entry(c->sink->ctx, c->opt.list_only ? UNC_OK : est) < 0)
        return UNC_ERR_SINK;
    return unc_fatal(est) ? est : r->lost;
}

/* The archive's comment, in a block of its own inside the first header: how
 * long, the version and method, 16 bits of its CRC-32, and it, packed like a
 * member. RAR 1.4's is bare text there; one it packed is passed over. What
 * cannot be read is dropped, as every format's is. */
static int rar_comment(Rar *r)
{
    UncSink *s = r->c->sink;
    RarLz *z = &r->z;
    uint8_t *h = r->h;
    uint32_t at = r->m.base + (r->m.old ? 7u : 20u), n, need = RAR_WIN_MIN;
    RarMember e;
    int err;

    if (!s->comment || !(r->m.flags & 0x02u) || (r->m.old && (r->m.flags & 0x10u)))
        return UNC_OK;
    if (at + 13 > r->m.next || rar_get(r, at, h, 13) != UNC_OK) return UNC_OK;
    e.flags = 0;
    e.ver = 20;
    if (r->m.old) {
        e.at = at + 2;
        e.size = e.pack = unc_get_u16le(h);
        e.method = 0;
    } else {
        n = unc_get_u16le(h + 5);
        if (h[2] != 0x75 || n < 13) return UNC_OK;
        e.at = at + 13;
        e.pack = n - 13;
        e.size = unc_get_u16le(h + 7);
        e.ver = h[9];
        e.method = (uint8_t)(h[10] - 0x30);
    }
    if (e.size == 0 || e.method > 5 || e.ver > 20 || e.at > r->m.next ||
        e.pack > r->m.next - e.at || (e.method == 0 && e.pack != e.size))
        return UNC_OK;
    n = unc_get_u16le(h + 11);
    while (need < e.size) need <<= 1;
    if (rar_room(r, &e, need) != UNC_OK) return UNC_OK;
    rar_out(r, UNC_FORK_DATA, 0);
    rar_fresh(r, &e);
    err = rar_start(r, &e);
    if (err == UNC_OK) {
        if (e.method == 0) {
            err = unc_read_full(&r->pio, z->win, (int32_t)e.size);
        } else {
            err = rar_run(r, &e, z->end);
        }
    }
    r->chain = 0;
    r->lost = UNC_OK;
    if (err != UNC_OK)
        return unc_fatal(err) ? err : UNC_OK;
    if (!r->m.old && ((unc_crc32(UNC_CRC32_INIT, z->win, (int32_t)e.size) ^
                       0xFFFFu) & 0xFFFFu) != n)
        return UNC_OK;
    return s->comment(s->ctx, z->win, (uint16_t)e.size) < 0 ? UNC_ERR_SINK
                                                            : UNC_OK;
}

static int rar_walk(Rar *r)
{
    UncCtx *c = r->c;
    RarFile f;
    uint32_t i, next;
    int err;

    r->size = r->seg ? r->seg->part_size(r->seg->ctx, 1) : unc_io_size32(c->io);
    if (r->size == UNC_SIZE_UNKNOWN) return UNC_ERR_IO;
    err = unc_rar_main(rar_get, r, r->size, &r->m);
    if (err != UNC_OK) return err;
    r->at = r->m.next;
    if ((err = rar_comment(r)) != UNC_OK) return err;
    for (;;) {
        err = rar_member(r, r->at, &f.a, NULL, &f.next);
        if (err == UNC_ERR_FORMAT) return UNC_OK;
        if (err != UNC_OK) return err;
        for (i = 0; i < f.a.nlen; i++) r->keep[i] = r->name[i];
        f.two = 0;
        if (f.a.host == 4 && !f.a.dir && !(f.a.flags & RAR_AFTER)) {
            err = rar_member(r, f.next, &f.b, &f.a, &next);
            if (err == UNC_OK && !(f.b.flags & RAR_BEFORE) &&
                rar_is_fork(r, &f.b, f.a.nlen)) {
                RarMember t;
                f.two = 1;
                f.next = next;
                if (!(f.b.flags & RAR_AFTER))
                    (void)rar_member(r, next, &t, &f.b, &next);
            }
        }
        r->at = f.next;
        err = rar_file(r, &f);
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
    r->iobuf = (uint8_t *)unc_alloc(c->al, UNC_IOBUF);
    err = r->iobuf ? rar_walk(r) : UNC_ERR_MEM;
    unc_free(c->al, r->z.m15);
    unc_free(c->al, r->z.m20);
    unc_free(c->al, r->z.win);
    unc_free(c->al, r->key);
    unc_free(c->al, r->iobuf);
    unc_free(c->al, r);
    return err;
}
