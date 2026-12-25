#include "service/import_rst.h"

#include "core/md.h"
#include "service/import_common.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RST_MAX_TARGETS 32
#define RST_NAME_MAX 63
#define RST_URL_MAX 511

typedef struct rst_ctx {
    char target_name[RST_MAX_TARGETS][RST_NAME_MAX + 1];
    char target_url[RST_MAX_TARGETS][RST_URL_MAX + 1];
    int target_count;
    yamd_md_buf footnotes;
} rst_ctx;

static int rst_ci_equal_n(const char *a, const char *b, size_t n) {
    size_t i;
    for (i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return 1;
}

static int rst_ci_prefix(const char *s, size_t len, const char *prefix) {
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

static int rst_is_adornment(const char *s, size_t len) {
    char c;
    size_t i;
    if (len < 2) return 0;
    c = s[0];
    if (!strchr("=-~^\"'`+#*:", c)) return 0;
    for (i = 1; i < len; i++)
        if (s[i] != c) return 0;
    return 1;
}

static int rst_heading_level(char c) {
    switch (c) {
    case '=': return 1;
    case '-': return 2;
    case '~': return 3;
    case '^': return 4;
    case '"': return 5;
    case '\'': return 6;
    default: return 6;
    }
}

/* reST measures the underline against the title by characters, not bytes: a
 * UTF-8 Chinese title takes three bytes per character but one column in a
 * two-column-per-CJK rendering, and requiring more underline bytes than the
 * title has bytes rejects perfectly valid headings. */
static size_t rst_char_count(const char *s, size_t len) {
    size_t i, n = 0;
    for (i = 0; i < len; i++)
        if (((unsigned char)s[i] & 0xC0) != 0x80) n++;
    return n;
}

static size_t rst_trim(const char *s, size_t st, size_t en, size_t *out_st) {
    while (st < en && (s[st] == ' ' || s[st] == '\t')) st++;
    while (en > st && (s[en - 1] == ' ' || s[en - 1] == '\t')) en--;
    if (out_st) *out_st = st;
    return en - st;
}

static int rst_indent_of(const char *s, size_t len) {
    int col = 0, i = 0;
    while ((size_t)i < len) {
        if (s[i] == ' ') col++;
        else if (s[i] == '\t') col = (col / 4 + 1) * 4;
        else break;
        i++;
    }
    return col;
}

static void rst_target_add(rst_ctx *ctx, const char *name, size_t nlen, const char *url,
                           size_t ulen) {
    int i;
    if (!nlen || !ulen || ctx->target_count >= RST_MAX_TARGETS) return;
    if (nlen > RST_NAME_MAX) nlen = RST_NAME_MAX;
    if (ulen > RST_URL_MAX) ulen = RST_URL_MAX;
    for (i = 0; i < ctx->target_count; i++) {
        if (strlen(ctx->target_name[i]) == nlen &&
            rst_ci_equal_n(ctx->target_name[i], name, nlen)) {
            memcpy(ctx->target_url[i], url, ulen);
            ctx->target_url[i][ulen] = '\0';
            return;
        }
    }
    memcpy(ctx->target_name[ctx->target_count], name, nlen);
    ctx->target_name[ctx->target_count][nlen] = '\0';
    memcpy(ctx->target_url[ctx->target_count], url, ulen);
    ctx->target_url[ctx->target_count][ulen] = '\0';
    ctx->target_count++;
}

static const char *rst_target_find(const rst_ctx *ctx, const char *name, size_t nlen) {
    int i;
    if (!nlen || nlen > RST_NAME_MAX) return NULL;
    for (i = 0; i < ctx->target_count; i++)
        if (strlen(ctx->target_name[i]) == nlen &&
            rst_ci_equal_n(ctx->target_name[i], name, nlen))
            return ctx->target_url[i];
    return NULL;
}

/* Collects `.. _name: url` hyperlink targets and skips all non-directive
 * comment blocks during the main pass. */
static void rst_collect_targets(rst_ctx *ctx, const char *s, size_t len) {
    size_t pos = 0;
    while (pos < len) {
        size_t ls, ll, next = yamd_import_line(s, len, pos, &ls, &ll);
        size_t a = 0, tl = rst_trim(s + ls, 0, ll, &a);
        const char *t = s + ls + a;
        if (tl > 4 && strncmp(t, ".. _", 4) == 0) {
            size_t colon = 4, i;
            while (colon < tl && t[colon] != ':') colon++;
            if (colon < tl) {
                size_t ns = 4, ne = colon, us = colon + 1, ul;
                while (ne > ns && t[ne - 1] == ' ') ne--;
                ul = rst_trim(t, us, tl, &us);
                (void)i;
                rst_target_add(ctx, t + ns, ne - ns, t + us, ul);
            }
        }
        pos = next;
    }
}

static void rst_inline(rst_ctx *ctx, const char *s, size_t len, yamd_md_buf *out);

static void rst_emit_role(rst_ctx *ctx, const char *role, size_t role_len, const char *content,
                          size_t clen, yamd_md_buf *out) {
    (void)ctx;
    if (rst_ci_prefix(role, role_len, "code") || rst_ci_prefix(role, role_len, "literal"))
        yamd_import_code_span(out, content, clen);
    else if (rst_ci_prefix(role, role_len, "math")) {
        (void)yamd_md_buf_append(out, "$", 1);
        yamd_import_plain(out, content, clen);
        (void)yamd_md_buf_append(out, "$", 1);
    } else if (rst_ci_prefix(role, role_len, "strong")) {
        yamd_md_buf tmp;
        yamd_md_buf_init(&tmp);
        rst_inline(ctx, content, clen, &tmp);
        (void)yamd_md_buf_append(out, "**", 2);
        (void)yamd_md_buf_append(out, tmp.data ? tmp.data : "", tmp.len);
        (void)yamd_md_buf_append(out, "**", 2);
        yamd_md_buf_free(&tmp);
    } else if (rst_ci_prefix(role, role_len, "emphasis") ||
               rst_ci_prefix(role, role_len, "emph")) {
        yamd_md_buf tmp;
        yamd_md_buf_init(&tmp);
        rst_inline(ctx, content, clen, &tmp);
        (void)yamd_md_buf_append(out, "*", 1);
        (void)yamd_md_buf_append(out, tmp.data ? tmp.data : "", tmp.len);
        (void)yamd_md_buf_append(out, "*", 1);
        yamd_md_buf_free(&tmp);
    } else if (rst_ci_prefix(role, role_len, "sub")) {
        (void)yamd_md_buf_append(out, "~", 1);
        yamd_import_plain(out, content, clen);
        (void)yamd_md_buf_append(out, "~", 1);
    } else if (rst_ci_prefix(role, role_len, "sup")) {
        (void)yamd_md_buf_append(out, "^", 1);
        yamd_import_plain(out, content, clen);
        (void)yamd_md_buf_append(out, "^", 1);
    } else {
        rst_inline(ctx, content, clen, out);
    }
}

static int rst_word_at(const char *s, size_t i) {
    return isalnum((unsigned char)s[i]) || s[i] == '-' || s[i] == '.' || s[i] == ':';
}

static void rst_inline(rst_ctx *ctx, const char *s, size_t len, yamd_md_buf *out) {
    size_t i = 0;
    while (i < len) {
        char c = s[i];
        if (c == '\\' && i + 1 < len) {
            yamd_import_text(out, s + i + 1, 1);
            i += 2;
            continue;
        }
        /* Roles: :role:`content` */
        if (c == ':' && i + 2 < len && isalpha((unsigned char)s[i + 1])) {
            size_t j = i + 1;
            while (j < len && (isalnum((unsigned char)s[j]) || s[j] == '-' || s[j] == '_')) j++;
            if (j < len && s[j] == ':' && j + 1 < len && s[j + 1] == '`') {
                size_t k = j + 2;
                while (k < len && s[k] != '`') k++;
                if (k < len) {
                    rst_emit_role(ctx, s + i + 1, j - i - 1, s + j + 2, k - j - 2, out);
                    i = k + 1;
                    continue;
                }
            }
        }
        /* Literal block: ``...`` */
        if (c == '`' && i + 1 < len && s[i + 1] == '`') {
            size_t j = i + 2;
            while (j + 1 < len && !(s[j] == '`' && s[j + 1] == '`')) j++;
            if (j + 1 < len) {
                yamd_import_code_span(out, s + i + 2, j - i - 2);
                i = j + 2;
                continue;
            }
        }
        /* Interpreted text or link: `...`_ / `label <url>`_ */
        if (c == '`') {
            size_t j = i + 1;
            while (j < len && s[j] != '`') {
                if (s[j] == '\\' && j + 1 < len) j++;
                j++;
            }
            if (j < len) {
                size_t k = j + 1, inner_s = i + 1, inner_e = j;
                int is_link = 0;
                if (k < len && s[k] == '_') {
                    is_link = 1;
                    k++;
                    if (k < len && s[k] == '_') k++;
                } else if (k < len && s[k] == ':' && k + 1 < len && s[k + 1] == '`') {
                    /* standalone interpreted role like `text`:role: */
                    is_link = 0;
                }
                if (is_link) {
                    size_t lt = inner_e;
                    while (lt > inner_s && s[lt - 1] != '<') lt--;
                    if (lt > inner_s && s[lt - 1] == '<' && inner_e > inner_s &&
                        s[inner_e - 1] == '>') {
                        size_t url_st = lt, url_en = inner_e - 1, lab_en = lt - 1;
                        while (lab_en > inner_s && (s[lab_en - 1] == ' ' || s[lab_en - 1] == '\t'))
                            lab_en--;
                        yamd_import_link(out, s + inner_s, lab_en - inner_s, s + url_st,
                                         url_en - url_st);
                    } else {
                        const char *url = rst_target_find(ctx, s + inner_s, inner_e - inner_s);
                        if (url)
                            yamd_import_link(out, s + inner_s, inner_e - inner_s, url,
                                             strlen(url));
                        else
                            yamd_import_text(out, s + inner_s, inner_e - inner_s);
                    }
                    i = k;
                    continue;
                }
                /* Plain interpreted text -> inline code. */
                yamd_import_code_span(out, s + inner_s, inner_e - inner_s);
                if (k > j + 1 && k - 1 < len && s[k - 1] == ':') {
                    while (k < len && (isalnum((unsigned char)s[k]) || s[k] == '-' ||
                                       s[k] == '_'))
                        k++;
                    if (k < len && s[k] == ':') k++;
                }
                i = k;
                continue;
            }
        }
        /* Strong **...** and emphasis *...*. */
        if ((c == '*' || c == '_') && i + 1 < len) {
            if (c == '*' && s[i + 1] == '*') {
                size_t j = i + 2;
                while (j + 1 < len && !(s[j] == '*' && s[j + 1] == '*')) j++;
                if (j + 1 < len && j > i + 2) {
                    yamd_md_buf tmp;
                    yamd_md_buf_init(&tmp);
                    rst_inline(ctx, s + i + 2, j - i - 2, &tmp);
                    (void)yamd_md_buf_append(out, "**", 2);
                    (void)yamd_md_buf_append(out, tmp.data ? tmp.data : "", tmp.len);
                    (void)yamd_md_buf_append(out, "**", 2);
                    yamd_md_buf_free(&tmp);
                    i = j + 2;
                    continue;
                }
            } else if (c == '*') {
                size_t j = i + 1;
                while (j < len && s[j] != '*') j++;
                if (j < len && j > i + 1) {
                    yamd_md_buf tmp;
                    yamd_md_buf_init(&tmp);
                    rst_inline(ctx, s + i + 1, j - i - 1, &tmp);
                    (void)yamd_md_buf_append(out, "*", 1);
                    (void)yamd_md_buf_append(out, tmp.data ? tmp.data : "", tmp.len);
                    (void)yamd_md_buf_append(out, "*", 1);
                    yamd_md_buf_free(&tmp);
                    i = j + 1;
                    continue;
                }
            }
        }
        /* Footnote/citation references: [label]_ */
        if (c == '[') {
            size_t j = i + 1;
            while (j < len && s[j] != ']') j++;
            if (j + 1 < len && s[j] == ']' && s[j + 1] == '_' && j > i + 1) {
                (void)yamd_md_buf_append(out, "[^", 2);
                yamd_import_text(out, s + i + 1, j - i - 1);
                (void)yamd_md_buf_append(out, "]", 1);
                i = j + 2;
                continue;
            }
        }
        {
            static const char k_special[] = "\\:@`*_[]";
            size_t st = i;
            while (i < len && !strchr(k_special, s[i])) i++;
            if (i < len && s[i] == '_' && (i + 1 >= len || s[i + 1] != '_')) {
                size_t w = i;
                while (w > st && rst_word_at(s, w - 1)) w--;
                if (w < i) {
                    const char *url = rst_target_find(ctx, s + w, i - w);
                    if (url) {
                        if (w > st) yamd_import_text(out, s + st, w - st);
                        yamd_import_link(out, s + w, i - w, url, strlen(url));
                        i++;
                        if (i < len && s[i] == '_') i++;
                        continue;
                    }
                }
            }
            if (i > st) {
                yamd_import_text(out, s + st, i - st);
                continue;
            }
            yamd_import_text(out, s + i, 1);
            i++;
        }
    }
}

/* Consumes indented body lines after a directive/literal marker with indent
 * greater than `base_indent`. Strips the smallest indent among non-blank
 * lines, preserving blank lines. */
static void rst_collect_indented(const char *s, size_t len, size_t *pos_io, int base_indent,
                                 yamd_md_buf *body) {
    size_t pos = *pos_io, save = pos;
    int min_indent = 1 << 20, any = 0;
    size_t first = pos;
    while (pos < len) {
        size_t ls, ll, a = 0, next = yamd_import_line(s, len, pos, &ls, &ll);
        size_t tl = rst_trim(s + ls, 0, ll, &a);
        if (tl == 0) {
            /* Keep blank line only if more indented content follows. */
            size_t look = next;
            int more = 0;
            while (look < len) {
                size_t l2s, l2l, l2a = 0, n2 = yamd_import_line(s, len, look, &l2s, &l2l);
                size_t t2 = rst_trim(s + l2s, 0, l2l, &l2a);
                if (t2 == 0) {
                    look = n2;
                    continue;
                }
                if (rst_indent_of(s + l2s, l2l) > base_indent) more = 1;
                break;
            }
            if (!more) break;
            pos = next;
            continue;
        }
        if (rst_indent_of(s + ls, ll) <= base_indent) break;
        if (!any) first = pos;
        any = 1;
        {
            int ind = rst_indent_of(s + ls, ll);
            if (ind < min_indent) min_indent = ind;
        }
        pos = next;
    }
    if (!any) {
        *pos_io = save;
        return;
    }
    if (min_indent < 0) min_indent = 0;
    {
        size_t p2 = first, end = pos;
        int started = 0;
        while (p2 < end) {
            size_t ls, ll, next = yamd_import_line(s, len, p2, &ls, &ll);
            int ind = rst_indent_of(s + ls, ll), strip = min_indent, k = 0;
            size_t a = 0;
            size_t tl = rst_trim(s + ls, 0, ll, &a);
            if (tl == 0 && next >= end) break; /* trailing blanks excluded below */
            while (strip > 0 && (size_t)k < ll) {
                if (s[ls + (size_t)k] == ' ') {
                    strip--;
                    k++;
                } else if (s[ls + (size_t)k] == '\t') {
                    strip -= 4;
                    k++;
                } else {
                    break;
                }
            }
            if (tl != 0 && ind < min_indent) k = 0;
            if (started) (void)yamd_md_buf_append(body, "\n", 1);
            started = 1;
            if ((size_t)k < ll) (void)yamd_md_buf_append(body, s + ls + (size_t)k, ll - (size_t)k);
            p2 = next;
        }
    }
    *pos_io = pos;
}

static void rst_inline_lines(rst_ctx *ctx, const char *body, size_t len, yamd_md_buf *out) {
    size_t pos = 0;
    int first_line = 1;
    while (pos < len) {
        size_t ls, ll, next = yamd_import_line(body, len, pos, &ls, &ll);
        size_t a = 0, tl = rst_trim(body + ls, 0, ll, &a);
        if (tl == 0) {
            if (!first_line) (void)yamd_md_buf_append(out, "\n", 1);
            first_line = 1;
        } else {
            if (!first_line) (void)yamd_md_buf_append(out, " ", 1);
            rst_inline(ctx, body + ls + a, tl, out);
            first_line = 0;
        }
        pos = next;
    }
}

static int rst_list_marker(const char *line, size_t len, size_t *content_st, int *ordered,
                           int *number) {
    size_t k = 0;
    int indent = rst_indent_of(line, len);
    size_t i = 0;
    while (i < len && (line[i] == ' ' || line[i] == '\t')) i++;
    k = i;
    if (k + 1 < len && (line[k] == '-' || line[k] == '+' || line[k] == '*') &&
        (line[k + 1] == ' ' || line[k + 1] == '\t')) {
        *ordered = 0;
        *number = 1;
        *content_st = k + 2;
        return indent;
    }
    if (k < len && ((line[k] >= '0' && line[k] <= '9') || line[k] == '#')) {
        size_t d = k;
        int num = 1;
        if (line[k] == '#') {
            d++;
        } else {
            num = 0;
            while (d < len && line[d] >= '0' && line[d] <= '9') {
                num = num * 10 + (line[d] - '0');
                d++;
            }
            if (num <= 0) num = 1;
        }
        if (d < len && (line[d] == '.' || line[d] == ')') && d + 1 < len &&
            (line[d + 1] == ' ' || line[d + 1] == '\t')) {
            *ordered = 1;
            *number = num;
            *content_st = d + 2;
            return indent;
        }
    }
    return -1;
}

static void rst_append_list_item(yamd_md_buf *out, int ordered, int number, int level,
                                 const char *body, size_t len) {
    int i;
    char prefix[80], num[32];
    size_t k = 0;
    for (i = 0; i < level && i < 15; i++) {
        prefix[k++] = ' ';
        prefix[k++] = ' ';
    }
    if (ordered) {
        snprintf(num, sizeof num, "%d. ", number > 0 ? number : 1);
        memcpy(prefix + k, num, strlen(num));
        k += strlen(num);
    } else {
        prefix[k++] = '-';
        prefix[k++] = ' ';
    }
    (void)yamd_md_buf_append(out, prefix, k);
    (void)yamd_md_buf_append(out, body, len);
    (void)yamd_md_buf_append(out, "\n", 1);
}

static int rst_title_with_underline(const char *s, size_t len, size_t pos, size_t *title_ls,
                                    size_t *title_ll, size_t *next_pos, int *level) {
    size_t ls, ll, a = 0, tl, nls, nll, nnext;
    if (pos >= len) return 0;
    (void)yamd_import_line(s, len, pos, &ls, &ll);
    if (rst_indent_of(s + ls, ll) != 0) return 0;
    tl = rst_trim(s + ls, 0, ll, &a);
    if (tl == 0 || rst_is_adornment(s + ls + a, tl)) return 0;
    nnext = yamd_import_line(s, len, pos, NULL, NULL);
    if (nnext >= len) return 0;
    (void)yamd_import_line(s, len, nnext, &nls, &nll);
    if (rst_indent_of(s + nls, nll) != 0) return 0;
    {
        size_t ua = 0, ul = rst_trim(s + nls, 0, nll, &ua);
        if (!rst_is_adornment(s + nls + ua, ul) || ul < 3 ||
            ul < rst_char_count(s + ls + a, tl))
            return 0;
        *title_ls = ls + a;
        *title_ll = tl;
        *next_pos = yamd_import_line(s, len, nnext, NULL, NULL);
        *level = rst_heading_level(s[nls + ua]);
        return 1;
    }
}

static int rst_overline_heading(const char *s, size_t len, size_t pos, size_t *title_ls,
                                size_t *title_ll, size_t *next_pos, int *level) {
    size_t ls, ll, n1, nls, nll, n2, tls, tll, u2ls, u2ll, a = 0, ta = 0, u2a = 0;
    if (pos >= len) return 0;
    n1 = yamd_import_line(s, len, pos, &ls, &ll);
    if (rst_indent_of(s + ls, ll) != 0 || !rst_is_adornment(s + ls, ll)) return 0;
    if (n1 >= len) return 0;
    n2 = yamd_import_line(s, len, n1, &nls, &nll);
    {
        size_t tl = rst_trim(s + nls, 0, nll, &ta);
        if (tl == 0 || rst_is_adornment(s + nls + ta, tl) || rst_indent_of(s + nls, nll) != 0)
            return 0;
        tls = nls + ta;
        tll = tl;
    }
    if (n2 >= len) return 0;
    {
        size_t nn = yamd_import_line(s, len, n2, &u2ls, &u2ll);
        size_t ul = rst_trim(s + u2ls, 0, u2ll, &u2a);
        if (rst_indent_of(s + u2ls, u2ll) != 0 || !rst_is_adornment(s + u2ls + u2a, ul) ||
            s[u2ls + u2a] != s[ls] || ul < 3)
            return 0;
        *title_ls = tls;
        *title_ll = tll;
        *next_pos = nn;
        *level = rst_heading_level(s[ls]);
        (void)a;
        return 1;
    }
}

int yamd_import_rst_to_markdown(const char *text, size_t len, char **out, size_t *out_len,
                                char *err, size_t err_cap) {
    yamd_md_buf buf;
    rst_ctx ctx;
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
    rst_collect_targets(&ctx, text, len);

    while (pos < len) {
        size_t ls, ll, next = yamd_import_line(text, len, pos, &ls, &ll);
        const char *line = text + ls;
        size_t a = 0, tl = rst_trim(line, 0, ll, &a);
        const char *t = line + a;
        int indent = rst_indent_of(line, ll);
        (void)next;

        if (tl == 0) {
            pos = next;
            list_depth = 0;
            continue;
        }
        /* Overline heading */
        {
            size_t tls, tll, np;
            int level;
            if (rst_overline_heading(text, len, pos, &tls, &tll, &np, &level)) {
                yamd_import_finish_block(&buf);
                int k;
                for (k = 0; k < level; k++) (void)yamd_md_buf_append(&buf, "#", 1);
                (void)yamd_md_buf_append(&buf, " ", 1);
                rst_inline(&ctx, text + tls, tll, &buf);
                (void)yamd_md_buf_append(&buf, "\n\n", 2);
                pos = np;
                list_depth = 0;
                continue;
            }
        }
        /* Underline heading */
        {
            size_t tls, tll, np;
            int level;
            if (rst_title_with_underline(text, len, pos, &tls, &tll, &np, &level)) {
                yamd_import_finish_block(&buf);
                int k;
                for (k = 0; k < level; k++) (void)yamd_md_buf_append(&buf, "#", 1);
                (void)yamd_md_buf_append(&buf, " ", 1);
                rst_inline(&ctx, text + tls, tll, &buf);
                (void)yamd_md_buf_append(&buf, "\n\n", 2);
                pos = np;
                list_depth = 0;
                continue;
            }
        }
        /* Directives and comments at column 0: .. */
        if (indent == 0 && tl > 2 && strncmp(t, ".. ", 3) == 0) {
            size_t body_pos = next;
            if (tl > 4 && strncmp(t, ".. _", 4) == 0) {
                pos = next;
                continue;
            }
            if (tl > 4 && t[3] == '[') {
                /* Footnote / citation definition: .. [name] body */
                size_t close = 4;
                while (close < tl && t[close] != ']') close++;
                if (close < tl) {
                    yamd_md_buf body;
                    yamd_md_buf_init(&body);
                    (void)yamd_md_buf_append(&body, t + close + 1, tl - close - 1);
                    rst_collect_indented(text, len, &body_pos, 0, &body);
                    if (ctx.footnotes.len > 0) (void)yamd_md_buf_append(&ctx.footnotes, "\n", 1);
                    (void)yamd_md_buf_append(&ctx.footnotes, "[^", 2);
                    yamd_import_text(&ctx.footnotes, t + 4, close - 4);
                    (void)yamd_md_buf_append(&ctx.footnotes, "]: ", 3);
                    {
                        size_t bs = 0;
                        while (bs < body.len && (body.data[bs] == ' ' || body.data[bs] == '\t'))
                            bs++;
                        rst_inline_lines(&ctx, body.data ? body.data + bs : "", body.len - bs,
                                         &ctx.footnotes);
                    }
                    yamd_md_buf_free(&body);
                    pos = body_pos;
                    continue;
                }
            }
            /* .. code-block:: lang / .. code:: lang */
            if ((tl >= 15 && rst_ci_prefix(t + 3, tl - 3, "code-block::")) ||
                (tl >= 9 && rst_ci_prefix(t + 3, tl - 3, "code::"))) {
                size_t lang_st = 3 + (rst_ci_prefix(t + 3, tl - 3, "code-block::") ? 12 : 6);
                size_t la = lang_st;
                while (la < tl && (t[la] == ' ' || t[la] == '\t')) la++;
                {
                    yamd_md_buf body;
                    yamd_md_buf_init(&body);
                    rst_collect_indented(text, len, &body_pos, 0, &body);
                    yamd_import_code_block(&buf, t + la, tl - la, body.data ? body.data : "",
                                           body.len);
                    yamd_md_buf_free(&body);
                }
                pos = body_pos;
                list_depth = 0;
                continue;
            }
            /* .. math:: */
            if (tl >= 9 && rst_ci_prefix(t + 3, tl - 3, "math::")) {
                yamd_md_buf body;
                yamd_md_buf_init(&body);
                /* math body may be indented; collect with base 0, or remainder on line */
                if (tl > 9) {
                    size_t ms = 3 + 6;
                    while (ms < tl && (t[ms] == ' ' || t[ms] == '\t')) ms++;
                    if (ms < tl) (void)yamd_md_buf_append(&body, t + ms, tl - ms);
                }
                {
                    yamd_md_buf body2;
                    yamd_md_buf_init(&body2);
                    rst_collect_indented(text, len, &body_pos, 0, &body2);
                    if (body2.len) {
                        if (body.len) (void)yamd_md_buf_append(&body, "\n", 1);
                        (void)yamd_md_buf_append(&body, body2.data ? body2.data : "", body2.len);
                    }
                    yamd_md_buf_free(&body2);
                }
                yamd_import_finish_block(&buf);
                (void)yamd_md_buf_append(&buf, "$$\n", 3);
                (void)yamd_md_buf_append(&buf, body.data ? body.data : "", body.len);
                if (body.len == 0 || !body.data || body.data[body.len - 1] != '\n')
                    (void)yamd_md_buf_append(&buf, "\n", 1);
                (void)yamd_md_buf_append(&buf, "$$\n\n", 4);
                yamd_md_buf_free(&body);
                pos = body_pos;
                list_depth = 0;
                continue;
            }
            /* .. image:: url with :alt: option */
            if ((tl >= 10 && rst_ci_prefix(t + 3, tl - 3, "image::")) ||
                (tl >= 11 && rst_ci_prefix(t + 3, tl - 3, "figure::"))) {
                size_t us = 3 + (rst_ci_prefix(t + 3, tl - 3, "image::") ? 7 : 8), ue;
                while (us < tl && (t[us] == ' ' || t[us] == '\t')) us++;
                ue = tl;
                while (ue > us && (t[ue - 1] == ' ' || t[ue - 1] == '\t')) ue--;
                {
                    char alt[512], url[1024];
                    size_t alen = 0, ulen = ue - us;
                    size_t p2 = body_pos;
                    if (ulen >= sizeof url) ulen = sizeof url - 1;
                    memcpy(url, t + us, ulen);
                    url[ulen] = '\0';
                    alt[0] = '\0';
                    /* Scan option lines and caption. */
                    while (p2 < len) {
                        size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                        size_t a2 = 0, t2l = rst_trim(text + l2s, 0, l2l, &a2);
                        if (rst_indent_of(text + l2s, l2l) == 0) break;
                        if (t2l > 5 && text[l2s + a2] == ':' &&
                            strncmp(text + l2s + a2, ":alt:", 5) == 0) {
                            size_t os = a2 + 5;
                            while (os < l2l && (text[l2s + os] == ' ' || text[l2s + os] == '\t'))
                                os++;
                            alen = l2l - os;
                            if (alen >= sizeof alt) alen = sizeof alt - 1;
                            memcpy(alt, text + l2s + os, alen);
                            alt[alen] = '\0';
                        }
                        p2 = n2;
                        body_pos = p2;
                    }
                    yamd_import_finish_block(&buf);
                    yamd_import_image(&buf, alt, strlen(alt), url, strlen(url));
                    (void)yamd_md_buf_append(&buf, "\n\n", 2);
                }
                pos = body_pos;
                list_depth = 0;
                continue;
            }
            /* Admonitions: .. note:: body */
            {
                static const struct {
                    const char *name;
                    const char *tag;
                } k_notes[] = { { "note::", "NOTE" },       { "warning::", "WARNING" },
                                { "tip::", "TIP" },         { "important::", "IMPORTANT" },
                                { "caution::", "CAUTION" }, { "attention::", "NOTE" },
                                { "danger::", "WARNING" },  { "error::", "CAUTION" },
                                { "hint::", "TIP" } };
                size_t ni;
                int matched = 0;
                for (ni = 0; ni < sizeof k_notes / sizeof k_notes[0]; ni++) {
                    size_t nlen = strlen(k_notes[ni].name);
                    if (tl >= 3 + nlen && rst_ci_prefix(t + 3, nlen, k_notes[ni].name)) {
                        yamd_md_buf body;
                        yamd_md_buf_init(&body);
                        size_t rest = 3 + nlen;
                        while (rest < tl && (t[rest] == ' ' || t[rest] == '\t')) rest++;
                        if (rest < tl) (void)yamd_md_buf_append(&body, t + rest, tl - rest);
                        {
                            yamd_md_buf body2;
                            yamd_md_buf_init(&body2);
                            rst_collect_indented(text, len, &body_pos, 0, &body2);
                            if (body2.len) {
                                if (body.len) (void)yamd_md_buf_append(&body, "\n", 1);
                                (void)yamd_md_buf_append(&body, body2.data ? body2.data : "",
                                                         body2.len);
                            }
                            yamd_md_buf_free(&body2);
                        }
                        yamd_import_finish_block(&buf);
                        (void)yamd_md_buf_append(&buf, "> [!", 4);
                        (void)yamd_md_buf_puts(&buf, k_notes[ni].tag);
                        (void)yamd_md_buf_append(&buf, "]\n", 2);
                        if (body.len) {
                            yamd_md_buf q;
                            yamd_md_buf_init(&q);
                            rst_inline_lines(&ctx, body.data ? body.data : "", body.len, &q);
                            (void)yamd_md_buf_append(&buf, "> ", 2);
                            (void)yamd_md_buf_append(&buf, q.data ? q.data : "", q.len);
                            (void)yamd_md_buf_append(&buf, "\n", 1);
                            yamd_md_buf_free(&q);
                        }
                        (void)yamd_md_buf_append(&buf, "\n", 1);
                        yamd_md_buf_free(&body);
                        pos = body_pos;
                        list_depth = 0;
                        matched = 1;
                        break;
                    }
                }
                if (matched) continue;
            }
            /* .. admonition:: Title */
            if (tl > 14 && rst_ci_prefix(t + 3, tl - 3, "admonition::")) {
                size_t ts = 3 + 12;
                while (ts < tl && (t[ts] == ' ' || t[ts] == '\t')) ts++;
                {
                    yamd_md_buf body;
                    yamd_md_buf_init(&body);
                    rst_collect_indented(text, len, &body_pos, 0, &body);
                    yamd_import_finish_block(&buf);
                    (void)yamd_md_buf_append(&buf, "> [!NOTE]\n", 10);
                    (void)yamd_md_buf_append(&buf, "> **", 3);
                    rst_inline(&ctx, t + ts, tl - ts, &buf);
                    (void)yamd_md_buf_append(&buf, "**\n", 3);
                    if (body.len) {
                        yamd_md_buf q;
                        yamd_md_buf_init(&q);
                        rst_inline_lines(&ctx, body.data ? body.data : "", body.len, &q);
                        (void)yamd_md_buf_append(&buf, "> ", 2);
                        (void)yamd_md_buf_append(&buf, q.data ? q.data : "", q.len);
                        (void)yamd_md_buf_append(&buf, "\n", 1);
                        yamd_md_buf_free(&q);
                    }
                    (void)yamd_md_buf_append(&buf, "\n", 1);
                    yamd_md_buf_free(&body);
                    pos = body_pos;
                    list_depth = 0;
                }
                continue;
            }
            /* Unknown directive or comment: skip its indented body. */
            {
                yamd_md_buf junk;
                yamd_md_buf_init(&junk);
                rst_collect_indented(text, len, &body_pos, 0, &junk);
                yamd_md_buf_free(&junk);
                pos = body_pos;
                list_depth = 0;
                continue;
            }
        }
        /* Lists. */
        {
            size_t content_st = 0;
            int ordered = 0, number = 1;
            int lvl = rst_list_marker(line, ll, &content_st, &ordered, &number);
            if (lvl >= 0) {
                int level;
                if (list_depth == 0) {
                    list_indent[0] = lvl;
                    list_depth = 1;
                } else if (lvl > list_indent[list_depth - 1]) {
                    if (list_depth < 64) list_indent[list_depth++] = lvl;
                } else {
                    while (list_depth > 1 && lvl < list_indent[list_depth - 1]) list_depth--;
                    list_indent[list_depth - 1] = lvl;
                }
                level = list_depth - 1;
                {
                    yamd_md_buf body;
                    yamd_md_buf_init(&body);
                    rst_inline(&ctx, line + content_st, ll - content_st, &body);
                    rst_append_list_item(&buf, ordered, number, level,
                                         body.data ? body.data : "", body.len);
                    yamd_md_buf_free(&body);
                }
                pos = next;
                continue;
            }
        }
        list_depth = 0;
        /* Indented block quote. */
        if (indent > 0) {
            size_t p2 = pos;
            yamd_md_buf q;
            int started = 0;
            yamd_md_buf_init(&q);
            while (p2 < len) {
                size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                size_t a2 = 0, t2 = rst_trim(text + l2s, 0, l2l, &a2);
                if (t2 == 0) {
                    size_t look = n2;
                    int more = 0;
                    while (look < len) {
                        size_t l3s, l3l, n3 = yamd_import_line(text, len, look, &l3s, &l3l);
                        size_t a3 = 0, t3 = rst_trim(text + l3s, 0, l3l, &a3);
                        if (t3 == 0) {
                            look = n3;
                            continue;
                        }
                        if (rst_indent_of(text + l3s, l3l) > 0) more = 1;
                        break;
                    }
                    if (!more) break;
                    if (started) (void)yamd_md_buf_append(&q, "\n>\n", 3);
                    p2 = n2;
                    continue;
                }
                if (rst_indent_of(text + l2s, l2l) == 0) break;
                if (started && q.len > 0 && q.data[q.len - 1] != '\n')
                    (void)yamd_md_buf_append(&q, "\n", 1);
                (void)yamd_md_buf_append(&q, "> ", 2);
                rst_inline(&ctx, text + l2s + a2, t2, &q);
                started = 1;
                p2 = n2;
            }
            if (started) {
                yamd_import_finish_block(&buf);
                (void)yamd_md_buf_append(&buf, q.data ? q.data : "", q.len);
                (void)yamd_md_buf_append(&buf, "\n\n", 2);
            }
            yamd_md_buf_free(&q);
            pos = p2;
            continue;
        }
        /* Paragraph, possibly ending in :: for a literal block. */
        {
            yamd_md_buf para;
            int literal = 0;
            yamd_md_buf_init(&para);
            while (pos < len) {
                size_t l2s, l2l, n2 = yamd_import_line(text, len, pos, &l2s, &l2l);
                size_t a2 = 0, t2 = rst_trim(text + l2s, 0, l2l, &a2);
                if (t2 == 0) break;
                if (rst_indent_of(text + l2s, l2l) != 0) break;
                /* Stop before a directive, list, heading or literal marker. */
                if (t2 > 2 && strncmp(text + l2s + a2, ".. ", 3) == 0) break;
                if (para.len > 0) {
                    size_t cs = 0;
                    int o, n;
                    if (rst_list_marker(text + l2s, l2l, &cs, &o, &n) >= 0) break;
                    {
                        size_t tls, tll, np;
                        int lvl;
                        if (rst_title_with_underline(text, len, pos, &tls, &tll, &np, &lvl) ||
                            rst_overline_heading(text, len, pos, &tls, &tll, &np, &lvl))
                            break;
                    }
                } else {
                    size_t cs = 0;
                    int o, n;
                    if (rst_list_marker(text + l2s, l2l, &cs, &o, &n) >= 0) break;
                }
                /* literal block marker */
                if (t2 >= 2 && text[l2s + a2 + t2 - 1] == ':' && text[l2s + a2 + t2 - 2] == ':') {
                    size_t cut = t2 - 2;
                    int spaced = 0, has_text = 0;
                    size_t kk;
                    while (cut > 0 && (text[l2s + a2 + cut - 1] == ' ' ||
                                       text[l2s + a2 + cut - 1] == '\t'))
                        cut--, spaced = 1;
                    for (kk = 0; kk < cut; kk++)
                        if (text[l2s + a2 + kk] != ' ' && text[l2s + a2 + kk] != '\t')
                            has_text = 1;
                    if (has_text) {
                        if (para.len > 0) (void)yamd_md_buf_append(&para, " ", 1);
                        rst_inline(&ctx, text + l2s + a2, cut, &para);
                        /* `Text::` renders as "Text:"; `Text ::` drops both colons. */
                        if (!spaced) (void)yamd_md_buf_append(&para, ":", 1);
                    }
                    literal = 1;
                    pos = n2;
                    break;
                }
                if (para.len > 0) (void)yamd_md_buf_append(&para, " ", 1);
                rst_inline(&ctx, text + l2s + a2, t2, &para);
                pos = n2;
            }
            yamd_import_finish_block(&buf);
            (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
            if (literal) {
                size_t lpos = pos;
                yamd_md_buf body;
                yamd_md_buf_init(&body);
                int base = 0;
                /* literal body is indented; allow blank lines within */
                rst_collect_indented(text, len, &lpos, base, &body);
                if (body.len == 0) {
                    /* empty literal block: still emit empty fence? omit */
                } else {
                    yamd_import_code_block(&buf, "", 0, body.data ? body.data : "", body.len);
                }
                yamd_md_buf_free(&body);
                pos = lpos;
            } else {
                (void)yamd_md_buf_append(&buf, "\n\n", 2);
            }
            yamd_md_buf_free(&para);
        }
    }
    if (ctx.footnotes.len > 0) {
        yamd_import_finish_block(&buf);
        (void)yamd_md_buf_append(&buf, ctx.footnotes.data ? ctx.footnotes.data : "",
                                 ctx.footnotes.len);
        (void)yamd_md_buf_append(&buf, "\n", 1);
    }
    yamd_md_buf_free(&ctx.footnotes);
    *out = buf.data ? buf.data : (char *)calloc(1, 1);
    *out_len = buf.len;
    if (!*out) return 0;
    return 1;
}
