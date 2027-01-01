/*
 * fmt_compressz.c — Unix compress (.Z): the three-byte header, and the LZW
 * codec (src/unc_lzw.c) driven over the rest of the file.
 *
 * Its own file and, on the Macintosh, its own 'OVLY' image since 2026-12-15:
 * it was in fmt_exo.c, whose image holds zlib and the zip reader (30 KB), and
 * opening a .Z kept all of that for a 482 B reader. It calls nothing of
 * fmt_exo.c's. The codec is the shared LZW image's, reached through the host
 * vector, and ShrinkIt's 12- and 16-bit compress threads drive the same codec
 * themselves (src/fmt_nufx.c).
 *
 *   .Z    reference/deark/src/fmtutil-lzw.c for the three-byte header
 *         (the codec itself is unc_lzw.c, which cites the same file)
 *
 * And what MacCompress 3.2 (Lloyd Chambers, 1989) adds in its *Unix
 * compress* format. The `.Z` file's resource fork is the original's, copied,
 * with one resource more, 'ZIVH' 0: the 48-byte header its own format starts
 * with (docs/formats/diskdoubler-container.md, *The header size, and the
 * 1990 header*), which has both forks' lengths, the dates and the Finder's
 * information. The host hands the fork over (UncOptions.rsrc); the file comes
 * out with that one taken back out of it.
 *   Source: MacCompress 3.2's code, CODE 2: @0x2b8e writes the resource,
 *   @0x2a40 reads and removes it, @0x227e fills the header; its help, TEXT
 *   320 and 410. Measured: tools/vmac/maccompress.py --whole.
 * The data fork's CRs and LFs are exchanged, whatever the file, unless that
 * was turned off, and nothing says whether it was. They are put back, as
 * MacCompress does unless told not to; but not in a TEXT file whose first
 * line end is a CR, which shows it was off.
 *
 * Harness: tests/harness/run_macgzip.py
 * Harness: tests/harness/run_zivh.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

/* Twice UNC_IOBUF, as fmt_exo.c's readers: LZW hands back a phrase at a
 * time and the output is written in runs. */
#define EXO_BUF (2u * UNC_IOBUF)

#define ZIVH_LEN  48u
#define ZIVH_MAP  65536u     /* a resource map longer is not MacCompress's  */

/* The resource fork handed over, and the one resource in it. */
typedef struct Zivh {
    uint8_t  h[ZIVH_LEN];
    uint8_t *map;
    uint32_t data, maplen;   /* where the data starts; the new map's length */
    uint32_t cut, gone;      /* what goes: from here, this many bytes       */
    uint32_t end;            /* where the map was                           */
} Zivh;

static void ziv_drop(uint8_t *p, uint32_t *len, uint32_t at, uint32_t n)
{
    uint32_t i;
    for (i = at; i + n < *len; i++) p[i] = p[i + n];
    *len -= n;
}

/* 1 with the 'ZIVH' read and the map rewritten without it, 0 where the fork
 * is none of MacCompress's, or UNC_ERR_MEM or UNC_ERR_IO. Every offset is
 * checked against the map it is in.
 * Source: Inside Macintosh: More Macintosh Toolbox, "Resource File Format". */
static int ziv_open(UncCtx *c, Zivh *z)
{
    uint8_t b[16], *m, *t = 0;
    uint32_t size, dlen, mlen, tl, nl, n, i, k, ref = 0, at, name;

    z->map = 0;
    if (!c->opt.rsrc) return 0;
    size = unc_io_size32(c->opt.rsrc);
    if (size < 46u || unc_read_at(c->opt.rsrc, 0, b, 16) != UNC_OK) return 0;
    z->data = unc_get_u32be(b);
    z->end = unc_get_u32be(b + 4);
    dlen = unc_get_u32be(b + 8);
    mlen = unc_get_u32be(b + 12);
    if (z->data < 16u || z->end < z->data || dlen != z->end - z->data ||
        z->end > size || mlen > size - z->end || mlen < 30u ||
        mlen > ZIVH_MAP) return 0;
    z->map = m = (uint8_t *)unc_alloc(c->al, mlen);
    if (!m) return UNC_ERR_MEM;
    if (unc_read_at(c->opt.rsrc, z->end, m, (int32_t)mlen) != UNC_OK)
        return UNC_ERR_IO;
    tl = unc_get_u16be(m + 24);
    nl = unc_get_u16be(m + 26);
    if (tl < 28u || tl + 2u > mlen || nl > mlen) return 0;
    n = (unc_get_u16be(m + tl) + 1u) & 0xFFFFu;
    if (n * 8u > mlen - tl - 2u) return 0;
    for (i = 0; i < n; i++) {
        t = m + tl + 2u + i * 8u;
        if (unc_get_u32be(t) == 0x5A495648u) break;            /* 'ZIVH' */
    }
    if (i == n || unc_get_u16be(t + 4) != 0) return 0;
    ref = tl + unc_get_u16be(t + 6);
    if (ref > mlen - 12u) return 0;
    at = unc_get_u32be(m + ref + 4) & 0xFFFFFFu;
    if (dlen < 4u + ZIVH_LEN || at > dlen - 4u - ZIVH_LEN ||
        unc_read_at(c->opt.rsrc, z->data + at, b, 4) != UNC_OK ||
        unc_get_u32be(b) != ZIVH_LEN ||
        unc_read_at(c->opt.rsrc, z->data + at + 4u, z->h, ZIVH_LEN) != UNC_OK ||
        unc_get_u32be(z->h) != 0xABCD0030u) return 0;
    z->cut = z->data + at;
    z->gone = 4u + ZIVH_LEN;

    /* The map without it: its data, its reference, its type and its name,
     * and everything that counts past one of them moved up. */
    name = unc_get_u16be(m + ref + 2);
    for (i = 0; i < n; i++) {
        uint8_t *q = m + tl + 2u + i * 8u;
        uint32_t rl = unc_get_u16be(q + 6);
        uint32_t nr = unc_get_u16be(q + 4) + 1u;
        if (tl + rl > mlen || nr * 12u > mlen - tl - rl) return 0;
        for (k = 0; k < nr; k++) {
            uint8_t *r = m + tl + rl + k * 12u;
            uint32_t o = unc_get_u32be(r + 4);
            if ((o & 0xFFFFFFu) > at) unc_put_u32be(r + 4, o - z->gone);
            /* Handles are the Resource Manager's in memory. */
            if (name != 0xFFFFu && nl + name < mlen &&
                unc_get_u16be(r + 2) != 0xFFFFu &&
                unc_get_u16be(r + 2) > name)
                unc_put_u16be(r + 2, (uint16_t)(unc_get_u16be(r + 2) - 1u -
                                                m[nl + name]));
        }
        rl -= 8u + (tl + rl > ref ? 12u : 0u);
        unc_put_u16be(q + 6, (uint16_t)rl);
    }
    unc_put_u16be(m + tl, (uint16_t)(n - 2u));
    unc_put_u16be(m + 26, (uint16_t)(nl - 20u));
    /* From the back, so that the first ones stay where they are. */
    if (name != 0xFFFFu && nl + name < mlen &&
        nl + name + 1u + m[nl + name] <= mlen)
        ziv_drop(m, &mlen, nl + name, 1u + m[nl + name]);
    ziv_drop(m, &mlen, ref, 12u);
    ziv_drop(m, &mlen, (uint32_t)(t - m), 8u);
    z->maplen = mlen;
    unc_put_u32be(m, z->data);
    unc_put_u32be(m + 4, z->end - z->gone);
    unc_put_u32be(m + 8, dlen - z->gone);
    unc_put_u32be(m + 12, mlen);
    return 1;
}

/* The fork without it, through `buf`. */
static int ziv_fork(UncCtx *c, const Zivh *z, uint8_t *buf, uint32_t cap)
{
    uint32_t at = 0;
    int err;

    while (at < z->end) {
        uint32_t stop = at < z->cut ? z->cut : z->end, n = stop - at;
        if (at == z->cut) { at += z->gone; continue; }
        if (n > cap) n = cap;
        if (unc_read_at(c->opt.rsrc, at, buf, (int32_t)n) != UNC_OK)
            return UNC_ERR_IO;
        if (at == 0)                               /* the header is the map's */
            for (err = 0; err < 16; err++) buf[err] = z->map[err];
        if (c->sink->write(c->sink->ctx, UNC_FORK_RSRC, buf, (int32_t)n) < 0)
            return UNC_ERR_SINK;
        if ((err = unc_progress_add(&c->ps, 0)) != UNC_OK) return err;
        at += n;
    }
    /* Its own copy of the header is the system's to fill, and was 0 or is as
     * MacCompress's Resource Manager left it. */
    return c->sink->write(c->sink->ctx, UNC_FORK_RSRC, z->map,
                          (int32_t)z->maplen) < 0 ? UNC_ERR_SINK : UNC_OK;
}

/* The format stores no name: the entry is named from the host's hint, as
 * gzip's is (fmt_exo.c's exo_hint_name, which is those same two lines and
 * is not shared, as fmt_lz4.c's are not). */
int unc_compressz_extract(UncCtx *c)
{
    uint8_t hdr[3], *iobuf, *obuf;
    uint32_t iocap = UNC_IOBUF, ocap = EXO_BUF;
    UncBufIn in;
    UncLzw z;
    UncEntryInfo e;
    int maxbits, blockmode, sret, est = UNC_OK;
    int err = UNC_OK, ziv, swap = -1;
    uint32_t made = 0;
    Zivh v;

    if (unc_read_at(c->io, 0, hdr, 3) != UNC_OK) return UNC_ERR_FORMAT;
    if (hdr[0] != 0x1F || hdr[1] != 0x9D) return UNC_ERR_FORMAT;
    maxbits = hdr[2] & 0x1F;
    blockmode = hdr[2] & 0x80;

    iobuf = (uint8_t *)unc_alloc(c->al, iocap + ocap);
    if (!iobuf) return UNC_ERR_MEM;
    obuf = iobuf + iocap;

    unc_entry_clear(&e);
    if (c->opt.name_hint && c->opt.name_hint_len)
        unc_entry_set_path(&e, c->opt.name_hint, c->opt.name_hint_len);
    e.data_size = UNC_SIZE_UNKNOWN;   /* no size stored in the format */
    e.rsrc_size = 0;
    ziv = ziv_open(c, &v);
    if (ziv < 0) { err = ziv; goto out; }
    if (ziv) {
        int i;
        e.data_size = unc_get_u32be(v.h + 4);
        /* A file that had no resource fork has one for the 'ZIVH' alone. */
        if (unc_get_u32be(v.h + 12))
            e.rsrc_size = v.end - v.gone + v.maplen;
        e.mod_date = unc_get_u32be(v.h + 24);
        e.create_date = unc_get_u32be(v.h + 28);
        e.type = unc_get_u32be(v.h + 32);
        e.creator = unc_get_u32be(v.h + 36);
        e.finder_flags = unc_get_u16be(v.h + 40);
        for (i = 0; i < 14; i++) e.finder_info[i] = v.h[32 + i];
        e.meta = UNC_META_FINFO;
        if (e.type != 0x54455854u) swap = 1;                   /* 'TEXT' */
    } else swap = 0;

    sret = c->sink->begin_entry(c->sink->ctx, &e);
    if (sret < 0) { err = UNC_ERR_SINK; goto out; }
    if (sret > 0) goto out;

    if (!c->opt.list_only) {
        unc_bufin_init(&in, c->io, &c->ps, iobuf, iocap);
        if (c->io->seek(c->io->ctx, 3) < 0) { err = UNC_ERR_IO; goto out; }
        {   /* Size the table from the stream, less the 3-byte header. */
            uint32_t insize = unc_io_size32(c->io);
            insize = (insize == UNC_SIZE_UNKNOWN || insize < 3)
                   ? 0 : insize - 3;
            est = unc_lzw_init(&z, c->al, &in, maxbits, blockmode, insize);
        }
        if (est == UNC_OK) {
            for (;;) {
                int32_t got = unc_lzw_read(&z, obuf, (int32_t)ocap);
                if (got < 0) { est = (int)got; break; }
                if (got == 0) break;   /* clean end of stream */
                made += (uint32_t)got;
                if (swap) {
                    int32_t i;
                    for (i = 0; i < got && swap; i++) {
                        if (obuf[i] != '\r' && obuf[i] != '\n') continue;
                        if (swap < 0) swap = obuf[i] == '\n';
                        if (swap) obuf[i] ^= '\r' ^ '\n';
                    }
                }
                if (!c->opt.test_only &&
                    c->sink->write(c->sink->ctx, UNC_FORK_DATA, obuf, got) < 0) {
                    est = UNC_ERR_SINK;
                    break;
                }
            }
            unc_lzw_free(&z, c->al);
        }
        /* `compress` has no length to hold a stream to; here there is one. */
        if (est == UNC_OK && ziv && made != e.data_size)
            est = UNC_ERR_TRUNCATED;
        if (est == UNC_OK && e.rsrc_size && !c->opt.test_only)
            est = ziv_fork(c, &v, obuf, ocap);
    }
    if (c->sink->end_entry(c->sink->ctx, est) < 0) err = UNC_ERR_SINK;
    if (unc_fatal(est)) err = est;

out:
    unc_free(c->al, v.map);
    unc_free(c->al, iobuf);
    return err;
}
