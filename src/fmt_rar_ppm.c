/* fmt_rar_ppm.c — PPMd variant H (Dmitry Shkarin, 2001), as RAR 3's blocks of
 * text use it. An image of its own, called a run of bytes at a time.
 *
 * The model is a tree of contexts in one arena, everything in it a multiple
 * of twelve bytes and every link an offset. The archive names the arena's
 * size and the model starts afresh when that is full, so the size is part of
 * the format: a smaller one would start afresh too soon, and what follows
 * would be noise. But most members never fill it. Where the memory named is
 * not to be had, what is to be had is taken, laid out the same way, and the
 * member is refused at the moment the two would part (`tight`).
 *
 * Written from docs/formats/rar.md, *PPMd*, which says where each fact was
 * read.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_rar_priv.h"

#define PP_UNIT  12u
#define PP_SIZES 38             /* block sizes, in units: 1..4 by 1, to 12
                                 * by 2, to 24 by 3, to 128 by 4 */
#define PP_MAXFREQ 124
#define PP_LEAST 0x10000u       /* an arena smaller than this is no use */

typedef struct PpState {        /* a byte, and where it leads */
    uint8_t  sym, freq;
    uint16_t hi, lo;            /* an offset: the text, or a context */
} PpState;

typedef struct PpContext {
    uint8_t last, zero;         /* states less one */
    union {
        struct { uint16_t sum, hi, lo; } many;  /* frequencies; the states */
        PpState one;                            /* a context of one state */
    } u;
    uint16_t shi, slo;          /* the context one shorter */
} PpContext;

typedef struct PpFree {         /* a free block while they are joined */
    uint16_t stamp, units;
    uint32_t next, prev;
} PpFree;

typedef union PpUnit {          /* twelve bytes, whichever they are: what is
                                 * read as another type goes through this */
    uint32_t  l[3];
    PpState   s[2];
    PpContext c;
    PpFree    f;
} PpUnit;

typedef struct PpSee { uint16_t sum; uint8_t shift, count; } PpSee;

typedef struct RarPpm {
    uint8_t *mem;
    uint32_t size;              /* of the arena; `tight`: less than named */
    uint32_t named;
    uint32_t text, units, low, high;
    uint32_t list[PP_SIZES];
    uint8_t  units_of[PP_SIZES], size_of[128];
    uint8_t  glue, tight, shortof;
    uint8_t  order, prev, escape, masked, high8, initesc;
    int32_t  fall, run, run0;
    uint32_t low32, code, range;
    int      err;
    uint32_t min, max;          /* contexts */
    PpState *found;
    uint8_t  mask[256];
    PpSee    see[25][16], none;
    uint8_t  see_of[256];
    uint16_t bin[128][64];
} RarPpm;

#define PP_CTX(p, o)   ((PpContext *)(void *)((p)->mem + (o)))
#define PP_STATE(p, o) ((PpState *)(void *)((p)->mem + (o)))
#define PP_NEXT(s)     ((uint32_t)(s)->hi << 16 | (s)->lo)
#define PP_STATES(c)   ((uint32_t)(c)->u.many.hi << 16 | (c)->u.many.lo)
#define PP_SHORTER(c)  ((uint32_t)(c)->shi << 16 | (c)->slo)

static UNC_INLINE void pp_lead(PpState *s, uint32_t o)
{
    s->hi = (uint16_t)(o >> 16);
    s->lo = (uint16_t)o;
}

static UNC_INLINE void pp_states(PpContext *c, uint32_t o)
{
    c->u.many.hi = (uint16_t)(o >> 16);
    c->u.many.lo = (uint16_t)o;
}

/* ------------------------------------------------------------------ */
/* The arena                                                           */
/* ------------------------------------------------------------------ */

/* A free block's first long is the next of its size. Offset 0 is the text's
 * first byte and no block, so it ends a list. */
static UNC_INLINE PpUnit *pp_unit(RarPpm *p, uint32_t o)
{
    return (PpUnit *)(void *)(p->mem + o);
}

static void pp_give(RarPpm *p, uint32_t o, int i)
{
    pp_unit(p, o)->l[0] = p->list[i];
    p->list[i] = o;
}

static uint32_t pp_take(RarPpm *p, int i)
{
    uint32_t o = p->list[i];
    p->list[i] = pp_unit(p, o)->l[0];
    return o;
}

/* A block of size `from` cut to size `to`, the rest given back in one piece
 * or two. */
static void pp_cut(RarPpm *p, uint32_t o, int from, int to)
{
    int n = p->units_of[from] - p->units_of[to], i = p->size_of[n - 1];
    o += p->units_of[to] * PP_UNIT;
    if (p->units_of[i] != n) {
        i--;
        pp_give(p, o, i);
        o += p->units_of[i] * PP_UNIT;
        n -= p->units_of[i];
        i = p->size_of[n - 1];
    }
    pp_give(p, o, i);
}

#define PP_FREE(p, o) (&pp_unit(p, o)->f)

/* Every free block into one list, neighbours joined, and out again. `head`
 * stands for the list's end; it lies behind the arena. */
static void pp_join(RarPpm *p)
{
    uint32_t head = p->size, o, q;
    PpFree *h = PP_FREE(p, head + PP_UNIT), *f, *g;
    int i;

    if (p->low != p->high) p->mem[p->low] = 0;
    PP_FREE(p, head)->stamp = 0;        /* no block starts at the end */
    head += PP_UNIT;
    h->stamp = 0;
    h->next = h->prev = head;
    for (i = 0; i < PP_SIZES; i++)
        while (p->list[i]) {
            o = pp_take(p, i);
            f = PP_FREE(p, o);
            f->prev = head;
            f->next = h->next;
            PP_FREE(p, h->next)->prev = o;
            h->next = o;
            f->stamp = 0xFFFF;
            f->units = p->units_of[i];
        }
    for (o = h->next; o != head; o = f->next) {
        f = PP_FREE(p, o);
        for (;;) {
            q = o + f->units * PP_UNIT;
            g = PP_FREE(p, q);
            if (g->stamp != 0xFFFF || (uint32_t)f->units + g->units >= 0x10000u)
                break;
            PP_FREE(p, g->prev)->next = g->next;
            PP_FREE(p, g->next)->prev = g->prev;
            f->units = (uint16_t)(f->units + g->units);
        }
    }
    while ((o = h->next) != head) {
        int n;
        f = PP_FREE(p, o);
        h->next = f->next;
        PP_FREE(p, f->next)->prev = head;
        for (n = f->units; n > 128; n -= 128, o += 128 * PP_UNIT)
            pp_give(p, o, PP_SIZES - 1);
        i = p->size_of[n - 1];
        if (p->units_of[i] != n) {
            int k;
            i--;
            k = n - p->units_of[i];
            pp_give(p, o + (uint32_t)(n - k) * PP_UNIT, k - 1);
        }
        pp_give(p, o, i);
    }
}

/* A block of size `i` when there is none ready: 0 when the arena is full. */
static uint32_t pp_find(RarPpm *p, int i)
{
    uint32_t n = p->units_of[i] * PP_UNIT;
    int k;

    if (p->tight) {             /* a whole arena would still have had room */
        p->shortof = 1;
        return 0;
    }
    if (p->glue == 0) {
        p->glue = 255;
        pp_join(p);
        if (p->list[i]) return pp_take(p, i);
    }
    for (k = i + 1; k < PP_SIZES; k++)
        if (p->list[k]) {
            uint32_t o = pp_take(p, k);
            pp_cut(p, o, k, i);
            return o;
        }
    p->glue--;
    if (p->units - p->text > n) return p->units -= n;
    return 0;
}

static uint32_t pp_units(RarPpm *p, int n)
{
    int i = p->size_of[n - 1];
    uint32_t o = p->low, size = p->units_of[i] * PP_UNIT;
    if (p->list[i]) return pp_take(p, i);
    if (size <= p->high - o) {
        p->low += size;
        return o;
    }
    return pp_find(p, i);
}

static uint32_t pp_context(RarPpm *p)
{
    if (p->high != p->low) return p->high -= PP_UNIT;
    if (p->list[0]) return pp_take(p, 0);
    return pp_find(p, 0);
}

static UNC_NOINLINE void pp_move(RarPpm *p, uint32_t to, uint32_t from, int units)
{
    PpUnit *d = pp_unit(p, to);
    const PpUnit *s = pp_unit(p, from);
    for (; units; units--, d++, s++) {
        d->l[0] = s->l[0];
        d->l[1] = s->l[1];
        d->l[2] = s->l[2];
    }
}

/* ------------------------------------------------------------------ */
/* The model                                                           */
/* ------------------------------------------------------------------ */

static void pp_restart(RarPpm *p)
{
    static const uint16_t first[8] = { 0x3CDD, 0x1F3F, 0x59BF, 0x48F3,
                                       0x64A1, 0x5ABC, 0x6632, 0x6051 };
    PpContext *c;
    PpState *s;
    uint32_t o;
    int i, k, m;

    for (i = 0; i < PP_SIZES; i++) p->list[i] = 0;
    p->text = 0;                /* a link into it is one past a byte: never 0 */
    p->high = p->size;
    p->low = p->units = p->size - PP_UNIT * (p->size / 8 / PP_UNIT * 7);
    p->glue = 0;
    for (i = 0; i < 256; i++) p->mask[i] = 0;
    p->prev = 0;
    p->fall = p->order;
    p->run = p->run0 = -(p->order < 12 ? p->order : 12) - 1;
    p->min = p->max = o = pp_context(p);
    c = PP_CTX(p, o);
    c->last = 255;
    c->zero = 0;
    c->shi = c->slo = 0;
    c->u.many.sum = 257;
    o = pp_units(p, 128);
    pp_states(c, o);
    s = p->found = PP_STATE(p, o);
    for (i = 0; i < 256; i++, s++) {
        s->sym = (uint8_t)i;
        s->freq = 1;
        s->hi = s->lo = 0;
    }
    for (i = 0; i < 128; i++)
        for (k = 0; k < 8; k++)
            for (m = 0; m < 64; m += 8)
                p->bin[i][k + m] = (uint16_t)(0x4000 - first[k] / (i + 2));
    for (i = 0; i < 25; i++)
        for (k = 0; k < 16; k++) {
            p->see[i][k].shift = 3;
            p->see[i][k].sum = (uint16_t)((5 * i + 10) << 3);
            p->see[i][k].count = 4;
        }
}

static void pp_swap(PpState *a, PpState *b)
{
    PpState t = *a;
    *a = *b;
    *b = t;
}

/* The state of `sym`, which is there. */
static UNC_INLINE PpState *pp_of(PpState *s, uint8_t sym)
{
    while (s->sym != sym) s++;
    return s;
}

/* Frequencies past the limit: all halved, the order kept, those at nothing
 * dropped. */
static UNC_NOINLINE void pp_rescale(RarPpm *p, PpContext *c)
{
    PpState *s = PP_STATE(p, PP_STATES(c)), t;
    int n = c->last + 1, i, j, esc, add = p->fall != 0, sum = 0;

    p->found->freq = (uint8_t)(p->found->freq + 4);
    esc = c->u.many.sum + 4;
    for (i = 0; i < n; i++) {
        esc -= s[i].freq;
        s[i].freq = (uint8_t)((s[i].freq + add) >> 1);
        sum += s[i].freq;
        if (i && s[i].freq > s[i - 1].freq) {
            t = s[i];
            for (j = i; j > 0 && t.freq > s[j - 1].freq; j--) s[j] = s[j - 1];
            s[j] = t;
        }
    }
    if (s[n - 1].freq == 0) {
        int none = 1, a, b;
        uint32_t o = PP_STATES(c);
        while (none < n && s[n - 1 - none].freq == 0) none++;
        esc += none;
        c->last = (uint8_t)(c->last - none);
        a = (n + 1) >> 1;
        if (c->last == 0) {
            t = s[0];
            do {
                t.freq = (uint8_t)((t.freq + 1) >> 1);
                esc >>= 1;
            } while (esc > 1);
            pp_give(p, o, p->size_of[a - 1]);
            c->u.one = t;
            p->found = &c->u.one;
            return;
        }
        b = (c->last + 2) >> 1;
        if (a != b) {
            int from = p->size_of[a - 1], to = p->size_of[b - 1];
            if (from != to) {
                if (p->list[to]) {
                    uint32_t q = pp_take(p, to);
                    pp_move(p, q, o, b);
                    pp_give(p, o, from);
                    pp_states(c, q);
                } else {
                    pp_cut(p, o, from, to);
                }
            }
        }
    }
    c->u.many.sum = (uint16_t)(sum + ((esc + 1) >> 1));
    p->found = PP_STATE(p, PP_STATES(c));
}

/* The contexts the byte just decoded leads to, one for each shorter context
 * whose state still leads into the text. 0: no room. */
static UNC_NOINLINE uint32_t pp_successors(RarPpm *p, int skip, PpState *s)
{
    PpState *list[64], up;
    uint32_t o = p->min, branch = PP_NEXT(p->found);
    PpContext *c = PP_CTX(p, o);
    uint8_t sym = p->found->sym;
    int n = 0;

    if (!skip) list[n++] = p->found;
    if (skip || PP_SHORTER(c)) {
        for (;;) {
            o = PP_SHORTER(c);
            c = PP_CTX(p, o);
            if (!s) s = c->last ? pp_of(PP_STATE(p, PP_STATES(c)), sym)
                                : &c->u.one;
            if (PP_NEXT(s) != branch) {
                o = PP_NEXT(s);
                c = PP_CTX(p, o);
                break;
            }
            if (n == 64) return 0;      /* an order is 63 at most */
            list[n++] = s;
            s = NULL;
            if (!PP_SHORTER(c)) break;
        }
    }
    if (n == 0) return o;
    up.sym = p->mem[branch];
    pp_lead(&up, branch + 1);
    if (c->last) {
        int cf, rest;
        s = pp_of(PP_STATE(p, PP_STATES(c)), up.sym);
        cf = s->freq - 1;
        rest = c->u.many.sum - c->last - 1 - cf;
        up.freq = (uint8_t)(1 + (2 * cf <= rest ? 5 * cf > rest
                                 : (2 * cf + 3 * rest - 1) / (2 * rest)));
    } else {
        up.freq = c->u.one.freq;
    }
    while (n--) {
        uint32_t q = pp_context(p);
        if (!q) return 0;
        c = PP_CTX(p, q);
        c->last = c->zero = 0;
        c->u.one = up;
        c->shi = (uint16_t)(o >> 16);
        c->slo = (uint16_t)o;
        pp_lead(list[n], q);
        o = q;
    }
    return o;
}

/* The byte decoded, put into every context from the longest down to the one
 * it was found in. */
static UNC_NOINLINE void pp_update(RarPpm *p)
{
    PpState f = *p->found, *s = NULL;
    PpContext *m = PP_CTX(p, p->min), *c;
    uint32_t next = PP_NEXT(&f), lead, o;
    int n, rest;

    if (f.freq < PP_MAXFREQ / 4 && PP_SHORTER(m)) {
        c = PP_CTX(p, PP_SHORTER(m));
        if (c->last) {
            s = PP_STATE(p, PP_STATES(c));
            if (s->sym != f.sym) {
                s = pp_of(s, f.sym);
                if (s[0].freq >= s[-1].freq) {
                    pp_swap(&s[0], &s[-1]);
                    s--;
                }
            }
            if (s->freq < PP_MAXFREQ - 9) {
                s->freq = (uint8_t)(s->freq + 2);
                c->u.many.sum = (uint16_t)(c->u.many.sum + 2);
            }
        } else {
            s = &c->u.one;
            if (s->freq < 32) s->freq++;
        }
    }
    if (p->fall == 0) {
        o = pp_successors(p, 1, s);
        if (!o) goto full;
        p->min = p->max = o;
        pp_lead(p->found, o);
        return;
    }
    p->mem[p->text++] = f.sym;
    lead = p->text;
    if (p->text >= p->units) {
        if (p->tight) p->shortof = 1;
        goto full;
    }
    if (next) {
        if (next <= p->text) {
            next = pp_successors(p, 0, s);
            if (!next) goto full;
        }
        if (--p->fall == 0) {
            lead = next;
            if (p->max != p->min) p->text--;
        }
    } else {
        pp_lead(p->found, lead);
        next = p->min;
    }
    n = m->last + 1;
    /* A context of one state is only ever the longest: the loop is empty. */
    rest = m->u.many.sum - n - (f.freq - 1);
    for (o = p->max; o != p->min; o = PP_SHORTER(c)) {
        uint32_t cf, sf;
        int k, freq;
        c = PP_CTX(p, o);
        k = c->last + 1;
        if (k != 1) {
            if (!(k & 1)) {
                int a = p->size_of[(k >> 1) - 1], b = p->size_of[k >> 1];
                if (a != b) {
                    uint32_t from = PP_STATES(c), q = pp_units(p, (k >> 1) + 1);
                    if (!q) goto full;
                    pp_move(p, q, from, k >> 1);
                    pp_give(p, from, a);
                    pp_states(c, q);
                }
            }
            if (4 * k <= n && c->u.many.sum <= 8 * k)
                c->u.many.sum = (uint16_t)(c->u.many.sum + 2);
            if (2 * k < n) c->u.many.sum++;
        } else {
            uint32_t q = pp_units(p, 1);
            if (!q) goto full;
            s = PP_STATE(p, q);
            *s = c->u.one;
            pp_states(c, q);
            s->freq = (uint8_t)(s->freq < PP_MAXFREQ / 4 - 1 ? s->freq * 2
                                                              : PP_MAXFREQ - 4);
            c->u.many.sum = (uint16_t)(s->freq + p->initesc + (n > 3));
        }
        cf = 2u * f.freq * (c->u.many.sum + 6u);
        sf = (uint32_t)rest + c->u.many.sum;
        if (cf < 6 * sf) {
            freq = 1 + (cf > sf) + (cf >= 4 * sf);
            c->u.many.sum = (uint16_t)(c->u.many.sum + 3);
        } else {
            freq = 4 + (cf >= 9 * sf) + (cf >= 12 * sf) + (cf >= 15 * sf);
            c->u.many.sum = (uint16_t)(c->u.many.sum + freq);
        }
        s = PP_STATE(p, PP_STATES(c)) + k;
        s->sym = f.sym;
        s->freq = (uint8_t)freq;
        pp_lead(s, lead);
        c->last = (uint8_t)k;
    }
    p->max = p->min = next;
    return;
full:
    if (p->shortof) { p->err = UNC_ERR_MEM; return; }
    pp_restart(p);
    p->escape = 0;
}

/* ------------------------------------------------------------------ */
/* The coder                                                           */
/* ------------------------------------------------------------------ */

static int pp_byte(RarPpm *p, UncBitIn *bi)
{
    int32_t v = unc_bitin_bits(bi, 8);
    if (v < 0) { p->err = bi->err; return 0; }
    return (int)v;
}

/* `n` of the range's parts, from the `from`th. */
static UNC_NOINLINE void pp_narrow(RarPpm *p, UncBitIn *bi, uint32_t from, uint32_t n)
{
    uint32_t low = p->low32 + p->range * from, range = p->range * n;
    while (!p->err) {
        if ((low ^ (low + range)) >= 0x1000000u) {
            if (range >= 0x8000u) break;
            range = (0u - low) & 0x7FFFu;
        }
        p->code = p->code << 8 | (uint32_t)pp_byte(p, bi);
        range <<= 8;
        low <<= 8;
    }
    p->low32 = low;
    p->range = range;
}

/* The place in a range of `n` parts. */
static UNC_INLINE uint32_t pp_place(RarPpm *p, uint32_t n)
{
    if ((p->range /= n) == 0) { p->err = UNC_ERR_CORRUPT; return 0; }
    return (p->code - p->low32) / p->range;
}

/* A context of one state: it, or not. */
static void pp_binary(RarPpm *p, UncBitIn *bi, PpContext *c)
{
    static const uint8_t escapes[16] = { 25, 14, 9, 7, 5, 5, 4, 4, 4, 3, 3, 3,
                                         2, 2, 2, 2 };
    PpState *s = &c->u.one;
    int last = PP_CTX(p, PP_SHORTER(c))->last;
    uint16_t *b;
    uint32_t v;

    p->high8 = p->found->sym >= 0x40 ? 8 : 0;
    b = &p->bin[(s->freq - 1) & 127]
               [p->prev + (last < 2 ? 2 * last : last < 11 ? 4 : 6) + p->high8 +
                (s->sym >= 0x40 ? 16 : 0) + ((p->run >> 26) & 0x20)];
    v = *b;
    p->range >>= 14;
    if (p->range == 0) { p->err = UNC_ERR_CORRUPT; return; }
    if ((p->code - p->low32) / p->range < v) {
        pp_narrow(p, bi, 0, v);
        *b = (uint16_t)(v + 128 - ((v + 32) >> 7));
        p->prev = 1;
        p->run++;
        p->found = s;
        if (s->freq < 128) s->freq++;
    } else {
        pp_narrow(p, bi, v, 0x4000u - v);
        v -= (v + 32) >> 7;
        *b = (uint16_t)v;
        p->initesc = escapes[(v >> 10) & 15];
        p->prev = 0;
        p->found = NULL;
        p->masked = 0;
        p->mask[s->sym] = p->escape;
    }
}

static void pp_first(RarPpm *p, UncBitIn *bi, PpContext *c)
{
    PpState *s = PP_STATE(p, PP_STATES(c));
    uint32_t sum = c->u.many.sum, at, to = s->freq;
    int i, n = c->last;

    if (sum == 0) { p->err = UNC_ERR_CORRUPT; return; }
    at = pp_place(p, sum);
    if (p->err) return;
    p->prev = 0;
    if (at < to) {
        pp_narrow(p, bi, 0, to);
        if (2 * to > sum) { p->prev = 1; p->run++; }
        s->freq = (uint8_t)(to + 4);
        c->u.many.sum = (uint16_t)(sum + 4);
        p->found = s;
        if (to + 4 > PP_MAXFREQ) pp_rescale(p, c);
        return;
    }
    for (i = n; i; i--) {
        uint32_t from = to;
        s++;
        to += s->freq;
        if (at < to) {
            pp_narrow(p, bi, from, s->freq);
            s->freq = (uint8_t)(s->freq + 4);
            c->u.many.sum = (uint16_t)(sum + 4);
            if (s[0].freq > s[-1].freq) {
                pp_swap(&s[0], &s[-1]);
                p->found = --s;
                if (s->freq > PP_MAXFREQ) pp_rescale(p, c);
            } else {
                p->found = s;
            }
            return;
        }
    }
    if (at >= sum || to > sum) { p->err = UNC_ERR_CORRUPT; return; }
    p->high8 = p->found->sym >= 0x40 ? 8 : 0;
    pp_narrow(p, bi, to, sum - to);
    p->masked = c->last;
    p->found = NULL;
    for (i = 0; i <= n; i++, s--) p->mask[s->sym] = p->escape;
}

/* A shorter context, the bytes the longer ones have left out of it. */
static UNC_NOINLINE void pp_second(RarPpm *p, UncBitIn *bi, PpContext *c)
{
    PpState *s = PP_STATE(p, PP_STATES(c)), *q;
    PpSee *see = &p->none;
    uint32_t esc = 1, sum = 0, at, to;
    int last = c->last, n = last - p->masked, i;

    if (last != 255) {
        PpContext *d = PP_CTX(p, PP_SHORTER(c));
        see = &p->see[p->see_of[n - 1]]
                     [(n < d->last - last) + 2 * (c->u.many.sum < 11 * (last + 1)) +
                      4 * (p->masked + 1 > n) + p->high8];
        esc = (uint32_t)see->sum >> see->shift;
        see->sum = (uint16_t)(see->sum - esc);
        if (esc == 0) esc = 1;
    }
    for (i = 0, q = s; i < n; q++)
        if (p->mask[q->sym] != p->escape) { sum += q->freq; i++; }
    at = pp_place(p, sum + esc);
    if (p->err) return;
    if (at < sum) {
        for (to = 0, q = s; ; q++) {
            if (p->mask[q->sym] == p->escape) continue;
            to += q->freq;
            if (at < to) break;
        }
        pp_narrow(p, bi, to - q->freq, q->freq);
        if (see->shift < 7 && --see->count == 0) {
            see->sum = (uint16_t)(see->sum * 2);
            see->count = (uint8_t)(3 << see->shift);
            see->shift++;
        }
        p->found = q;
        q->freq = (uint8_t)(q->freq + 4);
        c->u.many.sum = (uint16_t)(c->u.many.sum + 4);
        if (q->freq > PP_MAXFREQ) pp_rescale(p, c);
        p->escape++;
        p->run = p->run0;
        return;
    }
    if (at >= sum + esc) { p->err = UNC_ERR_CORRUPT; return; }
    pp_narrow(p, bi, sum, esc);
    see->sum = (uint16_t)(see->sum + sum + esc);
    p->masked = c->last;
    for (i = 0, q = s; i < n; q++)
        if (p->mask[q->sym] != p->escape) { p->mask[q->sym] = p->escape; i++; }
}

/* The next byte, or -1: an error (`err`), or an escape out of everything. */
static int pp_next(RarPpm *p, UncBitIn *bi)
{
    PpContext *c = PP_CTX(p, p->min);
    int sym, i;

    if (p->err) return -1;
    if (c->last) pp_first(p, bi, c);
    else pp_binary(p, bi, c);
    while (!p->err && !p->found) {
        do {
            uint32_t o = PP_SHORTER(c);
            p->fall++;
            if (!o) { p->err = UNC_ERR_CORRUPT; return -1; }
            p->min = o;
            c = PP_CTX(p, o);
        } while (c->last == p->masked);
        pp_second(p, bi, c);
    }
    if (p->err) return -1;
    sym = p->found->sym;
    if (p->fall == 0 && PP_NEXT(p->found) > p->text) {
        p->min = p->max = PP_NEXT(p->found);
    } else {
        pp_update(p);
        if (p->escape == 0) {
            p->escape = 1;
            for (i = 0; i < 256; i++) p->mask[i] = 0;
        }
    }
    return sym;
}

/* ------------------------------------------------------------------ */
/* What RAR 3's method asks                                            */
/* ------------------------------------------------------------------ */

/* The arena: what is named, or the most there is of it. Its links are longs
 * from its start and its blocks 12 bytes from its end, so both are whole
 * longs; behind it the end's mark and the joined list's head. Where it is less
 * than named and there are comments to come, a comment's decoder has to fit
 * beside it (the maintainer, 2026-12-31): if it does not, the arena gives up
 * that much and no more, since a file may fail for want of it. */
static uint8_t *pp_most(RarLz *z, uint32_t n)
{
    return (uint8_t *)unc_alloc(z->al, n + 2 * PP_UNIT);
}

static int pp_arena(RarLz *z, RarPpm *p, uint32_t mb)
{
    uint32_t want = mb << 20, spare;
    uint8_t *q;
    if (p->mem && p->named == want && !p->tight) return UNC_OK;
    unc_free(z->al, p->mem);
    p->mem = z->m3->arena = NULL;
    p->named = want;
    for (p->size = want; p->size >= PP_LEAST; ) {
        p->mem = pp_most(z, p->size);
        if (p->mem) {
            if (p->size != want && z->spare && (spare = z->spare(z->host)) != 0) {
                q = (uint8_t *)unc_alloc(z->al, spare);
                unc_free(z->al, q);
                if (!q && p->size >= PP_LEAST + spare) {
                    unc_free(z->al, p->mem);
                    q = pp_most(z, p->size - spare);
                    if (q) p->size -= spare;
                    p->mem = q ? q : pp_most(z, p->size);
                    if (!p->mem) break;
                }
            }
            z->m3->arena = p->mem;
            p->tight = p->size != want;
            return UNC_OK;
        }
        p->size -= p->size >> (p->size > 0x100000u ? 1 : 3);
        p->size &= ~3u;
    }
    p->named = 0;
    return UNC_ERR_MEM;
}

int unc_rar_ppm_open(RarLz *z, int order, uint32_t mb)
{
    RarPpm *p = z->m3->model;
    int i, m, k, step, err;

    if (order == 0 && (!p || p->order == 0)) return UNC_ERR_CORRUPT;
    if (!p) {
        p = (RarPpm *)unc_alloc(z->al, (uint32_t)sizeof *p);
        if (!p) return UNC_ERR_MEM;
        z->m3->model = p;
        p->mem = NULL;
        p->named = 0;
        for (i = 0, k = 1; i < PP_SIZES; i++) {
            p->units_of[i] = (uint8_t)k;
            k += i < 3 ? 1 : i < 7 ? 2 : i < 11 ? 3 : 4;
        }
        for (i = k = 0; k < 128; k++) {
            if (p->units_of[i] < k + 1) i++;
            p->size_of[k] = (uint8_t)i;
        }
        for (i = 0; i < 3; i++) p->see_of[i] = (uint8_t)i;
        for (m = 3, k = step = 1; i < 256; i++) {
            p->see_of[i] = (uint8_t)m;
            if (--k == 0) { m++; k = ++step; }
        }
    }
    p->err = UNC_OK;
    p->low32 = p->code = 0;
    p->range = 0xFFFFFFFFu;
    for (i = 0; i < 4; i++)
        p->code = p->code << 8 | (uint32_t)pp_byte(p, &z->bi);
    if (p->err) return p->err;
    if (order) {
        p->order = 0;
        if ((err = pp_arena(z, p, mb)) != UNC_OK) return err;
        p->order = (uint8_t)order;
        p->shortof = 0;
        p->escape = 1;
        p->none.sum = 0;
        p->none.shift = 7;
        p->none.count = 0;
        pp_restart(p);
    }
    return UNC_OK;
}

int unc_rar_ppm_byte(RarLz *z)
{
    RarPpm *p = z->m3->model;
    int v = pp_next(p, &z->bi);
    if (v < 0) z->bi.err = p->err;
    return v;
}

int unc_rar_ppm_run(RarLz *z, uint32_t goal, int escape)
{
    RarPpm *p = z->m3->model;
    UncBitIn *bi = &z->bi;
    int full = 0, wait = 64;

    while (z->pos != goal) {
        uint32_t back, n;
        int v, i;
        /* After a byte, not before: a window that waits for a filter's whole
         * stretch stays more than half full. */
        if (full) return RARP_FULL;
        /* 512 B of input can be nine seconds of a Mac Plus here, so progress
         * is told by the symbol too. */
        if (--wait == 0) {
            wait = 64;
            if (z->in.ps) {
                z->in.ps->since_tick = UNC_PROGRESS_STEP;
                if ((v = unc_progress_add(z->in.ps, 0)) != UNC_OK) return v;
            }
        }
        full = RAR_FULL(z);
        if ((v = pp_next(p, bi)) < 0) return p->err;
        if (v != escape) { RAR_PUT(z, v); continue; }
        if ((v = pp_next(p, bi)) < 0) return p->err;
        if (v == 0 || v == 2 || v == 3) return RARP_ESCAPE + v;
        if (v != 4 && v != 5) { RAR_PUT(z, escape); continue; }
        back = 0;
        for (i = v == 4 ? 3 : 0; i; i--) {
            int b = pp_next(p, bi);
            if (b < 0) return p->err;
            back = back << 8 | (uint32_t)b;
        }
        if ((i = pp_next(p, bi)) < 0) return p->err;
        n = (uint32_t)i + (v == 4 ? 32u : 4u);
        back = v == 4 ? back + 2 : 1;
        if ((i = unc_rar_copy(z, back, n)) != UNC_OK) return i;
    }
    return RARP_GOAL;
}
