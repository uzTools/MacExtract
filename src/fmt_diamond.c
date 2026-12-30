/*
 * fmt_diamond.c — Diamond, SOFT Technologies' archiver (Pack/Pack; 1990).
 *
 * An archive is one flag byte, a directory, and every fork's blocks in the
 * directory's order. It holds no signature, no size, no count and no
 * checksum of any kind.
 *
 *   +0  u8   DIA_* flags (fmt_diamond_priv.h)
 *   then blocks: s16 n, |n| bytes. n > 0 is packed; n < 0 is stored.
 *   The first (flags & 7) + 1 blocks, unpacked and joined, are the
 *   directory.
 *
 * The directory, for a DIA_TREE archive, is the packed folder's own Finder
 * info (20 bytes, with DIA_FINFO only) and then entries to its end:
 *
 *   u8   flags. DIA_POP leaves a folder; with DIA_POPS too, (low five
 *        bits + 1) more, and the entry's own flags are the next byte
 *   a folder:  its name, (flags & 31) bytes; Finder info, 20 bytes
 *   a file:    Str31 name; type, creator; created, modified (DIA_DATES);
 *              Finder info, 6 bytes; then, for each fork present and of
 *              more than one block, the count of blocks less one: a byte,
 *              or a negated big-endian word when its top bit is set
 *
 * A fork of an exact multiple of 32,767 bytes is counted one block more than
 * it has (0x0C10 divides its length, 0x0F9C stops at its end), and Diamond
 * itself cannot unpack an archive that holds one: every fork after it is
 * read a block late (measured, 5.6). dia_settle finds which fork it was.
 *
 * A lone file's directory is one entry with no name: it is named after the
 * archive, as the packed folder is, by the person unpacking it.
 *
 * Finder info is a file's fdFlags and fdLocation; or a folder's frFlags,
 * frView, frLocation, frRect and frScroll, in that order.
 *
 * With DIA_CRYPT the four characters of the password are XORed over every
 * whole long of each file block, starting afresh with each; the directory
 * is clear. Nothing in the archive says whether a password is right.
 *
 * A packed block is read from its end (dia_unpack):
 *   - the last u16, n, says how many bytes the next step makes: n + 1. An
 *     0xFFFF is followed, below it, by a second word, and n is 65,535 more;
 *   - those bytes are made downwards from the block's, with a map of n + 1
 *     bits, the map's own bytes at the top among them: a set bit changes
 *     between "copy a byte" and "a byte of zero";
 *   - what lies under the map is N tokens of three words, their 48 N bits
 *     turned through a right angle: all the words' top bits first, then
 *     all their next. The words are N match lengths less one, N literal
 *     counts, and N distances, sorted by match length (0, 1, 2, 3, then
 *     every longer one together);
 *   - the bytes not consumed yet, at the block's start, are the literals. A
 *     token is its literals, then a match of (len + 1) bytes from
 *     (distance + len + 1) back; what literals are left end the block.
 *
 * Source: Diamond 5.6 itself (Macintosh Garden, `diamond-5x.sit`), 'CODE'
 * 1, offsets into that resource: the directory written at 0x0B86..0x0D4E
 * and read at 0x1482..0x1910; a block written at 0x0FF2..0x1052; the key at
 * 0x0420 and 0x1148; the unpacker at 0x23E4..0x25D4, which the file holds
 * complemented (0x1AD4 turns it back). Read for the facts, nothing
 * transcribed. 5.2 and 6.0 carry the same bytes there; 5.0 writes the same
 * file. Graded against files Diamond packed (docs/formats/diamond.md).
 *
 * A set across disks (DIA_SET) is read through the joiner (unc_segment.c,
 * addressed; fmt_diamond_set.c says which disk is which). Each disk after
 * the first opens with two bytes of its own, then goes on with the block, or
 * the length word, that the disk before had no room for: no block is cut.
 * The directory, on the first disk, is what says when the last is reached.
 * So the walk only goes forward: what a disk does not hold is not looked
 * for before it is wanted (dia_head's `go`), and an entry that runs on to
 * the next disk is announced without its sizes.
 *
 * Harness: tests/harness/run_diamond.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_diamond_priv.h"

/* What Diamond allocates for the step before the tokens (0x001A): no block
 * it writes unmaps to more. */
#define DIA_MAPPED_MAX 74941u

/* One reader over the turned words: eight at a time. */
typedef struct DiaCur {
    uint32_t i;                 /* the next word to fetch */
    int      left;
    uint16_t w[8];
} DiaCur;

typedef struct Dia {
    UncCtx  *c;
    uint8_t *in;                /* a block as it lies in the file */
    uint8_t *out;               /* ...and unpacked */
    uint8_t *map;               /* the step between, grown as asked */
    uint32_t mapcap;
    uint8_t *dir;
    uint32_t dirlen, dp;        /* the directory and the place in it */
    uint32_t planes;            /* words in a plane */
    const UncSegMap *seg;       /* a set's disks, or NULL */
    int      part;              /* the one being read */
    uint32_t before;            /* bytes on the disks before it */
    uint32_t size;              /* the file's, or this disk's */
    uint32_t extra;             /* blocks counted that are not there */
    uint8_t  key[4];
    uint8_t  keyed;
    uint8_t  flags;
    uint8_t  lost;              /* where the next block is, or whose */
    DiaCur   cur[7];            /* lengths, literals, the five distances */
    UncPath  path;
} Dia;

static void dia_fill(Dia *d, DiaCur *q)
{
    uint32_t at = q->i;
    uint16_t mask = 0x8000u;
    int k;
    for (k = 0; k < 8; k++) q->w[k] = 0;
    do {
        const uint8_t *p = d->map + (at >> 3);
        /* p[1] of the last plane is at worst the first byte of the bit
         * map above the words. */
        uint8_t v = (uint8_t)(unc_get_u16be(p) >> (8u - (at & 7u)));
        for (k = 0; v; k++, v = (uint8_t)(v << 1))
            if (v & 0x80u) q->w[k] |= mask;
        at += d->planes;
        mask >>= 1;
    } while (mask);
    q->i += 8;
    q->left = 8;
}

static UNC_INLINE uint32_t dia_word(Dia *d, DiaCur *q)
{
    if (q->left == 0) dia_fill(d, q);
    return q->w[8 - q->left--];
}

/* Unpack in[0..len) to d->out. *made is what it came to. */
static int dia_unpack(Dia *d, uint32_t len, uint32_t *made)
{
    const uint8_t *b = d->in, *lit = b;
    uint32_t p, n, a, map, left, ntok, i, o = 0, tick = UNC_IOBUF, at[5];
    uint8_t *m;
    int z;

    if (len < 4) return UNC_ERR_CORRUPT;
    p = len - 2;
    n = unc_get_u16be(b + p);
    if (n == 0xFFFFu) {
        p -= 2;
        n = (uint32_t)unc_get_u16be(b + p) + 0xFFFFu;
    }
    if (p == 0 || n >= DIA_MAPPED_MAX) return UNC_ERR_CORRUPT;
    if (n + 1 > d->mapcap) {
        /* In steps of 4 KB, so that one block after another a little longer
         * does not ask each time. */
        uint32_t cap = (n + 1 + 4095u) & ~4095u;
        unc_free(d->c->al, d->map);
        d->mapcap = 0;
        d->map = (uint8_t *)unc_alloc(d->c->al, cap);
        if (!d->map) return UNC_ERR_MEM;
        d->mapcap = cap;
    }
    m = d->map;

    /* The bytes, downwards. The map's own are the first made, each before
     * its bits are asked for. */
    a = n;
    m[a] = b[--p];
    map = a - (n >> 3);
    z = (m[a] >> (7u - (n & 7u))) & 1;
    left = n;
    while (left) {
        uint32_t k = left - 1;
        const uint8_t *mb = m + map + (k >> 3);
        if ((left & 7u) == 0 && mb >= m + a && *mb == 0) {
            /* Eight bits with no change in them. */
            if (z) {
                for (i = 0; i < 8; i++) m[--a] = 0;
            } else {
                if (p < 8) return UNC_ERR_CORRUPT;
                for (i = 0; i < 8; i++) m[--a] = b[--p];
            }
            left -= 8;
            continue;
        }
        if (z) {
            m[--a] = 0;
        } else {
            if (p == 0) return UNC_ERR_CORRUPT;
            m[--a] = b[--p];
        }
        z ^= (*mb >> (7u - (k & 7u))) & 1;
        left = k;
    }

    ntok = map / 6u;
    if (ntok * 6u != map) return UNC_ERR_CORRUPT;
    d->planes = map >> 1;
    for (i = 0; i < 7; i++) d->cur[i].left = 0;

    /* Where each length's distances begin: count the lengths. */
    for (i = 0; i < 5; i++) at[i] = 0;
    d->cur[0].i = 0;
    for (i = 0; i < ntok; i++) {
        uint32_t v = dia_word(d, &d->cur[0]);
        at[v < 4 ? v : 4]++;
    }
    d->cur[0].i = 0;
    d->cur[0].left = 0;
    d->cur[1].i = ntok;
    a = ntok + ntok;
    for (i = 0; i < 5; i++) {
        d->cur[2 + i].i = a;
        a += at[i];
    }

    for (i = 0; i < ntok; i++) {
        uint32_t ml = dia_word(d, &d->cur[0]);
        uint32_t ll = dia_word(d, &d->cur[1]);
        uint32_t back = dia_word(d, &d->cur[2 + (ml < 4 ? ml : 4)]) + ml + 1;
        uint8_t *w = d->out + o;
        const uint8_t *s;
        if (ll > p) return UNC_ERR_CORRUPT;
        p -= ll;
        o += ll;
        if (back > o || o + ml + 1 > DIA_BLOCK) return UNC_ERR_CORRUPT;
        o += ml + 1;
        while (ll--) *w++ = *lit++;
        s = w - back;
        do *w++ = *s++; while (ml--);
        if (o >= tick) {
            int err = unc_progress_at(&d->c->ps, d->c->ps.done);
            if (err != UNC_OK) return err;
            tick = o + UNC_IOBUF;
        }
    }
    if (o + p > DIA_BLOCK) return UNC_ERR_CORRUPT;
    while (p--) d->out[o++] = *lit++;
    *made = o;
    return UNC_OK;
}

/* What is past the end of the file: nothing, or the set's next disk, whose
 * block follows its two bytes. Not without `go`. */
static int dia_turn(Dia *d, uint32_t *at, int go)
{
    const UncSegMap *m = d->seg;
    int err;
    if (!m) return (d->flags & DIA_SET) ? UNC_ERR_SEGMENTED
                                        : UNC_ERR_TRUNCATED;
    if (!go) return UNC_ERR_SEGMENTED;
    err = m->seek_part(m->ctx, d->part + 1, 0);
    if (err != UNC_OK) return err;
    d->before += d->size;
    d->size = m->part_size(m->ctx, ++d->part);
    *at = DIA_SET_HEAD;
    return UNC_OK;
}

/* `n` bytes at `at` of the file, or of the disk being read. */
static int dia_get(Dia *d, uint32_t at, uint8_t *p, uint32_t n)
{
    const UncSegMap *m = d->seg;
    if ((m ? m->seek_part(m->ctx, d->part, at)
           : d->c->io->seek(d->c->io->ctx, at)) < 0)
        return UNC_ERR_IO;
    return unc_read_full(d->c->io, p, (int32_t)n);
}

/* The block whose length word is at `*at`: its length, and whether it is
 * packed. *at is left at its bytes, on the next disk where they are there
 * and `go` allows. */
static int dia_head(Dia *d, uint32_t *at, uint32_t *n, int *packed, int go)
{
    uint8_t h[2];
    int err;
    if (*at >= d->size && (err = dia_turn(d, at, go)) != UNC_OK) return err;
    if (d->size - *at < 2 || dia_get(d, *at, h, 2) != UNC_OK)
        return UNC_ERR_TRUNCATED;
    *at += 2;
    *n = unc_get_u16be(h);
    *packed = !(*n & 0x8000u);
    if (!*packed) *n = 0x10000u - *n;
    if (*n == 0 || *n > DIA_BLOCK) return UNC_ERR_CORRUPT;
    if (*at == d->size && (err = dia_turn(d, at, go)) != UNC_OK) return err;
    return *n > d->size - *at ? UNC_ERR_TRUNCATED : UNC_OK;
}

static int dia_read(Dia *d, uint32_t at, uint32_t n)
{
    uint32_t k, got = 0;
    int err;
    while (got < n) {
        k = n - got;
        if (k > UNC_IOBUF) k = UNC_IOBUF;
        err = got ? unc_read_full(d->c->io, d->in + got, (int32_t)k)
                  : dia_get(d, at, d->in, k);
        if (err == UNC_OK) err = unc_progress_add(&d->c->ps, k);
        if (err != UNC_OK) return err;
        got += k;
    }
    return UNC_OK;
}

static void dia_xor(Dia *d, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < (n & ~3u); i++) d->in[i] ^= d->key[i & 3u];
}

/* The password, asked for once: tried on the first packed block from `at`
 * on, whose own structure is the only judge the format has. Where every
 * block is stored nothing can judge, and the first of four characters is
 * taken; nor on a set's disk with no packed block left. */
static int dia_password(Dia *d, uint32_t at)
{
    uint32_t n = 0, made, i, hold = d->c->ps.done;
    int packed = 0, err, again = 0;

    while (at < d->size) {
        if (dia_head(d, &at, &n, &packed, 0) != UNC_OK) { packed = 0; break; }
        if (packed) break;
        at += n;
    }
    if (packed) {
        err = dia_read(d, at, n);
        d->c->ps.done = hold;
        if (err != UNC_OK) return err;
    }
    for (;;) {
        err = unc_password(d->c, again);
        if (err != UNC_OK) return err;
        again = 1;
        if (d->c->pwlen != 4) continue;
        for (i = 0; i < 4; i++) d->key[i] = d->c->pw[i];
        if (packed) {
            err = unc_key_tick(&d->c->ps, 0);   /* seconds of a 68000 */
            if (err != UNC_OK) return err;
            dia_xor(d, n);
            err = dia_unpack(d, n, &made);
            if (err == UNC_ERR_CORRUPT) { dia_xor(d, n); continue; }
            if (err != UNC_OK) return err;
        }
        d->keyed = 1;
        return UNC_OK;
    }
}

/* Decode the block at `*at` and step over it: *p and *made are its bytes. */
static int dia_block(Dia *d, uint32_t *at, int crypt, const uint8_t **p,
                     uint32_t *made)
{
    uint32_t n, from;
    int packed, err = dia_head(d, at, &n, &packed, 1);
    if (err != UNC_OK) { d->lost = 1; return err; }
    from = *at;
    *at = from + n;
    err = dia_read(d, from, n);
    if (err != UNC_OK) return err;
    if (crypt) dia_xor(d, n);
    if (packed) {
        *p = d->out;
        return dia_unpack(d, n, made);
    }
    *p = d->in;
    *made = n;
    return UNC_OK;
}

/* A fork's `count` blocks from `*at`, not read: past them, what they take
 * and, where their heads say it, what they hold. */
static int dia_span(Dia *d, uint32_t *at, uint32_t count, uint32_t *comp,
                    uint32_t *size, int go)
{
    *comp = *size = 0;
    while (count--) {
        uint32_t n;
        int packed, err = dia_head(d, at, &n, &packed, go);
        if (err != UNC_OK) { *size = UNC_SIZE_UNKNOWN; return err; }
        *at += n;
        *comp += 2 + n;
        if (count) *size += DIA_BLOCK;
        else if (packed) *size = UNC_SIZE_UNKNOWN;
        else *size += n;
    }
    return UNC_OK;
}

/* A fork's `*count` blocks from `*at`, both kept up to date. */
static int dia_fork(Dia *d, uint32_t *at, uint32_t *count, UncFork fork)
{
    UncCtx *c = d->c;
    while (*count) {
        const uint8_t *p;
        uint32_t n;
        int err;
        --*count;               /* stepped over even if it is damaged */
        err = dia_block(d, at, d->flags & DIA_CRYPT, &p, &n);
        if (err != UNC_OK) return err;
        /* Every block but the last holds DIA_BLOCK. */
        if (*count) {
            if (n != DIA_BLOCK) return UNC_ERR_CORRUPT;
        } else if (n == DIA_BLOCK && d->seg) {
            /* And the last never does, but in the miscount dia_settle puts
             * right, which needs the whole archive in view: from here on a
             * set's blocks belong to other forks than are counted. */
            d->lost = 1;
            return UNC_ERR_CORRUPT;
        }
        while (n && !c->opt.test_only) {
            uint32_t k = n < UNC_COPY_BUF ? n : UNC_COPY_BUF;
            if (c->sink->write(c->sink->ctx, fork, p, (int32_t)k) < 0)
                return UNC_ERR_SINK;
            p += k;
            n -= k;
        }
    }
    return UNC_OK;
}

/* The next `n` bytes of the directory, or NULL past its end. */
static const uint8_t *dia_take(Dia *d, uint32_t n)
{
    const uint8_t *p = d->dir + d->dp;
    if (n > d->dirlen - d->dp) return NULL;
    d->dp += n;
    return p;
}

/* An entry of the directory, as it lies there. */
typedef struct DiaItem {
    uint32_t       up;          /* folders to leave first */
    const uint8_t *name;
    uint32_t       nlen;
    const uint8_t *tc;          /* type and creator; NULL for a folder */
    const uint8_t *dates;       /* NULL where not kept, as `info` */
    const uint8_t *info;
    uint32_t       blocks[2];   /* data fork, resource fork */
} DiaItem;

/* A fork's count of blocks. 0 past the directory's end. */
static uint32_t dia_count(Dia *d)
{
    const uint8_t *p = dia_take(d, 1);
    uint32_t v;
    if (!p) return 0;
    v = *p;
    if (v & 0x80u) {
        if (!(p = dia_take(d, 1))) return 0;
        v = 0x10000u - (v << 8 | *p);
    }
    return v + 1;
}

/* Read the entry at `dp` and step over it. */
static int dia_item(Dia *d, DiaItem *t)
{
    const uint8_t *p = dia_take(d, 1);
    uint32_t f, i;
    int tree = d->flags & DIA_TREE;

    if (!p) return UNC_ERR_CORRUPT;
    f = *p;
    t->up = 0;
    if (f & DIA_POP) {
        t->up = 1;
        if (f & DIA_POPS) {
            t->up += (f & 31u) + 1u;
            if (!(p = dia_take(d, 1))) return UNC_ERR_CORRUPT;
            f = *p;
        }
    }
    t->name = t->tc = t->dates = t->info = NULL;
    t->nlen = t->blocks[0] = t->blocks[1] = 0;
    if ((f & (DIA_POP | DIA_FOLDER)) && !tree) return UNC_ERR_CORRUPT;
    if (f & DIA_FOLDER) {
        t->nlen = f & 31u;
    } else if (tree) {
        if (!(p = dia_take(d, 1))) return UNC_ERR_CORRUPT;
        t->nlen = *p;
    }
    if (!(t->name = dia_take(d, t->nlen))) return UNC_ERR_CORRUPT;
    if (f & DIA_FOLDER)
        return !(d->flags & DIA_FINFO) || (t->info = dia_take(d, 20))
               ? UNC_OK : UNC_ERR_CORRUPT;
    if (!(t->tc = dia_take(d, 8)) ||
        ((f & DIA_DATES) && !(t->dates = dia_take(d, 8))) ||
        ((d->flags & DIA_FINFO) && !(t->info = dia_take(d, 6))))
        return UNC_ERR_CORRUPT;
    for (i = 0; i < 2; i++) {
        if (!(f & (DIA_DATA >> i))) continue;
        t->blocks[i] = (f & (DIA_DATA1 >> i)) ? 1 : dia_count(d);
        if (!t->blocks[i]) return UNC_ERR_CORRUPT;
    }
    return UNC_OK;
}

static void dia_dirinfo(const uint8_t *p, UncEntryInfo *e)
{
    int i;
    e->is_dir = 1;
    if (!p) return;
    e->finder_flags = unc_get_u16be(p);
    for (i = 0; i < 2; i++) {
        e->finder_info[8 + i] = p[i];
        e->finder_info[14 + i] = p[2 + i];
    }
    for (i = 0; i < 4; i++) {
        e->finder_info[10 + i] = p[4 + i];
        e->finder_info[16 + i] = p[16 + i];
    }
    for (i = 0; i < 8; i++) e->finder_info[i] = p[8 + i];
    e->meta = UNC_META_FINFO | UNC_META_FXINFO;
}

/* How many blocks the directory counts that the file does not hold, where
 * its forks of several can account for them: more is a file cut short. A
 * set's first disk is short of what the next ones hold, and how much gives
 * the progress bar an estimate of them all. */
static uint32_t dia_surplus(Dia *d, uint32_t at)
{
    uint32_t was = d->dp, want = 0, several = 0, have = 0, n;
    int packed, err = UNC_OK;
    DiaItem t;
    while (d->dp < d->dirlen && dia_item(d, &t) == UNC_OK)
        for (n = 0; n < 2; n++) {
            want += t.blocks[n];
            if (t.blocks[n] > 1) several++;
        }
    d->dp = was;
    while (have < want && at < d->size) {
        err = dia_head(d, &at, &n, &packed, 0);
        if (err != UNC_OK) break;
        at += n;
        have++;
    }
    if (d->flags & DIA_SET) {
        if (d->seg && have) d->c->ps.total = d->size / have * want;
        return 0;
    }
    want -= have;
    return err != UNC_OK || want > several ? 0 : want;
}

/* Fork `k` of `t`, whose blocks begin at `at`, counts more than one and the
 * archive has fewer than are counted: is the last of them another fork's?
 * A fork's last block is never full, a fork of several opens with a full
 * one, and one of a single block has none. So after this fork's full blocks
 * lie its short one, if it has it, the blocks of the single-block forks that
 * follow, and then a full block or the end: a short block where that should
 * be says the short one is there. */
static int dia_settle(Dia *d, DiaItem *t, int k, uint32_t at)
{
    uint32_t skip = t->blocks[k] - 1, was = d->dp, n, made;
    const uint8_t *p;
    int packed, err, more = 1;
    DiaItem u;

    if (k == 0 && t->blocks[1]) {
        more = t->blocks[1] == 1;
        if (more) skip++;
    }
    while (more && d->dp < d->dirlen) {
        err = dia_item(d, &u);
        if (err != UNC_OK) { d->dp = was; return err; }
        for (n = 0; n < 2 && more; n++) {
            more = u.blocks[n] <= 1;
            if (more) skip += u.blocks[n];
        }
    }
    d->dp = was;
    for (;;) {
        uint32_t from = at;
        if (at >= d->size) break;               /* the end: not there */
        err = dia_head(d, &at, &n, &packed, 0);
        if (err != UNC_OK) return err;
        if (!skip--) {
            made = d->c->ps.done;
            err = dia_block(d, &from, d->flags & DIA_CRYPT, &p, &n);
            d->c->ps.done = made;
            if (err != UNC_OK) return err;
            if (n != DIA_BLOCK) return UNC_OK;
            break;
        }
        at += n;
    }
    t->blocks[k]--;
    d->extra--;
    return UNC_OK;
}

/* The name the archive's own gives: without the " \xBA" ("∫") Diamond
 * appends to a packed file's, which it takes off again in unpacking
 * (0x11E2); in UTF-8 where the host's file names are. */
static uint32_t dia_hint(const UncCtx *c)
{
    const uint8_t *h = c->opt.name_hint;
    uint32_t n = c->opt.name_hint_len;
    if (!h) return 0;
    if (n > 2 && h[n - 2] == ' ' && h[n - 1] == 0xBA) return n - 2;
    if (n > 4 && h[n - 4] == ' ' && h[n - 3] == 0xE2 && h[n - 2] == 0x88 &&
        h[n - 1] == 0xAB)
        return n - 4;
    return n;
}

static int dia_begin_dir(Dia *d, const UncEntryInfo *e)
{
    UncSink *s = d->c->sink;
    int r = s->begin_entry(s->ctx, e);
    if (r < 0 || (r == 0 && s->end_entry(s->ctx, UNC_OK) < 0))
        return UNC_ERR_SINK;
    return UNC_OK;
}

/* The directory's blocks from offset 1. *at is left past them. */
static int dia_directory(Dia *d, uint32_t *at)
{
    uint32_t blocks = (d->flags & DIA_DIRBLOCKS) + 1u, i, cap = 0;
    for (i = 0; i < blocks; i++) {
        const uint8_t *p;
        uint32_t n, k;
        int err = dia_block(d, at, 0, &p, &n);
        if (err != UNC_OK) return err;
        if (i + 1 < blocks && n != DIA_BLOCK) return UNC_ERR_CORRUPT;
        if (!d->dir) {
            cap = blocks == 1 ? n : blocks * DIA_BLOCK;
            d->dir = (uint8_t *)unc_alloc(d->c->al, cap ? cap : 1);
            if (!d->dir) return UNC_ERR_MEM;
        }
        for (k = 0; k < n; k++) d->dir[d->dirlen + k] = p[k];
        d->dirlen += n;
    }
    return UNC_OK;
}

static int dia_walk(Dia *d)
{
    UncCtx *c = d->c;
    uint32_t at = 1, hint = dia_hint(c);
    const uint8_t *p;
    int err, off = 0;           /* off: the entries are past this disk */

    err = dia_get(d, 0, &d->flags, 1);
    if (err != UNC_OK) return err;
    if (d->seg) d->size = d->seg->part_size(d->seg->ctx, 1);
    if ((d->flags & (DIA_SET | DIA_FIRST)) == DIA_SET ||
        (d->flags & (DIA_SET | DIA_FIRST)) == DIA_FIRST)
        return UNC_ERR_FORMAT;
    err = dia_directory(d, &at);
    if (err != UNC_OK) return err;

    if (d->flags & DIA_TREE) {
        UncEntryInfo e;
        unc_entry_clear(&e);
        p = NULL;
        if ((d->flags & DIA_FINFO) && !(p = dia_take(d, 20)))
            return UNC_ERR_CORRUPT;
        dia_dirinfo(p, &e);
        if (hint) {
            unc_path_leaf(&d->path, &e, c->opt.name_hint, hint);
            err = dia_begin_dir(d, &e);
            if (err != UNC_OK) return err;
            (void)unc_path_push(&d->path, c->opt.name_hint, hint);
        }
    }
    d->extra = dia_surplus(d, at);

    while (d->dp < d->dirlen) {
        UncEntryInfo e;
        DiaItem t;
        uint32_t next, i;
        int est, r;

        err = dia_item(d, &t);
        if (err != UNC_OK) return err;
        while (t.up--) {
            /* The folder that was packed is never left. */
            if (unc_path_askdepth(&d->path) <= (hint ? 1 : 0))
                return UNC_ERR_CORRUPT;
            unc_path_pop(&d->path);
        }
        unc_entry_clear(&e);
        if (d->flags & DIA_TREE)
            unc_path_leaf(&d->path, &e, t.name, t.nlen);
        else
            unc_path_leaf(&d->path, &e, c->opt.name_hint, hint);

        if (!t.tc) {
            dia_dirinfo(t.info, &e);
            err = dia_begin_dir(d, &e);
            if (err != UNC_OK) return err;
            (void)unc_path_push(&d->path, t.name, t.nlen);
            continue;
        }
        e.type = unc_get_u32be(t.tc);
        e.creator = unc_get_u32be(t.tc + 4);
        for (i = 0; i < 8; i++) e.finder_info[i] = t.tc[i];
        if (t.dates) {
            e.create_date = unc_get_u32be(t.dates);
            e.mod_date = unc_get_u32be(t.dates + 4);
        }
        if (t.info) {
            e.finder_flags = unc_get_u16be(t.info);
            for (i = 0; i < 6; i++) e.finder_info[8 + i] = t.info[i];
            e.meta = UNC_META_FINFO;
        }

        est = UNC_OK;
        next = at;
        for (i = 0; i < 2 && est == UNC_OK; i++) {
            if (off && t.blocks[i]) continue;   /* the sizes stay unknown */
            if (d->extra && t.blocks[i] > 1) {
                if ((d->flags & DIA_CRYPT) && !d->keyed)
                    est = dia_password(d, at);
                if (est == UNC_OK) est = dia_settle(d, &t, (int)i, next);
                if (est != UNC_OK) break;
            }
            est = dia_span(d, &next, t.blocks[i],
                           i ? &e.comp_rsrc_size : &e.comp_data_size,
                           i ? &e.rsrc_size : &e.data_size, 0);
            if (est == UNC_ERR_SEGMENTED && d->seg) {
                if (i) e.comp_rsrc_size = UNC_SIZE_UNKNOWN;
                else e.comp_data_size = UNC_SIZE_UNKNOWN;
                off = 1;
                est = UNC_OK;
            }
        }

        r = c->sink->begin_entry(c->sink->ctx, &e);
        if (r < 0) return UNC_ERR_SINK;
        err = est;                      /* a break in the chain ends the walk */
        if (r == 0) {
            if (est == UNC_OK && !c->opt.list_only) {
                if ((d->flags & DIA_CRYPT) && !d->keyed &&
                    t.blocks[0] + t.blocks[1])
                    est = dia_password(d, at);
                if (est == UNC_OK)
                    est = dia_fork(d, &at, &t.blocks[0], UNC_FORK_DATA);
                if (est == UNC_OK)
                    est = dia_fork(d, &at, &t.blocks[1], UNC_FORK_RSRC);
                if (d->lost) err = est;
            }
            if (c->sink->end_entry(c->sink->ctx, est) < 0) return UNC_ERR_SINK;
            if (unc_fatal(est)) return est;
        }
        if (err != UNC_OK) return err;
        if (!off) {
            at = next;
        } else if (!c->opt.list_only) {
            /* What was not read of an entry that runs on is passed over,
             * disk by disk. A listing goes to no other. */
            uint32_t x, y;
            err = dia_span(d, &at, t.blocks[0] + t.blocks[1], &x, &y, 1);
            if (err != UNC_OK) return err;
            off = 0;
        }
        /* A listed or refused entry's blocks count too, a buffer at a time
         * as if read: the host is promised no longer step. */
        while (c->ps.done < d->before + at) {
            uint32_t k = d->before + at - c->ps.done;
            err = unc_progress_add(&c->ps, k < UNC_IOBUF ? k : UNC_IOBUF);
            if (err != UNC_OK) return err;
        }
    }
    return UNC_OK;
}

int unc_diamond_extract(UncCtx *c)
{
    Dia *d;
    int err;

    /* The two block buffers behind the state, in one piece; the state is
     * a multiple of four, and neither buffer needs more than a byte's. */
    d = (Dia *)unc_alloc(c->al, (uint32_t)sizeof *d + 2u * (DIA_BLOCK + 1u));
    if (!d) return UNC_ERR_MEM;
    d->c = c;
    d->in = (uint8_t *)(d + 1);
    d->out = d->in + DIA_BLOCK + 1u;
    d->map = d->dir = NULL;
    d->mapcap = d->dirlen = d->dp = 0;
    d->keyed = d->lost = 0;
    d->seg = c->segmap;
    d->part = 1;
    d->before = 0;
    d->size = unc_io_size32(c->io);
    unc_path_init(&d->path, c);
    err = dia_walk(d);
    unc_free(c->al, d->dir);
    unc_free(c->al, d->map);
    unc_free(c->al, d);
    return err;
}
