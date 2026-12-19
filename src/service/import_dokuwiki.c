#include "service/import_dokuwiki.h"

#include "core/md.h"
#include "service/import_common.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DK_MAX_FOOTNOTES 99

typedef struct dk_ctx {
    yamd_md_buf footnotes;
    int footnote_count;
} dk_ctx;

static int dk_ci_prefix(const char *s, size_t len, const char *prefix) {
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

static int dk_line_has_ci(const char *s, size_t len, const char *needle) {
    size_t n = strlen(needle), i;
    for (i = 0; i + n <= len; i++)
        if (dk_ci_prefix(s + i, len - i, needle)) return 1;
    return 0;
}

static size_t dk_trim(const char *s, size_t st, size_t en, size_t *out_st) {
    while (st < en && (s[st] == ' ' || s[st] == '\t' || s[st] == '\r')) st++;
    while (en > st && (s[en - 1] == ' ' || s[en - 1] == '\t' || s[en - 1] == '\r')) en--;
    if (out_st) *out_st = st;
    return en - st;
}

static void dk_inline(dk_ctx *ctx, const char *s, size_t len, yamd_md_buf *out);

static void dk_add_footnote(dk_ctx *ctx, const char *body, size_t len, yamd_md_buf *out) {
    int n;
    char mark[16];
    if (ctx->footnote_count >= DK_MAX_FOOTNOTES) {
        yamd_import_text(out, body, len);
        return;
    }
    n = ++ctx->footnote_count;
    snprintf(mark, sizeof mark, "[^%d]", n);
    (void)yamd_md_buf_append(out, mark, strlen(mark));
    if (ctx->footnotes.len > 0) (void)yamd_md_buf_append(&ctx->footnotes, "\n", 1);
    snprintf(mark, sizeof mark, "[^%d]: ", n);
    (void)yamd_md_buf_append(&ctx->footnotes, mark, strlen(mark));
    dk_inline(ctx, body, len, &ctx->footnotes);
}

/* Finds closing delimiter `d1 d2` at or after `start`, simple non-nesting. */
static size_t dk_find_close(const char *s, size_t len, size_t start, char d1, char d2) {
    size_t i;
    for (i = start; i + 1 < len; i++) {
        if (s[i] == d1 && s[i + 1] == d2) return i;
    }
    return len;
}

static void dk_inline(dk_ctx *ctx, const char *s, size_t len, yamd_md_buf *out) {
    size_t i = 0;
    while (i < len) {
        char c = s[i];
        if (c == '\\' && i + 1 < len) {
            yamd_import_text(out, s + i + 1, 1);
            i += 2;
            continue;
        }
        if (c == '%' && i + 1 < len && s[i + 1] == '%') {
            size_t j = dk_find_close(s, len, i + 2, '%', '%');
            if (j < len) {
                yamd_import_code_span(out, s + i + 2, j - i - 2);
                i = j + 2;
                continue;
            }
        }
        if (c == '\'' && i + 1 < len && s[i + 1] == '\'') {
            size_t j = dk_find_close(s, len, i + 2, '\'', '\'');
            if (j < len) {
                yamd_import_code_span(out, s + i + 2, j - i - 2);
                i = j + 2;
                continue;
            }
        }
        if ((c == '*' && i + 1 < len && s[i + 1] == '*') ||
            (c == '/' && i + 1 < len && s[i + 1] == '/' && (i == 0 || s[i - 1] != ':')) ||
            (c == '_' && i + 1 < len && s[i + 1] == '_') ||
            (c == '~' && i + 1 < len && s[i + 1] == '~')) {
            char d = c;
            size_t j = dk_find_close(s, len, i + 2, d, d);
            if (j < len && j > i + 2) {
                yamd_md_buf inner;
                yamd_md_buf_init(&inner);
                dk_inline(ctx, s + i + 2, j - i - 2, &inner);
                if (d == '*') (void)yamd_md_buf_append(out, "**", 2);
                else if (d == '/') (void)yamd_md_buf_append(out, "*", 1);
                else if (d == '_') (void)yamd_md_buf_append(out, "<u>", 3);
                else (void)yamd_md_buf_append(out, "~~", 2);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                if (d == '*') (void)yamd_md_buf_append(out, "**", 2);
                else if (d == '/') (void)yamd_md_buf_append(out, "*", 1);
                else if (d == '_') (void)yamd_md_buf_append(out, "</u>", 4);
                else (void)yamd_md_buf_append(out, "~~", 2);
                yamd_md_buf_free(&inner);
                i = j + 2;
                continue;
            }
        }
        if (c == '^' && i + 1 < len) {
            size_t j = i + 1;
            while (j < len && s[j] != '^') j++;
            if (j < len && j > i + 1) {
                (void)yamd_md_buf_append(out, "^", 1);
                yamd_import_text(out, s + i + 1, j - i - 1);
                (void)yamd_md_buf_append(out, "^", 1);
                i = j + 1;
                continue;
            }
        }
        if (c == ',' && i + 1 < len && s[i + 1] == ',') {
            size_t j = dk_find_close(s, len, i + 2, ',', ',');
            if (j < len && j > i + 2) {
                (void)yamd_md_buf_append(out, "~", 1);
                yamd_import_text(out, s + i + 2, j - i - 2);
                (void)yamd_md_buf_append(out, "~", 1);
                i = j + 2;
                continue;
            }
        }
        if (c == '(' && i + 1 < len && s[i + 1] == '(') {
            size_t j = dk_find_close(s, len, i + 2, ')', ')');
            if (j < len) {
                dk_add_footnote(ctx, s + i + 2, j - i - 2, out);
                i = j + 2;
                continue;
            }
        }
        if (c == '[' && i + 1 < len && s[i + 1] == '[') {
            size_t j = i + 2, bar = (size_t)-1;
            while (j + 1 < len && !(s[j] == ']' && s[j + 1] == ']')) {
                if (s[j] == '|' && bar == (size_t)-1) bar = j;
                j++;
            }
            if (j + 1 < len) {
                size_t ts = i + 2, tl = (bar == (size_t)-1 ? j : bar) - ts, ta;
                size_t ls = bar == (size_t)-1 ? ts : bar + 1;
                size_t ll = bar == (size_t)-1 ? tl : j - ls, la;
                tl = dk_trim(s + ts, 0, tl, &ta);
                ts += ta;
                ll = dk_trim(s + ls, 0, ll, &la);
                ls += la;
                yamd_import_link(out, ll ? s + ls : s + ts, ll ? ll : tl, s + ts, tl);
                i = j + 2;
                continue;
            }
        }
        if (c == '{' && i + 1 < len && s[i + 1] == '{') {
            size_t j = i + 2, bar = (size_t)-1;
            while (j + 1 < len && !(s[j] == '}' && s[j + 1] == '}')) {
                if (s[j] == '|' && bar == (size_t)-1) bar = j;
                j++;
            }
            if (j + 1 < len) {
                size_t ts = i + 2, tl = (bar == (size_t)-1 ? j : bar) - ts, ta;
                size_t ls = bar == (size_t)-1 ? ts : bar + 1;
                size_t ll = bar == (size_t)-1 ? 0 : j - ls, la;
                tl = dk_trim(s + ts, 0, tl, &ta);
                ts += ta;
                ll = dk_trim(s + ls, 0, ll, &la);
                ls += la;
                yamd_import_image(out, ll ? s + ls : NULL, ll, s + ts, tl);
                i = j + 2;
                continue;
            }
        }
        if (c == '<') {
            size_t gt = i + 1;
            int closing = 0;
            char name[24];
            size_t nlen = 0;
            while (gt < len && s[gt] != '>' && s[gt] != '<') gt++;
            if (gt < len && s[gt] == '>') {
                size_t k = i + 1;
                if (k < gt && s[k] == '/') {
                    closing = 1;
                    k++;
                }
                while (k < gt && (isalnum((unsigned char)s[k]) || s[k] == '-') &&
                       nlen + 1 < sizeof name)
                    name[nlen++] = (char)tolower((unsigned char)s[k++]);
                name[nlen] = '\0';
                if (!closing && strcmp(name, "br") == 0) {
                    (void)yamd_md_buf_append(out, "  \n", 3);
                    i = gt + 1;
                    continue;
                }
                if (!closing && strcmp(name, "nowiki") == 0) {
                    size_t j = gt + 1;
                    while (j + 9 <= len && !dk_ci_prefix(s + j, len - j, "</nowiki>")) j++;
                    if (j + 9 <= len) {
                        yamd_import_text(out, s + gt + 1, j - gt - 1);
                        i = j + 9;
                        continue;
                    }
                }
                if (!closing && (strcmp(name, "code") == 0 || strcmp(name, "tt") == 0)) {
                    const char *ctag = strcmp(name, "code") == 0 ? "</code>" : "</tt>";
                    size_t ctlen = strlen(ctag), j = gt + 1;
                    while (j + ctlen <= len && !dk_ci_prefix(s + j, len - j, ctag)) j++;
                    if (j + ctlen <= len) {
                        yamd_import_code_span(out, s + gt + 1, j - gt - 1);
                        i = j + ctlen;
                        continue;
                    }
                }
                if (!closing && (strcmp(name, "del") == 0 || strcmp(name, "s") == 0 ||
                                 strcmp(name, "u") == 0 || strcmp(name, "sub") == 0 ||
                                 strcmp(name, "sup") == 0 || strcmp(name, "b") == 0 ||
                                 strcmp(name, "strong") == 0 || strcmp(name, "i") == 0 ||
                                 strcmp(name, "em") == 0)) {
                    char ct[32];
                    size_t j = gt + 1;
                    snprintf(ct, sizeof ct, "</%s>", name);
                    while (j + strlen(ct) <= len && !dk_ci_prefix(s + j, len - j, ct)) j++;
                    if (j + strlen(ct) <= len) {
                        yamd_md_buf inner;
                        yamd_md_buf_init(&inner);
                        dk_inline(ctx, s + gt + 1, j - gt - 1, &inner);
                        if (strcmp(name, "del") == 0 || strcmp(name, "s") == 0)
                            (void)yamd_md_buf_append(out, "~~", 2);
                        else if (strcmp(name, "u") == 0)
                            (void)yamd_md_buf_append(out, "<u>", 3);
                        else if (strcmp(name, "sub") == 0)
                            (void)yamd_md_buf_append(out, "~", 1);
                        else if (strcmp(name, "sup") == 0)
                            (void)yamd_md_buf_append(out, "^", 1);
                        else if (strcmp(name, "b") == 0 || strcmp(name, "strong") == 0)
                            (void)yamd_md_buf_append(out, "**", 2);
                        else if (strcmp(name, "i") == 0 || strcmp(name, "em") == 0)
                            (void)yamd_md_buf_append(out, "*", 1);
                        (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                        if (strcmp(name, "del") == 0 || strcmp(name, "s") == 0)
                            (void)yamd_md_buf_append(out, "~~", 2);
                        else if (strcmp(name, "u") == 0)
                            (void)yamd_md_buf_append(out, "</u>", 4);
                        else if (strcmp(name, "sub") == 0)
                            (void)yamd_md_buf_append(out, "~", 1);
                        else if (strcmp(name, "sup") == 0)
                            (void)yamd_md_buf_append(out, "^", 1);
                        else if (strcmp(name, "b") == 0 || strcmp(name, "strong") == 0)
                            (void)yamd_md_buf_append(out, "**", 2);
                        else if (strcmp(name, "i") == 0 || strcmp(name, "em") == 0)
                            (void)yamd_md_buf_append(out, "*", 1);
                        yamd_md_buf_free(&inner);
                        i = j + strlen(ct);
                        continue;
                    }
                }
                i = gt + 1;
                continue;
            }
        }
        {
            static const char k_special[] = "\\%'*/_~^,([{<";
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

typedef struct dk_table_line {
    const char *line;
    size_t len;
} dk_table_line;

static int dk_table_cells(const char *line, size_t len, yamd_md_buf *cells, int *count,
                          dk_ctx *ctx) {
    size_t p = 0;
    int n = 0;
    if (len == 0 || (line[0] != '|' && line[0] != '^')) return 0;
    p = 1;
    while (p < len && n < 64) {
        size_t st = p;
        while (p < len && line[p] != '|' && line[p] != '^') p++;
        {
            size_t a = 0, cl = dk_trim(line + st, 0, p - st, &a);
            yamd_md_buf_init(&cells[n]);
            if (cl > 0) dk_inline(ctx, line + st + a, cl, &cells[n]);
            n++;
        }
        if (p >= len) break;
        p++;
    }
    *count = n;
    return n;
}

int yamd_import_dokuwiki_to_markdown(const char *text, size_t len, char **out, size_t *out_len,
                                     char *err, size_t err_cap) {
    yamd_md_buf buf, para;
    dk_ctx ctx;
    size_t pos = 0;
    int list_depth = 0, list_indent[64];

    if (!out || !out_len) {
        yamd_import_error(err, err_cap, "invalid input");
        return 0;
    }
    *out = NULL;
    *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    memset(&ctx, 0, sizeof ctx);
    yamd_md_buf_init(&ctx.footnotes);
    yamd_md_buf_init(&buf);
    yamd_md_buf_init(&para);

    while (pos < len) {
        size_t ls, ll, next = yamd_import_line(text, len, pos, &ls, &ll);
        const char *line = text + ls;
        size_t a = 0, tl = dk_trim(line, 0, ll, &a);
        const char *t = line + a;
        size_t k;

        if (tl == 0) {
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            pos = next;
            list_depth = 0;
            continue;
        }
        /* HTML / PHP / code block tags at line start. */
        if (t[0] == '<') {
            if (dk_ci_prefix(t, tl, "<html") || dk_ci_prefix(t, tl, "<php")) {
                const char *close_tag = dk_ci_prefix(t, tl, "<php") ? "</php>" : "</html>";
                size_t p2 = next;
                int found = dk_line_has_ci(t, tl, close_tag);
                while (!found && p2 < len) {
                    size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                    if (dk_line_has_ci(text + l2s, l2l, close_tag)) found = 1;
                    p2 = n2;
                }
                pos = found ? p2 : len;
                continue;
            }
            if ((dk_ci_prefix(t, tl, "<code") || dk_ci_prefix(t, tl, "<file")) &&
                !dk_line_has_ci(t, tl, "</")) {
                int is_file = !dk_ci_prefix(t, tl, "<code");
                size_t gt = 0, close_pos = len, p2 = next;
                char lang[64];
                size_t llen = 0;
                yamd_md_buf body;
                while (gt < tl && t[gt] != '>') gt++;
                if (gt >= tl) gt = 0;
                {
                    size_t la = 5;
                    while (la < gt && (t[la] == ' ' || t[la] == '\t')) la++;
                    while (la < gt && t[la] != ' ' && t[la] != '\t' && llen + 1 < sizeof lang)
                        lang[llen++] = t[la++];
                }
                lang[llen] = '\0';
                yamd_md_buf_init(&body);
                if (gt > 0 && gt + 1 < tl) {
                    size_t rest_a = 0, rest_l = dk_trim(t + gt + 1, 0, tl - gt - 1, &rest_a);
                    if (rest_l > 0) (void)yamd_md_buf_append(&body, t + gt + 1 + rest_a, rest_l);
                }
                while (p2 < len) {
                    size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                    size_t l2a = 0, l2t = dk_trim(text + l2s, 0, l2l, &l2a);
                    if (dk_ci_prefix(text + l2s + l2a, l2t, is_file ? "</file>" : "</code>")) {
                        close_pos = p2;
                        p2 = n2;
                        break;
                    }
                    if (body.len) (void)yamd_md_buf_append(&body, "\n", 1);
                    (void)yamd_md_buf_append(&body, text + l2s, l2l);
                    p2 = n2;
                }
                (void)close_pos;
                if (para.len > 0) {
                    yamd_import_finish_block(&para);
                    (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                    para.len = 0;
                }
                yamd_import_code_block(&buf, lang, llen, body.data ? body.data : "", body.len);
                yamd_md_buf_free(&body);
                pos = p2;
                continue;
            }
        }
        /* Headings ====== Title ====== */
        if (t[0] == '=') {
            size_t lead = 0, trail = 0;
            while (lead < tl && t[lead] == '=') lead++;
            while (trail < tl - lead && t[tl - 1 - trail] == '=') trail++;
            if (lead >= 1 && lead <= 6 && lead == trail && tl > lead + trail) {
                size_t hs = lead, he = tl - trail, ha, hl;
                int level = (int)(7 - lead);
                hl = dk_trim(t + hs, 0, he - hs, &ha);
                hs += ha;
                if (para.len > 0) {
                    yamd_import_finish_block(&para);
                    (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                    para.len = 0;
                }
                yamd_import_finish_block(&buf);
                for (k = 0; k < (size_t)level; k++) (void)yamd_md_buf_append(&buf, "#", 1);
                (void)yamd_md_buf_append(&buf, " ", 1);
                dk_inline(&ctx, t + hs, hl, &buf);
                (void)yamd_md_buf_append(&buf, "\n\n", 2);
                pos = next;
                continue;
            }
        }
        /* Horizontal rule ---- */
        if (tl >= 4 && t[0] == '-') {
            int rule = 1;
            for (k = 0; k < tl; k++)
                if (t[k] != '-') rule = 0;
            if (rule) {
                if (para.len > 0) {
                    yamd_import_finish_block(&para);
                    (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                    para.len = 0;
                }
                yamd_import_finish_block(&buf);
                (void)yamd_md_buf_append(&buf, "---\n\n", 5);
                pos = next;
                continue;
            }
        }
        /* Tables. */
        if (t[0] == '|' || t[0] == '^') {
            dk_table_line *rows = NULL;
            int nrows = 0, cap = 0, maxc = 0;
            size_t p2 = pos;
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            while (p2 < len) {
                size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                size_t l2a = 0, l2t = dk_trim(text + l2s, 0, l2l, &l2a);
                if (l2t == 0 || (text[l2s + l2a] != '|' && text[l2s + l2a] != '^')) break;
                if (nrows >= cap) {
                    int ncap = cap ? cap * 2 : 8;
                    dk_table_line *nr = (dk_table_line *)realloc(rows, (size_t)ncap * sizeof *nr);
                    if (!nr) break;
                    rows = nr;
                    cap = ncap;
                }
                rows[nrows].line = text + l2s + l2a;
                rows[nrows].len = l2t;
                /* cell count */
                {
                    yamd_md_buf tmp[64];
                    int cc = 0, i;
                    (void)dk_table_cells(rows[nrows].line, rows[nrows].len, tmp, &cc, &ctx);
                    if (cc > maxc) maxc = cc;
                    for (i = 0; i < cc && i < 64; i++) yamd_md_buf_free(&tmp[i]);
                }
                nrows++;
                p2 = n2;
            }
            if (nrows > 0 && maxc > 0) {
                int r;
                yamd_import_finish_block(&buf);
                for (r = 0; r < nrows; r++) {
                    yamd_md_buf cells[64];
                    int cc = 0, i;
                    (void)dk_table_cells(rows[r].line, rows[r].len, cells, &cc, &ctx);
                    if (cc > 64) cc = 64;
                    for (i = 0; i < maxc; i++) {
                        (void)yamd_md_buf_append(&buf, "| ", 2);
                        if (i < cc) {
                            if (r == 0) (void)yamd_md_buf_append(&buf, "**", 2);
                            (void)yamd_md_buf_append(&buf, cells[i].data ? cells[i].data : "",
                                                     cells[i].len);
                            if (r == 0) (void)yamd_md_buf_append(&buf, "**", 2);
                        }
                        (void)yamd_md_buf_append(&buf, " ", 1);
                    }
                    (void)yamd_md_buf_append(&buf, "|\n", 2);
                    if (r == 0) {
                        for (i = 0; i < maxc; i++) (void)yamd_md_buf_append(&buf, "| --- ", 6);
                        (void)yamd_md_buf_append(&buf, "|\n", 2);
                    }
                    for (i = 0; i < cc; i++) yamd_md_buf_free(&cells[i]);
                }
                (void)yamd_md_buf_append(&buf, "\n", 1);
            }
            free(rows);
            pos = p2;
            continue;
        }
        /* Block quotes: > */
        if (t[0] == '>') {
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            {
                yamd_md_buf q;
                size_t p2 = pos;
                yamd_md_buf_init(&q);
                while (p2 < len) {
                    size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                    size_t l2a = 0, l2t = dk_trim(text + l2s, 0, l2l, &l2a);
                    if (l2t == 0 || text[l2s + l2a] != '>') break;
                    {
                        size_t bs = l2s + l2a + 1, ba = 0, bl;
                        bl = dk_trim(text + bs, 0, l2s + l2l - bs, &ba);
                        if (q.len > 0) (void)yamd_md_buf_append(&q, "\n", 1);
                        (void)yamd_md_buf_append(&q, "> ", 2);
                        dk_inline(&ctx, text + bs + ba, bl, &q);
                    }
                    p2 = n2;
                }
                yamd_import_finish_block(&buf);
                (void)yamd_md_buf_append(&buf, q.data ? q.data : "", q.len);
                (void)yamd_md_buf_append(&buf, "\n\n", 2);
                yamd_md_buf_free(&q);
                pos = p2;
                continue;
            }
        }
        /* Lists: * or - with indentation, two spaces per level. */
        {
            int indent = 0;
            size_t p = 0;
            while (p < ll && (line[p] == ' ' || line[p] == '\t')) {
                indent += line[p] == '\t' ? 2 : 1;
                p++;
            }
            if (p + 1 < ll && (line[p] == '*' || line[p] == '-') && line[p + 1] == ' ') {
                int level;
                int ordered = line[p] == '-';
                size_t bs = p + 2;
                if (list_depth == 0) {
                    list_indent[0] = indent;
                    list_depth = 1;
                } else if (indent > list_indent[list_depth - 1]) {
                    if (list_depth < 64) list_indent[list_depth++] = indent;
                } else {
                    while (list_depth > 1 && indent < list_indent[list_depth - 1]) list_depth--;
                }
                level = list_depth - 1;
                if (level > 15) level = 15;
                if (para.len > 0) {
                    yamd_import_finish_block(&para);
                    (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                    para.len = 0;
                }
                for (k = 0; k < (size_t)level * 2; k++) (void)yamd_md_buf_append(&buf, " ", 1);
                if (ordered) (void)yamd_md_buf_append(&buf, "1. ", 3);
                else (void)yamd_md_buf_append(&buf, "- ", 2);
                dk_inline(&ctx, line + bs, ll - bs, &buf);
                (void)yamd_md_buf_append(&buf, "\n", 1);
                pos = next;
                continue;
            }
        }
        /* Paragraph line, with \\ hard break. */
        if (para.len > 0 && para.data[para.len - 1] != '\n')
            (void)yamd_md_buf_append(&para, " ", 1);
        {
            size_t el = tl;
            int hard = 0;
            if (el >= 2 && t[el - 1] == '\\' && t[el - 2] == '\\') {
                hard = 1;
                el -= 2;
            }
            dk_inline(&ctx, t, el, &para);
            if (hard) (void)yamd_md_buf_append(&para, "  \n", 3);
        }
        pos = next;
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
    yamd_md_buf_free(&para);
    *out = buf.data ? buf.data : (char *)calloc(1, 1);
    *out_len = buf.len;
    if (!*out) return 0;
    return 1;
}
