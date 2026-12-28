/* fmt_diamond_probe.c — Diamond's probe, in the sniffer's image.
 *
 * The format has no signature and no checksum (fmt_diamond.c), so what is
 * asked is that everything the file says about its own shape is true:
 *
 *   - the flag byte's two set bits are both there or both clear: a set's
 *     later disks open inside a fork, and are nobody's archive;
 *   - the blocks, each a length and its bytes, end exactly where the file
 *     does. An archive of n bytes costs one short read per 32 KB, and a
 *     file that is not one is dropped at the first length that does not
 *     fit;
 *   - the directory's first block is one Diamond could have written: a lone
 *     file's holds one entry, of a length its flags fix where it is stored
 *     and shorter than the longest where it is packed; a stored one of a
 *     folder's opens, past the Finder info, with an entry that fits;
 *     a packed one's last word leaves whole
 *     tokens under its map.
 *
 * What that lets past is measured: FORMATS.md, *Diamond*.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_diamond_priv.h"

/* A lone file's directory at its longest: flags, type and creator, dates,
 * Finder info and two counts. It is packed where that saves a byte. */
#define DIA_LONE_MAX (1u + 8u + 8u + 6u + 4u)

UncFormat unc_diamond_probe(const uint8_t *head, int32_t len, UncIO *io)
{
    uint32_t f, n, at, size, blocks = 0;
    uint8_t h[2];

    if (len < 14) return UNC_FORMAT_UNKNOWN;
    f = head[0];
    if ((f & DIA_SET) ? !(f & DIA_FIRST) : (f & DIA_FIRST))
        return UNC_FORMAT_UNKNOWN;
    n = unc_get_u16be(head + 1);
    if (n & 0x8000u) {
        /* A stored directory: its first entry, whose flags and name length
         * are in `head`. */
        uint32_t e, at0 = 3, need = 9;
        n = 0x10000u - n;
        if (f & DIA_TREE) {
            if (f & DIA_FINFO) at0 += 20;
            if (at0 + 2 > (uint32_t)len) return UNC_FORMAT_UNKNOWN;
        } else if (f & DIA_DIRBLOCKS) {
            return UNC_FORMAT_UNKNOWN;
        }
        e = head[at0];
        if (e & DIA_POP) return UNC_FORMAT_UNKNOWN;
        if (e & DIA_FOLDER) {
            if (!(f & DIA_TREE) || !(e & 31u)) return UNC_FORMAT_UNKNOWN;
            need = 1 + (e & 31u) + ((f & DIA_FINFO) ? 20u : 0u);
        } else {
            if (e & DIA_DATES) need += 8;
            if (f & DIA_FINFO) need += 6;
            if (e & DIA_DATA) need += (e & DIA_DATA1) ? 0 : 1;
            if (e & DIA_RSRC) need += (e & DIA_RSRC1) ? 0 : 1;
            if (f & DIA_TREE) {
                if (head[at0 + 1] == 0 || head[at0 + 1] > 31)
                    return UNC_FORMAT_UNKNOWN;
                need += 1u + head[at0 + 1];
            } else if (n > need + 2 || (e & DIA_POPS)) {
                return UNC_FORMAT_UNKNOWN;
            }
        }
        if (n < at0 - 3 + need) return UNC_FORMAT_UNKNOWN;
    } else if (!(f & DIA_TREE) && (n >= DIA_LONE_MAX || (f & DIA_DIRBLOCKS))) {
        return UNC_FORMAT_UNKNOWN;
    }

    size = unc_io_size32(io);
    if (size == UNC_SIZE_UNKNOWN) return UNC_FORMAT_UNKNOWN;
    for (at = 1; at < size; at += n) {
        if (size - at < 2 || unc_read_at(io, at, h, 2) != UNC_OK)
            return UNC_FORMAT_UNKNOWN;
        n = unc_get_u16be(h);
        at += 2;
        /* A full disk may hold a block's length and not the block. */
        if (at == size && (f & DIA_SET)) break;
        if (n & 0x8000u) n = 0x10000u - n;
        else if (at == 3) {
            /* The packed directory's last word: what it unmaps to is the
             * map and whole tokens of six bytes. */
            uint32_t m;
            if (n < 6 || n > size - at ||
                unc_read_at(io, at + n - 2, h, 2) != UNC_OK)
                return UNC_FORMAT_UNKNOWN;
            m = unc_get_u16be(h);
            m -= m >> 3;
            if (m < 6 || m % 6u != 0)
                return UNC_FORMAT_UNKNOWN;
        }
        if (n == 0 || n > DIA_BLOCK || n > size - at)
            return UNC_FORMAT_UNKNOWN;
        blocks++;
    }
    if (blocks <= (f & DIA_DIRBLOCKS)) return UNC_FORMAT_UNKNOWN;
    return (f & DIA_SET) ? UNC_FORMAT_DIASEG : UNC_FORMAT_DIAMOND;
}
