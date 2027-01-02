/* fmt_shar.c — shell archives, the text Unix sources were posted as.
 *
 * A shell archive is a Bourne shell script that writes its files when it is
 * run. Nothing is run here: the commands below are recognised, and every
 * other line is passed over.
 *
 * Sources:
 *   unshar 1.11 (Amanda Walker, Sak Wathanasin; public domain), the classic
 *       Macintosh's own reader, its C source in fixtures/
 *       derived-unshar_1.11_folder.sit: it too recognises lines, `sed` and
 *       `cat` with a here-document, the name after `>`, the end word after
 *       `<<`, `if test ! -d` and `cd`, and runs nothing.
 *   GNU sharutils 4.2.1 and 4.15.2 (GPL, read and run, none of their code
 *       here): src/shar.c for what `shar` writes round a file — `test N -eq`
 *       and `wc -c`, `set CC YY MM DD hh mm ss F`, `$shar_touch -am
 *       MMDDhhmmYY F`, `chmod MODE F`, `| uudecode`, `gzip -d <`, and a file
 *       carried from one part to the next by `>>`.
 *   POSIX.1-2017, Shell Command Language: here-documents (2.7.4), and what
 *       a backslash does in one whose end word is not quoted; `uudecode`,
 *       the historical algorithm.
 *   604 archives off the CD-ROMs Discmaster indexes, 104 of them from a
 *       Macintosh disc (FORMATS.md, *Shell archives*), for which forms are
 *       written.
 *
 * Each file is read twice: once to measure it and read the lines after it,
 * which hold its size, date, lock and final name, and once to write it.
 *
 * Text keeps the line ends the archive has. The size a `wc -c` test states
 * is compared with the bytes as they stand and with one byte a line end, as
 * the archive was before something gave it CR LF.
 *
 * Harness: tests/harness/run_shar.py
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_shar_priv.h"
#include "unc_date.h"

#define SH_LINE   1024     /* a command line, or a piece of a text line   */
#define SH_PATH   1024
#define SH_TERM   256
#define SH_PRE    32       /* the prefix a sed script strips              */
#define SH_CHUNKS 32       /* the pieces of one file across parts         */
#define SH_AFTER  40       /* lines read after a file for what they say   */
#define SH_AFTERC 400      /* the same when the file goes on in a part    */
#define SH_MISS   8        /* here-documents with no end, before they are
                            * no longer looked for: each look reads on to
                            * the end of the file                         */
#define SH_NONE   0xFFFFFFFFu

typedef struct ShRun {
    UncCtx    *c;
    UncBufIn   in;
    UncForkOut out;
    uint32_t   base, done0;
    uint32_t   lat;            /* where the line in `line` began          */
    uint32_t   packed;         /* of a file that is unpacked, before      */
    uint32_t   raw, norm;      /* bytes of the file: as they stand, and
                                * with one a line end                     */
    int32_t    llen;
    /* What the command being read asks for. */
    uint8_t    sed;            /* 1: strip `pre`; 2: a script not read    */
    uint8_t    npre, any;      /* `any`: strip that many, whatever it is  */
    uint8_t    anchored;
    uint8_t    hquoted, hdash;
    uint8_t    uu;             /* through uudecode: 1 before `begin`,
                                * 2 in the data, 3 past its end           */
    uint8_t    append;
    /* The line. */
    uint8_t    eol[2], neol;
    uint8_t    sol, more;      /* the piece starts a line; goes on        */
    uint8_t    live;           /* the text holds a live $ or backquote    */
    uint8_t    uubad;
    uint8_t    miss, started, varok;
    uint8_t    head[3], tail[8];            /* of what uudecode made      */
    /* The bytes of a packed file, for its decoder to pull (sh_pull). */
    const struct ShFile *pf;
    const uint8_t *pp;
    int32_t    pn;
    int        perr;
    uint8_t    pi, pin;        /* the piece; whether it is begun          */
    uint32_t   at[SH_CHUNKS];  /* the command line of each piece          */
    uint8_t    iobuf[UNC_IOBUF];
    uint8_t    obuf[UNC_IOBUF];
    uint8_t    line[SH_LINE + 2];
    uint8_t    w[SH_LINE + 4];
    uint8_t    term[SH_TERM];
    uint8_t    pre[SH_PRE];
    uint8_t    var[32], val[SH_TERM];   /* the last NAME=word             */
    uint8_t    name[SH_PATH];           /* the file, as its command has it */
    uint8_t    cwd[SH_PATH];            /* the folder `cd` left us in      */
    uint8_t    path[2 * SH_PATH];
} ShRun;

static uint32_t sh_tell(const ShRun *r)
{
    return r->base + unc_bufin_tell(&r->in);
}

static int sh_seek(ShRun *r, uint32_t at)
{
    r->c->ps.done = r->done0 + at;
    if (r->c->io->seek(r->c->io->ctx, at) < 0) return UNC_ERR_IO;
    unc_bufin_init(&r->in, r->c->io, &r->c->ps, r->iobuf, UNC_IOBUF);
    r->base = at;
    r->more = 0;
    return UNC_OK;
}

/* `s` into `d`, which holds `cap`: 0 when it does not fit. */
static int sh_copy(uint8_t *d, const uint8_t *s, int32_t cap)
{
    int32_t i;
    for (i = 0; i < cap; i++)
        if (!(d[i] = s[i])) return 1;
    d[0] = 0;
    return 0;
}

static int sh_same(const uint8_t *a, const uint8_t *b)
{
    return unc_shar_eq(a, (const char *)b);
}

/* A line, or the next SH_LINE bytes of a long one, from line[at] on.
 * Returns 1, 0 at the end of the file, or an error. */
static int sh_piece(ShRun *r, int32_t at)
{
    uint8_t *d = r->line;
    int32_t n = at;
    int b;

    r->sol = !r->more;
    r->more = 0;
    r->neol = 0;
    r->lat = sh_tell(r);
    for (;;) {
        const uint8_t *p;
        uint32_t got = unc_bufin_span(&r->in, &p), i, room;
        if (!got) {
            b = unc_bufin_next(&r->in);
            if (b < 0) {
                if (r->in.err != UNC_ERR_TRUNCATED) return r->in.err;
                r->llen = n;
                d[n] = 0;
                return n > at;
            }
            r->in.pos--;           /* the refill's first byte, in the span */
            continue;
        }
        room = (uint32_t)(SH_LINE - n);
        if (got > room) got = room;
        for (i = 0; i < got; i++) {
            uint8_t ch = p[i];
            if (ch == '\n' || ch == '\r') break;
            d[n++] = ch;
        }
        unc_bufin_drop(&r->in, i);
        if (i < got) break;
        if (n == SH_LINE) {
            r->more = 1;
            r->llen = n;
            d[n] = 0;
            return 1;
        }
    }
    b = unc_bufin_next(&r->in);
    r->eol[0] = (uint8_t)b;
    r->neol = 1;
    if (b == '\r' && unc_bufin_peek(&r->in) == '\n') {
        unc_bufin_next(&r->in);
        r->eol[1] = '\n';
        r->neol = 2;
    }
    r->llen = n;
    d[n] = 0;
    return 1;
}

/* A command line whole, the lines a backslash carries on joined to it. What
 * does not fit is dropped. */
static int sh_cmdline(ShRun *r)
{
    uint32_t lat;
    int k = sh_piece(r, 0);
    lat = r->lat;
    while (k == 1 && !r->more && r->llen && r->line[r->llen - 1] == '\\') {
        k = sh_piece(r, r->llen - 1);
        if (k == 0) k = 1;
    }
    while (k == 1 && r->more) k = sh_piece(r, SH_LINE - 1);
    if (k == 0 && r->more) k = 1;
    r->lat = lat;
    return k;
}

/* A sed script that strips what a line begins with: `s/^X//`, `s/.//`, any
 * delimiter, literal characters and dots. */
static void sh_script(ShRun *r, const uint8_t *s)
{
    uint8_t d;
    int n = 0;

    r->sed = 2;
    r->anchored = 0;
    r->any = 1;
    if (*s++ != 's' || !(d = *s++)) return;
    if (*s == '^') { r->anchored = 1; s++; }
    while (*s && *s != d) {
        if (*s == '[' || *s == '*' || *s == '$') return;
        if (*s != '.') r->any = 0;
        if (*s == '\\') {
            s++;
            if (!*s || (*s >= '0' && *s <= '9') || *s == '(' || *s == '{')
                return;
        } else if (*s == '.' && !r->any) return;
        if (n == SH_PRE) return;
        r->pre[n++] = *s++;
    }
    if (!*s || s[1] != d || s[2]) return;
    if (!r->anchored && !r->any) return;
    r->npre = (uint8_t)n;
    r->sed = 1;
}

/* The last step of a path. The folder before it may be a variable:
 * `gzip -dc ${lock_dir}/gzi`. */
static const uint8_t *sh_leaf(const uint8_t *s)
{
    const uint8_t *f = s;
    for (; *s; s++)
        if (*s == '/') f = s + 1;
    return f;
}

/* A file or folder nobody means to keep: the system's, or one `shar` makes
 * for the run and removes (`_sh12345`, `_shar_wnt_.tmp`, `_sharnew.tmp`). */
static int sh_private(const uint8_t *f)
{
    if (!*f) return 1;
    if (f[0] == '_' && f[1] == 's' && f[2] == 'h' &&
        ((f[3] >= '0' && f[3] <= '9') || (f[3] == 'a' && f[4] == 'r') ||
         unc_shar_eq(f + 3, "PID")))
        return 1;
    if (f[0] == '/' && ((f[1] == 't' && f[2] == 'm' && f[3] == 'p') ||
                        (f[1] == 'd' && f[2] == 'e' && f[3] == 'v')))
        return 1;
    return 0;
}

/* Where a command writes: its name into r->name. `text`: a here-document,
 * whose file may be private and still be decoded into one that is not. */
static int sh_target(ShRun *r, const ShCmd *c, int text)
{
    const uint8_t *f = c->out;
    if (!f) return 0;
    if (c->outdyn) {
        if (*f != '$') return 0;
        if (r->varok && sh_same(f + 1, r->var)) {
            f = r->val;                     /* `> $OUT`, set just above */
        } else {                            /* `> ${lock_dir}/uue`      */
            const uint8_t *l = sh_leaf(f);
            if (!text || l == f || *l == '$' || !sh_copy(r->name + 5, l, SH_PATH - 5))
                return 0;
            r->name[0] = '_'; r->name[1] = 's'; r->name[2] = 'h';
            r->name[3] = '0'; r->name[4] = '/';
            return 1;
        }
    }
    if (sh_private(f) && !(text && f[0] == '_')) return 0;
    return sh_copy(r->name, f, SH_PATH);
}

/* A command that writes a file from a here-document: what it asks for, into
 * `r`. `next` is the rest of the line, where `| uudecode` is; the command's
 * words are spent. 1, or 0 when it is not one. */
static int sh_take(ShRun *r, const ShCmd *c, const uint8_t *next)
{
    const uint8_t *script;
    ShCmd n;

    /* `uudecode <<`, and `$unpacker <<` where the script chose one: read as
     * a document, and passed over when no `begin` line is in it. */
    int uu = c->here && c->nw == 1 && !c->out && !c->piped &&
             ((c->dyn & 1) || unc_shar_eq(c->w[0], "uudecode"));

    if (!unc_shar_reads(c, &script) && !uu) return 0;
    if (!sh_copy(r->term, c->here, SH_TERM)) return 0;
    r->hquoted = c->hquoted;
    r->hdash = c->hdash;
    r->append = c->append;
    r->sed = 0;
    r->uu = 0;
    if (script) sh_script(r, script);
    if (c->piped || uu) {
        if (c->out || !next) return 0;
        if (!uu) {
            unc_shar_cmd(next, r->w, &n);
            if (!n.nw || !unc_shar_eq(n.w[0], "uudecode")) return 0;
        }
        r->uu = 1;
        r->append = 0;
        r->name[0] = 0;
        return 1;
    }
    return sh_target(r, c, 1);
}

/* In a here-document whose end word is not quoted a backslash quotes $, `
 * and itself and joins lines; a live $ or ` would be the shell's to fill in,
 * and is noted. */
static void sh_expand(ShRun *r)
{
    int32_t i, n = 0;
    for (i = 0; i < r->llen; i++) {
        uint8_t ch = r->line[i], nx = i + 1 < r->llen ? r->line[i + 1] : 0;
        if (ch == '\\') {
            if (i + 1 == r->llen && r->neol) { r->neol = 0; break; }
            if (nx == '\\' || nx == '$' || nx == '`') { ch = nx; i++; }
        } else if (ch == '`' ||
                   (ch == '$' && ((nx >= '0' && nx <= '9') || nx == '_' ||
                                  ((nx | 0x20) >= 'a' && (nx | 0x20) <= 'z') ||
                                  nx == '{' || nx == '(' || nx == '$' ||
                                  nx == '*' || nx == '@' || nx == '#' ||
                                  nx == '?' || nx == '!' || nx == '-')))
            r->live = 1;
        r->line[n++] = ch;
    }
    r->llen = n;
}

/* One line of a uuencoded document: its bytes over the line itself. Returns
 * how many; sets r->name from `begin`. */
static int32_t sh_uu(ShRun *r, const uint8_t *p, int32_t len)
{
    int32_t n, got = 0, i;
    uint8_t *o = r->w;

    if (r->uu == 1) {
        if (len > 10 && p[0] == 'b' && p[1] == 'e' && p[2] == 'g' &&
            p[3] == 'i' && p[4] == 'n' && p[5] == ' ') {
            i = 6;
            while (i < len && p[i] != ' ') i++;
            while (i < len && p[i] == ' ') i++;
            /* `p` is in r->line, which ends with a NUL. */
            if (i < len && sh_copy(r->name, p + i, SH_PATH)) r->uu = 2;
        }
        return 0;
    }
    if (r->uu != 2 || !len) return 0;
    n = (p[0] - 0x20) & 0x3f;
    if (!n || (len == 3 && p[0] == 'e' && p[1] == 'n' && p[2] == 'd')) {
        r->uu = 3;
        return 0;
    }
    for (i = 1; got < n; i += 4) {
        uint8_t q[4];
        int k;
        for (k = 0; k < 4; k++) {          /* a line may have lost spaces */
            uint8_t ch = i + k < len ? p[i + k] : (uint8_t)' ';
            if (ch < 0x20 || ch > 0x60) r->uubad = 1;
            q[k] = (uint8_t)((ch - 0x20) & 0x3f);
        }
        o[0] = (uint8_t)(q[0] << 2 | q[1] >> 4);
        o[1] = (uint8_t)(q[1] << 4 | q[2] >> 2);
        o[2] = (uint8_t)(q[2] << 6 | q[3]);
        o += 3;
        got += 3;
    }
    return n;
}

/* The next line of a here-document as the file has it, at *at, counted in
 * raw and norm: 2; or 1 at the end word, 0 when the archive ends first, or an
 * error. */
static int sh_step(ShRun *r, const uint8_t **at, int32_t *len)
{
    const uint8_t *p = r->line;
    int32_t n, i;
    int k = sh_piece(r, 0);
    if (k != 1) return k;
    n = r->llen;
    if (r->hdash && r->sol)
        while (n && *p == '\t') { p++; n--; }
    if (r->sol && !r->more) {
        for (i = 0; i < n && p[i] == r->term[i]; i++) ;
        if (i == n && !r->term[i]) return 1;
    }
    if (!r->hquoted) {
        int32_t cut = (int32_t)(p - r->line);
        sh_expand(r);
        n = r->llen - cut;
        if (n < 0) n = 0;
    }
    if (r->sed == 1 && r->sol && n >= r->npre) {
        for (i = 0; i < r->npre && (r->any || p[i] == r->pre[i]); i++) ;
        if (i == r->npre) { p += i; n -= i; }
    }
    if (r->uu) {
        n = sh_uu(r, p, n);
        p = r->w;
        r->neol = 0;
        if (!r->raw && n > 2)
            for (i = 0; i < 3; i++) r->head[i] = p[i];
        if (n) {
            for (i = 0; i + n < 8; i++) r->tail[i] = r->tail[i + n];
            for (; i < 8; i++) r->tail[i] = p[n - 8 + i];
        }
    }
    r->raw += (uint32_t)n + r->neol;
    r->norm += (uint32_t)n + (r->neol != 0);
    *at = p;
    *len = n;
    return 2;
}

/* The text of a here-document, from the line after its command to its end
 * word, and with `write` written. Returns as sh_step, but never 2. */
static int sh_body(ShRun *r, int write)
{
    for (;;) {
        const uint8_t *p;
        int32_t n;
        int k = sh_step(r, &p, &n);
        if (k != 2) return k;
        if (!write) continue;
        if (unc_fork_write(&r->out, p, (uint32_t)n) != UNC_OK ||
            (r->neol && unc_fork_write(&r->out, r->eol, r->neol) != UNC_OK))
            return UNC_ERR_SINK;
    }
}

/* A here-document no file comes of: past it, or where it was when it has no
 * end. */
static int sh_pass(ShRun *r, const ShCmd *c)
{
    uint32_t here = sh_tell(r), raw = r->raw, norm = r->norm;
    int k;
    if (r->miss >= SH_MISS || !sh_copy(r->term, c->here, SH_TERM) ||
        !r->term[0]) return UNC_OK;
    r->hdash = c->hdash;
    r->hquoted = 1;
    r->sed = r->uu = 0;
    k = sh_body(r, 0);
    r->raw = raw;                  /* the file's, which may be measured   */
    r->norm = norm;
    if (k) return k < 0 ? k : UNC_OK;
    r->miss++;
    return sh_seek(r, here);
}

/* All digits: the number, or SH_NONE. */
static uint32_t sh_num(const uint8_t *s)
{
    uint32_t v = 0;
    if (!*s) return SH_NONE;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || v > 429496728u) return SH_NONE;
        v = v * 10u + (uint32_t)(*s - '0');
    }
    return v;
}

static uint32_t sh_two(const uint8_t *s)
{
    return (uint32_t)(s[0] - '0') * 10u + (uint32_t)(s[1] - '0');
}

/* A local time, as `touch` takes one, to the Macintosh's. */
static uint32_t sh_date(uint32_t y, uint32_t mo, uint32_t d, uint32_t h,
                        uint32_t mi, uint32_t s)
{
    uint32_t t;
    if (y < 1980 || y > 2040 || !mo || mo > 12 || !d || d > 31 || h > 23 ||
        mi > 59 || s > 59) return 0;
    t = unc_dos_to_mac((y - 1980) << 9 | mo << 5 | d,
                       h << 11 | mi << 5 | s >> 1);
    return t ? t + (s & 1) : 0;
}

/* What a file's own lines say of it. */
typedef struct ShFile {
    uint32_t want;             /* its size, or SH_NONE                    */
    uint32_t date;
    uint32_t resume;           /* where the walk goes on                  */
    uint8_t  npart;            /* pieces in r->at                         */
    uint8_t  lock;
    uint8_t  pack;             /* packed by gzip, compress, bzip2, xz: 1-4 */
    uint8_t  open;             /* 1 to 3: unpacked here, by its magic      */
    uint8_t  cont;             /* it goes on in a part not seen yet       */
    uint8_t  uu;               /* a later line decodes it                 */
    uint8_t  made;             /* uudecode made it, on its own line       */
    int      est;
} ShFile;

/* A word that stands for a count: `wc -c < F`, or the variable a writer
 * keeps it in, `$len`, `$Wc_c` or `$shar_count`. */
static int sh_counts(const uint8_t *s)
{
    if (s[0] == '$')
        return unc_shar_eq(s + 1, "len") || unc_shar_eq(s + 1, "Wc_c") ||
               unc_shar_eq(s + 1, "shar_count");
    for (; *s; s++)
        if (s[0] == 'w' && s[1] == 'c' && s[2] == ' ') return 1;
    return 0;
}

static void sh_after(ShRun *r, const ShCmd *c, ShFile *f)
{
    uint8_t *const *w = c->w;
    const uint8_t *last = w[c->nw - 1];
    int i, n = c->nw;

    if (unc_shar_eq(w[0], "test") || unc_shar_eq(w[0], "[")) {
        for (i = 2; i + 1 < n && f->want == SH_NONE; i++) {
            if (!unc_shar_eq(w[i], "-ne") && !unc_shar_eq(w[i], "-eq") &&
                !unc_shar_eq(w[i], "!=")) continue;
            if (c->dyn >> (i + 1) & 1 && sh_counts(w[i + 1]))
                f->want = sh_num(w[i - 1]);
            else if (c->dyn >> (i - 1) & 1 && sh_counts(w[i - 1]))
                f->want = sh_num(w[i + 1]);
        }
    } else if (unc_shar_eq(w[0], "set") && n == 9 && sh_same(w[8], r->name)) {
        for (i = 1; i < 8; i++) if (sh_num(w[i]) > 99u) return;
        f->date = sh_date(sh_num(w[1]) * 100u + sh_num(w[2]), sh_num(w[3]),
                          sh_num(w[4]), sh_num(w[5]), sh_num(w[6]),
                          sh_num(w[7]));
    } else if (n == 4 && unc_shar_eq(w[1], "-am") && sh_same(last, r->name) &&
               (unc_shar_eq(w[0], "$shar_touch") ||
                unc_shar_eq(w[0], "touch"))) {
        for (i = 0; w[2][i] >= '0' && w[2][i] <= '9'; i++) ;
        if (i == 10 && !w[2][10]) {
            uint32_t y = sh_two(w[2] + 8);
            f->date = sh_date(y + (y < 69 ? 2000u : 1900u), sh_two(w[2]),
                              sh_two(w[2] + 2), sh_two(w[2] + 4),
                              sh_two(w[2] + 6), 0);
        }
    } else if (unc_shar_eq(w[0], "chmod") && n == 3 &&
               sh_same(last, r->name)) {
        uint32_t m = 0;
        for (i = 0; w[1][i] >= '0' && w[1][i] <= '7'; i++)
            m = m * 8u + (uint32_t)(w[1][i] - '0');
        if (i >= 3 && !w[1][i])
            f->lock = m & 0200u ? UNC_LOCK_NO : UNC_LOCK_YES;
    } else if (unc_shar_eq(w[0], "mv") && n >= 3 &&
               sh_same(w[n - 2], r->name) && !(c->dyn >> (n - 1) & 1)) {
        sh_copy(r->name, last, SH_PATH);
    } else if (c->out && !c->outdyn && (c->in || n > 1) &&
               sh_same(sh_leaf(c->in ? c->in : last), sh_leaf(r->name))) {
        static const char *const tool[8] = { "gzip", "compress", "bzip2",
            "xz", "gunzip", "uncompress", "bunzip2", "unxz" };
        for (i = 0; i < 8 && !unc_shar_eq(w[0], tool[i]); i++) ;
        if (i < 8 && sh_copy(r->name, c->out, SH_PATH))
            f->pack = (uint8_t)((i & 3) + 1);
    } else {
        /* `echo File F is continued in part 2`, quoted whole, in pieces
         * or not at all. */
        for (i = 1; i < n; i++) {
            const char *m = "is continued in part";
            const uint8_t *s = w[i];
            int k = 0;
            for (; *s && m[k]; s++) {
                for (k = 0; m[k] && s[k] == (uint8_t)m[k]; k++) ;
            }
            if (!m[k] || (i + 2 < n && unc_shar_eq(w[i], "is") &&
                          unc_shar_eq(w[i + 1], "continued") &&
                          unc_shar_eq(w[i + 2], "in"))) f->cont = 1;
        }
    }
}

/* Back at the text of piece `i`, its command read again. */
static int sh_again(ShRun *r, int i)
{
    const uint8_t *p = r->line;
    ShCmd c;
    int k = sh_seek(r, r->at[i]);
    if (k == UNC_OK) k = sh_cmdline(r);
    if (k != 1) return k < 0 ? k : UNC_ERR_IO;
    while ((p = unc_shar_cmd(p, r->w, &c)) != 0)
        if (c.here) return sh_take(r, &c, p) ? UNC_OK : UNC_ERR_IO;
    return UNC_ERR_IO;
}

/* Does this command decode the file just written: `uudecode F`,
 * `uudecode < F` or `cat F | uudecode`? */
static int sh_decodes(const ShRun *r, const ShCmd *c, const uint8_t *next)
{
    const uint8_t *f = c->in ? c->in : c->nw == 2 ? c->w[1] : 0;
    if (!f || !(f[0] == '$' ? sh_same(sh_leaf(f), sh_leaf(r->name))
                            : sh_same(f, r->name))) return 0;
    if (unc_shar_eq(c->w[0], "uudecode")) return 1;
    if (!c->piped || !unc_shar_eq(c->w[0], "cat")) return 0;
    while (*next == '|' || *next == ' ') next++;
    return next[0] == 'u' && next[1] == 'u' && next[2] == 'd';
}

/* The file measured again through uudecode, which names it. One with no
 * document in it stays as it was. */
static int sh_decode(ShRun *r, ShFile *f)
{
    uint32_t here = sh_tell(r), raw = r->raw, norm = r->norm;
    uint8_t uu = 1, name[40];          /* a writer's own file: a short name */
    int k, i;
    if (!sh_copy(name, r->name, sizeof name)) return UNC_OK;
    r->raw = r->norm = 0;
    r->head[0] = 0;
    for (i = 0; i < f->npart; i++) {
        k = sh_again(r, i);
        if (k != UNC_OK) return k;
        if (!i) r->path[0] = 0;
        sh_copy(r->name, r->path, SH_PATH);
        r->uu = uu;
        k = sh_body(r, 0);
        if (k < 0) return k;
        sh_copy(r->path, r->name, SH_PATH);
        uu = r->uu;
    }
    if (!r->name[0]) {
        sh_copy(r->name, name, SH_PATH);
        r->raw = raw;
        r->norm = norm;
    } else {
        f->uu = 1;
        f->want = SH_NONE;          /* what was stated is the text's size */
        if (r->uu != 3 || r->uubad)
            f->est = r->uubad ? UNC_ERR_CORRUPT : UNC_ERR_TRUNCATED;
    }
    return sh_seek(r, here);
}

/* Measure the file whose command line began at `at`, and read what follows
 * it. Returns UNC_OK with f filled in, or an error that ends the walk. */
static int sh_measure(ShRun *r, ShFile *f, uint32_t at, int text)
{
    int left = SH_AFTER, k = 1;

    f->want = SH_NONE;
    f->date = 0;
    f->npart = f->lock = f->pack = f->open = f->cont = f->uu = f->made = 0;
    f->est = UNC_OK;
    r->raw = r->norm = 0;
    r->head[0] = 0;
    r->live = r->uubad = 0;
    if (text) {
        r->at[f->npart++] = at;
        if (r->append) f->est = UNC_ERR_TRUNCATED;   /* its start is not here */
        if (r->sed == 2) f->est = UNC_ERR_UNSUPPORTED;
        k = sh_body(r, 0);
        if (k < 0) return k;
        if (!k) f->est = UNC_ERR_TRUNCATED;
        if (r->uu && (r->uu != 3 || r->uubad))
            f->est = r->uubad ? UNC_ERR_CORRUPT : UNC_ERR_TRUNCATED;
        f->made = r->uu;
    }
    f->resume = sh_tell(r);

    while (k == 1 && left-- > 0) {
        const uint8_t *p;
        ShCmd c;
        k = sh_cmdline(r);
        if (k != 1) break;
        if (r->line[0] == '#' && r->line[1] == '!' && !f->cont) break;
        for (p = r->line; (p = unc_shar_cmd(p, r->w, &c)) != 0; ) {
            if (c.here) {
                const uint8_t *s;
                if (c.append && f->cont && f->npart < SH_CHUNKS &&
                    unc_shar_reads(&c, &s) && c.out && !c.outdyn &&
                    sh_same(c.out, r->name)) {
                    at = r->lat;
                    if (!sh_take(r, &c, p)) { k = 0; break; }
                    r->at[f->npart++] = at;
                    f->cont = 0;
                    k = sh_body(r, 0);
                    if (k < 0) return k;
                    if (!k) f->est = UNC_ERR_TRUNCATED;
                    f->resume = sh_tell(r);
                    left = SH_AFTER;
                    break;
                }
                if (unc_shar_reads(&c, &s) && (c.out || c.piped)) {
                    k = 0;                               /* the next file */
                } else {
                    k = sh_pass(r, &c);
                    if (k < 0) return k;
                    k = 1;
                }
                break;
            }
            if (!c.nw) {                       /* `> F`, the next file's */
                if (c.out && !sh_private(c.out)) { k = 0; break; }
                continue;
            }
            if (f->npart && !f->uu && sh_decodes(r, &c, p)) {
                k = sh_decode(r, f);
                if (k < 0) return k;
                k = 1;
                break;
            }
            if (unc_shar_eq(c.w[0], "cd") || unc_shar_eq(c.w[0], "mkdir") ||
                (!f->cont && r->line[0] == 'e' &&
                 unc_shar_eq(c.w[0], "exit"))) {
                if (!f->cont) { k = 0; break; }
            }
            {
                uint8_t was = f->cont;
                sh_after(r, &c, f);
                if (f->cont && !was) left = SH_AFTERC;
            }
        }
    }
    if (k < 0) return k;
    /* A writer's own file cut by the end of a part: its document names it. */
    if (f->cont && !f->uu && sh_private(r->name)) {
        k = sh_decode(r, f);
        if (k < 0) return k;
    }
    /* `gzip -d` reads compress's files too. Neither magic: as it is. */
    r->packed = r->raw;
    if (f->pack == 3 && r->head[0] == 'B' && r->head[1] == 'Z' &&
        r->head[2] == 'h') {
        f->open = 3;
        r->raw = r->norm = f->want;
    } else if (f->pack && r->head[0] == 0x1F) {
        if (f->pack == 1 && r->head[1] == 0x8B && r->head[2] == 8 &&
            r->raw >= 18) {
            f->open = 1;
            r->raw = r->norm = unc_get_u32le(r->tail + 4);
        } else if (r->head[1] == 0x9D) {
            f->open = 2;                       /* no size but the script's */
            r->raw = r->norm = f->want;
        }
    }
    if (f->est == UNC_OK) {
        if (f->cont) f->est = UNC_ERR_TRUNCATED;
        else if (r->live) f->est = UNC_ERR_UNSUPPORTED;
        else if (f->want != SH_NONE && (!f->pack || f->open) && f->want != r->raw &&
                 f->want != r->norm) f->est = UNC_ERR_CORRUPT;
    }
    return UNC_OK;
}

/* `cwd` and `name`, or an absolute `name` alone, made one path in r->path,
 * with no `.`, `..` or empty step. Returns its length. */
static uint32_t sh_path(ShRun *r, const uint8_t *name)
{
    const uint8_t *s = r->cwd;
    uint32_t n = 0;
    int pass;

    for (pass = *name == '/'; pass < 2; pass++) {
        if (pass) s = name;
        while (*s) {
            uint32_t k;
            while (*s == '/') s++;
            for (k = 0; s[k] && s[k] != '/'; k++) ;
            if (k == 2 && s[0] == '.' && s[1] == '.') {
                while (n && r->path[--n] != '/') ;
            } else if (k && !(k == 1 && s[0] == '.')) {
                uint32_t i;
                if (n) r->path[n++] = '/';
                for (i = 0; i < k; i++) r->path[n++] = s[i];
            }
            s += k;
        }
    }
    r->path[n] = 0;
    return n;
}

/* An entry begun: the sink's answer, or a negative error. */
static int sh_begin(ShRun *r, const ShFile *f, int dir)
{
    UncEntryInfo e;
    uint32_t n = sh_path(r, r->name);
    if (f && f->pack && !f->open && n + 5 < sizeof r->path) {  /* its own name, packed */
        static const char ext[4][4] = { "gz", "Z", "bz2", "xz" };
        const char *x = ext[f->pack - 1];
        r->path[n++] = '.';
        while (*x) r->path[n++] = (uint8_t)*x++;
        r->path[n] = 0;
    }
    unc_entry_clear(&e);
    unc_entry_set_path(&e, r->path, n);
    if (e.name_truncated) unc_entry_long_name(r->c, &e, r->path, n);
    e.data_size = e.rsrc_size = 0;
    if (dir) {
        e.is_dir = 1;
    } else {
        e.data_size = r->raw;      /* SH_NONE is UNC_SIZE_UNKNOWN */
        /* As ShrinkIt's threads are numbered: what keeps its image. */
        if (f->open) e.method_data = f->open == 1 ? 6 : f->open == 3 ? 7 : 0;
        e.mod_date = f->date;
        e.locked = f->lock;
    }
    return r->c->sink->begin_entry(r->c->sink->ctx, &e);
}

/* UncIO.read over what uudecode makes of the file's pieces. */
static int32_t sh_pull(void *ctx, void *buf, int32_t len)
{
    ShRun *r = (ShRun *)ctx;
    uint8_t *d = (uint8_t *)buf;
    int32_t n = 0;

    while (n < len) {
        int k;
        if (r->pn) {
            r->pn--;
            d[n++] = *r->pp++;
            continue;
        }
        if (!r->pin) {
            uint8_t uu = r->uu;
            if (r->pi == r->pf->npart) break;
            k = sh_again(r, r->pi);
            if (k != UNC_OK) { r->perr = k; return -1; }
            if (r->pf->uu) r->uu = uu;
            r->pin = 1;
        }
        k = sh_step(r, &r->pp, &r->pn);
        if (k < 0) { r->perr = k; return -1; }
        if (k != 2) {
            r->pn = 0;
            r->pin = 0;
            r->pi++;
        }
    }
    return n;
}

static int sh_emit(void *ctx, const uint8_t *p, int32_t n)
{
    return unc_fork_write(&((ShRun *)ctx)->out, p, (uint32_t)n);
}

/* The file a script unpacks, unpacked. Source: reference/notes/rfc1952.txt
 * for the gzip member; a `.Z`'s three bytes are src/fmt_compressz.c's. */
static int sh_unpack(ShRun *r, const ShFile *f)
{
    static const uint8_t zhead[2] = { 0x78, 0x9C };  /* plain deflate */
    UncAlloc *al = r->c->al;
    uint32_t size = r->raw, packed = r->packed;
    uint8_t crc[4], *buf = (uint8_t *)unc_alloc(al, 2u * UNC_IOBUF);
    UncBufIn in;
    UncIO io;
    int i, err = UNC_OK;

    if (!buf) return UNC_ERR_MEM;
    for (i = 0; i < 4; i++) crc[i] = r->tail[i];
    io.ctx = r;
    io.read = sh_pull;
    io.seek = 0;
    io.tell = io.size = 0;
    r->pf = f;
    r->pn = 0;
    r->pi = r->pin = 0;
    r->perr = UNC_OK;
    r->uu = 1;
    r->out.crc32 = 0xFFFFFFFFu;
    unc_bufin_init(&in, &io, NULL, buf, UNC_IOBUF);
    if (f->open == 1) {
        int flg = 0;
        for (i = 0; i < 10; i++) {
            int b = unc_bufin_next(&in);
            if (i == 3) flg = b;
        }
        if (flg & 4) {
            i = unc_bufin_next(&in);
            i |= unc_bufin_next(&in) << 8;
            while (i-- > 0) unc_bufin_next(&in);
        }
        for (i = 8; i <= 16; i <<= 1)                /* name, comment */
            if (flg & i) while (unc_bufin_next(&in) > 0) ;
        if (flg & 2) { unc_bufin_next(&in); unc_bufin_next(&in); }
        err = in.err != UNC_OK ? in.err
            : unc_nufx_inflate(&in, al, zhead, size, sh_emit, r,
                               buf + UNC_IOBUF, UNC_IOBUF);
    } else if (f->open == 3) {
        err = unc_bz2_decode(&in, al, size, sh_emit, r, buf + UNC_IOBUF,
                             UNC_IOBUF);
    } else {
        UncLzw z;
        int flg;
        unc_bufin_next(&in);
        unc_bufin_next(&in);
        flg = unc_bufin_next(&in);
        err = unc_lzw_init(&z, al, &in, flg & 0x1F, flg & 0x80, packed - 3u);
        if (err == UNC_OK) {
            while (err == UNC_OK) {
                int32_t n = unc_lzw_read(&z, buf + UNC_IOBUF, UNC_IOBUF);
                if (n == 0) break;
                err = n < 0 ? (int)n : sh_emit(r, buf + UNC_IOBUF, n);
            }
            unc_lzw_free(&z, al);
        }
    }
    if (err == UNC_OK) err = unc_fork_flush(&r->out);
    if (err == UNC_OK) {
        if (f->open == 1 && ~r->out.crc32 != unc_get_u32le(crc))
            err = UNC_ERR_CRC;
        if (f->open != 1 && size != SH_NONE && r->out.written != size)
            err = UNC_ERR_CORRUPT;
    }
    if (r->perr != UNC_OK) err = r->perr;
    unc_free(al, buf);
    return err;
}

static int sh_file(ShRun *r, uint32_t at, int text)
{
    UncCtx *c = r->c;
    ShFile f;
    int sret, i, err = sh_measure(r, &f, at, text);

    if (err != UNC_OK) return err;
    /* No `begin` line, or the script's own file and nothing made of it; but
     * one that came through uudecode is somebody's, packed in a way not
     * known here, and is given as it is. */
    if (!r->name[0] || (text && !f.uu && !f.made && sh_private(r->name)))
        return sh_seek(r, f.resume);
    sret = sh_begin(r, &f, 0);
    if (sret < 0) return UNC_ERR_SINK;
    if (sret == 0) {
        int est = f.est;
        uint8_t uu = 1;
        if (!c->opt.list_only && est != UNC_ERR_UNSUPPORTED) {
            unc_fork_out(&r->out, c, UNC_FORK_DATA, !c->opt.test_only,
                         f.open == 1 ? UNC_CK_CRC32 : UNC_CK_NONE, r->obuf,
                         UNC_IOBUF);
            if (f.open) {
                int k = sh_unpack(r, &f);
                if (est == UNC_OK || unc_fatal(k)) est = k;
            } else for (i = 0; i < f.npart && !unc_fatal(est); i++) {
                int k = sh_again(r, i);
                if (k == UNC_OK) {
                    if (f.uu) r->uu = uu;
                    k = sh_body(r, 1);
                    uu = r->uu;
                }
                if (k < 0) est = k;
            }
            if (!unc_fatal(est) && unc_fork_flush(&r->out) != UNC_OK)
                est = UNC_ERR_SINK;
        }
        if (c->sink->end_entry(c->sink->ctx, est) < 0) return UNC_ERR_SINK;
        if (unc_fatal(est)) return est;
    }
    return sh_seek(r, f.resume);
}

int unc_shar_extract(UncCtx *c)
{
    ShRun *r = (ShRun *)unc_alloc(c->al, sizeof *r);
    int k;

    if (!r) return UNC_ERR_MEM;
    r->c = c;
    r->done0 = c->ps.done;
    r->raw = r->norm = 0;
    r->miss = r->started = r->varok = 0;
    r->cwd[0] = 0;
    k = sh_seek(r, 0);
    if (k == UNC_OK) k = 1;
    while (k == 1) {
        const uint8_t *p;
        ShCmd cmd;
        uint32_t at;

        k = sh_cmdline(r);
        if (k != 1) break;
        at = r->lat;
        if (r->line[0] == '#' || r->line[0] == ':') r->started = 1;
        for (p = r->line; (p = unc_shar_cmd(p, r->w, &cmd)) != 0; ) {
            int err = UNC_OK;
            if (cmd.here) {
                err = sh_take(r, &cmd, p) ? sh_file(r, at, 1)
                                          : sh_pass(r, &cmd);
                if (err != UNC_OK) k = err;
                break;
            }
            if (!r->started) continue;
            if (!cmd.nw) {                           /* `> F`: an empty file */
                if (cmd.out && !cmd.append && sh_target(r, &cmd, 0)) {
                    r->append = r->uu = 0;
                    err = sh_file(r, at, 0);
                    if (err != UNC_OK) k = err;
                    break;
                }
                continue;
            }
            if (cmd.nw == 1) {                       /* NAME=word */
                uint8_t *q = cmd.w[0], *eq = q;
                while (*eq && *eq != '=') eq++;
                if (*eq) {
                    *eq = 0;
                    r->varok = (uint8_t)(!(cmd.dyn & 1) &&
                                         sh_copy(r->var, q, sizeof r->var) &&
                                         sh_copy(r->val, eq + 1, SH_TERM));
                    continue;
                }
            }
            if (r->line[0] == 'e' && unc_shar_eq(cmd.w[0], "exit")) {
                r->cwd[0] = 0;
                r->started = 0;
                break;
            }
            if (cmd.nw == 2 && !(cmd.dyn & 2) &&
                unc_shar_eq(cmd.w[0], "cd") && !sh_private(cmd.w[1])) {
                sh_path(r, cmd.w[1]);
                sh_copy(r->cwd, r->path, SH_PATH);
            } else if (unc_shar_eq(cmd.w[0], "mkdir") &&
                       (cmd.nw == 2 ||
                        (cmd.nw == 3 && unc_shar_eq(cmd.w[1], "-p")))) {
                const uint8_t *d = cmd.w[cmd.nw - 1];
                if (cmd.dyn >> (cmd.nw - 1) & 1 || sh_private(d) ||
                    !sh_copy(r->name, d, SH_PATH) || !sh_path(r, r->name))
                    continue;
                err = sh_begin(r, 0, 1);
                if (err < 0 || (err == 0 &&
                    c->sink->end_entry(c->sink->ctx, UNC_OK) < 0)) {
                    k = UNC_ERR_SINK;
                    break;
                }
            }
        }
    }
    unc_free(c->al, r);
    return k;
}
