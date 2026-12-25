#include "service/import_mediawiki.h"

#include "core/md.h"
#include "service/import_common.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MW_MAX_REFS 64

typedef struct mw_ref {
    char name[64];
    int number;
} mw_ref;

typedef struct mw_ctx {
    yamd_md_buf footnotes;
    int ref_count;
    mw_ref refs[MW_MAX_REFS];
    int ref_named_count;
} mw_ctx;

static int mw_ci_prefix(const char *s, size_t len, const char *prefix) {
    size_t n = strlen(prefix), i;
    if (len < n) return 0;
    for (i = 0; i < n; i++) {
        char a = s[i], b = prefix[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return 0;
    }
    return 1;
}

static int mw_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

static size_t mw_trim_range(const char *s, size_t st, size_t en, size_t *out_st) {
    while (st < en && mw_space((unsigned char)s[st])) st++;
    while (en > st && mw_space((unsigned char)s[en - 1])) en--;
    if (out_st) *out_st = st;
    return en - st;
}

/* Removes HTML comments and {{templates}} (balanced), preserving newlines. */
static void mw_preprocess(const char *s, size_t len, yamd_md_buf *out) {
    size_t i = 0;
    while (i < len) {
        if (i + 3 < len && strncmp(s + i, "<!--", 4) == 0) {
            size_t j = i + 4;
            while (j + 2 < len && strncmp(s + j, "-->", 3) != 0) {
                if (s[j] == '\n') (void)yamd_md_buf_append(out, "\n", 1);
                j++;
            }
            i = (j + 2 < len) ? j + 3 : len;
            continue;
        }
        if (i + 1 < len && s[i] == '{' && s[i + 1] == '{') {
            int depth = 1;
            size_t j = i + 2;
            while (j < len && depth > 0) {
                if (j + 1 < len && s[j] == '{' && s[j + 1] == '{') {
                    depth++;
                    j += 2;
                } else if (j + 1 < len && s[j] == '}' && s[j + 1] == '}') {
                    depth--;
                    j += 2;
                } else {
                    if (s[j] == '\n') (void)yamd_md_buf_append(out, "\n", 1);
                    j++;
                }
            }
            i = j;
            continue;
        }
        (void)yamd_md_buf_append(out, s + i, 1);
        i++;
    }
}

static void mw_inline(mw_ctx *ctx, const char *s, size_t len, yamd_md_buf *out);

static void mw_ref_add(mw_ctx *ctx, const char *name, size_t name_len, const char *body,
                       size_t body_len, yamd_md_buf *out) {
    int n = 0, i;
    if (name && name_len > 0) {
        if (name_len >= sizeof ctx->refs[0].name) name_len = sizeof ctx->refs[0].name - 1;
        for (i = 0; i < ctx->ref_named_count; i++) {
            if (strlen(ctx->refs[i].name) == name_len &&
                memcmp(ctx->refs[i].name, name, name_len) == 0) {
                char num[16];
                snprintf(num, sizeof num, "[^%d]", ctx->refs[i].number);
                (void)yamd_md_buf_append(out, num, strlen(num));
                return;
            }
        }
    }
    if (ctx->ref_count >= 999) {
        (void)yamd_md_buf_append(out, "[^?]", 5);
        return;
    }
    n = ++ctx->ref_count;
    {
        char num[16];
        snprintf(num, sizeof num, "[^%d]", n);
        (void)yamd_md_buf_append(out, num, strlen(num));
    }
    if (ctx->footnotes.len > 0) (void)yamd_md_buf_append(&ctx->footnotes, "\n", 1);
    {
        char head[32];
        snprintf(head, sizeof head, "[^%d]: ", n);
        (void)yamd_md_buf_append(&ctx->footnotes, head, strlen(head));
    }
    mw_inline(ctx, body, body_len, &ctx->footnotes);
    if (name && name_len > 0 && ctx->ref_named_count < MW_MAX_REFS) {
        memcpy(ctx->refs[ctx->ref_named_count].name, name, name_len);
        ctx->refs[ctx->ref_named_count].name[name_len] = '\0';
        ctx->refs[ctx->ref_named_count].number = n;
        ctx->ref_named_count++;
    }
}

static size_t mw_find_ci(const char *s, size_t len, size_t pos, const char *needle) {
    size_t n = strlen(needle), i;
    if (n == 0) return len;
    for (i = pos; i + n <= len; i++) {
        if (mw_ci_prefix(s + i, len - i, needle)) return i;
    }
    return len;
}

static void mw_html_tag(mw_ctx *ctx, const char *s, size_t len, size_t *io, yamd_md_buf *out) {
    size_t i = *io, gt = i + 1;
    int closing = 0;
    char name[32];
    size_t nlen = 0;
    while (gt < len && s[gt] != '>' && s[gt] != '<') gt++;
    if (gt >= len || s[gt] != '>') {
        yamd_import_text(out, s + i, 1);
        *io = i + 1;
        return;
    }
    {
        size_t k = i + 1;
        if (k < gt && s[k] == '/') {
            closing = 1;
            k++;
        }
        while (k < gt && (isalnum((unsigned char)s[k]) || s[k] == '-') && nlen + 1 < sizeof name)
            name[nlen++] = (char)tolower((unsigned char)s[k++]);
        name[nlen] = '\0';
    }
    if (nlen == 0) {
        yamd_import_text(out, s + i, 1);
        *io = i + 2;
        return;
    }
    if (!closing) {
        /* self-closing or void tags */
        int self_close = gt > i && s[gt - 1] == '/';
        if (strcmp(name, "br") == 0) {
            (void)yamd_md_buf_append(out, "  \n", 3);
            *io = gt + 1;
            return;
        }
        if (self_close && strcmp(name, "ref") != 0) {
            *io = gt + 1;
            return;
        }
        if (strcmp(name, "b") == 0 || strcmp(name, "strong") == 0 || strcmp(name, "i") == 0 ||
            strcmp(name, "em") == 0 || strcmp(name, "s") == 0 || strcmp(name, "del") == 0 ||
            strcmp(name, "u") == 0 || strcmp(name, "sub") == 0 || strcmp(name, "sup") == 0) {
            char close_tag[40];
            size_t clen, close;
            snprintf(close_tag, sizeof close_tag, "</%s>", name);
            clen = strlen(close_tag);
            close = mw_find_ci(s, len, gt + 1, close_tag);
            if (close < len) {
                yamd_md_buf inner;
                yamd_md_buf_init(&inner);
                mw_inline(ctx, s + gt + 1, close - gt - 1, &inner);
                if (strcmp(name, "b") == 0 || strcmp(name, "strong") == 0)
                    (void)yamd_md_buf_append(out, "**", 2);
                else if (strcmp(name, "i") == 0 || strcmp(name, "em") == 0)
                    (void)yamd_md_buf_append(out, "*", 1);
                else if (strcmp(name, "s") == 0 || strcmp(name, "del") == 0)
                    (void)yamd_md_buf_append(out, "~~", 2);
                else if (strcmp(name, "u") == 0)
                    (void)yamd_md_buf_append(out, "<u>", 3);
                else if (strcmp(name, "sub") == 0)
                    (void)yamd_md_buf_append(out, "~", 1);
                else if (strcmp(name, "sup") == 0)
                    (void)yamd_md_buf_append(out, "^", 1);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                if (strcmp(name, "b") == 0 || strcmp(name, "strong") == 0)
                    (void)yamd_md_buf_append(out, "**", 2);
                else if (strcmp(name, "i") == 0 || strcmp(name, "em") == 0)
                    (void)yamd_md_buf_append(out, "*", 1);
                else if (strcmp(name, "s") == 0 || strcmp(name, "del") == 0)
                    (void)yamd_md_buf_append(out, "~~", 2);
                else if (strcmp(name, "u") == 0)
                    (void)yamd_md_buf_append(out, "</u>", 4);
                else if (strcmp(name, "sub") == 0)
                    (void)yamd_md_buf_append(out, "~", 1);
                else if (strcmp(name, "sup") == 0)
                    (void)yamd_md_buf_append(out, "^", 1);
                yamd_md_buf_free(&inner);
                *io = close + clen;
                return;
            }
        }
        if (strcmp(name, "nowiki") == 0 || strcmp(name, "pre") == 0) {
            size_t close = mw_find_ci(s, len, gt + 1, "</nowiki>");
            size_t clen = 9;
            if (strcmp(name, "pre") == 0) {
                close = mw_find_ci(s, len, gt + 1, "</pre>");
                clen = 6;
            }
            if (close >= len) {
                /* Also accept nowiki self closing <nowiki/> handled above; to end. */
                yamd_import_text(out, s + gt + 1, len - gt - 1);
                *io = len;
                return;
            }
            if (strcmp(name, "pre") == 0) {
                yamd_import_code_span(out, s + gt + 1, close - gt - 1);
            } else {
                yamd_import_text(out, s + gt + 1, close - gt - 1);
            }
            *io = close + clen;
            return;
        }
        if (strcmp(name, "ref") == 0) {
            char rname[64];
            size_t rnlen = 0;
            int named_self = 0;
            size_t k;
            for (k = i + 1; k < gt; k++) {
                if (mw_ci_prefix(s + k, gt - k, "name=") && (k == i + 1 || mw_space((unsigned char)s[k - 1]) || s[k - 1] == ' ')) {
                    size_t vs = k + 5, ve = vs;
                    if (ve < gt && (s[ve] == '"' || s[ve] == '\'')) {
                        char q = s[ve++];
                        while (ve < gt && s[ve] != q) {
                            if (rnlen + 1 < sizeof rname) rname[rnlen++] = s[ve];
                            ve++;
                        }
                    } else {
                        while (ve < gt && !mw_space((unsigned char)s[ve])) {
                            if (rnlen + 1 < sizeof rname) rname[rnlen++] = s[ve];
                            ve++;
                        }
                    }
                    rname[rnlen] = '\0';
                }
            }
            if (self_close) {
                /* <ref name="x" /> is a reuse in wikitext; output marker if known */
                if (rnlen) {
                    mw_ref_add(ctx, rname, rnlen, "", 0, out);
                }
                *io = gt + 1;
                return;
            }
            {
                size_t close = mw_find_ci(s, len, gt + 1, "</ref>");
                if (close <= len) {
                    /* inline open/close on same line; tags are already pieces */
                    (void)named_self;
                    mw_ref_add(ctx, rnlen ? rname : NULL, rnlen, s + gt + 1, close - gt - 1, out);
                    *io = close + 6;
                    return;
                }
            }
        }
        if (strcmp(name, "math") == 0) {
            size_t close = mw_find_ci(s, len, gt + 1, "</math>");
            if (close < len) {
                (void)yamd_md_buf_append(out, "$", 1);
                yamd_import_plain(out, s + gt + 1, close - gt - 1);
                (void)yamd_md_buf_append(out, "$", 1);
                *io = close + 7;
                return;
            }
        }
        if (strcmp(name, "code") == 0 || strcmp(name, "tt") == 0) {
            size_t close = mw_find_ci(s, len, gt + 1, "</code>");
            size_t clen = 7;
            if (strcmp(name, "tt") == 0) {
                close = mw_find_ci(s, len, gt + 1, "</tt>");
                clen = 5;
            }
            if (close < len) {
                yamd_import_code_span(out, s + gt + 1, close - gt - 1);
                *io = close + clen;
                return;
            }
        }
        *io = gt + 1;
        return;
    }
    *io = gt + 1;
}

static void mw_wikilink(mw_ctx *ctx, const char *s, size_t len, size_t *io, yamd_md_buf *out) {
    size_t start = *io + 2, end = start;
    (void)ctx;
    size_t bar = (size_t)-1;
    while (end + 1 < len && !(s[end] == ']' && s[end + 1] == ']')) {
        if (s[end] == '|' && bar == (size_t)-1) bar = end;
        end++;
    }
    if (end + 1 >= len) {
        yamd_import_text(out, s + *io, 2);
        *io += 2;
        return;
    }
    {
        size_t t_st = start, t_len = (bar == (size_t)-1 ? end : bar) - start;
        size_t l_st = bar == (size_t)-1 ? start : bar + 1;
        size_t l_len = bar == (size_t)-1 ? t_len : end - l_st;
        size_t ta;
        t_len = mw_trim_range(s + t_st, 0, t_len, &ta);
        t_st += ta;
        if (mw_ci_prefix(s + t_st, t_len, "category:") ||
            mw_ci_prefix(s + t_st, t_len, "分类:") || mw_ci_prefix(s + t_st, t_len, "分類:")) {
            *io = end + 2;
            return;
        }
        if (mw_ci_prefix(s + t_st, t_len, "file:") || mw_ci_prefix(s + t_st, t_len, "image:") ||
            mw_ci_prefix(s + t_st, t_len, "文件:") || mw_ci_prefix(s + t_st, t_len, "檔案:")) {
            size_t colon = 0;
            while (colon < t_len && s[t_st + colon] != ':') colon++;
            if (colon < t_len) {
                size_t us = t_st + colon + 1, ul = t_len - colon - 1, ua;
                ul = mw_trim_range(s + us, 0, ul, &ua);
                us += ua;
                {
                    size_t la;
                    l_len = mw_trim_range(s + l_st, 0, l_len, &la);
                    l_st += la;
                }
                yamd_import_image(out, s + l_st, l_len, s + us, ul);
            } else {
                yamd_import_link(out, s + l_st, l_len, s + t_st, t_len);
            }
            *io = end + 2;
            return;
        }
        yamd_import_link(out, s + l_st, l_len, s + t_st, t_len);
    }
    *io = end + 2;
}

static void mw_inline(mw_ctx *ctx, const char *s, size_t len, yamd_md_buf *out) {
    size_t i = 0;
    while (i < len) {
        char c = s[i];
        if (c == '\'' && i + 1 < len && s[i + 1] == '\'') {
            size_t run = 0, n, j;
            while (i + run < len && s[i + run] == '\'') run++;
            n = run >= 5 ? 5 : (run >= 3 ? 3 : 2);
            if (run >= 2) {
                j = i + n;
                while (j < len) {
                    size_t cl = 0;
                    while (j + cl < len && s[j + cl] == '\'') cl++;
                    if (cl >= n) break;
                    j += cl > 0 ? cl : 1;
                }
                if (j < len && j > i + n) {
                    yamd_md_buf inner;
                    yamd_md_buf_init(&inner);
                    mw_inline(ctx, s + i + n, j - (i + n), &inner);
                    if (n == 5) (void)yamd_md_buf_append(out, "***", 3);
                    else if (n == 3) (void)yamd_md_buf_append(out, "**", 2);
                    else (void)yamd_md_buf_append(out, "*", 1);
                    (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                    if (n == 5) (void)yamd_md_buf_append(out, "***", 3);
                    else if (n == 3) (void)yamd_md_buf_append(out, "**", 2);
                    else (void)yamd_md_buf_append(out, "*", 1);
                    yamd_md_buf_free(&inner);
                    i = j + n;
                    continue;
                }
                {
                    size_t k;
                    for (k = 0; k < run; k++) yamd_import_text(out, "'", 1);
                    i += run;
                    continue;
                }
            }
            yamd_import_text(out, "'", 1);
            i++;
            continue;
        }
        if (c == '[' && i + 1 < len && s[i + 1] == '[') {
            mw_wikilink(ctx, s, len, &i, out);
            continue;
        }
        if (c == '[') {
            size_t j = i + 1;
            while (j < len && s[j] != ']') j++;
            if (j < len) {
                size_t cs = i + 1, cl = j - i - 1, ca;
                size_t url_len, label_st, label_len;
                cl = mw_trim_range(s + cs, 0, cl, &ca);
                cs += ca;
                url_len = 0;
                while (url_len < cl && !mw_space((unsigned char)s[cs + url_len])) url_len++;
                if (url_len > 0) {
                    label_st = cs + url_len;
                    label_len = cl - url_len;
                    {
                        size_t la;
                        label_len = mw_trim_range(s + label_st, 0, label_len, &la);
                        label_st += la;
                    }
                    yamd_import_link(out, label_len ? s + label_st : s + cs,
                                     label_len ? label_len : url_len, s + cs, url_len);
                    i = j + 1;
                    continue;
                }
            }
        }
        if (c == '<' && i + 1 < len && (isalpha((unsigned char)s[i + 1]) ||
                                        s[i + 1] == '/' || s[i + 1] == '!')) {
            mw_html_tag(ctx, s, len, &i, out);
            continue;
        }
        {
            static const char k_special[] = "'[<";
            size_t st = i;
            while (i < len && !strchr(k_special, s[i])) i++;
            if (i > st) {
                yamd_import_text(out, s + st, i - st);
                continue;
            }
            yamd_import_text(out, s + i, 1);
            i++;
        }
    }
}

/* ---- tables ---- */

typedef struct mw_cell {
    yamd_md_buf text;
    int header;
    char align; /* '<', '>', '^', 0 */
} mw_cell;

typedef struct mw_row {
    mw_cell *cells;
    int count;
    int cap;
} mw_row;

typedef struct mw_table {
    mw_row *rows;
    int count;
    int cap;
} mw_table;

static void mw_table_free(mw_table *t) {
    int i, j;
    for (i = 0; i < t->count; i++) {
        for (j = 0; j < t->rows[i].count; j++) yamd_md_buf_free(&t->rows[i].cells[j].text);
        free(t->rows[i].cells);
    }
    free(t->rows);
}

static mw_row *mw_table_new_row(mw_table *t, int *is_new) {
    if (*is_new) {
        if (t->count >= t->cap) {
            int ncap = t->cap ? t->cap * 2 : 8;
            mw_row *nr = (mw_row *)realloc(t->rows, (size_t)ncap * sizeof *nr);
            if (!nr) return NULL;
            t->rows = nr;
            t->cap = ncap;
        }
        memset(&t->rows[t->count], 0, sizeof t->rows[t->count]);
        t->count++;
        *is_new = 0;
    }
    if (t->count == 0) return NULL;
    return &t->rows[t->count - 1];
}

static mw_cell *mw_row_add_cell(mw_row *r) {
    if (r->count >= r->cap) {
        int ncap = r->cap ? r->cap * 2 : 4;
        mw_cell *nc = (mw_cell *)realloc(r->cells, (size_t)ncap * sizeof *nc);
        if (!nc) return NULL;
        r->cells = nc;
        r->cap = ncap;
    }
    memset(&r->cells[r->count], 0, sizeof r->cells[r->count]);
    yamd_md_buf_init(&r->cells[r->count].text);
    return &r->cells[r->count++];
}

/* Splits cell attributes from content: `style="..." | value`. */
static void mw_table_cell_set(mw_ctx *ctx, mw_cell *cell, const char *s, size_t len, int header) {
    size_t i = 0, a = 0, b = len;
    char align = 0;
    b = mw_trim_range(s, 0, len, &a);
    s += a;
    len = b;
    /* find a single pipe separating attributes */
    for (i = 0; i < len; i++) {
        if (s[i] == '|' && !(i + 1 < len && s[i + 1] == '|')) {
            size_t j;
            char attrs[256];
            size_t al = i < sizeof attrs - 1 ? i : sizeof attrs - 1;
            memcpy(attrs, s, al);
            attrs[al] = '\0';
            if (strstr(attrs, "text-align:center") || strstr(attrs, "text-align: center") ||
                strstr(attrs, "align=\"center\"") || strstr(attrs, "align='center'"))
                align = '^';
            else if (strstr(attrs, "text-align:right") || strstr(attrs, "text-align: right") ||
                     strstr(attrs, "align=\"right\"") || strstr(attrs, "align='right'"))
                align = '>';
            else if (strstr(attrs, "text-align:left") || strstr(attrs, "text-align: left") ||
                     strstr(attrs, "align=\"left\"") || strstr(attrs, "align='left'"))
                align = '<';
            j = i + 1;
            while (j < len && (s[j] == ' ' || s[j] == '\t')) j++;
            s += j;
            len -= j;
            (void)a;
            break;
        }
    }
    cell->header = header;
    cell->align = align;
    mw_inline(ctx, s, len, &cell->text);
}

static void mw_table_parse(mw_ctx *ctx, const char *s, size_t len, size_t *io, mw_table *t) {
    size_t pos = *io;
    int new_row = 1;
    while (pos < len) {
        size_t ls, ll, next = yamd_import_line(s, len, pos, &ls, &ll);
        const char *line = s + ls;
        size_t a = 0, tl = mw_trim_range(line, 0, ll, &a);
        const char *tline = line + a;
        pos = next;
        if (tl == 0) continue;
        if (tl >= 2 && tline[0] == '|' && tline[1] == '}') break;
        if (tl >= 2 && tline[0] == '|' && tline[1] == '-') {
            new_row = 1;
            continue;
        }
        if (tl >= 2 && tline[0] == '|' && tline[1] == '+') continue; /* caption */
        if (tline[0] == '|' || tline[0] == '!') {
            int header = tline[0] == '!';
            size_t p = 1, start;
            mw_row *row = mw_table_new_row(t, &new_row);
            if (!row) break;
            /* cells are separated by || or !! or single | at line starts */
            while (p <= tl) {
                size_t q = p;
                char sep1 = header ? '!' : '|';
                while (q < tl) {
                    if (tline[q] == sep1 && q + 1 < tl && tline[q + 1] == sep1) break;
                    q++;
                }
                start = p;
                {
                    mw_cell *cell = mw_row_add_cell(row);
                    if (!cell) break;
                    {
                        size_t clen = q - start;
                        int ch = header;
                        mw_table_cell_set(ctx, cell, tline + start, clen, ch);
                    }
                }
                if (q + 1 < tl && tline[q] == sep1 && tline[q + 1] == sep1)
                    p = q + 2;
                else
                    break;
            }
        } else {
            /* continuation of last cell */
            if (t->count > 0 && t->rows[t->count - 1].count > 0) {
                mw_cell *cell = &t->rows[t->count - 1].cells[t->rows[t->count - 1].count - 1];
                if (cell->text.len) (void)yamd_md_buf_append(&cell->text, " ", 1);
                mw_inline(ctx, tline, tl, &cell->text);
            }
        }
    }
    *io = pos;
}

static void mw_emit_table(mw_table *t, yamd_md_buf *out) {
    int i, j, maxc = 0;
    size_t k;
    if (t->count == 0) return;
    for (i = 0; i < t->count; i++)
        if (t->rows[i].count > maxc) maxc = t->rows[i].count;
    if (maxc == 0) return;
    yamd_import_finish_block(out);
    for (i = 0; i < t->count; i++) {
        mw_row *r = &t->rows[i];
        for (j = 0; j < maxc; j++) {
            (void)yamd_md_buf_append(out, "| ", 2);
            if (j < r->count) {
                mw_cell *cell = &r->cells[j];
                if (cell->header)
                    (void)yamd_md_buf_append(out, "**", 2);
                (void)yamd_md_buf_append(out, cell->text.data ? cell->text.data : "",
                                         cell->text.len);
                if (cell->header) (void)yamd_md_buf_append(out, "**", 2);
                (void)yamd_md_buf_append(out, " ", 1);
            }
        }
        (void)yamd_md_buf_append(out, "|\n", 2);
        if (i == 0) {
            for (j = 0; j < maxc; j++) {
                char align = j < r->count ? r->cells[j].align : 0;
                if (align == '^') (void)yamd_md_buf_puts(out, "| :---: ");
                else if (align == '>') (void)yamd_md_buf_puts(out, "| ---: ");
                else if (align == '<') (void)yamd_md_buf_puts(out, "| :--- ");
                else (void)yamd_md_buf_puts(out, "| --- ");
            }
            (void)yamd_md_buf_append(out, "|\n", 2);
        }
    }
    (void)yamd_md_buf_append(out, "\n", 1);
    (void)k;
}

/* Block tag extraction: returns 1 when a multi-line <tag> block was consumed. */
static int mw_block_tag(mw_ctx *ctx, const char *s, size_t len, size_t *io, yamd_md_buf *out) {
    size_t pos = *io, ls, ll;
    const char *line;
    size_t a = 0, tl;
    if (pos >= len) return 0;
    (void)yamd_import_line(s, len, pos, &ls, &ll);
    line = s + ls;
    tl = mw_trim_range(line, 0, ll, &a);
    if (tl < 3 || line[a] != '<') return 0;
    if (mw_ci_prefix(line + a, tl, "<pre") || mw_ci_prefix(line + a, tl, "<blockquote") ||
        mw_ci_prefix(line + a, tl, "<source") || mw_ci_prefix(line + a, tl, "<syntaxhighlight")) {
        char name[32];
        size_t nlen = 0, k = a + 1;
        char lang[64];
        size_t llen = 0;
        int closing = 0;
        while (k < ll && (isalnum((unsigned char)line[k]) || line[k] == '-') &&
               nlen + 1 < sizeof name)
            name[nlen++] = (char)tolower((unsigned char)line[k++]);
        name[nlen] = '\0';
        if (strcmp(name, "source") == 0 || strcmp(name, "syntaxhighlight") == 0) {
            size_t p = k;
            while (p < ll) {
                if (mw_ci_prefix(line + p, ll - p, "lang=") ||
                    mw_ci_prefix(line + p, ll - p, "lang =")) {
                    size_t v = p + 4;
                    while (v < ll && (line[v] == ' ' || line[v] == '=')) v++;
                    if (v < ll && (line[v] == '"' || line[v] == '\'')) {
                        char q = line[v++];
                        while (v < ll && line[v] != q) {
                            if (llen + 1 < sizeof lang) lang[llen++] = line[v];
                            v++;
                        }
                    }
                    break;
                }
                p++;
            }
        }
        {
            yamd_md_buf body;
            size_t p = ls;
            char close_tag[48];
            size_t close_len;
            snprintf(close_tag, sizeof close_tag, "</%s>", name);
            close_len = strlen(close_tag);
            /* find opening tag end on first line and start body after '>' */
            {
                size_t gt = a + 1;
                while (gt < ll && line[gt] != '>') gt++;
                if (gt >= ll) {
                    *io = yamd_import_line(s, len, pos, NULL, NULL);
                    return 0;
                }
                {
                    size_t rest = mw_trim_range(line + gt + 1, 0, ll - gt - 1, &a);
                    size_t body_st = gt + 1 + a;
                    yamd_md_buf_init(&body);
                    if (rest > 0 && !(rest >= close_len &&
                                      mw_ci_prefix(line + body_st, rest, close_tag))) {
                        (void)yamd_md_buf_append(&body, line + body_st, rest);
                        closing = 0;
                    } else {
                        closing = rest > 0 && mw_ci_prefix(line + body_st, rest, close_tag);
                    }
                    p = yamd_import_line(s, len, p, NULL, NULL);
                }
            }
            while (!closing && p < len) {
                size_t l2s, l2l, n2 = yamd_import_line(s, len, p, &l2s, &l2l);
                size_t close_at = mw_find_ci(s + l2s, l2l, 0, close_tag);
                if (close_at < l2l) {
                    if (body.len) (void)yamd_md_buf_append(&body, "\n", 1);
                    if (close_at > 0) (void)yamd_md_buf_append(&body, s + l2s, close_at);
                    closing = 1;
                    p = n2;
                    break;
                }
                if (body.len) (void)yamd_md_buf_append(&body, "\n", 1);
                (void)yamd_md_buf_append(&body, s + l2s, l2l);
                p = n2;
            }
            if (strcmp(name, "pre") == 0 || strcmp(name, "source") == 0 ||
                strcmp(name, "syntaxhighlight") == 0) {
                yamd_import_code_block(out, lang, llen, body.data ? body.data : "", body.len);
            } else if (strcmp(name, "blockquote") == 0) {
                yamd_md_buf q;
                yamd_md_buf_init(&q);
                size_t bpos = 0;
                const char *bd = body.data ? body.data : "";
                while (bpos < body.len) {
                    size_t b2s, b2l, b2n = yamd_import_line(bd, body.len, bpos, &b2s, &b2l);
                    size_t ba = 0, bt = mw_trim_range(bd + b2s, 0, b2l, &ba);
                    if (q.len) (void)yamd_md_buf_append(&q, "\n", 1);
                    (void)yamd_md_buf_append(&q, "> ", 2);
                    mw_inline(ctx, bd + b2s + ba, bt, &q);
                    bpos = b2n;
                }
                yamd_import_finish_block(&q);
                (void)yamd_md_buf_append(out, q.data ? q.data : "", q.len);
                yamd_md_buf_free(&q);
            }
            yamd_md_buf_free(&body);
            *io = p;
            return 1;
        }
    }
    return 0;
}

int yamd_import_mediawiki_to_markdown(const char *text, size_t len, char **out, size_t *out_len,
                                      char *err, size_t err_cap) {
    yamd_md_buf clean, buf, para;
    mw_ctx ctx;
    size_t pos = 0;
    int list_depth = 0;

    if (!out || !out_len || (!text && len > 0)) {
        yamd_import_error(err, err_cap, "invalid input");
        return 0;
    }
    *out = NULL;
    *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    memset(&ctx, 0, sizeof ctx);
    yamd_md_buf_init(&ctx.footnotes);
    yamd_md_buf_init(&clean);
    yamd_md_buf_init(&buf);
    yamd_md_buf_init(&para);
    mw_preprocess(text ? text : "", len, &clean);
    text = clean.data ? clean.data : "";
    len = clean.len;

    while (pos < len) {
        size_t ls, ll, next = yamd_import_line(text, len, pos, &ls, &ll);
        size_t a = 0, tl = mw_trim_range(text + ls, 0, ll, &a);
        const char *line = text + ls;
        const char *t = line + a;
        size_t q;

        if (tl == 0) {
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            list_depth = 0;
            pos = next;
            continue;
        }
        /* Multi-line HTML blocks. */
        pos = ls;
        if (mw_block_tag(&ctx, text, len, &pos, &buf)) {
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            list_depth = 0;
            continue;
        }
        pos = next;
        /* Magic words. */
        if (tl >= 5 && t[0] == '_' && t[1] == '_') {
            if (mw_ci_prefix(t, tl, "__toc__")) {
                if (para.len > 0) {
                    yamd_import_finish_block(&para);
                    (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                    para.len = 0;
                }
                yamd_import_finish_block(&buf);
                (void)yamd_md_buf_append(&buf, "[TOC]\n\n", 7);
            }
            if (mw_ci_prefix(t, tl, "__toc__") || mw_ci_prefix(t, tl, "__notoc__") ||
                mw_ci_prefix(t, tl, "__forcetoc__") || mw_ci_prefix(t, tl, "__noeditsection__"))
                continue;
        }
        /* Headings: == Title == */
        if (t[0] == '=') {
            size_t eq = 0;
            while (eq < tl && t[eq] == '=') eq++;
            if (eq >= 1 && eq <= 6 && tl > eq) {
                size_t re = 0;
                while (re < tl - eq && t[tl - 1 - re] == '=') re++;
                if (re >= 1 && tl > eq + re) {
                    size_t hs = eq, he = tl - re, ha, hl;
                    hl = mw_trim_range(t + hs, 0, he - hs, &ha);
                    hs += ha;
                    if (para.len > 0) {
                        yamd_import_finish_block(&para);
                        (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                        para.len = 0;
                    }
                    yamd_import_finish_block(&buf);
                    for (q = 0; q < eq; q++) (void)yamd_md_buf_append(&buf, "#", 1);
                    (void)yamd_md_buf_append(&buf, " ", 1);
                    mw_inline(&ctx, t + hs, hl, &buf);
                    (void)yamd_md_buf_append(&buf, "\n\n", 2);
                    list_depth = 0;
                    continue;
                }
            }
        }
        if (tl >= 4 && t[0] == '-' && t[1] == '-' && t[2] == '-' && t[3] == '-') {
            size_t k;
            int rule = 1;
            for (k = 0; k < tl; k++)
                if (t[k] != '-' && t[k] != ' ') rule = 0;
            if (rule) {
                if (para.len > 0) {
                    yamd_import_finish_block(&para);
                    (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                    para.len = 0;
                }
                yamd_import_finish_block(&buf);
                (void)yamd_md_buf_append(&buf, "---\n\n", 5);
                list_depth = 0;
                continue;
            }
        }
        /* Tables. */
        if (tl >= 2 && t[0] == '{' && t[1] == '|') {
            mw_table table;
            size_t tpos = ls;
            memset(&table, 0, sizeof table);
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            mw_table_parse(&ctx, text, len, &tpos, &table);
            mw_emit_table(&table, &buf);
            mw_table_free(&table);
            pos = tpos;
            list_depth = 0;
            continue;
        }
        /* Preformatted (leading space). */
        if (ll > 0 && line[0] == ' ') {
            yamd_md_buf pre;
            size_t p2 = ls;
            yamd_md_buf_init(&pre);
            while (p2 < len) {
                size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                if (l2l == 0 || text[l2s] != ' ') break;
                if (pre.len) (void)yamd_md_buf_append(&pre, "\n", 1);
                (void)yamd_md_buf_append(&pre, text + l2s + 1, l2l - 1);
                p2 = n2;
            }
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            yamd_import_code_block(&buf, "", 0, pre.data ? pre.data : "", pre.len);
            yamd_md_buf_free(&pre);
            pos = p2;
            list_depth = 0;
            continue;
        }
        /* Lists: prefix of * # ; : followed by space. */
        {
            size_t p = 0;
            while (p < tl && (t[p] == '*' || t[p] == '#' || t[p] == ';' || t[p] == ':')) p++;
            if (p > 0 && p < tl && (t[p] == ' ' || t[p] == '\t')) {
                int level = (int)p - 1;
                int ordered = t[p - 1] == '#';
                int def = t[p - 1] == ';' || t[p - 1] == ':';
                size_t bs = p;
                while (bs < tl && (t[bs] == ' ' || t[bs] == '\t')) bs++;
                if (para.len > 0) {
                    yamd_import_finish_block(&para);
                    (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                    para.len = 0;
                }
                {
                    int k;
                    if (level > 15) level = 15;
                    for (k = 0; k < level; k++) (void)yamd_md_buf_append(&buf, "  ", 2);
                    if (def) {
                        if (t[p - 1] == ';') {
                            (void)yamd_md_buf_append(&buf, "- **", 4);
                            mw_inline(&ctx, t + bs, tl - bs, &buf);
                            (void)yamd_md_buf_append(&buf, "**\n", 3);
                        } else {
                            (void)yamd_md_buf_append(&buf, "- ", 2);
                            mw_inline(&ctx, t + bs, tl - bs, &buf);
                            (void)yamd_md_buf_append(&buf, "\n", 1);
                        }
                    } else if (ordered) {
                        (void)yamd_md_buf_append(&buf, "1. ", 3);
                        mw_inline(&ctx, t + bs, tl - bs, &buf);
                        (void)yamd_md_buf_append(&buf, "\n", 1);
                    } else {
                        (void)yamd_md_buf_append(&buf, "- ", 2);
                        mw_inline(&ctx, t + bs, tl - bs, &buf);
                        (void)yamd_md_buf_append(&buf, "\n", 1);
                    }
                }
                (void)list_depth;
                continue;
            }
        }
        list_depth = 0;
        /* Paragraph line. */
        if (para.len > 0) (void)yamd_md_buf_append(&para, " ", 1);
        mw_inline(&ctx, t, tl, &para);
    }
    if (para.len > 0) {
        yamd_import_finish_block(&para);
        (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
    }
    if (ctx.footnotes.len > 0) {
        yamd_import_finish_block(&buf);
        (void)yamd_md_buf_append(&buf, ctx.footnotes.data ? ctx.footnotes.data : "",
                                 ctx.footnotes.len);
        (void)yamd_md_buf_append(&buf, "\n", 1);
    }
    yamd_md_buf_free(&ctx.footnotes);
    yamd_md_buf_free(&clean);
    yamd_md_buf_free(&para);
    *out = buf.data ? buf.data : (char *)calloc(1, 1);
    *out_len = buf.len;
    if (!*out) return 0;
    return 1;
}
