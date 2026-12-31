/*
 * unc_sidecar.c — Mac OS X's AppleDouble sidecars, put back on the file
 * they describe.
 *
 * Where Mac OS X puts a file somewhere that cannot hold a resource fork
 * or Finder info, it writes them into a second file, "._" + the name: an
 * AppleDouble header file. Two writers put those into archives:
 *
 *   zip, the Finder's Compress (ditto): `dir/name` and, under a top
 *        folder of its own, `__MACOSX/dir/._name`. Measured on a
 *        Finder-made zip of 2006 (fixtures/SOURCES.md, `macosx-*`): each
 *        sidecar follows its file, after the `__MACOSX/...` folder
 *        records it needs.
 *   tar, bsdtar: `dir/._name`, inline, as the member BEFORE `dir/name`.
 *        Source: reference/notes/libarchive_write_set_format_pax.c,
 *        archive_write_pax_header — "._" spliced in front of the last
 *        component, written and finished before the entry itself.
 *
 * What the sidecar holds is the writer's: entry 9 (32 bytes of Finder
 * info, then on Mac OS X the extended attributes) at 50 and entry 2 (the
 * resource fork) after it. Source: reference/notes/copyfile.c,
 * copyfile_pack and `apple_double_header_t`. Entries 4, 8, 10 and 12
 * are read too, because other writers of the same file (RFC 1740) carry
 * them; what each one means is fmt_applesingle.c's (unc_as_record).
 *
 * Which names are sidecars, and which folders are not emitted. Source:
 * reference/notes/copyfile.c, ATTR_FILE_PREFIX "._" before the file's
 * own name; reference/notes/libarchive_read_support_format_zip.c, the
 * "__MACOSX/" + dir + "._" + name it looks a file's sidecar up by, and
 * the directories under "__MACOSX/" it does not expose; and the Finder's
 * own zip, Aqua_Candy_Two.zip (Mac OS X 10.4), which writes exactly that
 * (DECISIONS.md 2026-10-17, *the sidecars Mac OS X left beside the
 * file*). What makes a file a sidecar rather than a file whose name
 * starts "._": copyfile.c's ADH_MAGIC 0x00051607 and ADH_VERSION
 * 0x00020000, and one of the two entries copyfile_pack writes,
 * AD_FINDERINFO 9 or AD_RESOURCE 2, present (copyfile's own reader asks
 * for exactly 9 then 2; either alone is taken here, as RFC 1740 lets
 * another writer carry one). 32 zero bytes of Finder info are how
 * copyfile says it had none: its unpack sets the Finder info only when
 * they differ from `emptyfinfo`.
 *
 * Where the two readers disagree, this follows neither: XADMaster pairs a zip
 * sidecar only with an ADJACENT file, and libarchive pairs it by name
 * anywhere in the directory but loses one whose file is absent
 * (reference/notes/libarchive_read_support_format_zip.c, the `tree_rsrc`
 * that only a lookup reads). Here a sidecar pairs with its file wherever
 * the directory puts either, and one that pairs with nothing comes out
 * as itself (DECISIONS.md 2026-10-17, *the sidecars Mac OS X left
 * beside the file*).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define SIDE_NONE UNC_SIZE_UNKNOWN

/* ------------------------------------------------------------------ */
/* The AppleDouble header, captured out of a stream                   */
/* ------------------------------------------------------------------ */

/* The metadata of the sidecar is kept whole, in a buffer the size it
 * needs. The first UNC_AD_HD bytes live in the capture itself (`hd`):
 * the 26-byte header, a table of up to 8 entries (copyfile writes 2) and
 * the Finder info after them, which no allocation can refuse. The table
 * says where the entries the engine reads end (entry 9, the Finder info
 * and the extended attributes, whole; entry 4 up to 255 bytes and the
 * 32-byte entries 8, 10 and 12 as far as they are read); where that is
 * past `hd`, one block of that size is allocated, and freed once the
 * entry that takes it has been filled in (unc_ad_apply). Entry 2,
 * the resource fork, is a span and is never held. Where the region is
 * more than UNC_AD_CAP, or the block is refused, the first UNC_AD_CAP
 * bytes, then the first UNC_AD_WIN, then `hd` alone are held instead,
 * and what lies wholly inside is read: an entry past it is not, and a
 * Spotlight list that ends past it is not either. Never an error: the
 * file is still put together with its fork. A table of more than 8
 * entries needs its own block, and a sidecar without it is not taken. */
void unc_ad_init(UncAdCap *a, uint32_t size, UncAlloc *al)
{
    a->buf = a->hd;
    a->al = al;
    a->got = a->tlen = a->roff = a->rlen = 0;   /* no entry 2: no fork */
    a->bcap = UNC_AD_HD;
    a->need = 26;
    a->size = size;
    a->state = UNC_AD_READING;
}

void unc_ad_free(UncAdCap *a)
{
    if (a->buf && a->buf != a->hd) unc_free(a->al, a->buf);
    a->buf = NULL;
    a->got = 0;
}

/* What of entry `id` is read, of its `len` bytes: unc_ad_apply's own. */
static uint32_t side_need(uint32_t id, uint32_t len)
{
    uint32_t take = id == 4 ? UNC_ENTRY_COMMENT_MAX : 32;
    if (id == 9) return len;
    if (id != 4 && (id < 8 || id > 12)) return 0;
    return len < take ? len : take;
}

/* Move what is held into a block of `want` bytes. 1 if there is one. */
static int side_grow(UncAdCap *a, uint32_t want)
{
    uint8_t *nb = (uint8_t *)unc_alloc(a->al, want);
    uint32_t i;
    if (!nb) return 0;
    for (i = 0; i < a->got; i++) nb[i] = a->buf[i];
    if (a->buf != a->hd) unc_free(a->al, a->buf);
    a->buf = nb;
    a->bcap = want;
    return 1;
}

/* The header, once its 26 bytes are in: 1 if this is not a sidecar. */
static int side_head(UncAdCap *a)
{
    uint32_t n;
    if (unc_get_u32be(a->buf) != 0x00051607u ||
        unc_get_u32be(a->buf + 4) != 0x00020000u)
        return 1;
    n = unc_get_u16be(a->buf + 24);
    a->tlen = 26 + 12 * n;
    if (a->tlen > UNC_AD_CAP || a->tlen > a->size) return 1;
    if (a->tlen > a->bcap && !side_grow(a, a->tlen)) return 1;
    a->need = a->tlen;
    return 0;
}

/* The table, once it is in: a sidecar, and how much of it to keep. */
static void side_table(UncAdCap *a)
{
    uint32_t i, n = unc_get_u16be(a->buf + 24), have = 0, r = a->tlen;

    for (i = 0; i < n; i++) {
        const uint8_t *t = a->buf + 26 + 12 * i;
        uint32_t id = unc_get_u32be(t), off = unc_get_u32be(t + 4);
        uint32_t len = unc_get_u32be(t + 8), need = side_need(id, len);
        if (id == 2) {
            if (off > a->size || len > a->size - off) goto not;
            a->roff = off;
            a->rlen = len;
        }
        if (id == 2 || id == 9) have = 1;
        if (need && off <= a->size && need <= a->size - off && off + need > r)
            r = off + need;
    }
    if (!have) goto not;
    a->state = UNC_AD_YES;
    if (r > a->bcap) {
        uint32_t want = r < UNC_AD_CAP ? r : UNC_AD_CAP;
        if (!side_grow(a, want) && want > UNC_AD_WIN && a->bcap < UNC_AD_WIN)
            (void)side_grow(a, UNC_AD_WIN);
    }
    a->need = r < a->bcap ? r : a->bcap;
    return;
  not:
    a->state = UNC_AD_NOT;
    unc_ad_free(a);
}

int unc_ad_feed(UncAdCap *a, const uint8_t *p, uint32_t n)
{
    while (a->state != UNC_AD_NOT) {
        for (; n && a->got < a->need; n--) a->buf[a->got++] = *p++;
        if (a->got < a->need) return 0;
        if (a->state == UNC_AD_YES) return 1;   /* the region is in */
        if (!a->tlen) {                         /* the header is in */
            if (side_head(a)) { a->state = UNC_AD_NOT; unc_ad_free(a); }
            continue;
        }
        side_table(a);                          /* the table is in */
        if (a->state == UNC_AD_YES && a->got >= a->need) return 1;
    }
    return 1;
}

/* The stream ended: what was captured decides. Source:
 * reference/notes/rfc1740.txt, appendix A — u32 magic, u32 version, 16
 * bytes of filler, u16 count, then count × {u32 id, u32 offset, u32
 * length}. A sidecar: magic 0x00051607, version 0x00020000, an entry 2
 * or 9 (copyfile.c, above); and a resource fork that fits the file. A
 * stream that ends inside the table is not one; one that ends inside the
 * metadata is, with what it held. */
void unc_ad_end(UncAdCap *a)
{
    if (a->state != UNC_AD_READING) return;
    a->state = UNC_AD_NOT;
    unc_ad_free(a);
}

/* ------------------------------------------------------------------ */
/* The Spotlight comment, out of the extended attributes              */
/* ------------------------------------------------------------------ */

static int side_eq(const uint8_t *a, const uint8_t *b, uint32_t n)
{
    while (n--) if (*a++ != *b++) return 0;
    return 1;
}

/* The attribute's name, NUL and all: its `namelen` counts the NUL.
 * Source: H. Oakley, "Finder Comments: worth avoiding", Eclectic Light,
 * 2020-11-06 (https://eclecticlight.co/2020/11/06/finder-comments-worth-
 * avoiding/): the Finder's secondary copy of a comment is "a xattr of
 * type com.apple.metadata:kMDItemFinderComment", its text "a String in
 * a property list" (the same, 2023-05-27); reference/notes/copyfile.c,
 * attr_entry_t ("length of name including NULL termination char"). */
static const uint8_t k_spot[] = "com.apple.metadata:kMDItemFinderComment";

/* A big-endian integer of 1..4 bytes. Source:
 * reference/notes/CFBinaryPList.c, _getSizedInt. */
static uint32_t side_int(const uint8_t *p, uint32_t n)
{
    uint32_t v = 0;
    while (n--) v = (v << 8) | *p++;
    return v;
}

/* The attribute block. Source: reference/notes/copyfile.c,
 * attr_header_t, attr_entry_t and ATTR_ENTRY_LENGTH — two bytes of pad
 * after the Finder info, then u32 magic 'ATTR', debug_tag, total_size,
 * data_start, data_length, three reserved words, u16 flags, u16
 * num_attrs (36 bytes); then each entry is u32 offset (from the start of
 * the FILE), u32 length, u16 flags, u8 namelen, the name, padded to 4.
 * An entry 9 of 70 bytes or fewer, 32 + 2 + 36, holds no attribute
 * (XADMaster's XADAppleDouble.m tests the same length). Where
 * the Spotlight comment's value is, out of entry 9 at `foff`: 1 if the
 * buffer holds the block and an entry of that name. */
static int side_attr(const uint8_t *w, uint32_t lim, uint32_t foff,
                     uint32_t flen, uint32_t *doff, uint32_t *dlen)
{
    uint32_t h = foff + 34, p, k, n;

    if (flen <= 70 || foff > lim) return 0;
    if (flen < lim - foff) lim = foff + flen;  /* the entries, inside 9 */
    if (h > lim || lim - h < 36 || unc_get_u32be(w + h) != 0x41545452u)
        return 0;
    n = unc_get_u16be(w + h + 34);
    for (p = h + 36, k = 0; k < n; k++) {
        uint32_t nl;
        if (p > lim || lim - p < 11) return 0;
        nl = w[p + 10];
        if (lim - p - 11 < nl) return 0;
        if (nl == sizeof k_spot && side_eq(w + p + 11, k_spot, nl)) {
            *doff = unc_get_u32be(w + p);
            *dlen = unc_get_u32be(w + p + 4);
            return 1;
        }
        p += (11 + nl + 3) & ~3u;
    }
    return 0;
}

/* Mac OS X 10.5 and later keep the Finder's comment as the extended
 * attribute `com.apple.metadata:kMDItemFinderComment`, and copyfile
 * packs every extended attribute into entry 9 after its 32 bytes of
 * Finder info. That attribute's value, if it is a binary property list
 * whose top object is a string, becomes the entry's comment, as UTF-8
 * (UNC_META_CMT_UTF8). Anything else — no such attribute, another kind
 * of top object, a list that ends past the buffer, a string
 * with a UTF-16 unit UTF-8 cannot hold — leaves the comment unstated,
 * and never fails the file (DECISIONS.md 2026-10-18, *the comment
 * Spotlight kept*).
 *
 * The property list. Source: reference/notes/CFBinaryPList.c,
 * __CFBinaryPlistGetTopLevelInfo, _readInt and the ASCII and Unicode16
 * cases of __CFBinaryPlistCreateObjectFiltered; the trailer's layout is
 * reference/notes/CF_ForFoundationOnly.h, CFBinaryPlistTrailer (5 unused
 * bytes, sort version, offset int size, object ref size, then u64 object
 * count, top object, offset-table offset). Every check CF makes of the
 * header and trailer is made here; on top of it, a value that needs more
 * than 32 bits is refused, as is an integer wider than 4 bytes. A 0x5n
 * string is ASCII: a byte with the top bit set fails CF's ASCII decoding
 * and Python's plistlib alike, and is refused. A 0x6n string is UTF-16BE
 * code units; a surrogate pair becomes one 4-byte sequence and a lone
 * surrogate among the units read refuses the string.
 *
 * The list is read whole, from the buffer. The string is cut at
 * UNC_ENTRY_COMMENT_MAX, between characters; a cut one is marked
 * UNC_META_CMT_CUT. A list that ends past what the buffer kept (a
 * region over UNC_AD_CAP, or a fallback buffer) is not read.
 *
 * Written over the buffer, which nothing reads after this: the UTF-8
 * goes from the attribute block's own start (entry 9 + 34) and the
 * UTF-16 it comes from is first moved to the buffer's END, so that the
 * output, at most UNC_ENTRY_COMMENT_MAX bytes, can only overtake it in a
 * layout no writer makes; a write that would is refused instead. */
static void side_spot(UncAdCap *a, UncEntryInfo *e, uint32_t foff,
                      uint32_t flen)
{
    uint8_t *w = a->buf;
    const uint8_t *b, *t, *tb;
    uint32_t h = foff + 34, k, doff, dlen, av;
    uint32_t nobj, top, otab, ois, ors, off, q, cnt, m, o, s, d;

    if (!side_attr(w, a->got, foff, flen, &doff, &dlen) || doff > a->got)
        return;

    /* The header and the trailer, both in the buffer. */
    b = w + doff;
    av = a->got - doff;                 /* of the list, what the buffer holds */
    if (dlen < 32 + 8 + 1 || av < 8 ||
        !side_eq(b, (const uint8_t *)"bplist0", 7))
        return;
    if (dlen > av) return;              /* it ends past what was kept */
    t = b + dlen - 32;
    ois = t[6];
    ors = t[7];
    if (unc_get_u32be(t + 8) || unc_get_u32be(t + 16) ||
        unc_get_u32be(t + 24))
        return;
    nobj = unc_get_u32be(t + 12);
    top = unc_get_u32be(t + 20);
    otab = unc_get_u32be(t + 28);
    if (nobj < 1 || top >= nobj || otab < 9 || otab >= dlen - 32 ||
        ois < 1 || ois > 4 || ors < 1)
        return;
    if (nobj > (dlen - 32 - otab) / ois || otab + nobj * ois != dlen - 32)
        return;
    if ((ors < 4 && (nobj >> (8 * ors))) || (ois < 4 && (otab >> (8 * ois))))
        return;
    tb = t - nobj * ois;                /* the table ends at the trailer */
    for (k = 0; k < nobj; k++)
        if (side_int(tb + k * ois, ois) >= otab) return;
    off = side_int(tb + top * ois, ois);
    if (off < 8 || off >= av) return;

    /* The top object: a string, its count in the marker or after it. */
    m = b[off];
    q = off + 1;
    cnt = m & 0x0Fu;
    if (cnt == 0x0Fu) {
        uint32_t isz;
        if (q >= otab || q >= av || (b[q] & 0xF0u) != 0x10u ||
            (b[q] & 0x0Fu) > 2)
            return;
        isz = 1u << (b[q] & 0x0Fu);
        q++;
        if (isz > otab - q || isz > av - q) return;
        cnt = side_int(b + q, isz);
        q += isz;
    }
    m &= 0xF0u;
    if ((m != 0x50u && m != 0x60u) || cnt > otab - q ||
        (m == 0x60u && cnt * 2 > otab - q))
        return;
    av = av > q ? av - q : 0;           /* of the string, what it holds */
    if (m == 0x50u) {
        o = cnt < av ? cnt : av;
        for (k = 0; k < o; k++) if (b[q + k] & 0x80u) return;
        if (o > UNC_ENTRY_COMMENT_MAX) o = UNC_ENTRY_COMMENT_MAX;
        k = o;
        d = doff + q;
    } else {
        /* At most one unit per byte out, so no more than this is read. */
        uint32_t u = cnt < UNC_ENTRY_COMMENT_MAX ? cnt : UNC_ENTRY_COMMENT_MAX;
        if (u > av / 2) u = av / 2;
        s = a->got - 2 * u;
        for (k = 2 * u; k-- > 0; ) w[s + k] = b[q + k];
        d = h;
        for (o = 0, k = 0; k < u; ) {
            uint32_t c = unc_get_u16be(w + s + 2 * k), un = 1, nb;
            if (c >= 0xD800u && c < 0xE000u) {
                uint32_t c2;
                if (c >= 0xDC00u) return;
                if (k + 1 >= u) {
                    if (u == cnt) return;
                    break;                     /* the cut, between pairs */
                }
                c2 = unc_get_u16be(w + s + 2 * k + 2);
                if (c2 < 0xDC00u || c2 >= 0xE000u) return;
                c = 0x10000u + ((c - 0xD800u) << 10) + (c2 - 0xDC00u);
                un = 2;
            }
            nb = c < 0x80u ? 1u : c < 0x800u ? 2u : c < 0x10000u ? 3u : 4u;
            if (o + nb > UNC_ENTRY_COMMENT_MAX) break;
            if (d + o + nb > s + 2 * (k + un)) return;
            if (nb == 1) w[d + o] = (uint8_t)c;
            else {
                uint32_t j = nb;
                while (--j) {
                    w[d + o + j] = (uint8_t)(0x80u | (c & 0x3Fu));
                    c >>= 6;
                }
                w[d + o] = (uint8_t)((0xF00u >> nb) | c);
            }
            o += nb;
            k += un;
        }
    }
    if (o) {
        e->comment = w + d;
        e->comment_len = (uint16_t)o;
        e->meta |= (uint8_t)(UNC_META_CMT_UTF8 |
                             (k < cnt ? UNC_META_CMT_CUT : 0));
    }
}

/* What the sidecar states, onto the file's entry. Once per capture: the
 * Spotlight comment is decoded over the buffer (side_spot), and the block
 * is freed here. The entry's comment, which lay in it, is kept in `hd`
 * until the capture is used again: the host may read it until end_entry
 * returns (macextract.h), and the Macintosh shell does. The block was
 * freed right after begin_entry, comment and all, until 2026-12-24. */
void unc_ad_apply(UncAdCap *a, UncEntryInfo *e)
{
    uint32_t i, n, k, foff = 0, flen = 0;
    if (a->state != UNC_AD_YES || !a->buf) return;
    n = unc_get_u16be(a->buf + 24);
    for (i = 0; i < n; i++) {
        const uint8_t *t = a->buf + 26 + 12 * i;
        uint32_t id = unc_get_u32be(t), off = unc_get_u32be(t + 4);
        uint32_t len = unc_get_u32be(t + 8);
        const uint8_t *b;
        /* The lengths unc_as_record reads; the comment at the engine's
         * ceiling. */
        uint32_t take = id == 4 ? UNC_ENTRY_COMMENT_MAX : 32;
        if (id == 9) { foff = off; flen = len; }
        if (len < take) take = len;
        /* Checked before `b` is formed: an entry past the buffer, such as
         * a resource fork after a long attribute block, has no pointer. */
        if (off > a->got || take > a->got - off) continue;
        b = a->buf + off;
        if (id == 4) {
            if (take) {
                e->comment = b;
                e->comment_len = (uint16_t)take;
                e->meta &= (uint8_t)~(UNC_META_CMT_UTF8 |
                                      UNC_META_CMT_CUT);
            }
        } else if (id >= 8 && id <= 12) {
            /* 32 zero bytes of Finder info are copyfile's "none". */
            for (k = 0; id == 9 && k < take && !b[k]; k++) {}
            if (id != 9 || k < take) unc_as_record(e, id, b, take);
        }
    }
    /* The Spotlight comment only where nothing else stated one, the
     * Finder's secondary copy (DECISIONS.md 2026-10-18, *the comment
     * Spotlight kept*; XADArchiveParser.m does the same). An entry-4
     * comment, the zip's own per-file comment, a 0x334d Finder comment
     * and a pax `comment` record all win over it. */
    if (!e->comment_len && flen) side_spot(a, e, foff, flen);
    /* The block goes back before the entry's forks are decoded beside it,
     * and the comment out of it first, whichever it is: `hd` is read by
     * nothing once a block took over. */
    if (a->buf != a->hd && e->comment_len) {
        const uint8_t *s = e->comment;
        uint8_t *d = a->hd;
        e->comment = d;
        for (k = e->comment_len; k; k--) *d++ = *s++;
    }
    unc_ad_free(a);
}

/* ------------------------------------------------------------------ */
/* Names                                                              */
/* ------------------------------------------------------------------ */

static const uint8_t k_macosx[] = "__MACOSX/";

/* A sidecar's name, split into the folder and the leaf of the file it
 * describes: p[*d .. *d + *dl) and p[*l .. n). 1 if it is a sidecar's. */
static int side_split(const uint8_t *p, uint32_t n, uint32_t *d,
                      uint32_t *dl, uint32_t *l)
{
    uint32_t s = n >= 9 && side_eq(p, k_macosx, 9) ? 9u : 0u, k = n;
    while (k > s && p[k - 1] != '/') k--;
    if (n - k < 3 || p[k] != '.' || p[k + 1] != '_') return 0;
    *d = s;
    *dl = k > s ? k - s - 1 : 0;
    *l = k + 2;
    return 1;
}

int unc_side_kind(const uint8_t *p, uint32_t n, int isdir)
{
    uint32_t d, dl, l;
    if (isdir)
        return n >= 8 && side_eq(p, k_macosx, 8) && (n == 8 || p[8] == '/')
             ? UNC_SIDE_DIR : UNC_SIDE_NO;
    return side_split(p, n, &d, &dl, &l) ? UNC_SIDE_FILE : UNC_SIDE_NO;
}

int unc_side_of(const uint8_t *s, uint32_t sn, const uint8_t *p, uint32_t pn)
{
    uint32_t d, dl, l, ll;
    if (!side_split(s, sn, &d, &dl, &l)) return 0;
    ll = sn - l;
    if (pn != (dl ? dl + 1 : 0) + ll) return 0;
    if (dl && (!side_eq(p, s + d, dl) || p[dl] != '/')) return 0;
    return side_eq(p + pn - ll, s + l, ll);
}

/* ------------------------------------------------------------------ */
/* zip: pairing over the central directory                            */
/* ------------------------------------------------------------------ */

/* MacZip's second record for a file: "XtraStuf.mac/" and the file's whole
 * path, holding the resource fork itself, after the one with the data fork;
 * a file with no data fork has this one alone. Source: Info-ZIP's Zip 3.0,
 * macos/source/pathname.c, ResourceMark and Real2RfDfFilen, and recurse.c,
 * ProcessFiles; its UnZip pairs by the name alone (RfDfFilen2Real) and
 * builds no folder of that name (macos.c). Zip's only: tar has no such
 * writer. */
static const uint8_t k_xtra[] = "XtraStuf.mac/";

int unc_side_xtra(const uint8_t *p, uint32_t n)
{
    return n > UNC_SIDE_XTRA && side_eq(p, k_xtra, UNC_SIDE_XTRA);
}

int unc_side_zip_kind(const uint8_t *p, uint32_t n, int isdir)
{
    if (unc_side_xtra(p, n) ||
        (isdir && n == UNC_SIDE_XTRA - 1 && side_eq(p, k_xtra, n)))
        return isdir ? UNC_SIDE_DIR : UNC_SIDE_FILE;
    return unc_side_kind(p, n, isdir);
}

static int side_zip_of(const uint8_t *s, uint32_t sn, const uint8_t *p,
                       uint32_t pn)
{
    if (unc_side_xtra(s, sn))
        return pn == sn - UNC_SIDE_XTRA && side_eq(s + UNC_SIDE_XTRA, p, pn);
    return unc_side_of(s, sn, p, pn);
}

/* The name of the record at `r`, its trailing '/' gone, and where the
 * next record starts — or SIDE_NONE if no record is there. Source:
 * reference/notes/zip_appnote.txt 4.3.12 — 46 fixed bytes, the name's
 * length at +28, the extra field's at +30, the comment's at +32. */
static uint32_t side_rec_at(const uint8_t *cd, uint32_t cdsize, uint32_t r,
                            const uint8_t **p, uint32_t *n, int *dir)
{
    const uint8_t *c = cd + r;
    uint32_t nl;
    if (r > cdsize || cdsize - r < 46 ||
        c[0] != 'P' || c[1] != 'K' || c[2] != 1 || c[3] != 2)
        return SIDE_NONE;
    nl = unc_get_u16le(c + 28);
    if (cdsize - r - 46 < nl) return SIDE_NONE;
    *p = c + 46;
    *dir = nl > 0 && c[46 + nl - 1] == '/';
    while (nl > 0 && c[46 + nl - 1] == '/') nl--;
    *n = nl;
    return r + 46 + unc_get_u16le(c + 28) + unc_get_u16le(c + 30) +
           unc_get_u16le(c + 32);
}
#define side_rec(z, r, p, n, d) side_rec_at((z)->cd, (z)->cdsize, r, p, n, d)

/* A 1,024-bit filter over the leaves, so that a file nothing names a
 * sidecar for costs one test rather than a walk of the directory. A
 * sidecar's key is the leaf it names, less "._" (`skip`, side_skip). */
static uint32_t side_hash(const uint8_t *p, uint32_t n, uint32_t skip)
{
    uint32_t h = 0, k = n;
    while (k > 0 && p[k - 1] != '/') k--;
    for (k += skip; k < n; k++) h = h * 31u + p[k];
    return h & 1023u;
}

#define side_skip(p, n) (unc_side_xtra(p, n) ? 0u : 2u)

#define SIDE_SET(m, h)  ((m)[(h) >> 3] |= (uint8_t)(1u << ((h) & 7u)))
#define SIDE_HAS(m, h)  ((m)[(h) >> 3] & (1u << ((h) & 7u)))

/* Two walks of the directory: the first only asks whether any record is
 * named as a sidecar, so that a zip with none allocates nothing — not
 * even for a moment, which would move its peak (tools/run_segments.py's
 * un-buffered walk is aimed at that peak, and caught it). */
UncSideZip *unc_side_zip_open(UncAlloc *al, const uint8_t *cd,
                              uint32_t cdsize, uint32_t n,
                              UncProgressState *ps)
{
    UncSideZip *z = NULL;
    uint32_t r, k, pass, found = 0;
    for (pass = 0; pass < 2; pass++) {
        for (r = 0, k = 0; k < n; k++) {
            const uint8_t *p;
            uint32_t len;
            int dir, kind;
            uint32_t nx = side_rec_at(cd, cdsize, r, &p, &len, &dir);
            if (nx == SIDE_NONE) break;
            kind = unc_side_zip_kind(p, len, dir);
            if (kind == UNC_SIDE_FILE) {
                found = 1;
                if (!z) break;
                SIDE_SET(z->sides, side_hash(p, len, side_skip(p, len)));
            } else if (kind == UNC_SIDE_NO && z) {
                SIDE_SET(z->files, side_hash(p, len, 0));
            }
            r = nx;
        }
        if (!z) {
            if (!found) return NULL;
            z = (UncSideZip *)unc_alloc(al, (uint32_t)sizeof *z);
            if (!z) return NULL;
            z->cd = cd;
            z->cdsize = cdsize;
            z->n = n;
            z->cap.buf = NULL;
            z->caprel = z->lastfile = SIDE_NONE;
            z->ps = ps;
            z->abort = 0;
            for (k = 0; k < 128; k++) z->files[k] = z->sides[k] = 0;
        }
    }
    return z;
}

/* The first record after `from`, going round the directory, that is the
 * sidecar of `key` (want == 0) or the file the sidecar `key` names
 * (want == 1). Starting from the record itself rather than from wherever
 * the walk is makes the answer the record's own, whoever asks: a file and
 * its sidecar each ask the other's question, and must agree, or a
 * sidecar would be skipped that no file took.
 *
 * The walk can be long on a hostile directory (sidecars all after their
 * files cost one per pair), so it ticks once per UNC_PROGRESS_STEP bytes
 * of directory stepped over; a Cancel sets `abort`, which the caller of
 * unc_side_zip_pair asks. */
static uint32_t side_scan(UncSideZip *z, uint32_t from,
                          const uint8_t *key, uint32_t kn, int want)
{
    const uint8_t *p;
    uint32_t n, k, acc = 0;
    int dir;
    uint32_t r = side_rec(z, from, &p, &n, &dir);
    for (k = 0; k <= z->n && r != SIDE_NONE && !z->abort; k++) {
        uint32_t nx = side_rec(z, r, &p, &n, &dir);
        if (nx == SIDE_NONE) {          /* the end: round to the start */
            if (r == 0) break;
            r = 0;
            continue;
        }
        if (r == from) break;
        if (want ? unc_side_zip_kind(p, n, dir) == UNC_SIDE_NO &&
                   side_zip_of(key, kn, p, n)
                 : !dir && side_zip_of(p, n, key, kn))
            return r;
        acc += nx - r;
        if (acc >= UNC_PROGRESS_STEP) {
            acc = 0;
            if (z->ps && unc_progress_at(z->ps, z->ps->done) != UNC_OK)
                z->abort = 1;
        }
        r = nx;
    }
    return SIDE_NONE;
}

/* A file's sidecar is the first one naming it after it, round the
 * directory: in the Finder's order that is a few records on, past the
 * folder records under __MACOSX. A sidecar pairs with the file it names
 * only if that file's own search finds it, so of two sidecars for one
 * file, the other comes out as itself (DECISIONS.md 2026-10-17, *the
 * sidecars Mac OS X left beside the file*). */
uint32_t unc_side_zip_pair(UncSideZip *z, uint32_t rel, int *isside)
{
    const uint8_t *p, *tp;
    uint32_t n, tn, t;
    int dir, tdir, kind;

    *isside = 0;
    if (side_rec(z, rel, &p, &n, &dir) == SIDE_NONE) return SIDE_NONE;
    kind = unc_side_zip_kind(p, n, dir);
    if (kind == UNC_SIDE_DIR) return SIDE_NONE;
    if (kind == UNC_SIDE_NO) {
        z->lastfile = rel;
        if (!SIDE_HAS(z->sides, side_hash(p, n, 0))) return SIDE_NONE;
        return side_scan(z, rel, p, n, 0);
    }
    *isside = 1;
    if (!SIDE_HAS(z->files, side_hash(p, n, side_skip(p, n)))) return SIDE_NONE;
    /* Its file is most often the last one walked (the Finder's order),
     * which is one comparison; otherwise the directory is searched. */
    t = z->lastfile;
    if (t == SIDE_NONE || side_rec(z, t, &tp, &tn, &tdir) == SIDE_NONE ||
        !side_zip_of(p, n, tp, tn))
        t = side_scan(z, rel, p, n, 1);
    if (t == SIDE_NONE) return SIDE_NONE;
    (void)side_rec(z, t, &tp, &tn, &tdir);
    return side_scan(z, t, tp, tn, 0) == rel ? t : SIDE_NONE;
}
