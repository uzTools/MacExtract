/* ovl_sittrack.c — which of StuffIt's methods a file uses, read off the
 * bytes an envelope writes it as.
 *
 * A StuffIt archive inside an envelope (.sit.hqx, .sit.bin, ...) is written
 * to disk by the envelope's layer and read as a layer of its own. The
 * release before that layer gives back the method images the archive does
 * not use (mac/release_plan.inc.c, release_layer), and this is how it
 * knows which, with no read of its own: while the envelope's reader runs,
 * the layer's sink is wrapped (OVL_TRACK_WRAP, from the envelope's image,
 * tools/overlay/ovl_sittrack.h) and the first entry's data fork is followed
 * as it passes, header by header, each entry's forks skipped by their
 * stored lengths — the walks of src/fmt_sit.c and src/fmt_sit5.c, step for
 * step. OVL_TRACK_RESULT answers as the destination dialog's count does
 * (a bit per method nibble, 0x10000 for a module, 0x20000 for an
 * encrypted fork) and 0x40000 for a StuffIt 5 archive, which Private File's
 * layer needs to know (mac/release_plan.inc.c, release_layer), or -1 whenever it lost
 * its place: a stream that is not StuffIt, a header that fails its CRC or
 * runs past what is held, a second entry, a cut stream, an offset that
 * goes backwards. -1 keeps every method.
 *
 * In the sniffer's image, which every envelope layer keeps; its header
 * buffer is the envelope layer's allocation, given back at OVL_TRACK_DONE.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_host_gen.h"

#define TRK_MAX 512u                /* the longest header held */
enum { TRK_OFF, TRK_HEAD, TRK_SIT, TRK_SIT5, TRK_DONE, TRK_LOST };

static struct {
    short    state;
    int32_t  mask;                  /* the methods seen */
    uint32_t pos;                   /* the stream's next byte */
    uint32_t at, have, need;        /* the header being held, from `at` */
    uint32_t next;                  /* where the next header starts */
    uint32_t total;                 /* classic: the archive's size */
    int32_t  left;                  /* StuffIt 5: entries still to come */
    uint32_t entries;               /* the sink's entries so far */
    uint8_t *hb;
    UncAlloc *al;
    UncSink  sink;
    const UncSink *orig;
    int32_t  result;
} T = { TRK_OFF, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, { 0, 0, 0, 0, 0, 0 },
        0, -1 };

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}
static uint32_t be16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

/* Hold bytes up to `n` from `at` before going on; past TRK_MAX is lost. */
static int want(uint32_t n)
{
    if (n > TRK_MAX) { T.state = TRK_LOST; return 0; }
    if (T.have < n) { T.need = n; return 0; }
    return 1;
}

/* The next header at `next`, of `n` bytes to start with. */
static void next_header(uint32_t next, uint32_t n)
{
    if (next < T.at + T.have) { T.state = TRK_LOST; return; }
    T.next = next;
    T.at = next;
    T.have = 0;
    T.need = n;
}

/* One classic entry header (src/fmt_sit.c, unc_sit_extract's walk). */
static void sit_entry(const uint8_t *h)
{
    uint32_t r = h[0], d = h[1], start = T.at + 112, rc, dc;
    if (unc_crc16_arc(0, h, 110) != be16(h + 110)) {
        T.state = TRK_LOST;
        return;
    }
    if ((r & 0x6F) == 0x20 || (d & 0x6F) == 0x20 ||
        (r & 0x6F) == 0x21 || (d & 0x6F) == 0x21) {
        next_header(start, 112);
    } else {
        rc = be32(h + 92);
        dc = be32(h + 96);
        T.mask |= (1L << (r & 15)) | (1L << (d & 15));
        /* Any module (sit_fork_module): an Optimizer, an encryptor or a
         * Compressor, on a fork that has bytes. */
        if ((be32(h + 88) && ((d & 0xC0) || (d & 15) == 7)) ||
            (be32(h + 84) && ((r & 0xC0) || (r & 15) == 7)))
            T.mask |= 0x10000L;
        /* An encrypted fork (src/fmt_sit.c: 0x80, or `NewDE`'s 0x10). */
        if ((r | d) & 0x90) T.mask |= 0x20000L;
        if (start + rc < start || start + rc + dc < start + rc) {
            T.state = TRK_LOST;
            return;
        }
        next_header(start + rc + dc, 112);
    }
    if (T.state != TRK_LOST && T.next + 112 > T.total) T.state = TRK_DONE;
}

/* One StuffIt 5 entry header (src/fmt_sit5.c, unc_sit5_extract's walk),
 * worked out again from the start each time more of it is held. */
static void sit5_entry(const uint8_t *h)
{
    uint32_t hsize, namelen, datalen, datacomp, hpos, blen, flags2;
    uint32_t rsrccomp = 0, dirfiles = 0, datastart;
    int dir, ver, dm = 0, rm = 0;
    if (!want(48)) return;
    if (be32(h) != 0xA5A5A5A5ul) { T.state = TRK_LOST; return; }
    ver = h[4];
    hsize = be16(h + 6);
    dir = h[9] & 0x40;
    namelen = be16(h + 30);
    datalen = be32(h + 34);
    datacomp = be32(h + 38);
    hpos = 46;
    if (dir) {
        if (!want(hpos + 2)) return;
        dirfiles = be16(h + hpos);
        hpos += 2;
        if (datalen == 0xFFFFFFFFul) {      /* the extra entry */
            if (hsize == 0) { T.state = TRK_LOST; return; }
            T.left++;
            if (--T.left <= 0) T.state = TRK_DONE;
            else next_header(T.at + hsize, 48);
            return;
        }
    } else {
        if (!want(hpos + 2)) return;
        dm = h[hpos];
        hpos += 2 + h[hpos + 1];
    }
    hpos += namelen;
    if (hpos < hsize) {
        if (!want(hpos + 2)) return;
        hpos += 4 + be16(h + hpos);
    }
    blen = ver == 1 ? 36 : 32;
    if (!want(hpos + blen)) return;
    flags2 = be16(h + hpos);
    hpos += blen;
    if (flags2 & 1) {
        if (!want(hpos + 14)) return;
        rsrccomp = be32(h + hpos + 4);
        rm = h[hpos + 12];
        hpos += 14 + h[hpos + 13];
    }
    datastart = T.at + hpos;
    if (dir) {
        T.left += (int32_t)dirfiles;
        if (--T.left <= 0) { T.state = TRK_DONE; return; }
        next_header(datastart, 48);
        return;
    }
    T.mask |= (1L << (dm & 15)) | (1L << (rm & 15));
    if (datastart + rsrccomp < datastart ||
        datastart + rsrccomp + datacomp < datastart + rsrccomp) {
        T.state = TRK_LOST;
        return;
    }
    T.next = datastart + rsrccomp + datacomp;
    if (--T.left <= 0) { T.state = TRK_DONE; return; }
    next_header(T.next, 48);
}

/* What the held bytes say, once `need` of them are held. */
static void step(void)
{
    const uint8_t *h = T.hb;
    switch (T.state) {
    case TRK_HEAD:
        if (T.have >= 22 && T.need == 22) {
            if (unc_sit_probe(h, 22, NULL)) {
                T.state = TRK_SIT;
                T.total = be32(h + 6);
                next_header(22, 112);
                if (T.next + 112 > T.total) T.state = TRK_DONE;
                return;
            }
            T.need = 100;
            return;
        }
        if (unc_sit5_probe(h, 100, NULL) && h[82] == 5) {
            T.state = TRK_SIT5;
            T.mask |= 0x40000L;             /* which kind it is */
            T.left = (int32_t)be16(h + 92);
            if (T.left <= 0) { T.state = TRK_DONE; return; }
            next_header(be32(h + 94), 48);
            return;
        }
        T.state = TRK_OFF;
        return;
    case TRK_SIT:
        sit_entry(h);
        return;
    case TRK_SIT5:
        sit5_entry(h);
        return;
    }
}

static void feed(const uint8_t *p, uint32_t n)
{
    while (n != 0 && (T.state == TRK_HEAD || T.state == TRK_SIT ||
                      T.state == TRK_SIT5)) {
        uint32_t k;
        if (T.pos < T.at) {                 /* a fork's bytes, skipped */
            k = T.at - T.pos;
            if (k > n) k = n;
        } else {                            /* a header, held */
            k = T.need - T.have;
            if (k > n) k = n;
            {
                uint32_t i;
                for (i = 0; i < k; i++) T.hb[T.have + i] = p[i];
            }
            T.have += k;
            if (T.have == T.need) step();
        }
        T.pos += k;
        p += k;
        n -= k;
    }
    if (T.state == TRK_DONE || T.state == TRK_OFF) T.pos += n;
}

static int w_begin(void *c, const UncEntryInfo *i)
{
    (void)c;
    if (!i->is_dir && ++T.entries > 1 && T.state != TRK_OFF)
        T.state = TRK_LOST;
    return T.orig->begin_entry(T.orig->ctx, i);
}
static int w_write(void *c, UncFork f, const void *b, int32_t n)
{
    (void)c;
    if (f == UNC_FORK_DATA && n > 0) feed((const uint8_t *)b, (uint32_t)n);
    return T.orig->write(T.orig->ctx, f, b, n);
}
static int w_end(void *c, int st)
{
    (void)c;
    return T.orig->end_entry(T.orig->ctx, st);
}
static int w_comment(void *c, const uint8_t *b, uint16_t n)
{
    (void)c;
    return T.orig->comment(T.orig->ctx, b, n);
}
static int w_info(void *c, const UncEntryInfo *i)
{
    (void)c;
    return T.orig->set_info(T.orig->ctx, i);
}

/* The envelope layer's sink, wrapped (a = its UncCtx). */
static void track_wrap(UncCtx *c)
{
    T.result = -1;
    T.state = TRK_OFF;
    T.hb = (uint8_t *)unc_alloc(c->al, TRK_MAX);
    if (!T.hb) return;
    T.al = c->al;
    T.state = TRK_HEAD;
    T.mask = 0;
    T.pos = T.at = T.have = T.next = T.total = 0;
    T.need = 22;
    T.entries = 0;
    T.orig = c->sink;
    T.sink.ctx = NULL;
    T.sink.begin_entry = w_begin;
    T.sink.write = w_write;
    T.sink.end_entry = w_end;
    T.sink.comment = c->sink->comment ? w_comment : NULL;
    T.sink.set_info = c->sink->set_info ? w_info : NULL;
    T.sink.reopen = NULL;           /* a RAR's, and no envelope's */
    c->sink = &T.sink;
}

/* ...and given back: what the stream said, if all of it was there. */
static void track_done(UncCtx *c, int32_t status)
{
    if (!T.hb) return;
    c->sink = T.orig;
    if (T.state == TRK_DONE && status == UNC_OK &&
        T.pos >= T.next && T.pos >= T.total)
        T.result = T.mask;
    unc_free(T.al, T.hb);
    T.hb = NULL;
}

int32_t ovl_sittrack(int32_t which, void *a, int32_t status);
int32_t ovl_sittrack(int32_t which, void *a, int32_t status)
{
    if (which == OVL_TRACK_WRAP) track_wrap((UncCtx *)a);
    else if (which == OVL_TRACK_DONE) track_done((UncCtx *)a, status);
    return T.result;
}
