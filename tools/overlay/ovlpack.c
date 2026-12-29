/*
 * ovlpack.c — packs one overlay image for the bundle. A program of the build
 * machine, compiled and run by tools/overlay/mkbundle.py; what unpacks is
 * mac/ovl_part.inc.c, part_unpack.
 *
 *     ovlpack <dictionary> <image> <out>
 *
 * The format is this project's own, of ZX0's kind (Einar Saukas: Elias gamma
 * lengths, a repeated offset, an optimal parse), and no reader of ZX0 reads
 * it. A stream of bytes, with single bits taken from bytes of their own, high
 * bit first, each fetched when a bit is wanted and none is left:
 *
 *     gamma    v = 1; while the next bit is 0: v = 2v + the bit after it
 *     after a match, and at the start:
 *         0    gamma n, then n bytes as they are; and after those
 *                  0    gamma n: n bytes from the last match's offset
 *                  1    a match, as below
 *         1    a match: gamma h, a byte c, and the rest of a gamma v whose
 *              first bit is c's lowest: v + 1 bytes from the offset
 *              ((h - 1) << 7 | c >> 1) + 1 back
 *
 * It ends when the image is as long as it should be. An offset that reaches
 * before the image's start goes on in the dictionary, as if that lay before it.
 *
 * SPDX-License-Identifier: 0BSD
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXN   70000
#define STATES 16               /* parses kept a position, one an offset */
#define LITS   1024             /* the longest run of literals tried */

typedef struct {
    int cost, off, lit;         /* bits; the last match's offset; ends in one */
    int from, state, len;       /* where it came from */
    int fresh;                  /* a match with an offset of its own */
} State;

static unsigned char in[MAXN], out[MAXN];
static State st[MAXN + 1][STATES];
static int count[MAXN + 1];

static int gamma_bits(int v)
{
    int n = 1;
    for (; v > 1; v >>= 1) n += 2;
    return n;
}

static void add(int p, State s)
{
    int i, worst = 0;
    for (i = 0; i < count[p]; i++) {
        if (st[p][i].off == s.off && st[p][i].lit == s.lit) {
            if (s.cost < st[p][i].cost) st[p][i] = s;
            return;
        }
        if (st[p][i].cost > st[p][worst].cost) worst = i;
    }
    if (count[p] < STATES) st[p][count[p]++] = s;
    else if (s.cost < st[p][worst].cost) st[p][worst] = s;
}

static int outn, bitat, bitleft;
static void bit(int b)
{
    if (bitleft == 0) { bitat = outn++; out[bitat] = 0; bitleft = 8; }
    bitleft--;
    out[bitat] |= (unsigned char)(b << bitleft);
}
/* `skip`: without its first bit, which went elsewhere. */
static void gamma_put(int v, int skip)
{
    int n = 0;
    while (v >> (n + 1)) n++;
    while (n-- > 0) {
        if (!skip) bit(0);
        skip = 0;
        bit((v >> n) & 1);
    }
    if (!skip) bit(1);
}

static int load(const char *path, unsigned char *to, int room)
{
    FILE *f = fopen(path, "rb");
    int n;
    if (f == NULL) { perror(path); exit(1); }
    n = (int)fread(to, 1, (size_t)room, f);
    if (n == room) { fprintf(stderr, "ovlpack: %s is too long\n", path); exit(1); }
    fclose(f);
    return n;
}

int main(int argc, char **argv)
{
    static int head[65536], prev[MAXN], order[MAXN][2];
    int dict, end, p, i, n;
    State s;
    FILE *f;
    if (argc != 4) { fprintf(stderr, "ovlpack dictionary image out\n"); return 2; }
    dict = load(argv[1], in, 16384);
    end = dict + load(argv[2], in + dict, 32770);
    if (end == dict) { fprintf(stderr, "ovlpack: nothing to pack\n"); return 1; }
    for (i = 0; i < 65536; i++) head[i] = -1;
    memset(&s, 0, sizeof s);
    s.off = 1;
    add(dict, s);
    for (p = 0; p < end; p++) {
        int key = p + 1 < end ? in[p] << 8 | in[p + 1] : -1;
        if (p >= dict) {
            int best = 0, q, longest = 1;
            for (i = 0; i < count[p]; i++) {
                State *a = &st[p][i];
                if (a->cost < st[p][best].cost) best = i;
                s.from = p; s.state = i; s.off = a->off; s.fresh = 0;
                if (!a->lit) {
                    s.lit = 1;
                    for (n = 1; n <= LITS && p + n <= end; n++) {
                        s.len = n;
                        s.cost = a->cost + 1 + gamma_bits(n) + 8 * n;
                        add(p + n, s);
                    }
                } else if (a->off <= p) {
                    s.lit = 0;
                    for (n = 0; p + n < end && in[p + n] == in[p + n - a->off]; n++) {
                        s.len = n + 1;
                        s.cost = a->cost + 1 + gamma_bits(n + 1);
                        add(p + n + 1, s);
                    }
                }
            }
            s.state = best; s.lit = 0; s.fresh = 1;
            /* Nearest first: of two offsets that give a length, the near. */
            for (q = key < 0 ? -1 : head[key]; q >= 0; q = prev[q]) {
                for (n = 2; p + n < end && in[p + n] == in[q + n]; n++) ;
                for (; longest < n; ) {
                    s.len = ++longest;
                    s.off = p - q;
                    s.cost = st[p][best].cost + 1 +
                             gamma_bits(((s.off - 1) >> 7) + 1) + 7 +
                             gamma_bits(longest - 1);
                    add(p + longest, s);
                }
            }
        }
        if (key >= 0) { prev[p] = head[key]; head[key] = p; }
    }
    /* Back along the cheapest, then written forwards. */
    for (i = n = 0; i < count[end]; i++)
        if (st[end][i].cost < st[end][n].cost) n = i;
    for (p = end, i = 0; p > dict; i++) {
        order[i][0] = p; order[i][1] = n;
        s = st[p][n];
        p = s.from; n = s.state;
    }
    while (i-- > 0) {
        s = st[order[i][0]][order[i][1]];
        if (s.fresh) {
            int o = s.off - 1, v = s.len - 1;
            bit(1);
            gamma_put((o >> 7) + 1, 0);
            out[outn++] = (unsigned char)((o & 0x7F) << 1 | (v == 1));
            if (v > 1) gamma_put(v, 1);
        } else {
            bit(0);
            gamma_put(s.len, 0);
            if (s.lit) {
                memcpy(out + outn, in + s.from, (size_t)s.len);
                outn += s.len;
            }
        }
    }
    f = fopen(argv[3], "wb");
    if (f == NULL || fwrite(out, 1, (size_t)outn, f) != (size_t)outn ||
        fclose(f) != 0) { perror(argv[3]); return 1; }
    return 0;
}
