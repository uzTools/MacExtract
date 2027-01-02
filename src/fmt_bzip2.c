/*
 * fmt_bzip2.c — a bzip2 file (`.bz2`, `.tbz`): one or more bzip2 streams,
 * each read by fmt_nufx_bz2.c, their output one file.
 *
 * Source: reference/bzip2/bzip2.c (bzip2 1.0.8, Julian Seward),
 *     uncompressStream: streams follow each other at a byte's start and are
 *     read until the file ends; what does not start a stream is an error
 *     where the first should be and "trailing garbage after EOF ignored"
 *     after one. The name is the file's without its suffix; the format has
 *     no name, date or size of its own.
 *
 * Harness: tests/harness/run_bzip2.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "unc_internal.h"

#define BZF_STAGE 512u

static int bzf_emit(void *ctx, const uint8_t *p, int32_t n)
{
    return unc_fork_write((UncForkOut *)ctx, p, (uint32_t)n);
}

int unc_bzip2_extract(UncCtx *c)
{
    UncBufIn in;
    UncForkOut out;
    UncEntryInfo e;
    uint8_t *iobuf;
    uint32_t hint, size = unc_io_size32(c->io), done0 = c->ps.done;
    int sret, first = 1, again = 0, est = UNC_OK, err = UNC_OK;

    iobuf = (uint8_t *)unc_alloc(c->al, UNC_IOBUF + UNC_IOBUF + BZF_STAGE);
    if (!iobuf) return UNC_ERR_MEM;
    if (c->io->seek(c->io->ctx, 0) < 0) {
        unc_free(c->al, iobuf);
        return UNC_ERR_IO;
    }
    unc_bufin_init(&in, c->io, &c->ps, iobuf, UNC_IOBUF);

    unc_entry_clear(&e);
    if (c->opt.name_hint && c->opt.name_hint_len)
        unc_entry_set_path(&e, c->opt.name_hint, c->opt.name_hint_len);
    e.data_size = UNC_SIZE_UNKNOWN;
    e.rsrc_size = 0;
    unc_entry_note(&e, c->opt.own);
    sret = c->sink->begin_entry(c->sink->ctx, &e);
    if (sret != 0) {
        unc_free(c->al, iobuf);
        return sret < 0 ? UNC_ERR_SINK : UNC_OK;
    }
    unc_fork_out(&out, c, UNC_FORK_DATA, !c->opt.test_only, UNC_CK_NONE,
                 iobuf + UNC_IOBUF, UNC_IOBUF);
    while (!c->opt.list_only) {
        /* Text is a quarter or a fifth of itself in bzip2. Where there was
         * more, the decoder needs the old buffer and the new one at once. */
        hint = size - unc_bufin_tell(&in);
        hint = again || hint > 150000u ? 900000u : hint * 6u;
        est = unc_bz2_stream(&in, c->al, UNC_SIZE_UNKNOWN, hint, bzf_emit,
                             &out, iobuf + UNC_IOBUF + UNC_IOBUF, BZF_STAGE);
        if (est == UNC_ERR_MEM && first && !again && hint < 900000u &&
            unc_fork_pos(&out) == 0) {
            /* Both did not fit: from the start, with the most there is. */
            again = 1;
            c->ps.done = done0;
            if (c->io->seek(c->io->ctx, 0) < 0) { est = UNC_ERR_IO; break; }
            unc_bufin_init(&in, c->io, &c->ps, iobuf, UNC_IOBUF);
            continue;
        }
        if (est == UNC_ERR_FORMAT && !first) {
            est = unc_fatal(in.err) ? in.err : UNC_OK;
            break;
        }
        if (est != UNC_OK) {
            /* The input's own word for it: a Cancel, or the file's end. */
            if (est != UNC_ERR_MEM && est != UNC_ERR_SINK && in.err != UNC_OK)
                est = in.err;
            break;
        }
        first = 0;
        if (unc_bufin_peek(&in) < 0) {
            if (unc_fatal(in.err)) est = in.err;
            break;
        }
    }
    if (unc_fork_flush(&out) != UNC_OK) est = UNC_ERR_SINK;
    if (c->sink->end_entry(c->sink->ctx, est) < 0) err = UNC_ERR_SINK;
    else if (unc_fatal(est)) err = est;
    unc_free(c->al, iobuf);
    return err;
}
