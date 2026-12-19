#include "service/import_org.h"

#include "core/md.h"
#include "service/import_common.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct org_ctx {
    yamd_md_buf footnotes;
    int footnote_count;
} org_ctx;

static int org_ci_prefix(const char *s, size_t len, const char *prefix) {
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

static int org_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

static int org_is_alnum(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

static int org_is_image_path(const char *s, size_t len) {
    static const char *const k_ext[] = { ".png", ".jpg", ".jpeg", ".gif", ".webp",
                                         ".svg", ".bmp",  ".avif" };
    size_t i;
    for (i = 0; i < sizeof k_ext / sizeof k_ext[0]; i++) {
        size_t n = strlen(k_ext[i]);
        if (len > n) {
            size_t j;
            int same = 1;
            for (j = 0; j < n; j++) {
                char a = s[len - n + j], b = k_ext[i][j];
                if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
                if (a != b) same = 0;
            }
            if (same) return 1;
        }
    }
    return 0;
}

static int org_find_close(const char *s, size_t len, size_t open, char delim) {
    size_t i;
    for (i = open + 1; i < len; i++) {
        if (s[i] == '\\') {
            i++;
            continue;
        }
        if (s[i] == delim && i > open + 1 && !org_is_space((unsigned char)s[i - 1]) &&
            (i + 1 >= len || !org_is_alnum((unsigned char)s[i + 1])))
            return (int)i;
    }
    return -1;
}

static void org_inline(org_ctx *ctx, const char *s, size_t len, yamd_md_buf *out);

static void org_inline(org_ctx *ctx, const char *s, size_t len, yamd_md_buf *out) {
    size_t i = 0;
    while (i < len) {
        char c = s[i];
        if (c == '\\' && i + 1 < len) {
            size_t j = i + 1;
            if (isalpha((unsigned char)s[j])) {
                while (j < len && isalpha((unsigned char)s[j])) j++;
                yamd_import_text(out, s + i, j - i);
                i = j;
                continue;
            }
            yamd_import_text(out, s + j, 1);
            i += 2;
            continue;
        }
        if ((c == '=' || c == '~') && i + 1 < len) {
            size_t j = i + 1;
            while (j < len && s[j] != c) j++;
            if (j < len && j > i + 1) {
                yamd_import_code_span(out, s + i + 1, j - i - 1);
                i = j + 1;
                continue;
            }
        }
        if ((c == '*' || c == '/' || c == '_' || c == '+') && i + 1 < len &&
            !org_is_space((unsigned char)s[i + 1]) &&
            (i == 0 || !org_is_alnum((unsigned char)s[i - 1]))) {
            int close = org_find_close(s, len, i, c);
            if (close > (int)i + 1) {
                yamd_md_buf inner;
                yamd_md_buf_init(&inner);
                org_inline(ctx, s + i + 1, (size_t)close - i - 1, &inner);
                if (c == '*') (void)yamd_md_buf_append(out, "**", 2);
                else if (c == '/') (void)yamd_md_buf_append(out, "*", 1);
                else if (c == '_') (void)yamd_md_buf_append(out, "<u>", 3);
                else (void)yamd_md_buf_append(out, "~~", 2);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                if (c == '*') (void)yamd_md_buf_append(out, "**", 2);
                else if (c == '/') (void)yamd_md_buf_append(out, "*", 1);
                else if (c == '_') (void)yamd_md_buf_append(out, "</u>", 4);
                else (void)yamd_md_buf_append(out, "~~", 2);
                yamd_md_buf_free(&inner);
                i = (size_t)close + 1;
                continue;
            }
        }
        if (c == '[' && i + 1 < len && s[i + 1] == '[') {
            size_t j = i + 2;
            while (j + 1 < len && !(s[j] == ']' && s[j + 1] == ']')) j++;
            if (j + 1 < len) {
                size_t target_st = i + 2, target_len = j - (i + 2), desc_st = 0, desc_len = 0;
                size_t k;
                for (k = i + 2; k + 1 < j; k++) {
                    if (s[k] == ']' && s[k + 1] == '[') {
                        target_len = k - (i + 2);
                        desc_st = k + 2;
                        desc_len = j - (k + 2);
                        break;
                    }
                }
                if (target_len >= 5 && org_ci_prefix(s + target_st, target_len, "file:")) {
                    target_st += 5;
                    target_len -= 5;
                }
                if (org_is_image_path(s + target_st, target_len)) {
                    yamd_import_image(out, desc_st ? s + desc_st : "", desc_len,
                                      s + target_st, target_len);
                } else {
                    yamd_import_link(out, desc_st ? s + desc_st : s + target_st,
                                     desc_st ? desc_len : target_len, s + target_st, target_len);
                }
                i = j + 2;
                continue;
            }
        }
        if (c == '[' && i + 3 < len && s[i + 1] == 'f' && s[i + 2] == 'n' && s[i + 3] == ':') {
            size_t j = i + 4;
            while (j < len && s[j] != ']') j++;
            if (j < len && j > i + 4) {
                (void)yamd_md_buf_append(out, "[^", 2);
                yamd_import_text(out, s + i + 4, j - i - 4);
                (void)yamd_md_buf_append(out, "]", 1);
                i = j + 1;
                continue;
            }
        }
        if ((c == '^' || c == '_') && i + 1 < len && s[i + 1] == '{') {
            size_t j = i + 2;
            while (j < len && s[j] != '}') j++;
            if (j < len) {
                (void)yamd_md_buf_append(out, c == '^' ? "^" : "~", 1);
                yamd_import_text(out, s + i + 2, j - i - 2);
                (void)yamd_md_buf_append(out, c == '^' ? "^" : "~", 1);
                i = j + 1;
                continue;
            }
        }
        {
            static const char k_special[] = "\\=~*_+/[]^{";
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

static int org_trimmed(const char *s, size_t *st, size_t *en) {
    size_t a = *st, b = *en;
    while (a < b && (s[a] == ' ' || s[a] == '\t')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
    *st = a;
    *en = b;
    return b > a;
}

/* Iterates lines of a block region, appending their text with newlines. */
static void org_collect_block(const char *s, size_t len, size_t *pos_io, const char *end_prefix,
                              yamd_md_buf *body) {
    size_t pos = *pos_io;
    while (pos < len) {
        size_t ls, ll, next = yamd_import_line(s, len, pos, &ls, &ll);
        size_t a = 0, b = ll;
        if (org_trimmed(s + ls, &a, &b) &&
            org_ci_prefix(s + ls + a, b - a, end_prefix)) {
            *pos_io = next;
            return;
        }
        if (body->len > 0) (void)yamd_md_buf_append(body, "\n", 1);
        (void)yamd_md_buf_append(body, s + ls, ll);
        pos = next;
    }
    *pos_io = pos;
}

static void org_append_list_item(yamd_md_buf *out, int ordered, int number, int level,
                                 int task, const char *body, size_t body_len) {
    char prefix[64], num[32];
    int i;
    yamd_md_buf line;
    size_t k;
    for (i = 0; i < level && i < 16; i++) prefix[i * 2] = ' ', prefix[i * 2 + 1] = ' ';
    k = (size_t)(level < 16 ? level * 2 : 32);
    if (ordered) {
        snprintf(num, sizeof num, "%d. ", number > 0 ? number : 1);
        memcpy(prefix + k, num, strlen(num));
        k += strlen(num);
    } else {
        prefix[k++] = '-';
        prefix[k++] = ' ';
    }
    if (task >= 0) {
        memcpy(prefix + k, task ? "[x] " : "[ ] ", 4);
        k += 4;
    }
    prefix[k] = '\0';
    yamd_md_buf_init(&line);
    (void)yamd_md_buf_puts(&line, prefix);
    (void)yamd_md_buf_append(&line, body, body_len);
    (void)yamd_md_buf_append(out, line.data ? line.data : "", line.len);
    (void)yamd_md_buf_append(out, "\n", 1);
    yamd_md_buf_free(&line);
}

static void org_table(org_ctx *ctx, const char *s, size_t len, size_t *pos_io, yamd_md_buf *out) {
    yamd_md_buf rows[256];
    int nrows = 0, i, ncols = 0;
    size_t pos = *pos_io;
    while (pos < len) {
        size_t ls, ll, next = yamd_import_line(s, len, pos, &ls, &ll);
        size_t a = 0, b = ll;
        int sep = 1;
        size_t k;
        if (!org_trimmed(s + ls, &a, &b) || s[ls + a] != '|') break;
        for (k = a; k < b; k++) {
            char c = s[ls + k];
            if (c != '|' && c != '-' && c != '+' && c != ':' && c != ' ' && c != '\t') sep = 0;
        }
        if (!sep && nrows < 256) {
            yamd_md_buf row;
            int cols = 0, header = nrows == 0;
            size_t p = a + 1;
            yamd_md_buf_init(&row);
            (void)yamd_md_buf_append(&row, "|", 1);
            while (p < b) {
                size_t start = p, ca, cb;
                while (p < b && s[ls + p] != '|') p++;
                ca = start;
                cb = p;
                if (cb > ca && s[ls + cb - 1] == '\\') cb--;
                while (ca < cb && (s[ls + ca] == ' ' || s[ls + ca] == '\t')) ca++;
                while (cb > ca && (s[ls + cb - 1] == ' ' || s[ls + cb - 1] == '\t')) cb--;
                if (header) {
                    (void)yamd_md_buf_append(&row, " **", 3);
                    org_inline(ctx, s + ls + ca, cb - ca, &row);
                    (void)yamd_md_buf_append(&row, "** |", 4);
                } else {
                    (void)yamd_md_buf_append(&row, " ", 1);
                    org_inline(ctx, s + ls + ca, cb - ca, &row);
                    (void)yamd_md_buf_append(&row, " |", 2);
                }
                cols++;
                if (p < b && s[ls + p] == '|') p++;
            }
            rows[nrows++] = row;
            if (cols > ncols) ncols = cols;
        }
        pos = next;
    }
    *pos_io = pos;
    if (nrows == 0) return;
    yamd_import_finish_block(out);
    if (ncols < 1) ncols = 1;
    for (i = 0; i < nrows; i++) {
        (void)yamd_md_buf_append(out, rows[i].data ? rows[i].data : "", rows[i].len);
        (void)yamd_md_buf_append(out, "\n", 1);
        if (i == 0) {
            int c;
            for (c = 0; c < ncols; c++)
                (void)yamd_md_buf_append(out, c == 0 ? "| --- " : "| --- ", 6);
            (void)yamd_md_buf_append(out, "|\n", 2);
        }
        yamd_md_buf_free(&rows[i]);
    }
    (void)yamd_md_buf_append(out, "\n", 1);
}

int yamd_import_org_to_markdown(const char *text, size_t len, char **out, size_t *out_len,
                                char *err, size_t err_cap) {
    yamd_md_buf buf, para;
    org_ctx ctx;
    size_t pos = 0;
    int indent_stack[64], depth = 0;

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
        size_t a = 0, b = ll;
        int blank = !org_trimmed(line, &a, &b);
        const char *t = line + a;
        size_t tl = b - a;
        pos = next;
        if (blank) {
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            depth = 0;
            continue;
        }
        /* Comments, drawers, metadata. */
        if (t[0] == '#' && tl >= 1 && (tl == 1 || t[1] == ' ' || t[1] == '\t')) continue;
        if (tl >= 1 && t[0] == ':' && (org_ci_prefix(t, tl, ":properties:") ||
                                       org_ci_prefix(t, tl, ":logbook:"))) {
            int guard = 0;
            while (pos < len && guard++ < 4096) {
                size_t l2s, l2l, n2 = yamd_import_line(text, len, pos, &l2s, &l2l);
                size_t x = 0, y = l2l;
                pos = n2;
                if (org_trimmed(text + l2s, &x, &y) &&
                    org_ci_prefix(text + l2s + x, y - x, ":end:"))
                    break;
            }
            continue;
        }
        /* BEGIN blocks. */
        if (tl > 8 && org_ci_prefix(t, tl, "#+begin_")) {
            size_t ns = 8, ne = 8;
            char name[32];
            size_t args_st = tl, args_len = 0;
            yamd_md_buf body;
            while (ne < tl && !org_is_space((unsigned char)t[ne])) ne++;
            if (ne - ns < sizeof name) {
                size_t k;
                for (k = ns; k < ne; k++) {
                    char c = t[k];
                    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
                    name[k - ns] = c;
                }
                name[ne - ns] = '\0';
            } else {
                name[0] = '\0';
            }
            if (ne < tl) {
                size_t aa = ne;
                while (aa < tl && (t[aa] == ' ' || t[aa] == '\t')) aa++;
                args_st = aa;
                args_len = tl - aa;
            }
            yamd_md_buf_init(&body);
            {
                char endp[48];
                snprintf(endp, sizeof endp, "#+end_%s", name);
                org_collect_block(text, len, &pos, endp, &body);
            }
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            if (strcmp(name, "src") == 0) {
                char lang[64];
                size_t li = 0;
                while (li < args_len && li + 1 < sizeof lang &&
                       !org_is_space((unsigned char)t[args_st + li]))
                    lang[li] = t[args_st + li], li++;
                lang[li] = '\0';
                yamd_import_code_block(&buf, lang, li, body.data ? body.data : "", body.len);
            } else if (strcmp(name, "example") == 0 || strcmp(name, "verse") == 0) {
                yamd_import_code_block(&buf, "", 0, body.data ? body.data : "", body.len);
            } else if (strcmp(name, "quote") == 0) {
                yamd_md_buf q;
                size_t p2 = 0;
                yamd_md_buf_init(&q);
                while (p2 < body.len) {
                    size_t l2s, l2l, n2 = yamd_import_line(body.data ? body.data : "",
                                                           body.len, p2, &l2s, &l2l);
                    size_t x = l2s, y = l2s + l2l;
                    (void)org_trimmed(body.data ? body.data : "", &x, &y);
                    if (q.len > 0) (void)yamd_md_buf_append(&q, "\n", 1);
                    (void)yamd_md_buf_append(&q, "> ", 2);
                    org_inline(&ctx, (body.data ? body.data : "") + x, y - x, &q);
                    p2 = n2;
                }
                yamd_import_finish_block(&q);
                (void)yamd_md_buf_append(&buf, q.data ? q.data : "", q.len);
                yamd_md_buf_free(&q);
            } else if (strcmp(name, "center") == 0) {
                org_inline(&ctx, body.data ? body.data : "", body.len, &para);
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            /* comment/export and unknown blocks are skipped */
            yamd_md_buf_free(&body);
            continue;
        }
        if (tl > 2 && org_ci_prefix(t, tl, "#+")) continue;
        /* Footnotes definition: [fn:name] body */
        if (tl > 5 && t[0] == '[' && t[1] == 'f' && t[2] == 'n' && t[3] == ':' &&
            memchr(t, ']', tl) != NULL) {
            const char *close = (const char *)memchr(t, ']', tl);
            size_t nl = (size_t)(close - t) - 4;
            size_t body_st = (size_t)(close - t) + 1;
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            if (ctx.footnotes.len > 0) (void)yamd_md_buf_append(&ctx.footnotes, "\n", 1);
            (void)yamd_md_buf_append(&ctx.footnotes, "[^", 2);
            yamd_import_text(&ctx.footnotes, t + 4, nl);
            (void)yamd_md_buf_append(&ctx.footnotes, "]: ", 3);
            while (body_st < tl && (t[body_st] == ' ' || t[body_st] == '\t')) body_st++;
            org_inline(&ctx, t + body_st, tl - body_st, &ctx.footnotes);
            ctx.footnote_count++;
            continue;
        }
        /* Headings: one to six stars at column zero followed by a space. */
        {
            size_t stars = 0;
            if (a == 0 && line[0] == '*')
                while (stars < ll && line[stars] == '*') stars++;
            if (a == 0 && line[0] == '*' && stars >= 1 && stars <= 6 && stars < ll &&
                (line[stars] == ' ' || line[stars] == '\t')) {
            size_t level = stars, k = stars;
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            yamd_import_finish_block(&buf);
            {
                size_t hs = k;
                while (hs < tl && (t[hs] == ' ' || t[hs] == '\t')) hs++;
                for (k = 0; k < level; k++) (void)yamd_md_buf_append(&buf, "#", 1);
                (void)yamd_md_buf_append(&buf, " ", 1);
                org_inline(&ctx, t + hs, tl - hs, &buf);
                (void)yamd_md_buf_append(&buf, "\n\n", 2);
            }
            depth = 0;
            continue;
            }
        }
        /* Horizontal rule. */
        if (tl >= 5 && t[0] == '-') {
            size_t k;
            int rule = 1;
            for (k = 0; k < tl; k++)
                if (t[k] != '-' && t[k] != ' ' && t[k] != '\t') rule = 0;
            if (rule) {
                yamd_import_finish_block(&buf);
                (void)yamd_md_buf_append(&buf, "---\n\n", 5);
                depth = 0;
                continue;
            }
        }
        /* Tables. */
        if (t[0] == '|') {
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            pos = ls + a;
            org_table(&ctx, text, len, &pos, &buf);
            depth = 0;
            continue;
        }
        /* Lists (bullets, ordered, checkboxes). */
        {
            size_t k = 0;
            int indent = 0, is_item = 0, ordered = 0, number = 1, task = -1;
            while (ls + k < ls + ll && text[ls + k] == ' ') k++, indent++;
            if (k < ll) {
                char m = line[k];
                if ((m == '-' || m == '+' || m == '*') && k + 1 < ll &&
                    (line[k + 1] == ' ' || line[k + 1] == '\t')) {
                    is_item = 1;
                    k += 2;
                } else if (m >= '0' && m <= '9') {
                    size_t d = k;
                    int num = 0;
                    while (d < ll && line[d] >= '0' && line[d] <= '9') {
                        num = num * 10 + (line[d] - '0');
                        d++;
                    }
                    if (d < ll && (line[d] == '.' || line[d] == ')') && d + 1 < ll &&
                        (line[d + 1] == ' ' || line[d + 1] == '\t')) {
                        is_item = 1;
                        ordered = 1;
                        number = num > 0 ? num : 1;
                        k = d + 2;
                    }
                }
            }
            if (is_item) {
                int level;
                while (k < ll && (line[k] == ' ' || line[k] == '\t')) k++;
                if (depth == 0) {
                    indent_stack[0] = indent;
                    depth = 1;
                } else if (indent > indent_stack[depth - 1]) {
                    if (depth < 64) indent_stack[depth++] = indent;
                } else {
                    while (depth > 1 && indent < indent_stack[depth - 1]) depth--;
                }
                level = depth - 1;
                if (k + 3 < ll && line[k] == '[' && line[k + 2] == ']' && line[k + 3] == ' ') {
                    char c = line[k + 1];
                    task = (c == 'X' || c == 'x') ? 1 : 0;
                    k += 4;
                }
                if (para.len > 0) {
                    yamd_import_finish_block(&para);
                    (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                    para.len = 0;
                }
                {
                    yamd_md_buf body;
                    yamd_md_buf_init(&body);
                    org_inline(&ctx, line + k, ll - k, &body);
                    org_append_list_item(&buf, ordered, number, level, task > 0 ? 1 : task == 0 ? 0 : -1,
                                         body.data ? body.data : "", body.len);
                    yamd_md_buf_free(&body);
                }
                continue;
            }
        }
        /* Paragraph line: join into current paragraph. */
        if (para.len > 0 && para.data[para.len - 1] != '\n')
            (void)yamd_md_buf_append(&para, " ", 1);
        {
            int hard = 0;
            size_t el = tl;
            if (el >= 2 && t[el - 1] == '\\' && t[el - 2] == '\\') {
                hard = 1;
                el -= 2;
                while (el > 0 && (t[el - 1] == ' ' || t[el - 1] == '\t')) el--;
            }
            org_inline(&ctx, t, el, &para);
            if (hard) {
                (void)yamd_md_buf_append(&para, "  \n", 3);
            }
        }
        depth = 0;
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
    yamd_md_buf_free(&para);
    yamd_md_buf_free(&ctx.footnotes);
    *out = buf.data ? buf.data : (char *)calloc(1, 1);
    *out_len = buf.len;
    if (!*out) return 0;
    return 1;
}
