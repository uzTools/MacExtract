/* fmt_shar_cmd.c — one line of a shell archive, read as the shell reads it:
 * simple commands, their words unquoted, their redirections. Used by the
 * probe and by the decoder, so each one's image compiles it.
 *
 * Source: POSIX.1-2017, Shell Command Language, 2.2 (quoting), 2.3 (token
 * recognition), 2.4 (reserved words) and 2.7 (redirection).
 *
 * SPDX-License-Identifier: 0BSD
 */
#include "fmt_shar_priv.h"

int unc_shar_eq(const uint8_t *a, const char *b)
{
    while (*a && *a == (uint8_t)*b) { a++; b++; }
    return *a == (uint8_t)*b;
}

static int sh_meta(uint8_t c)
{
    return c == 0 || c == ' ' || c == '\t' || c == ';' || c == '&' ||
           c == '|' || c == '<' || c == '>' || c == '(' || c == ')';
}

/* One word, unquoted into *wp and ended with a NUL. *fl: 1, something in it
 * was quoted; 2, it holds a live $ or backquote. A backquoted command stays
 * in the word whole, its spaces with it. */
static const uint8_t *sh_word(const uint8_t *p, uint8_t **wp, int *fl)
{
    uint8_t *w = *wp;
    uint8_t q = 0;

    *fl = 0;
    for (;;) {
        uint8_t c = *p;
        if (!c || (!q && sh_meta(c))) break;
        p++;
        if (q == '\'') {
            if (c == q) q = 0; else *w++ = c;
        } else if (c == '\\' && *p &&
                   (!q || *p == '$' || *p == '`' || *p == '"' || *p == '\\')) {
            *w++ = *p++;
            *fl |= 1;
        } else if (c == '"') {
            q = q ? 0 : c;
            *fl |= 1;
        } else if (c == '\'' && !q) {
            q = c;
            *fl |= 1;
        } else {
            *w++ = c;
            if (c == '$') *fl |= 2;
            if (c == '`') {
                *fl |= 2;
                while (*p && *p != '`') *w++ = *p++;
                if (*p) *w++ = *p++;
            }
        }
    }
    *w++ = 0;
    *wp = w;
    return p;
}

static int sh_keyword(const uint8_t *w)
{
    return unc_shar_eq(w, "if") || unc_shar_eq(w, "then") ||
           unc_shar_eq(w, "else") || unc_shar_eq(w, "elif") ||
           unc_shar_eq(w, "do") || unc_shar_eq(w, "{") || unc_shar_eq(w, "!");
}

const uint8_t *unc_shar_cmd(const uint8_t *p, uint8_t *w, ShCmd *c)
{
    uint8_t fd = 0;
    int fl, i;

    c->in = c->out = c->here = 0;
    c->dyn = 0;
    c->nw = c->outdyn = c->append = c->hquoted = c->hdash = c->piped = 0;
    for (i = 0; i < SH_WORDS; i++) c->w[i] = 0;
    while (*p == ' ' || *p == '\t' || *p == ';' || *p == '&' || *p == '|' ||
           *p == '(' || *p == ')') p++;
    if (!*p || *p == '#') return 0;
    for (;;) {
        uint8_t *at = w;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '#') break;
        if (*p == '<' || *p == '>') {
            uint8_t dir = *p++;
            int twice = 0, dash = 0, dup = 0, fd1 = fd < '2';
            fd = 0;
            if (*p == dir) { p++; twice = 1; }
            if (twice && dir == '<' && *p == '-') { p++; dash = 1; }
            if (*p == '&' || *p == '|') { dup = *p == '&'; p++; }
            while (*p == ' ' || *p == '\t') p++;
            p = sh_word(p, &w, &fl);
            if (dup || !fd1) continue;
            if (dir == '>') {
                c->out = at;
                c->outdyn = (uint8_t)(fl >> 1);
                c->append = (uint8_t)twice;
            } else if (twice) {
                c->here = at;
                c->hquoted = (uint8_t)(fl & 1);
                c->hdash = (uint8_t)dash;
            } else c->in = at;
            continue;
        }
        if (sh_meta(*p)) {
            c->piped = *p == '|' && p[1] != '|';
            break;
        }
        p = sh_word(p, &w, &fl);
        /* `2>`: a digit that touches the sign is the file it is of. */
        if ((*p == '<' || *p == '>') && !fl && *at >= '0' && *at <= '9' &&
            !at[1]) {
            fd = *at;
            continue;
        }
        if (!c->nw && !fl && sh_keyword(at)) continue;
        if (c->nw < SH_WORDS) {
            c->w[c->nw] = at;
            if (fl & 2) c->dyn |= (uint16_t)(1u << c->nw);
            c->nw++;
        }
    }
    return p;
}

int unc_shar_reads(const ShCmd *c, const uint8_t **script)
{
    *script = 0;
    if (!c->here || !*c->here || !c->nw) return 0;
    if (unc_shar_eq(c->w[0], "cat"))
        return c->nw == 1 || (c->nw == 2 && unc_shar_eq(c->w[1], "-"));
    if (!unc_shar_eq(c->w[0], "sed")) return 0;
    if (c->nw == 2) *script = c->w[1];
    else if (c->nw == 3 && unc_shar_eq(c->w[1], "-e")) *script = c->w[2];
    return *script != 0;
}
