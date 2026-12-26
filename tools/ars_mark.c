/* ars_mark.c — which inputs enter Arsenic, for ci.sh's variant 1b.
 *
 * Linked into build/san/macextract-mark with -Wl,--wrap=unc_arsenic_decode:
 * the first call appends this process's command line to $UNC_ARS_MARK, then
 * every call goes on to the real decoder. The engine's objects are the ones
 * build/san/macextract links. tools/run_diff.py and run_robustness.py read
 * the file (--entered); an input that never comes here runs the same code
 * under -DUNC_ARS_FORCE_SAMPLED, which only sit_arsenic.c reads
 * (DECISIONS.md 2026-12-26, *the checks that were run twice*).
 *
 * SPDX-License-Identifier: 0BSD
 */
#define _POSIX_C_SOURCE 200809L
#include "../src/unc_internal.h"
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>

int __real_unc_arsenic_decode(UncBufIn *in, UncAlloc *al, uint32_t outlen,
                              UncForkOut *f);
int __wrap_unc_arsenic_decode(UncBufIn *in, UncAlloc *al, uint32_t outlen,
                              UncForkOut *f);

static void mark(void)
{
    const char *path = getenv("UNC_ARS_MARK");
    char b[8192];
    ssize_t n, i;
    int fd;
    if (!path) return;
    fd = open("/proc/self/cmdline", O_RDONLY);
    n = fd < 0 ? -1 : read(fd, b, sizeof b - 1);
    if (fd >= 0) close(fd);
    if (n <= 0) abort();
    for (i = 0; i < n; i++) if (b[i] == 0) b[i] = 1;
    b[n] = '\n';
    fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0 || write(fd, b, (size_t)n + 1) != n + 1) abort();
    close(fd);
}

int __wrap_unc_arsenic_decode(UncBufIn *in, UncAlloc *al, uint32_t outlen,
                              UncForkOut *f)
{
    static int done;
    if (!done) { done = 1; mark(); }
    return __real_unc_arsenic_decode(in, al, outlen, f);
}
