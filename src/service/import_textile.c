#include "service/import_textile.h"

#include "core/md.h"
#include "service/import_common.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct tx_ctx {
    yamd_md_buf footnotes;
    int footnote_count;
} tx_ctx;

static int tx_ci_prefix(const char *s, size_t len, const char *prefix) {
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

static size_t tx_trim(const char *s, size_t st, size_t en, size_t *out_st) {
    while (st < en && (s[st] == ' ' || s[st] == '\t' || s[st] == '\r')) st++;
    while (en > st && (s[en - 1] == ' ' || s[en - 1] == '\t' || s[en - 1] == '\r')) en--;
    if (out_st) *out_st = st;
    return en - st;
}

static int dl_blank_line(const char *line, size_t len) {
    size_t i;
    for (i = 0; i < len; i++)
        if (line[i] != ' ' && line[i] != '\t' && line[i] != '\r') return 0;
    return 1;
}

static int tx_word(unsigned char c) {
    return isalnum(c) || c == '_';
}

static void tx_inline(tx_ctx *ctx, const char *s, size_t len, yamd_md_buf *out);

static size_t tx_find_delim(const char *s, size_t len, size_t start, const char *delim,
                            size_t dlen) {
    size_t i;
    for (i = start; i + dlen <= len; i++)
        if (memcmp(s + i, delim, dlen) == 0) return i;
    return len;
}

static void tx_inline(tx_ctx *ctx, const char *s, size_t len, yamd_md_buf *out) {
    size_t i = 0;
    while (i < len) {
        char c = s[i];
        if (c == '\\' && i + 1 < len) {
            yamd_import_text(out, s + i + 1, 1);
            i += 2;
            continue;
        }
        /* Inline notextile <notextile>...</notextile> */
        if (c == '<' && tx_ci_prefix(s + i, len - i, "<notextile>")) {
            size_t j = i + 11;
            while (j + 12 <= len && !tx_ci_prefix(s + j, len - j, "</notextile>")) j++;
            yamd_import_text(out, s + i + 11, (j + 12 <= len ? j : len) - i - 11);
            i = j + 12 <= len ? j + 12 : len;
            continue;
        }
        /* Inline HTML tags. */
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
                if (!closing && (strcmp(name, "code") == 0 || strcmp(name, "tt") == 0)) {
                    const char *ctag = strcmp(name, "code") == 0 ? "</code>" : "</tt>";
                    size_t ctlen = strlen(ctag), j = gt + 1;
                    while (j + ctlen <= len && !tx_ci_prefix(s + j, len - j, ctag)) j++;
                    if (j + ctlen <= len) {
                        yamd_import_code_span(out, s + gt + 1, j - gt - 1);
                        i = j + ctlen;
                        continue;
                    }
                }
                if (!closing && (strcmp(name, "b") == 0 || strcmp(name, "strong") == 0 ||
                                 strcmp(name, "i") == 0 || strcmp(name, "em") == 0 ||
                                 strcmp(name, "s") == 0 || strcmp(name, "del") == 0 ||
                                 strcmp(name, "u") == 0 || strcmp(name, "sub") == 0 ||
                                 strcmp(name, "sup") == 0 || strcmp(name, "notextile") == 0)) {
                    char ctag[32];
                    size_t ctlen, j = gt + 1;
                    snprintf(ctag, sizeof ctag, "</%s>", name);
                    ctlen = strlen(ctag);
                    while (j + ctlen <= len && !tx_ci_prefix(s + j, len - j, ctag)) j++;
                    if (j + ctlen <= len) {
                        yamd_md_buf inner;
                        yamd_md_buf_init(&inner);
                        if (strcmp(name, "notextile") == 0)
                            yamd_import_text(&inner, s + gt + 1, j - gt - 1);
                        else
                            tx_inline(ctx, s + gt + 1, j - gt - 1, &inner);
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
                        i = j + ctlen;
                        continue;
                    }
                }
                i = gt + 1;
                continue;
            }
        }
        /* Footnote reference [1] or [1] after fn definition, [fn1]. */
        if (c == '[') {
            size_t j = i + 1;
            while (j < len && s[j] != ']') j++;
            if (j < len && j > i + 1 && j - i - 1 < 24) {
                size_t k = i + 1, kn = 0;
                char lab[24];
                if (j - i - 1 > 2 && s[k] == 'f' && s[k + 1] == 'n') k += 2;
                while (k < j && (isalnum((unsigned char)s[k]) || s[k] == '-' || s[k] == '_')) {
                    lab[kn++] = s[k++];
                }
                if (k == j && kn > 0) {
                    (void)yamd_md_buf_append(out, "[^", 2);
                    (void)yamd_md_buf_append(out, lab, kn);
                    (void)yamd_md_buf_append(out, "]", 1);
                    i = j + 1;
                    continue;
                }
            }
        }
        /* Image !url! or !url(alt)! */
        if (c == '!') {
            size_t j = i + 1;
            while (j < len && s[j] != '!' && s[j] != '\n') j++;
            if (j < len && s[j] == '!') {
                size_t us = i + 1, ue = j, alt_s = 0, alt_l = 0;
                size_t k;
                for (k = i + 1; k < j; k++) {
                    if (s[k] == '(') {
                        size_t ae = k + 1;
                        while (ae < j && s[ae] != ')') ae++;
                        if (ae < j) {
                            ue = k;
                            alt_s = k + 1;
                            alt_l = ae - alt_s;
                        }
                        break;
                    }
                }
                {
                    size_t ua;
                    size_t ul = tx_trim(s + us, 0, ue - us, &ua);
                    us += ua;
                    yamd_import_image(out, alt_l ? s + alt_s : NULL, alt_l, s + us, ul);
                }
                i = j + 1;
                continue;
            }
        }
        /* Quoted link "label":url */
        if (c == '"') {
            size_t j = i + 1;
            while (j < len && s[j] != '"') {
                if (s[j] == '\\' && j + 1 < len) j++;
                j++;
            }
            if (j < len && j + 1 < len && s[j + 1] == ':') {
                size_t us = j + 2, ue = us;
                while (ue < len && !isspace((unsigned char)s[ue]) && s[ue] != ')' &&
                       s[ue] != ']' && s[ue] != ',')
                    ue++;
                if (ue > us) {
                    yamd_import_link(out, s + i + 1, j - i - 1, s + us, ue - us);
                    i = ue;
                    continue;
                }
            }
        }
        /* Inline formatting delimiters. */
        if ((c == '*' || c == '_') && i + 1 < len && !isspace((unsigned char)s[i + 1]) &&
            (i == 0 || !tx_word((unsigned char)s[i - 1]))) {
            size_t j = i + 1;
            while (j < len && s[j] != c) j++;
            if (j < len && j > i + 1 && !isspace((unsigned char)s[j - 1]) &&
                (j + 1 >= len || !tx_word((unsigned char)s[j + 1]))) {
                yamd_md_buf inner;
                yamd_md_buf_init(&inner);
                tx_inline(ctx, s + i + 1, j - i - 1, &inner);
                (void)yamd_md_buf_append(out, c == '*' ? "**" : "*", c == '*' ? 2 : 1);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                (void)yamd_md_buf_append(out, c == '*' ? "**" : "*", c == '*' ? 2 : 1);
                yamd_md_buf_free(&inner);
                i = j + 1;
                continue;
            }
        }
        if (c == '?' && i + 1 < len && s[i + 1] == '?') {
            size_t j = tx_find_delim(s, len, i + 2, "??", 2);
            if (j < len) {
                yamd_md_buf inner;
                yamd_md_buf_init(&inner);
                tx_inline(ctx, s + i + 2, j - i - 2, &inner);
                (void)yamd_md_buf_append(out, "<cite>", 6);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                (void)yamd_md_buf_append(out, "</cite>", 7);
                yamd_md_buf_free(&inner);
                i = j + 2;
                continue;
            }
        }
        if ((c == '-' || c == '+' || c == '^' || c == '~') && i + 1 < len &&
            !isspace((unsigned char)s[i + 1]) && (i == 0 || !tx_word((unsigned char)s[i - 1]))) {
            size_t j = i + 1;
            while (j < len && s[j] != c) j++;
            if (j < len && j > i + 1 && !isspace((unsigned char)s[j - 1])) {
                yamd_md_buf inner;
                yamd_md_buf_init(&inner);
                tx_inline(ctx, s + i + 1, j - i - 1, &inner);
                if (c == '-') (void)yamd_md_buf_append(out, "~~", 2);
                else if (c == '+') (void)yamd_md_buf_append(out, "<u>", 3);
                else if (c == '^') (void)yamd_md_buf_append(out, "^", 1);
                else (void)yamd_md_buf_append(out, "~", 1);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                if (c == '-') (void)yamd_md_buf_append(out, "~~", 2);
                else if (c == '+') (void)yamd_md_buf_append(out, "</u>", 4);
                else if (c == '^') (void)yamd_md_buf_append(out, "^", 1);
                else (void)yamd_md_buf_append(out, "~", 1);
                yamd_md_buf_free(&inner);
                i = j + 1;
                continue;
            }
        }
        if (c == '@') {
            size_t j = i + 1;
            while (j < len && s[j] != '@') {
                if (s[j] == '\\' && j + 1 < len) j++;
                j++;
            }
            if (j < len && j > i + 1) {
                yamd_import_code_span(out, s + i + 1, j - i - 1);
                i = j + 1;
                continue;
            }
        }
        {
            static const char k_special[] = "\\<![*_?+-^~@\"'";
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

static int tx_block_sig(const char *t, size_t tl, int *kind, int *level, char *label,
                        size_t label_cap, size_t *content_st) {
    /* kind: 0 paragraph p, 1 heading, 2 bq, 3 code bc/pre, 4 notextile,
     * 5 footnote. Returns 1 when a block signature was recognized. */
    size_t p = 0;
    *level = 0;
    if (tl >= 2 && t[0] == 'h' && t[1] >= '1' && t[1] <= '6') {
        *kind = 1;
        *level = t[1] - '0';
        p = 2;
    } else if (tl >= 2 && t[0] == 'b' && t[1] == 'q') {
        *kind = 2;
        p = 2;
    } else if (tl >= 2 && ((t[0] == 'b' && t[1] == 'c') || (t[0] == 'p' && t[1] == 'r' &&
                                                             tl >= 4 && t[2] == 'e' &&
                                                             t[3] == '.'))) {
        *kind = 3;
        p = t[1] == 'c' ? 2 : 3;
    } else if (tl >= 9 && tx_ci_prefix(t, tl, "notextile")) {
        *kind = 4;
        p = 9;
    } else if (tl >= 3 && t[0] == 'f' && t[1] == 'n') {
        size_t q = 2, ln = 0;
        while (q < tl && (isalnum((unsigned char)t[q]) || t[q] == '-' || t[q] == '_') && ln + 1 < label_cap)
            label[ln++] = t[q++];
        if (ln == 0) return 0;
        label[ln] = '\0';
        *kind = 5;
        p = q;
    } else if (tl >= 1 && t[0] == 'p') {
        *kind = 0;
        p = 1;
    } else {
        return 0;
    }
    /* Optional attributes: (...) {...} [...] before the dot. */
    while (p < tl && (t[p] == '(' || t[p] == '{' || t[p] == '[')) {
        char open = t[p], close = open == '(' ? ')' : (open == '{' ? '}' : ']');
        size_t q = p + 1;
        while (q < tl && t[q] != close) q++;
        if (q >= tl) return 0;
        p = q + 1;
    }
    if (p < tl && (t[p] == ':')) {
        /* block cite/attribute suffix like bq.:url */
        p++;
        while (p < tl && !isspace((unsigned char)t[p]) && t[p] != '.') p++;
    }
    if (p >= tl || t[p] != '.') return 0;
    p++;
    if (p < tl && (t[p] == ' ' || t[p] == '\t')) {
        while (p < tl && (t[p] == ' ' || t[p] == '\t')) p++;
    } else if (p < tl) {
        return 0;
    }
    *content_st = p;
    return 1;
}

typedef struct tx_cell {
    yamd_md_buf text;
    int header;
} tx_cell;

static int tx_table_cells(const char *line, size_t len, tx_cell *cells, int *count, tx_ctx *ctx) {
    size_t p = 0;
    int n = 0;
    *count = 0;
    if (len == 0 || line[0] != '|') return 0;
    p = 1;
    while (p < len && n < 32) {
        size_t st = p;
        while (p < len && line[p] != '|') p++;
        {
            size_t a = 0, cl = tx_trim(line + st, 0, p - st, &a);
            const char *cell = line + st + a;
            int header = 0;
            if (cl >= 2 && cell[0] == '_' && cell[1] == '.') {
                header = 1;
                cell += 2;
                cl -= 2;
                a = 0;
                cl = tx_trim(cell, 0, cl, &a);
                cell += a;
            }
            yamd_md_buf_init(&cells[n].text);
            cells[n].header = header;
            if (cl > 0) tx_inline(ctx, cell, cl, &cells[n].text);
            n++;
        }
        if (p < len) p++;
    }
    *count = n;
    return n;
}

int yamd_import_textile_to_markdown(const char *text, size_t len, char **out, size_t *out_len,
                                    char *err, size_t err_cap) {
    yamd_md_buf buf, para;
    tx_ctx ctx;
    size_t pos = 0;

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
        size_t a = 0, tl = tx_trim(line, 0, ll, &a);
        const char *t = line + a;
        size_t k;

        if (tl == 0) {
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            pos = next;
            continue;
        }
        /* Block signatures. */
        {
            int kind = -1, level = 0;
            char label[32];
            size_t cs = 0;
            label[0] = '\0';
            if (tx_block_sig(t, tl, &kind, &level, label, sizeof label, &cs)) {
                if (para.len > 0) {
                    yamd_import_finish_block(&para);
                    (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                    para.len = 0;
                }
                if (kind == 1) {
                    yamd_import_finish_block(&buf);
                    for (k = 0; k < (size_t)level; k++) (void)yamd_md_buf_append(&buf, "#", 1);
                    (void)yamd_md_buf_append(&buf, " ", 1);
                    tx_inline(&ctx, t + cs, tl - cs, &buf);
                    (void)yamd_md_buf_append(&buf, "\n\n", 2);
                } else if (kind == 2 || kind == 0) {
                    yamd_md_buf block;
                    yamd_md_buf_init(&block);
                    tx_inline(&ctx, t + cs, tl - cs, &block);
                    {
                        size_t p2 = next;
                        while (p2 < len) {
                            size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                            size_t l2a = 0, l2t = tx_trim(text + l2s, 0, l2l, &l2a);
                            if (l2t == 0) break;
                            if (text[l2s + l2a] == '|' || text[l2s] == '*' || text[l2s] == '#')
                                break;
                            (void)yamd_md_buf_append(&block, " ", 1);
                            tx_inline(&ctx, text + l2s + l2a, l2t, &block);
                            p2 = n2;
                        }
                        next = p2;
                    }
                    yamd_import_finish_block(&buf);
                    if (kind == 2) {
                        yamd_md_buf q;
                        yamd_md_buf_init(&q);
                        (void)yamd_md_buf_append(&q, "> ", 2);
                        (void)yamd_md_buf_append(&q, block.data ? block.data : "", block.len);
                        (void)yamd_md_buf_append(&q, "\n\n", 2);
                        yamd_md_buf_append(&buf, q.data ? q.data : "", q.len);
                        yamd_md_buf_free(&q);
                    } else {
                        (void)yamd_md_buf_append(&buf, block.data ? block.data : "", block.len);
                        (void)yamd_md_buf_append(&buf, "\n\n", 2);
                    }
                    yamd_md_buf_free(&block);
                } else if (kind == 3 || kind == 4) {
                    yamd_md_buf body;
                    yamd_md_buf_init(&body);
                    (void)yamd_md_buf_append(&body, t + cs, tl - cs);
                    {
                        size_t p2 = next;
                        while (p2 < len) {
                            size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                            if (dl_blank_line(text + l2s, l2l)) break;
                            (void)yamd_md_buf_append(&body, "\n", 1);
                            (void)yamd_md_buf_append(&body, text + l2s, l2l);
                            p2 = n2;
                        }
                        next = p2;
                    }
                    if (kind == 3) {
                        yamd_import_code_block(&buf, "", 0, body.data ? body.data : "", body.len);
                    } else {
                        yamd_import_finish_block(&buf);
                        yamd_import_text(&buf, body.data ? body.data : "", body.len);
                        (void)yamd_md_buf_append(&buf, "\n\n", 2);
                    }
                    yamd_md_buf_free(&body);
                } else if (kind == 5) {
                    yamd_md_buf body;
                    yamd_md_buf_init(&body);
                    tx_inline(&ctx, t + cs, tl - cs, &body);
                    {
                        size_t p2 = next;
                        while (p2 < len) {
                            size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                            if (dl_blank_line(text + l2s, l2l)) break;
                            (void)yamd_md_buf_append(&body, " ", 1);
                            tx_inline(&ctx, text + l2s, l2l, &body);
                            p2 = n2;
                        }
                        next = p2;
                    }
                    if (ctx.footnotes.len > 0) (void)yamd_md_buf_append(&ctx.footnotes, "\n", 1);
                    (void)yamd_md_buf_append(&ctx.footnotes, "[^", 2);
                    yamd_import_text(&ctx.footnotes, label, strlen(label));
                    (void)yamd_md_buf_append(&ctx.footnotes, "]: ", 3);
                    (void)yamd_md_buf_append(&ctx.footnotes, body.data ? body.data : "", body.len);
                    ctx.footnote_count++;
                    yamd_md_buf_free(&body);
                }
                pos = next;
                continue;
            }
        }
        /* Lists: * / # prefixes with level by length. */
        {
            size_t p = 0;
            char first;
            while (p < tl && (t[p] == '*' || t[p] == '#')) p++;
            first = p > 0 ? t[p - 1] : 0;
            if (p > 0 && p < tl && (t[p] == ' ' || t[p] == '\t')) {
                int level = (int)p - 1;
                int ordered = first == '#';
                size_t bs = p + 1;
                if (level > 15) level = 15;
                if (para.len > 0) {
                    yamd_import_finish_block(&para);
                    (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                    para.len = 0;
                }
                for (k = 0; k < (size_t)level * 2; k++) (void)yamd_md_buf_append(&buf, " ", 1);
                if (ordered) (void)yamd_md_buf_append(&buf, "1. ", 3);
                else (void)yamd_md_buf_append(&buf, "- ", 2);
                tx_inline(&ctx, t + bs, tl - bs, &buf);
                (void)yamd_md_buf_append(&buf, "\n", 1);
                pos = next;
                continue;
            }
        }
        /* Horizontal rule. */
        if (tl >= 3 && (t[0] == '-' || t[0] == '*')) {
            int rule = 1;
            for (k = 1; k < tl; k++)
                if (t[k] != t[0]) rule = 0;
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
        if (t[0] == '|') {
            tx_cell rows[64][32];
            int row_count = 0, row_cells[64] = {0}, maxc = 0, r, c;
            size_t p2 = pos;
            if (para.len > 0) {
                yamd_import_finish_block(&para);
                (void)yamd_md_buf_append(&buf, para.data ? para.data : "", para.len);
                para.len = 0;
            }
            while (p2 < len && row_count < 64) {
                size_t l2s, l2l, n2 = yamd_import_line(text, len, p2, &l2s, &l2l);
                size_t l2a = 0, l2t = tx_trim(text + l2s, 0, l2l, &l2a);
                if (l2t == 0 || text[l2s + l2a] != '|') break;
                (void)tx_table_cells(text + l2s + l2a, l2t, rows[row_count], &row_cells[row_count],
                                     &ctx);
                if (row_cells[row_count] > maxc) maxc = row_cells[row_count];
                if (row_cells[row_count] > 32) row_cells[row_count] = 32;
                row_count++;
                p2 = n2;
            }
            if (row_count > 0 && maxc > 0) {
                yamd_import_finish_block(&buf);
                for (r = 0; r < row_count; r++) {
                    for (c = 0; c < maxc; c++) {
                        (void)yamd_md_buf_append(&buf, "| ", 2);
                        if (c < row_cells[r]) {
                            (void)yamd_md_buf_append(&buf,
                                                     rows[r][c].text.data ? rows[r][c].text.data
                                                                          : "",
                                                     rows[r][c].text.len);
                            (void)yamd_md_buf_append(&buf, " ", 1);
                        }
                    }
                    (void)yamd_md_buf_append(&buf, "|\n", 2);
                    if (r == 0) {
                        for (c = 0; c < maxc; c++) (void)yamd_md_buf_append(&buf, "| --- ", 6);
                        (void)yamd_md_buf_append(&buf, "|\n", 2);
                    }
                }
                (void)yamd_md_buf_append(&buf, "\n", 1);
            }
            for (r = 0; r < row_count; r++)
                for (c = 0; c < row_cells[r]; c++) yamd_md_buf_free(&rows[r][c].text);
            pos = p2;
            continue;
        }
        /* Blockquote > lines. */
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
                    size_t l2a = 0, l2t = tx_trim(text + l2s, 0, l2l, &l2a);
                    if (l2t == 0 || text[l2s + l2a] != '>') break;
                    {
                        size_t bs = l2s + l2a + 1, ba = 0, bl;
                        bl = tx_trim(text + bs, 0, l2s + l2l - bs, &ba);
                        if (q.len > 0) (void)yamd_md_buf_append(&q, "\n", 1);
                        (void)yamd_md_buf_append(&q, "> ", 2);
                        tx_inline(&ctx, text + bs + ba, bl, &q);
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
        /* Paragraph. */
        if (para.len > 0) (void)yamd_md_buf_append(&para, " ", 1);
        tx_inline(&ctx, t, tl, &para);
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
