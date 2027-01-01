/*
 * fmt_ship.c — ship, Mark Adler's mailable encoding of 1991, and unship.
 *
 * Source: reference/ship/ship.c (ship 1.1, "Not copyrighted 1991 Mark
 *     Adler", fetched by tools/fetch_references.sh), cited by routine. It
 *     is the encoder and the decoder, and there is no other description.
 *     The Macintosh had a port of it, `unship` (John Cavanaugh, 1993).
 *
 * Layout: text, with any mail around it. A line `$`, or `$ f` for the fast
 * coding, and then one line that says what it is (unship):
 *
 *   ship NAME           a file starts; its data lines follow
 *   more                the data stops here and goes on in another part
 *   cont COUNT NAME     a later part: COUNT bytes of the file came before
 *   end                 the file is complete
 *
 * and any other word is passed over. Control characters and a line's
 * leading blanks are not data (the encoder puts a blank before a leading
 * dot), nor is a character outside the alphabet of safe[], where `!` is
 * also `{` and `|` also `+` (aliases[]).
 *
 *   base 85 (decode): five digits, the lowest first, are four bytes, the
 *       lowest first; a line's last k digits, when k < 5, are k - 1 bytes;
 *   fast: a character is 6 or 7 bits of a stream read from bit 0 up: below
 *       22, 7 bits, its value; below 44, 7 bits, 64 and its value less 22;
 *       above, 6 bits, its value less 22. Lines and parts do not break it.
 *
 * The file's CRC-32, lowest byte first, is its data's last four bytes
 * (cgetc, cputc), so four bytes are held back throughout.
 *
 * COUNT is what the encoder had READ when it cut. unship asks for what it
 * has decoded, and so refuses a set ship itself cut in or just after the
 * CRC, which is not read from the file: COUNT is then up to four less, and
 * is taken here (sh_fits).
 *
 * Parts may come in any order, which ship.c leaves to "a future version":
 * the next part in the file is tried first, and when it is not the one
 * wanted the file's parts are listed, once.
 *
 * Harness: tests/harness/run_ship.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define SH_LINE  300       /* a name's line; a data line may be longer    */
#define SH_PARTS 512       /* sections listed when they are out of order  */
#define SH_LOW   22u       /* LOWSZ: safe[]'s 86 characters less 64       */
#define SH_BAD   0xFF

enum { SH_EOF, SH_SHIP, SH_MORE, SH_CONT, SH_END };

typedef struct ShPart {
    uint32_t at;           /* its first data line; bit 31: fast           */
    uint32_t count;        /* COUNT; 0 for a `ship`                       */
    uint32_t name;         /* CRC-32 of the name                          */
} ShPart;

typedef struct ShRun {
    UncCtx    *c;
    UncBufIn   in;
    uint32_t   base;       /* where `in` was started, in the file         */
    uint32_t   done0;      /* the progress count when this file began     */
    uint8_t   *iobuf, *ln, *inv;
    int32_t    len;        /* of the line in `ln`                         */
    int        open;       /* the line goes on past `ln`                  */
    uint32_t   lat;        /* where it starts                             */
    /* the section last read */
    uint32_t   kat;        /* where its `$` is                            */
    uint32_t   count, name;
    int32_t    nat;        /* where the name is in `ln`                   */
    int        fast;
    /* the file being decoded */
    UncForkOut out;
    uint32_t   hold;       /* the last `held` bytes, oldest lowest        */
    uint32_t   bits;
    int        held, nbits;
    ShPart    *part;       /* 0 until a part is out of order              */
    int        nparts;
} ShRun;

static int sh_seek(ShRun *r, uint32_t at)
{
    r->c->ps.done = r->done0 + at;
    if (r->c->io->seek(r->c->io->ctx, at) < 0) return UNC_ERR_IO;
    unc_bufin_init(&r->in, r->c->io, &r->c->ps, r->iobuf, UNC_IOBUF);
    r->base = at;
    r->open = 0;
    return UNC_OK;
}

/* The next line, or the next piece of one longer than `ln`, its leading
 * blanks and its control characters dropped, ended with a NUL. 1, 0 at the
 * end of the file, or an error. */
static int sh_line(ShRun *r)
{
    int b, any = 0, start = !r->open;

    r->len = 0;
    if (start) r->lat = r->base + unc_bufin_tell(&r->in);
    r->open = 0;
    for (;;) {
        b = unc_bufin_next(&r->in);
        if (b < 0) {
            if (r->in.err != UNC_ERR_TRUNCATED) return r->in.err;
            break;
        }
        any = 1;
        if (b == '\r' || b == '\n') break;
        if (b < ' ' || b >= 0x7F || (b == ' ' && start && !r->len)) continue;
        r->ln[r->len++] = (uint8_t)b;
        if (r->len == SH_LINE) { r->open = 1; break; }
    }
    if (!r->open)
        while (r->len && r->ln[r->len - 1] == ' ') r->len--;
    r->ln[r->len] = 0;
    return any;
}

/* `$` is 1, `$ f` is 2, any other line 0. */
static int sh_mark(const ShRun *r)
{
    if (r->open || r->ln[0] != '$') return 0;
    if (r->len == 1) return 1;
    return r->len == 3 && r->ln[1] == ' ' && r->ln[2] == 'f' ? 2 : 0;
}

/* The line after a `$`, whose kind `mark` is: one of the four words, or the
 * next one that is. */
static int sh_word(ShRun *r, int mark)
{
    static const char word[] = "ship more cont end ";
    int k, kind, cont = 0;

    r->kat = r->lat;
    for (;;) {
        const char *w = word;
        cont = r->open;                     /* the rest of a long line */
        k = sh_line(r);
        if (k <= 0) return k;
        if (cont) continue;
        k = sh_mark(r);
        if (k) { mark = k; r->kat = r->lat; continue; }
        for (kind = SH_SHIP; *w; kind++) {
            int32_t i;
            for (i = 0; w[i] != ' ' && r->ln[i] == (uint8_t)w[i]; i++) ;
            if (w[i] == ' ' && r->ln[i] == (kind & 1 ? ' ' : 0)) {
                i++;
                if (kind == SH_CONT) {
                    r->count = 0;
                    for (; r->ln[i] >= '0' && r->ln[i] <= '9'; i++)
                        r->count = r->count * 10u + (uint32_t)(r->ln[i] - '0');
                    if (r->ln[i++] != ' ') break;
                }
                if (kind & 1) {
                    r->nat = i;
                    r->name = unc_crc32(0xFFFFFFFFu, r->ln + i, r->len - i);
                }
                r->fast = mark == 2;
                /* A name longer than the line: the data is after it. */
                while (r->open) {
                    k = unc_bufin_next(&r->in);
                    if (k < 0 || k == '\r' || k == '\n') r->open = 0;
                }
                return kind;
            }
            while (*w++ != ' ') ;
        }
    }
}

/* The next section, whatever is before it passed over. */
static int sh_next(ShRun *r)
{
    for (;;) {
        int cont = r->open, k = sh_line(r);
        if (k <= 0) return k;
        if (!cont && (k = sh_mark(r)) != 0) return sh_word(r, k);
    }
}

static int sh_byte(ShRun *r, uint32_t b)
{
    if (r->held < 4) r->held++;
    else if (unc_fork_put(&r->out, (uint8_t)r->hold) != UNC_OK)
        return UNC_ERR_SINK;
    r->hold = (r->hold >> 8) | (b << 24);
    return UNC_OK;
}

/* `n` base 85 digits, the lowest first: n - 1 bytes. */
static int sh_group(ShRun *r, const uint8_t *dig, int n)
{
    uint32_t v = 0;
    int i = n;
    while (i) {                            /* v * 85 + the digit */
        v += v << 2;
        v += v << 4;
        v += dig[--i];
    }
    for (; n > 1; n--, v >>= 8)
        if (sh_byte(r, v & 0xFFu) != UNC_OK) return UNC_ERR_SINK;
    return UNC_OK;
}

/* The data lines, and what the section that ends them is. */
static int sh_body(ShRun *r)
{
    uint8_t dig[5];
    int nd = 0, k;

    for (;;) {
        const uint8_t *p = r->ln;
        int cont = r->open;
        k = sh_line(r);
        if (k <= 0) return k;
        if (!cont) {
            k = sh_mark(r);
            if (k == r->fast + 1) return sh_word(r, k);
        }
        for (; *p; p++) {
            uint32_t v = r->inv[*p];
            if (v == SH_BAD) continue;
            if (r->fast) {
                int n = 7;
                if (v >= SH_LOW) {
                    v -= SH_LOW;
                    if (v < SH_LOW) v += 64u;
                    else n = 6;
                }
                r->bits |= v << r->nbits;
                r->nbits += n;
                if (r->nbits >= 8) {
                    if (sh_byte(r, r->bits & 0xFFu) != UNC_OK)
                        return UNC_ERR_SINK;
                    r->bits >>= 8;
                    r->nbits -= 8;
                }
                continue;
            }
            if (v > 84u) continue;
            dig[nd++] = (uint8_t)v;
            if (nd == 5) {
                if (sh_group(r, dig, 5) != UNC_OK) return UNC_ERR_SINK;
                nd = 0;
            }
        }
        if (!r->open) {
            if (sh_group(r, dig, nd) != UNC_OK) return UNC_ERR_SINK;
            nd = 0;
        }
    }
}

/* Whether the part that starts after `count` bytes is the one wanted. */
static int sh_fits(const ShRun *r, uint32_t count)
{
    uint32_t got = unc_fork_pos(&r->out) + (uint32_t)r->held +
                   (r->nbits != 0);
    return got - count <= 4u;
}

/* Every `ship` and `cont` of the file. */
static int sh_list(ShRun *r)
{
    int k;
    if (r->part) return UNC_OK;
    r->part = (ShPart *)unc_alloc(r->c->al, SH_PARTS * sizeof(ShPart));
    if (!r->part) return UNC_ERR_MEM;
    k = sh_seek(r, 0);
    if (k != UNC_OK) return k;
    while ((k = sh_next(r)) > 0) {
        ShPart *p = r->part + r->nparts;
        if (!(k & 1) || r->nparts == SH_PARTS) continue;
        p->at = r->base + unc_bufin_tell(&r->in);
        if (r->fast) p->at |= 0x80000000u;
        p->count = k == SH_CONT ? r->count : 0;
        p->name = r->name;
        r->nparts++;
    }
    return k;
}

/* A file's data from here to its `end`. `*next` is where the file's reader
 * goes on when that is not where this one stops: the first section that was
 * not this file's. */
static int sh_file(ShRun *r, uint32_t *next)
{
    uint32_t name = r->name;

    for (;;) {
        uint32_t was = unc_fork_pos(&r->out) + (uint32_t)r->held;
        int i, k = sh_body(r);

        if (k == SH_END) {
            if (unc_fork_flush(&r->out) != UNC_OK) return UNC_ERR_SINK;
            if (r->held < 4) return UNC_ERR_TRUNCATED;
            return r->hold == ~r->out.crc32 ? UNC_OK : UNC_ERR_CRC;
        }
        if (k < 0) return k;
        if (k == SH_MORE) k = sh_next(r);
        if (k < 0) return k;
        if (k == SH_CONT && r->name == name && sh_fits(r, r->count)) continue;
        if (*next == UNC_SIZE_UNKNOWN)
            *next = k != SH_EOF ? r->kat : r->base + unc_bufin_tell(&r->in);
        /* The same empty part for ever. */
        if (was == unc_fork_pos(&r->out) + (uint32_t)r->held)
            return UNC_ERR_TRUNCATED;
        k = sh_list(r);
        if (k != UNC_OK) return k;
        for (i = 0; i < r->nparts; i++)
            if (r->part[i].count && r->part[i].name == name &&
                sh_fits(r, r->part[i].count)) break;
        if (i == r->nparts) return UNC_ERR_TRUNCATED;      /* missing */
        k = sh_seek(r, r->part[i].at & 0x7FFFFFFFu);
        if (k != UNC_OK) return k;
        r->fast = (r->part[i].at & 0x80000000u) != 0;
    }
}

/* A `cont` no file before it took: 1 when its `ship` is nowhere, said once
 * a name, 0 when it is that file's business, or an error. */
static int sh_orphan(ShRun *r, uint32_t back)
{
    uint32_t name = r->name;
    int i, k = UNC_OK, listed = r->part != 0;

    k = sh_list(r);
    if (k != UNC_OK) return k;
    for (i = 0; i < r->nparts; i++)
        if (!r->part[i].count && r->part[i].name == name) break;
    if (i < r->nparts) return listed ? UNC_OK : sh_seek(r, back);
    for (i = 0; i < r->nparts; i++)
        if (r->part[i].name == name) { r->part[i].count = 0; break; }
    if (i == r->nparts) return UNC_OK;     /* past the list */
    /* The line again, for the name in it. */
    if (!listed) {
        k = sh_seek(r, back);
        if (k == UNC_OK) k = sh_next(r);
        if (k < 0) return k;
    }
    return 1;
}

int unc_ship_extract(UncCtx *c)
{
    ShRun r;
    int err, any = 0, k, i;

    r.iobuf = (uint8_t *)unc_alloc(c->al, UNC_IOBUF + UNC_IOBUF + 128 +
                                   SH_LINE + 1);
    if (!r.iobuf) return UNC_ERR_MEM;
    r.inv = r.iobuf + UNC_IOBUF + UNC_IOBUF;
    r.ln = r.inv + 128;
    for (i = 0; i < 128; i++)              /* mkinv */
        r.inv[i] = (uint8_t)(i >= '"' && i <= 'Z' ? i - '"' + 1 :
                             i >= 'a' && i <= 'z' ? i - 'a' + 59 : SH_BAD);
    r.inv['{'] = r.inv['!'] = 0;
    r.inv['|'] = r.inv['+'];
    r.inv['_'] = 58;
    r.inv['}'] = 85;
    r.c = c;
    r.part = 0;
    r.nparts = 0;
    r.done0 = c->ps.done;
    err = sh_seek(&r, 0);

    while (err == UNC_OK) {
        UncEntryInfo e;
        uint32_t next = UNC_SIZE_UNKNOWN;
        int sret, est = UNC_OK;

        k = sh_next(&r);
        if (k <= 0) { err = k; break; }
        if (!(k & 1)) continue;
        if (k == SH_CONT) {
            k = sh_orphan(&r, r.kat);
            if (k < 0) { err = k; break; }
            /* Listed just now: the same section comes round again. */
            if (!k) continue;
            est = UNC_ERR_TRUNCATED;
        }
        unc_entry_clear(&e);
        i = (int)(r.len - r.nat);
        if (i > 0 && !(i == 1 && r.ln[r.nat] == '-'))
            unc_entry_set_name(&e, r.ln + r.nat, (uint32_t)i);
        else if (c->opt.name_hint && c->opt.name_hint_len)
            unc_entry_set_name(&e, c->opt.name_hint, c->opt.name_hint_len);
        e.data_size = UNC_SIZE_UNKNOWN;
        e.rsrc_size = 0;
        any = 1;
        sret = c->sink->begin_entry(c->sink->ctx, &e);
        if (sret < 0) { err = UNC_ERR_SINK; break; }
        if (sret > 0) continue;
        if (!c->opt.list_only && est == UNC_OK) {
            unc_fork_out(&r.out, c, UNC_FORK_DATA, !c->opt.test_only,
                         UNC_CK_CRC32, r.iobuf + UNC_IOBUF, UNC_IOBUF);
            r.out.crc32 = 0xFFFFFFFFu;
            r.hold = r.bits = 0;
            r.held = r.nbits = 0;
            est = sh_file(&r, &next);
            if (est != UNC_OK && !unc_fatal(est) &&
                unc_fork_flush(&r.out) != UNC_OK) est = UNC_ERR_SINK;
        }
        if (c->sink->end_entry(c->sink->ctx, est) < 0) err = UNC_ERR_SINK;
        else if (unc_fatal(est)) err = est;
        else if (next != UNC_SIZE_UNKNOWN) err = sh_seek(&r, next);
    }
    if (r.part) unc_free(c->al, r.part);
    unc_free(c->al, r.iobuf);
    return err == UNC_OK && !any ? UNC_ERR_FORMAT : err;
}
