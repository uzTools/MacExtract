/* ovl_twin.c — a file the archive wrote before, opened to be read back
 * (UncSink.reopen), for RAR 5's hard links and files kept once. In the image
 * of its method: the application's own code, which only such an archive runs
 * (DECISIONS.md 2026-12-31, *the 416 bytes every Macintosh paid for a link*).
 *
 * The path is taken as sink_begin takes one, by the application's own
 * functions. A file that was numbered is another's bytes there, or nobody's,
 * which the engine finds out by the archive's checksum.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "overlay.h"
#include "ovl_twin.h"

#ifdef macintosh
#include <Files.h>
#include <Dialogs.h>
#include "macextract.h"
#include "../../mac/fm_inline.h"        /* its own FSClose, GetEOF */
#include "../../mac/seg_types.h"

#include "../../mac/dir_hash.inc.c"

int32_t ovl_twin(const void *a, const void *b)
{
    const OvlTwinArgs *t = (const OvlTwinArgs *)a;
    const SegSetupFns *x = (const SegSetupFns *)b;
    const uint8_t *nm;
    long dir = t->root, size;
    uint32_t lost;
    int i, start = 0, len, d, e, f;
    Str63 comp;

    if (t->of == NULL) {
        FSClose(t->f->refNum);
        return 0;
    }
    nm = t->of->name;
    len = t->of->name_len;
    if (t->of->name_utf8) len = x->Utf8ToMacRoman((uint8_t *)nm, len, &lost);
    for (i = 0; i < len; i++)
        if (nm[i] == '/') {
            x->ComponentToStr63(nm + start, i - start, comp);
            if (x->EnsureDir(t->sink, dir, comp, DirHash(nm + start, i - start),
                             dir == t->root, &dir, &d, &e, &f) != noErr)
                return -1;
            start = i + 1;
        }
    x->ComponentToStr63(nm + start, len - start, comp);
    if (x->MyOpenFork(t->vol, dir, comp, fsRdPerm, 0, &t->f->refNum) != noErr)
        return -1;
    (void)GetEOF(t->f->refNum, &size);
    t->f->size = (uint32_t)size;
    t->f->pos = 0;
    t->io->ctx = t->f;
    t->io->read = x->fio_read;
    t->io->seek = x->fio_seek;
    t->io->tell = x->fio_tell;
    t->io->size = x->fio_size;
    return 0;
}
#else
/* The images of the host lane, which has no File Manager. */
int32_t ovl_twin(const void *a, const void *b)
{
    (void)a;
    (void)b;
    return -1;
}
#endif
