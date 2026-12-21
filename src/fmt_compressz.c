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
 * Harness: tests/harness/run_macgzip.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

/* Twice UNC_IOBUF, as fmt_exo.c's readers: LZW hands back a phrase at a
 * time and the output is written in runs. */
#define EXO_BUF (2u * UNC_IOBUF)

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
    int err = UNC_OK;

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
                if (!c->opt.test_only &&
                    c->sink->write(c->sink->ctx, UNC_FORK_DATA, obuf, got) < 0) {
                    est = UNC_ERR_SINK;
                    break;
                }
            }
            unc_lzw_free(&z, c->al);
        }
    }
    if (c->sink->end_entry(c->sink->ctx, est) < 0) err = UNC_ERR_SINK;
    if (unc_fatal(est)) err = est;

out:
    unc_free(c->al, iobuf);
    return err;
}
