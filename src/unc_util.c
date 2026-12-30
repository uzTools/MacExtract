/*
 * unc_util.c — I/O helpers, progress pump (the CRC primitives are unc_crc.c).
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

/* ------------------------------------------------------------------ */
/* I/O helpers                                                        */
/* ------------------------------------------------------------------ */

int unc_read_full(UncIO *io, void *buf, int32_t len)
{
    uint8_t *p = (uint8_t *)buf;
    int32_t got = 0;
    while (got < len) {
        int32_t r = io->read(io->ctx, p + got, len - got);
        if (r < 0) return UNC_ERR_IO;
        if (r == 0) return UNC_ERR_TRUNCATED;
        got += r;
    }
    return UNC_OK;
}

int unc_read_at(UncIO *io, unc_off_t pos, void *buf, int32_t len)
{
    if (io->seek(io->ctx, pos) < 0) return UNC_ERR_IO;
    return unc_read_full(io, buf, len);
}

uint32_t unc_io_size32(UncIO *io)
{
    unc_off_t n = io->size(io->ctx);
    return n > (unc_off_t)UNC_U32_MAX ? UNC_U32_MAX : (uint32_t)n;
}

int unc_skip(UncIO *io, uint32_t len)
{
    unc_off_t pos = io->tell(io->ctx);
    /* Detect wraparound at whatever width offsets are carried in. */
    if (pos + len < pos) return UNC_ERR_CORRUPT;
    if (io->seek(io->ctx, pos + len) < 0) return UNC_ERR_IO;
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* Progress pump                                                      */
/* ------------------------------------------------------------------ */

int unc_progress_add(UncProgressState *ps, uint32_t n)
{
    ps->done += n;
    ps->since_tick += n;
    if (ps->since_tick >= UNC_PROGRESS_STEP) {
        ps->since_tick = 0;
        if (ps->part) {
            uint32_t pct = (ps->done - ps->from) / ps->part;
            return unc_key_tick(ps, pct < 100 ? pct : 100);
        }
        if (!ps->hold && ps->prog && ps->prog->tick &&
            !ps->prog->tick(ps->prog->ctx, ps->done, ps->total))
            return UNC_ERR_ABORTED;
    }
    return UNC_OK;
}

int unc_progress_at(UncProgressState *ps, uint32_t done)
{
    if (ps && ps->prog && ps->prog->tick &&
        !ps->prog->tick(ps->prog->ctx, done, ps->total))
        return UNC_ERR_ABORTED;
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* Entry helpers                                                      */
/* ------------------------------------------------------------------ */

void unc_entry_clear(UncEntryInfo *e)
{
    uint8_t *p = (uint8_t *)e;
    uint32_t i;
    for (i = 0; i < sizeof *e; i++) p[i] = 0;
    e->data_size = UNC_SIZE_UNKNOWN;
    e->rsrc_size = UNC_SIZE_UNKNOWN;
    e->comp_data_size = UNC_SIZE_UNKNOWN;
    e->comp_rsrc_size = UNC_SIZE_UNKNOWN;
}

int unc_entry_set_name(UncEntryInfo *e, const uint8_t *name, uint32_t len)
{
    /* Mac name component: apply the classic reversible '/'->':' swap
     * (':' cannot occur in an HFS name, '/' can), so '/' in e->name is
     * always a path separator. zip/tar set e->name directly. */
    uint32_t i;
    if (len > UNC_NAME_MAX) {   /* truncate, keep going, and SAY so */
        e->name_truncated = 1;
        e->name_full_len = (uint16_t)(len > 65535u ? 65535u : len);
        len = UNC_NAME_MAX;
    }
    for (i = 0; i < len; i++)
        e->name[i] = name[i] == '/' ? (uint8_t)':' : name[i];
    e->name[len] = 0;
    e->name_len = (uint16_t)len;
    return UNC_OK;
}

void unc_entry_set_path(UncEntryInfo *e, const uint8_t *path, uint32_t len)
{
    uint32_t i;
    if (len > UNC_NAME_MAX) {
        e->name_truncated = 1;
        e->name_full_len = (uint16_t)(len > 65535u ? 65535u : len);
        len = UNC_NAME_MAX;
    }
    for (i = 0; i < len; i++) e->name[i] = path[i];
    e->name[len] = 0;
    e->name_len = (uint16_t)len;
}

void unc_entry_long_name(UncCtx *c, UncEntryInfo *e, const uint8_t *name,
                         uint32_t len)
{
    uint32_t i, n;
    if (!c->opt.long_name || c->opt.long_name_cap < 2 || !len) return;
    n = len < c->opt.long_name_cap - 1u ? len : c->opt.long_name_cap - 1u;
    for (i = 0; i < n; i++) c->opt.long_name[i] = name[i];
    c->opt.long_name[n] = 0;
    e->name_truncated = 2;      /* 1 says it was cut; 2 says where it is */
}

void unc_entry_path_append(UncEntryInfo *e, const uint8_t *comp, uint32_t len)
{
    uint32_t o = e->name_len;
    uint32_t i;
    if (o > 0 && o < UNC_NAME_MAX) e->name[o++] = '/';
    for (i = 0; i < len && o < UNC_NAME_MAX; i++)
        e->name[o++] = comp[i] == '/' ? (uint8_t)':' : comp[i];
    if (i < len) {                        /* the component did not fit */
        uint32_t want = (uint32_t)e->name_len + (e->name_len ? 1u : 0u) + len;
        e->name_truncated = 1;
        e->name_full_len = (uint16_t)(want > 65535u ? 65535u : want);
    }
    e->name[o] = 0;
    e->name_len = (uint16_t)o;
}

/* ------------------------------------------------------------------ */
/* Buffered byte-wise input                                           */
/* ------------------------------------------------------------------ */

void unc_bufin_init(UncBufIn *b, UncIO *io, UncProgressState *ps,
                    uint8_t *storage, uint32_t cap)
{
    b->io = io;
    b->ps = ps;
    b->buf = storage;
    b->cap = cap;
    b->len = b->pos = b->full = 0;
    b->lenfed = 0;
    b->limit = UNC_U32_MAX;
    /* A decoder's 4 KB is seconds of a Mac Plus on the slow methods, so it
     * gets it in slices, with progress at each. A stored copy's larger buffer
     * goes whole: it is written as it is read. */
    b->slice = cap <= UNC_IOBUF ? UNC_PROGRESS_STEP : cap;
    b->crypt = NULL;
    b->err = UNC_OK;
}

/* Absolute stream position: what has been pulled from io, less what is
 * still sitting unread in the buffer. */
uint32_t unc_bufin_tell(const UncBufIn *b)
{
    return b->lenfed - (b->len - b->pos);
}

/* Consume forward to an absolute position. Going backwards is a caller
 * bug (a decoder that needs it must seek the io and re-init instead). */
int unc_bufin_skip_to(UncBufIn *b, uint32_t abs)
{
    uint32_t at = unc_bufin_tell(b);
    if (abs < at) return UNC_ERR_CORRUPT;
    while (at < abs) {
        uint32_t chunk = abs - at;
        if (b->pos < b->len) {
            uint32_t have = b->len - b->pos;
            if (chunk > have) chunk = have;
            b->pos += chunk;
        } else {
            if (unc_bufin_next(b) < 0) return b->err;
            chunk = 1;
        }
        at += chunk;
    }
    return UNC_OK;
}

/* A UncBufIn over bytes already in memory: the same reader, with the
 * buffer pre-filled and its limit set so a read past the end reports
 * truncation instead of reaching for an io that is not there. Now
 * Compress needs it — it decompresses block-to-block inside RAM and
 * still wants the shared bit reader and canonical-Huffman decoder. */
void unc_bufin_init_mem(UncBufIn *b, const uint8_t *mem, uint32_t len)
{
    b->io = NULL;
    b->ps = NULL;
    b->buf = (uint8_t *)mem;
    b->cap = len;
    b->len = b->full = len;
    b->pos = 0;
    b->lenfed = len;
    b->limit = len;
    b->crypt = NULL;   /* the bytes are already plain: a caller with a
                        * cipher decrypts them before handing them over */
    b->err = UNC_OK;
}

int unc_bufin_next_slow(UncBufIn *b)
{
    int32_t r;
    uint32_t want = b->cap, at = b->lenfed;
    if (b->err != UNC_OK) return -1;   /* sticky */
    if (b->len < b->full) goto slice;
    /* `lenfed` passes `limit` by up to a block's padding (below): the
     * difference is then not a length. */
    if (b->lenfed >= b->limit) want = 0;
    else if (b->limit - b->lenfed < want) want = b->limit - b->lenfed;
    if (want == 0) { b->err = UNC_ERR_TRUNCATED; return -1; }
    if (b->crypt && b->crypt->blocksize > 1) {
        /* A block cipher cannot decrypt half a block, and io->read is
         * allowed to come up short, so fill the buffer rather than take
         * what arrives. At a genuine EOF the tail is padded to the block
         * size, and THE PAD VALUE CANNOT BE OBSERVED — measured
         * 2026-09-27, not reasoned: this path executes 3 times over
         * tools/run_crypt.py's 45 cases, and the suite is byte-for-byte
         * green with the pad changed to 0xA5. Zero is kept because it is
         * what the reference handles use (XADPackItDESHandle memsets the
         * block), but nothing depends on it, so the citation is a note
         * and not a source. */
        uint32_t got = 0, room = want;
        want -= want % b->crypt->blocksize;
        if (want == 0) want = b->crypt->blocksize;
        if (want > b->cap) want = b->cap;
        if (want > room) want = room;   /* the rest of the block is pad */
        while (got < want) {
            int32_t n = b->io->read(b->io->ctx, b->buf + got,
                                    (int32_t)(want - got));
            if (n < 0)  { b->err = UNC_ERR_IO; return -1; }
            if (n == 0) break;
            got += (uint32_t)n;
        }
        if (got == 0) { b->err = UNC_ERR_TRUNCATED; return -1; }
        while (got % b->crypt->blocksize) b->buf[got++] = 0;
        r = (int32_t)got;
    } else {
        r = b->io->read(b->io->ctx, b->buf, (int32_t)want);
        if (r < 0)  { b->err = UNC_ERR_IO; return -1; }
        if (r == 0) { b->err = UNC_ERR_TRUNCATED; return -1; }
    }
    b->full = (uint32_t)r;
    b->len = b->pos = 0;
    if (b->crypt) unc_crypt_apply(b->crypt, b->buf, b->full, at);
slice:
    r = (int32_t)(b->full - b->len);
    if ((uint32_t)r > b->slice) r = (int32_t)b->slice;
    b->len += (uint32_t)r;
    b->lenfed += (uint32_t)r;
    if (b->ps) {
        int e = unc_progress_add(b->ps, (uint32_t)r);
        if (e != UNC_OK) { b->err = e; return -1; }
    }
    return b->buf[b->pos++];
}

/* See unc_internal.h for what this reader does that fmt_uu.c's and
 * fmt_btoa.c's do not: it takes CRLF as one terminator. */
int unc_readline(UncBufIn *in, uint8_t *buf, int32_t cap, int32_t *len,
                 int *eof)
{
    int32_t n = 0;

    for (;;) {
        int c;
        /* What the buffer already holds, scanned in place: a call and a
         * cursor store a byte were a sixth of a MIME attachment's decode,
         * the boundary scan reading every line (tools/m68kprof.py,
         * 2026-11-21). The byte path below takes the refill and EOF. */
        {
            const uint8_t *p;
            uint32_t k, have = unc_bufin_span(in, &p);
            for (k = 0; k < have; k++) {
                uint8_t ch = p[k];
                if (ch == '\n' || ch == '\r') break;
                if (n < cap - 1) buf[n++] = ch;
            }
            unc_bufin_drop(in, k);
        }
        c = unc_bufin_next(in);
        if (c < 0) {
            if (in->err != UNC_ERR_TRUNCATED) return in->err;
            *eof = 1;
            break;
        }
        if (c == '\r') {
            if (unc_bufin_peek(in) == '\n') (void)unc_bufin_next(in);
            break;
        }
        if (c == '\n') break;
        if (n < cap - 1) buf[n++] = (uint8_t)c;
    }
    buf[n] = 0;
    *len = n;
    if (*eof && n == 0) return UNC_ERR_TRUNCATED;
    return UNC_OK;
}

/* ------------------------------------------------------------------ */
/* Sink helpers                                                       */
/* ------------------------------------------------------------------ */

int unc_copy_fork(UncCtx *c, UncFork fork, uint32_t size,
                  uint8_t *buf, uint32_t bufsz)
{
    uint32_t left = size;
    while (left > 0) {
        int32_t want = (int32_t)(left < bufsz ? left : bufsz);
        int32_t r = c->io->read(c->io->ctx, buf, want);
        int e;
        if (r < 0) return UNC_ERR_IO;
        if (r == 0) return UNC_ERR_TRUNCATED;
        if (!c->opt.test_only &&
            c->sink->write(c->sink->ctx, fork, buf, r) < 0)
            return UNC_ERR_SINK;
        left -= (uint32_t)r;
        e = unc_progress_add(&c->ps, (uint32_t)r);
        if (e != UNC_OK) return e;
    }
    return UNC_OK;
}

void unc_fork_out(UncForkOut *o, UncCtx *c, UncFork fork, int write,
                  UncCk ck, uint8_t *buf, uint32_t cap)
{
    o->c = c;
    o->fork = fork;
    o->buf = buf;
    o->cap = cap;
    o->len = 0;
    o->written = 0;
    o->ck = ck;
    o->write = (uint8_t)(write != 0);
    o->split = 0;
    o->crc32 = 0;
    o->dstart = o->dend = o->rstart = o->rend = 0;
    o->delta = o->dacc = o->skip = 0;
    o->skipval = 0;
}

void unc_fork_split(UncForkOut *o, uint32_t dstart, uint32_t dend,
                    uint32_t rstart, uint32_t rend)
{
    o->split = 1;
    o->dstart = dstart;
    o->dend = dend;
    o->rstart = rstart;
    o->rend = rend;
}

/* The part of the staged run that falls inside [start, end), to `fork`. */
static int fork_span(UncForkOut *o, UncFork fork, uint32_t start, uint32_t end)
{
    uint32_t from = o->written, to = o->written + o->len;
    if (from < start) from = start;
    if (to > end) to = end;
    if (from >= to) return UNC_OK;
    if (o->c->sink->write(o->c->sink->ctx, fork,
                          o->buf + (from - o->written),
                          (int32_t)(to - from)) != 0)
        return UNC_ERR_SINK;
    return UNC_OK;
}

int unc_fork_write(UncForkOut *o, const uint8_t *p, uint32_t n)
{
    /* A piece at a time, as much as the buffer holds: one compare a
     * byte where unc_fork_put in a loop was a load, a store and two
     * compares through `o` (12 instructions a byte, 15 % of a StuffIt
     * method 13 run; tools/m68kprof.py, 2026-11-21). The end pointer
     * keeps the copy `move.b (An)+,(Am)+`; a buffer already full at
     * entry copies nothing and is flushed. */
    while (n > 0) {
        uint32_t k = o->cap - o->len;
        uint8_t *d = o->buf + o->len;
        const uint8_t *e;
        if (k > n) k = n;
        n -= k;
        o->len += k;
        e = p + k;
        while (p != e) *d++ = *p++;
        if (o->len == o->cap) {
            int err = unc_fork_flush(o);
            if (err != UNC_OK) return err;
        }
    }
    return UNC_OK;
}

int unc_fork_flush(UncForkOut *o)
{
    int err = UNC_OK;

    if (o->len == 0) return UNC_OK;

    /* An Optimizer's output is turned back into the file here, ahead of
     * the checksum and the sink, so that everything downstream — the
     * CRC, `written`, the split spans — sees the restored bytes and
     * nothing else has to know. Source: the modules' own 'DCMP'
     * resources, disassembled (FORMATS.md, *What an Optimizer did to
     * the fork*). */
    if (o->skip) {
        uint32_t n = o->skip < o->len ? o->skip : o->len, i;
        for (i = 0; i < n; i++)
            o->skipval = (o->skipval << 8) | o->buf[i];
        o->len -= n;
        o->skip = (uint8_t)(o->skip - n);
        for (i = 0; i < o->len; i++) o->buf[i] = o->buf[i + n];
        if (o->len == 0) return UNC_OK;
    }
    if (o->delta) {
        uint32_t i;
        uint8_t a = o->dacc;
        for (i = 0; i < o->len; i++) {
            a = (uint8_t)(a + o->buf[i]);
            o->buf[i] = a;
        }
        o->dacc = a;
    }

    /* The checksum is over what was DECODED, so it is taken whether or
     * not the bytes are written: a test-only run and a password
     * candidate are both graded by it. */
    if (o->ck) o->crc32 = o->ck(o->crc32, o->buf, (int32_t)o->len);

    if (o->write) {
        if (o->split) {
            err = fork_span(o, UNC_FORK_DATA, o->dstart, o->dend);
            if (err == UNC_OK)
                err = fork_span(o, UNC_FORK_RSRC, o->rstart, o->rend);
        } else if (o->c->sink->write(o->c->sink->ctx, o->fork, o->buf,
                                     (int32_t)o->len) < 0) {
            err = UNC_ERR_SINK;
        }
    }

    o->written += o->len;
    o->len = 0;
    return err;
}

/* ------------------------------------------------------------------ */
/* A folder path being walked                                         */
/* ------------------------------------------------------------------ */

/* Where the component that ends at `n` begins, in a '/'-joined path: the
 * byte after the last separator before it, or 0. This scan is what makes
 * a stack of per-level lengths unnecessary, and it is exact rather than
 * a guess — a '/' inside a component is swapped to ':' on the way in, by
 * this file's own push and leaf, so every '/' here is one the walker
 * wrote. */
static uint32_t path_back(const uint8_t *buf, uint32_t n)
{
    while (n > 0) {
        n--;
        if (buf[n] == '/') return n;
    }
    return 0;
}

void unc_path_init(UncPath *p, struct UncCtx *c)
{
    p->len = 0;
    p->depth = 0;
    p->truncdepth = 0;
    p->lost = 0;
    p->c = c;
    /* The host's buffer if it can hold more of a path than ours can.
     * Two bytes is the smallest one that holds anything at all. */
    if (c && c->opt.long_name && c->opt.long_name_cap > UNC_NAME_MAX + 1u) {
        p->w = c->opt.long_name;
        p->wcap = c->opt.long_name_cap;
    } else {
        p->w = p->buf;
        p->wcap = UNC_NAME_MAX + 1u;
    }
    p->w[0] = 0;
}

int unc_path_push(UncPath *p, const uint8_t *name, uint32_t nlen)
{
    uint32_t i, room = p->wcap - 1u;         /* keep one for the NUL */
    /* No room for even the separator this level needs — or an outer
     * level already had none. Leave the path alone and COUNT it, so the
     * pop this descent will be matched by undoes the omission instead of
     * a level that was really pushed.
     *
     * Or UNC_PATH_DEPTH_MAX levels are open, which the string does not
     * prevent: a host's 64 KB buffer has room for more, and an empty
     * name on an empty path costs no byte at all (unc_internal.h). */
    if (p->lost || (p->len && p->len >= room) ||
        p->depth >= UNC_PATH_DEPTH_MAX) {
        p->lost++;
        if (!p->truncdepth) p->truncdepth = p->depth + p->lost;
        return UNC_ERR_TRUNCATED;
    }
    if (p->len) p->w[p->len++] = '/';
    p->depth++;
    for (i = 0; i < nlen && p->len < room; i++) {
        uint8_t ch = name[i];
        p->w[p->len++] = (uint8_t)(ch == '/' ? ':' : ch);
    }
    if (i < nlen && !p->truncdepth) p->truncdepth = p->depth;
    p->w[p->len] = 0;
    return UNC_OK;
}

void unc_path_pop(UncPath *p)
{
    if (p->lost) { p->lost--; return; }      /* undo an omitted push */
    if (p->depth > 0) {
        p->len = (uint16_t)path_back(p->w, p->len);
        p->depth--;
        p->w[p->len] = 0;
    }
    if (p->truncdepth > p->depth) p->truncdepth = 0;
}

void unc_path_leaf(const UncPath *p, UncEntryInfo *e,
                   const uint8_t *name, uint32_t nlen)
{
    uint8_t full[UNC_NAME_MAX + 1];
    uint32_t n = p->len, i, want;

    /* What the entry is REPORTED at: the path, cut to UNC_NAME_MAX. */
    if (n > UNC_NAME_MAX) n = UNC_NAME_MAX;
    for (i = 0; i < n; i++) full[i] = p->w[i];
    if (n && n < UNC_NAME_MAX) full[n++] = '/';
    for (i = 0; i < nlen && n < UNC_NAME_MAX; i++) {
        uint8_t ch = name[i];
        full[n++] = (uint8_t)(ch == '/' ? ':' : ch);
    }
    unc_entry_set_path(e, full, n);

    if (i < nlen || p->truncdepth) {
        e->name_truncated = 1;
        /* And what it IS. Where the host offered a buffer the walk has
         * been building the whole path in it all along, so finishing it
         * with this leaf is an append and a NUL — there is no second
         * length to have kept in step, which is what the two stacks and
         * the depth limit that bounded them were for.
         *
         * Where it offered none the path stopped at UNC_NAME_MAX and
         * what did not fit was never counted, so the length is reported
         * as 0: the documented "the format cannot say" (macextract.h),
         * which is what it is. Counting past the end of a buffer nobody
         * can read is a number no host here has ever asked for — the
         * CLI offers 64 KB and the Macintosh shell reads no length. */
        want = (uint32_t)p->len + (p->len ? 1u : 0u) + nlen;
        if (p->lost || p->w == p->buf || want >= p->wcap) {
            e->name_full_len = 0;
            return;
        }
        for (i = 0; i < nlen; i++) {
            uint8_t ch = name[i];
            p->w[p->len + (p->len ? 1u : 0u) + i] =
                (uint8_t)(ch == '/' ? ':' : ch);
        }
        if (p->len) p->w[p->len] = '/';
        p->w[want] = 0;
        e->name_full_len = (uint16_t)(want > 65535u ? 65535u : want);
        e->name_truncated = 2;
    }
}
