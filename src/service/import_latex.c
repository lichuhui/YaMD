#include "service/import_latex.h"
#include "service/i18n.h"

#include "core/md.h"
#include "service/export_util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct latex_ctx {
    yamd_md_buf footnotes;
    int footnote_count;
    int list_depth;
} latex_ctx;

static void latex_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static void latex_parse(latex_ctx *ctx, const char *s, size_t lo, size_t hi, yamd_md_buf *out);

static int latex_is_alpha(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int latex_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static void latex_trim_right_spaces(yamd_md_buf *b) {
    while (b->len > 0 && (b->data[b->len - 1] == ' ' || b->data[b->len - 1] == '\t'))
        b->len--;
    if (b->data) b->data[b->len] = '\0';
}

static void latex_ensure_blank(yamd_md_buf *out) {
    size_t nl = 0;
    if (!out || out->len == 0) return;
    latex_trim_right_spaces(out);
    while (out->len > nl && out->data[out->len - 1 - nl] == '\n' && nl < 2) nl++;
    while (nl < 2) {
        (void)yamd_md_buf_append(out, "\n", 1);
        nl++;
    }
}

static void latex_append_escaped(yamd_md_buf *out, const char *s, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        char c = s[i];
        if (c == '\\' || c == '`' || c == '*' || c == '_' || c == '[' || c == ']' ||
            c == '$' || c == '~' || c == '^' || c == '|') {
            (void)yamd_md_buf_append(out, "\\", 1);
        }
        (void)yamd_md_buf_append(out, &c, 1);
    }
}

static void latex_append_space(yamd_md_buf *out, int newlines) {
    if (newlines >= 2) {
        latex_trim_right_spaces(out);
        if (out->len > 0) {
            size_t nl = 0;
            while (out->len > nl && out->data[out->len - 1 - nl] == '\n' && nl < 2) nl++;
            while (nl < 2) {
                (void)yamd_md_buf_append(out, "\n", 1);
                nl++;
            }
        }
    } else if (out->len > 0 && out->data[out->len - 1] != ' ' &&
               out->data[out->len - 1] != '\n') {
        (void)yamd_md_buf_append(out, " ", 1);
    }
}

static size_t latex_skip_ws(const char *s, size_t pos, size_t hi) {
    while (pos < hi && latex_is_space((unsigned char)s[pos])) pos++;
    return pos;
}

/* Reads a balanced `{...}` group starting at `*pos` (after optional spaces).
 * Sets `*start`/`*len` to the inner range and advances `*pos` past `}`. */
static int latex_read_group(const char *s, size_t hi, size_t *pos, size_t *start, size_t *len) {
    size_t p = latex_skip_ws(s, *pos, hi), st;
    int depth = 1;
    if (p >= hi || s[p] != '{') return 0;
    p++;
    st = p;
    while (p < hi) {
        if (s[p] == '\\') {
            p += (p + 1 < hi) ? 2 : 1;
            continue;
        }
        if (s[p] == '{') depth++;
        else if (s[p] == '}') {
            depth--;
            if (depth == 0) {
                *start = st;
                *len = p - st;
                *pos = p + 1;
                return 1;
            }
        }
        p++;
    }
    return 0;
}

static int latex_read_optional(const char *s, size_t hi, size_t *pos, size_t *start, size_t *len) {
    size_t p = latex_skip_ws(s, *pos, hi), st;
    int depth = 1;
    if (p >= hi || s[p] != '[') return 0;
    p++;
    st = p;
    while (p < hi) {
        if (s[p] == '\\') {
            p += (p + 1 < hi) ? 2 : 1;
            continue;
        }
        if (s[p] == '[') depth++;
        else if (s[p] == ']') {
            depth--;
            if (depth == 0) {
                *start = st;
                *len = p - st;
                *pos = p + 1;
                return 1;
            }
        }
        p++;
    }
    return 0;
}

/* Copies a group with LaTeX escapes decoded and no Markdown escaping (for
 * code spans and URLs). */
static void latex_unescape_group(const char *s, size_t lo, size_t hi, yamd_md_buf *out) {
    size_t i = lo;
    while (i < hi) {
        if (s[i] == '\\' && i + 1 < hi) {
            char c = s[i + 1];
            if (c == '%' || c == '&' || c == '#' || c == '_' || c == '$' || c == '{' ||
                c == '}' || c == ' ' || c == ',' || c == ';' || c == ':' || c == '!' ||
                c == '-' || c == '/') {
                if (c == ' ' || c == ',' || c == ';' || c == ':' || c == '!' || c == '-')
                    (void)yamd_md_buf_append(out, " ", 1);
                else
                    (void)yamd_md_buf_append(out, &c, 1);
                i += 2;
                continue;
            }
            if (i + 14 <= hi && strncmp(s + i, "\\textbackslash", 14) == 0) {
                (void)yamd_md_buf_append(out, "\\", 1);
                i += 14;
                while (i < hi && s[i] == '{') {
                    size_t e = i + 1;
                    while (e < hi && s[e] != '}') e++;
                    i = e < hi ? e + 1 : hi;
                }
                continue;
            }
            if (i + 16 <= hi && strncmp(s + i, "\\textasciitilde", 16) == 0) {
                (void)yamd_md_buf_append(out, "~", 1);
                i += 16;
                while (i < hi && s[i] == '{') {
                    size_t e = i + 1;
                    while (e < hi && s[e] != '}') e++;
                    i = e < hi ? e + 1 : hi;
                }
                continue;
            }
            if (i + 17 <= hi && strncmp(s + i, "\\textasciicircum", 17) == 0) {
                (void)yamd_md_buf_append(out, "^", 1);
                i += 17;
                while (i < hi && s[i] == '{') {
                    size_t e = i + 1;
                    while (e < hi && s[e] != '}') e++;
                    i = e < hi ? e + 1 : hi;
                }
                continue;
            }
        }
        if (s[i] == '~') {
            (void)yamd_md_buf_append(out, " ", 1);
            i++;
            continue;
        }
        if (s[i] == '{' || s[i] == '}') {
            i++;
            continue;
        }
        (void)yamd_md_buf_append(out, s + i, 1);
        i++;
    }
}

static size_t latex_find_env_end(const char *s, size_t pos, size_t hi, const char *env, size_t env_len) {
    char pat_b[64], pat_e[64];
    size_t plen, depth = 1;
    if (env_len + 8 >= sizeof pat_b) return (size_t)-1;
    pat_b[0] = '\\'; pat_b[1] = 'b'; pat_b[2] = 'e'; pat_b[3] = 'g'; pat_b[4] = 'i'; pat_b[5] = 'n';
    pat_b[6] = '{';
    memcpy(pat_b + 7, env, env_len);
    pat_b[7 + env_len] = '}';
    plen = 8 + env_len;
    pat_b[plen] = '\0';
    pat_e[0] = '\\'; pat_e[1] = 'e'; pat_e[2] = 'n'; pat_e[3] = 'd';
    pat_e[4] = '{';
    memcpy(pat_e + 5, env, env_len);
    pat_e[5 + env_len] = '}';
    pat_e[6 + env_len] = '\0';
    while (pos + 4 < hi) {
        if (s[pos] == '\\') {
            if (pos + plen <= hi && memcmp(s + pos, pat_b, plen) == 0) {
                depth++;
                pos += plen;
                continue;
            }
            if (pos + 6 + env_len <= hi && memcmp(s + pos, pat_e, 6 + env_len) == 0) {
                depth--;
                if (depth == 0) return pos;
                pos += 6 + env_len;
                continue;
            }
            pos++;
            continue;
        }
        pos++;
    }
    return (size_t)-1;
}

static const char *latex_read_env_name(const char *s, size_t hi, size_t *pos, size_t *name_len) {
    size_t p = latex_skip_ws(s, *pos, hi), st, e;
    if (p >= hi || s[p] != '{') return NULL;
    st = ++p;
    while (p < hi && s[p] != '}') p++;
    if (p >= hi) return NULL;
    e = p;
    *pos = p + 1;
    *name_len = e - st;
    return s + st;
}

static void latex_append_code_span(yamd_md_buf *out, const char *s, size_t len) {
    size_t i, run = 0, max_run = 0, fence, k;
    for (i = 0; i < len; i++) {
        if (s[i] == '`') {
            run++;
            if (run > max_run) max_run = run;
        } else {
            run = 0;
        }
    }
    fence = max_run + 1;
    if (fence < 1) fence = 1;
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
    if (len > 0 && (s[0] == '`' || s[len - 1] == '`'))
        (void)yamd_md_buf_append(out, " ", 1);
    (void)yamd_md_buf_append(out, s, len);
    if (len > 0 && (s[0] == '`' || s[len - 1] == '`'))
        (void)yamd_md_buf_append(out, " ", 1);
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
}

static void latex_append_fenced(yamd_md_buf *out, const char *lit, size_t len, const char *lang) {
    size_t i, run = 0, max_run = 0, fence, k;
    for (i = 0; i < len; i++) {
        if (lit[i] == '`') {
            run++;
            if (run > max_run) max_run = run;
        } else {
            run = 0;
        }
    }
    fence = max_run + 1;
    if (fence < 3) fence = 3;
    latex_ensure_blank(out);
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
    if (lang && lang[0]) (void)yamd_md_buf_puts(out, lang);
    (void)yamd_md_buf_append(out, "\n", 1);
    if (len) (void)yamd_md_buf_append(out, lit, len);
    if (len == 0 || lit[len - 1] != '\n') (void)yamd_md_buf_append(out, "\n", 1);
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
    (void)yamd_md_buf_puts(out, "\n\n");
}

static void latex_append_quoted(yamd_md_buf *out, const yamd_md_buf *inner) {
    size_t i = 0, len = inner->len;
    const char *s = inner->data ? inner->data : "";
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == ' ')) len--;
    if (len == 0) return;
    latex_ensure_blank(out);
    while (i <= len) {
        size_t end = i;
        while (end < len && s[end] != '\n') end++;
        (void)yamd_md_buf_puts(out, end > i ? "> " : ">");
        if (end > i) (void)yamd_md_buf_append(out, s + i, end - i);
        (void)yamd_md_buf_append(out, "\n", 1);
        if (end >= len) break;
        i = end + 1;
    }
    (void)yamd_md_buf_append(out, "\n", 1);
}

static void latex_parse_inline_group(latex_ctx *ctx, const char *s, size_t lo, size_t hi,
                                     yamd_md_buf *out);

static void latex_parse_list(latex_ctx *ctx, const char *s, size_t lo, size_t hi, int ordered,
                             int depth, yamd_md_buf *out) {
    size_t p = lo, start_num = 1;
    size_t body_lo = lo;
    int num;
    /* Scan a leading \setcounter{enumX}{N} for the ordered start. */
    while (p < hi) {
        while (p < hi && latex_is_space((unsigned char)s[p])) p++;
        if (p + 12 < hi && strncmp(s + p, "\\setcounter{", 12) == 0) {
            size_t after = p + 12, brace = after, gs, gl, gs2, gl2, next;
            while (brace < hi && s[brace] != '}') brace++;
            if (brace < hi) {
                size_t b = brace + 1, e = brace + 1;
                if (e < hi && s[e] == '{') {
                    gs2 = e + 1;
                    while (e < hi && s[e] != '}') e++;
                    gl2 = e - (gs2);
                    {
                        char numbuf[32];
                        size_t nl = gl2 < sizeof numbuf - 1 ? gl2 : sizeof numbuf - 1;
                        memcpy(numbuf, s + gs2, nl);
                        numbuf[nl] = '\0';
                        next = (size_t)atoi(numbuf);
                        if (memcmp(s + after, "enumi", 5) == 0 || depth == 0) {
                            if (strncmp(s + after, "enum", 4) == 0)
                                start_num = next + 1;
                        }
                    }
                    (void)gs; (void)gl; (void)b;
                    p = e < hi ? e + 1 : hi;
                    body_lo = p;
                    continue;
                }
            }
        }
        break;
    }
    (void)body_lo;
    (void)start_num;
    num = (int)start_num;
    /* Iterate items at this environment's nesting level. */
    while (p < hi) {
        size_t item_end, item_lo;
        /* Find next \item or end of range, skipping nested environments. */
        size_t q = p;
        int env_depth = 0;
        while (q < hi) {
            if (q + 8 <= hi && strncmp(s + q, "\\begin{", 7) == 0) {
                env_depth++;
                q += 7;
                continue;
            }
            if (q + 6 <= hi && strncmp(s + q, "\\end{", 5) == 0) {
                if (env_depth == 0) break;
                env_depth--;
                q += 5;
                continue;
            }
            if (env_depth == 0 && q + 5 <= hi && strncmp(s + q, "\\item", 5) == 0 &&
                (q + 5 == hi || !latex_is_alpha((unsigned char)s[q + 5]))) {
                /* Item boundary: handled below by outer scanning. */
                break;
            }
            q++;
        }
        if (q >= hi && p >= hi) break;
        /* Find the actual next item start from p. */
        if (!(p + 5 <= hi && strncmp(s + p, "\\item", 5) == 0 &&
              (p + 5 == hi || !latex_is_alpha((unsigned char)s[p + 5])))) {
            size_t r = p;
            int ed = 0;
            while (r < hi) {
                if (r + 7 <= hi && strncmp(s + r, "\\begin{", 7) == 0) {
                    ed++;
                    r += 7;
                    continue;
                }
                if (r + 5 <= hi && strncmp(s + r, "\\end{", 5) == 0) {
                    if (ed == 0) break;
                    ed--;
                    r += 5;
                    continue;
                }
                if (ed == 0 && r + 5 <= hi && strncmp(s + r, "\\item", 5) == 0 &&
                    (r + 5 == hi || !latex_is_alpha((unsigned char)s[r + 5])))
                    break;
                r++;
            }
            p = r;
            if (p >= hi) break;
            if (!(p + 5 <= hi && strncmp(s + p, "\\item", 5) == 0)) break;
        }
        p += 5;
        if (p < hi && s[p] == '[') {
            size_t os, ol, op = p;
            if (latex_read_optional(s, hi, &op, &os, &ol)) p = op;
        }
        item_lo = p;
        {
            size_t r = p;
            int ed = 0;
            while (r < hi) {
                if (r + 7 <= hi && strncmp(s + r, "\\begin{", 7) == 0) {
                    ed++;
                    r += 7;
                    continue;
                }
                if (r + 5 <= hi && strncmp(s + r, "\\end{", 5) == 0) {
                    if (ed == 0) break;
                    ed--;
                    r += 5;
                    continue;
                }
                if (ed == 0 && r + 5 <= hi && strncmp(s + r, "\\item", 5) == 0 &&
                    (r + 5 == hi || !latex_is_alpha((unsigned char)s[r + 5])))
                    break;
                r++;
            }
            item_end = r;
        }
        {
            yamd_md_buf inner;
            char marker[32];
            size_t i, mlen, indent = (size_t)depth * 2;
            int first_line = 1;
            yamd_md_buf_init(&inner);
            ctx->list_depth = depth + 1;
            latex_parse(ctx, s, item_lo, item_end, &inner);
            ctx->list_depth = depth;
            while (inner.len > 0 &&
                   (inner.data[inner.len - 1] == '\n' || inner.data[inner.len - 1] == ' '))
                inner.len--;
            if (inner.data) inner.data[inner.len] = '\0';
            if (ordered) snprintf(marker, sizeof marker, "%d. ", num++);
            else snprintf(marker, sizeof marker, "%s", "- ");
            mlen = strlen(marker);
            {
                size_t ls = 0;
                while (ls <= inner.len) {
                    size_t le = ls;
                    while (le < inner.len && inner.data[le] != '\n') le++;
                    if (first_line) {
                        for (i = 0; i < indent; i++) (void)yamd_md_buf_append(out, " ", 1);
                        (void)yamd_md_buf_puts(out, marker);
                        (void)yamd_md_buf_append(out, inner.data ? inner.data + ls : "", le - ls);
                        (void)yamd_md_buf_append(out, "\n", 1);
                        first_line = 0;
                    } else if (le > ls || ls < inner.len) {
                        int pref = 0;
                        size_t k;
                        for (k = 0; k < le - ls; k++)
                            if (inner.data[ls + k] == ' ') pref++;
                            else break;
                        if (pref >= (int)(indent + 2)) {
                            (void)yamd_md_buf_append(out, inner.data + ls, le - ls);
                        } else {
                            for (i = 0; i < indent + mlen; i++)
                                (void)yamd_md_buf_append(out, " ", 1);
                            (void)yamd_md_buf_append(out, inner.data + ls, le - ls);
                        }
                        (void)yamd_md_buf_append(out, "\n", 1);
                    }
                    if (le >= inner.len) break;
                    ls = le + 1;
                }
            }
            yamd_md_buf_free(&inner);
        }
        p = item_end;
    }
    (void)body_lo;
}

static void latex_parse_tabular(latex_ctx *ctx, const char *s, size_t lo, size_t hi, yamd_md_buf *out) {
    size_t pos = lo, spec_s = 0, spec_l = 0;
    int aligns[32];
    int col_count = 0, row_count = 0;
    size_t body_lo;
    size_t p;
    if (latex_read_group(s, hi, &pos, &spec_s, &spec_l)) {
        size_t i;
        for (i = 0; i < spec_l && col_count < 32; i++) {
            char c = s[spec_s + i];
            if (c == 'l' || c == 'c' || c == 'r' || c == 'p' || c == 'm' || c == 'b' ||
                c == 'X') {
                aligns[col_count++] = c == 'c' ? 2 : c == 'r' ? 3 : c == 'l' ? 1 : 0;
                if ((c == 'p' || c == 'm' || c == 'b') && i + 1 < spec_l && s[spec_s + i + 1] == '{') {
                    /* skip the width group */
                    size_t q = spec_s + i + 1, depth = 0;
                    while (q < spec_s + spec_l) {
                        if (s[q] == '{') depth++;
                        else if (s[q] == '}') {
                            depth--;
                            if (depth == 0) {
                                i = q - spec_s;
                                break;
                            }
                        }
                        q++;
                    }
                }
            }
        }
        body_lo = pos;
    } else {
        body_lo = lo;
    }
    if (col_count == 0) {
        /* derive from first row count */
        col_count = 1;
        aligns[0] = 0;
    }
    latex_ensure_blank(out);
    p = body_lo;
    while (p < hi) {
        size_t row_start = p, row_end;
        int ed = 0;
        while (p < hi) {
            if (p + 7 <= hi && strncmp(s + p, "\\begin{", 7) == 0) {
                ed++;
                p += 7;
                continue;
            }
            if (p + 5 <= hi && strncmp(s + p, "\\end{", 5) == 0) {
                if (ed == 0) break;
                ed--;
                p += 5;
                continue;
            }
            if (ed == 0 && p + 1 < hi && s[p] == '\\' && s[p + 1] == '\\') break;
            if (p < hi && s[p] == '\\') {
                p += (p + 1 < hi) ? 2 : 1;
                continue;
            }
            p++;
        }
        row_end = p;
        if (row_end > row_start) {
            /* Strip \hline and trim. */
            size_t rs = row_start, re = row_end;
            int cells = 0;
            yamd_md_buf cells_buf[32];
            size_t cell_start = rs, q;
            int ed2 = 0, first_cell = 1;
            for (q = 0; q < 32; q++) yamd_md_buf_init(&cells_buf[q]);
            q = rs;
            while (q <= re) {
                int split = (q == re);
                if (!split) {
                    if (q + 7 <= re && strncmp(s + q, "\\begin{", 7) == 0) {
                        ed2++;
                        q += 7;
                        continue;
                    }
                    if (q + 5 <= re && strncmp(s + q, "\\end{", 5) == 0) {
                        if (ed2 > 0) ed2--;
                        q += 5;
                        continue;
                    }
                    if (ed2 == 0 && s[q] == '&') split = 1;
                    else if (s[q] == '\\') {
                        q += (q + 1 < re) ? 2 : 1;
                        continue;
                    }
                }
                if (split) {
                    if (cells < 32) {
                        size_t cs = cell_start, ce = q;
                        while (cs < ce && latex_is_space((unsigned char)s[cs])) cs++;
                        while (ce > cs && latex_is_space((unsigned char)s[ce - 1])) ce--;
                        if (first_cell) {
                            while (cs + 6 <= ce && strncmp(s + cs, "\\hline", 6) == 0) cs += 6;
                            while (cs < ce && latex_is_space((unsigned char)s[cs])) cs++;
                        }
                        while (ce >= cs + 6 && strncmp(s + ce - 6, "\\hline", 6) == 0) ce -= 6;
                        while (ce > cs && latex_is_space((unsigned char)s[ce - 1])) ce--;
                        latex_parse_inline_group(ctx, s, cs, ce, &cells_buf[cells]);
                        while (cells_buf[cells].len > 0 &&
                               (cells_buf[cells].data[cells_buf[cells].len - 1] == '\n' ||
                                cells_buf[cells].data[cells_buf[cells].len - 1] == ' '))
                            cells_buf[cells].len--;
                        cells++;
                    }
                    first_cell = 0;
                    cell_start = q + 1;
                }
                if (q == re) break;
                q++;
            }
            if (cells > 0) {
                size_t k;
                int any = 0;
                for (k = 0; k < (size_t)cells; k++)
                    if (cells_buf[k].len > 0) any = 1;
                if (!any) cells = 0;
            }
            if (cells > 0) {
                size_t k;
                if (row_count == 0) {
                    (void)yamd_md_buf_puts(out, "|");
                    for (k = 0; k < (size_t)cells; k++) {
                        (void)yamd_md_buf_append(out, " ", 1);
                        (void)yamd_md_buf_append(out,
                                                 cells_buf[k].data ? cells_buf[k].data : "",
                                                 cells_buf[k].len);
                        (void)yamd_md_buf_puts(out, " |");
                    }
                    (void)yamd_md_buf_append(out, "\n|", 2);
                    for (k = 0; k < (size_t)cells; k++) {
                        int al = k < (size_t)col_count ? aligns[k] : 0;
                        if (al == 2) (void)yamd_md_buf_puts(out, " :---: |");
                        else if (al == 3) (void)yamd_md_buf_puts(out, " ---: |");
                        else if (al == 1) (void)yamd_md_buf_puts(out, " :--- |");
                        else (void)yamd_md_buf_puts(out, " --- |");
                    }
                    (void)yamd_md_buf_append(out, "\n", 1);
                } else {
                    (void)yamd_md_buf_puts(out, "|");
                    for (k = 0; k < (size_t)cells; k++) {
                        (void)yamd_md_buf_append(out, " ", 1);
                        (void)yamd_md_buf_append(out,
                                                 cells_buf[k].data ? cells_buf[k].data : "",
                                                 cells_buf[k].len);
                        (void)yamd_md_buf_puts(out, " |");
                    }
                    (void)yamd_md_buf_append(out, "\n", 1);
                }
                row_count++;
            }
            for (q = 0; q < 32; q++) yamd_md_buf_free(&cells_buf[q]);
        }
        if (p + 1 < hi && s[p] == '\\' && s[p + 1] == '\\') p += 2;
        else if (p < hi) p++;
    }
    if (row_count > 0) (void)yamd_md_buf_append(out, "\n", 1);
}

static void latex_parse_inline_group(latex_ctx *ctx, const char *s, size_t lo, size_t hi,
                                     yamd_md_buf *out) {
    latex_parse(ctx, s, lo, hi, out);
}

static void latex_handle_env(latex_ctx *ctx, const char *s, size_t *pos, size_t hi,
                             yamd_md_buf *out) {
    size_t p = *pos, nl = 0;
    const char *env = latex_read_env_name(s, hi, &p, &nl);
    size_t env_end, content_lo, content_hi;
    char name[48];
    if (!env || nl == 0 || nl >= sizeof name) {
        *pos = p;
        return;
    }
    memcpy(name, env, nl);
    name[nl] = '\0';
    env_end = latex_find_env_end(s, p, hi, name, nl);
    if (env_end == (size_t)-1) {
        *pos = hi;
        return;
    }
    content_lo = p;
    content_hi = env_end;
    *pos = env_end + 6 + nl;

    if (strcmp(name, "verbatim") == 0 || strcmp(name, "Verbatim") == 0 ||
        strcmp(name, "lstlisting") == 0) {
        const char *lang = NULL;
        if (strcmp(name, "lstlisting") == 0) {
            size_t q = latex_skip_ws(s, content_lo, content_hi);
            if (q < content_hi && s[q] == '[') {
                size_t os, ol, op = q;
                if (latex_read_optional(s, content_hi, &op, &os, &ol)) {
                    static char langbuf[32];
                    size_t k;
                    for (k = 0; k + 9 < ol; k++) {
                        if (strncmp(s + os + k, "language=", 9) == 0) {
                            size_t st = os + k + 9, e = st;
                            while (e < os + ol && s[e] != ',' && s[e] != ']' && e - st < 31) e++;
                            memcpy(langbuf, s + st, e - st);
                            langbuf[e - st] = '\0';
                            lang = langbuf;
                            break;
                        }
                    }
                    content_lo = op;
                }
            }
        }
        {
            size_t vl = content_lo, vh = content_hi;
            while (vl < vh && (s[vl] == '\n' || s[vl] == '\r')) vl++;
            while (vh > vl && (s[vh - 1] == '\n' || s[vh - 1] == '\r')) vh--;
            latex_append_fenced(out, s + vl, vh - vl, lang);
        }
    } else if (strcmp(name, "equation") == 0 || strcmp(name, "equation*") == 0 ||
               strcmp(name, "align") == 0 || strcmp(name, "align*") == 0 ||
               strcmp(name, "displaymath") == 0 || strcmp(name, "gather") == 0 ||
               strcmp(name, "gather*") == 0) {
        size_t vl = content_lo, vh = content_hi;
        while (vl < vh && (s[vl] == '\n' || s[vl] == '\r')) vl++;
        while (vh > vl && (s[vh - 1] == '\n' || s[vh - 1] == '\r')) vh--;
        latex_ensure_blank(out);
        (void)yamd_md_buf_puts(out, "$$\n");
        (void)yamd_md_buf_append(out, s + vl, vh - vl);
        (void)yamd_md_buf_puts(out, "\n$$\n\n");
    } else if (strcmp(name, "quote") == 0 || strcmp(name, "quotation") == 0) {
        yamd_md_buf inner;
        yamd_md_buf_init(&inner);
        latex_parse(ctx, s, content_lo, content_hi, &inner);
        latex_append_quoted(out, &inner);
        yamd_md_buf_free(&inner);
    } else if (strcmp(name, "itemize") == 0) {
        latex_ensure_blank(out);
        latex_parse_list(ctx, s, content_lo, content_hi, 0, ctx->list_depth, out);
        (void)yamd_md_buf_append(out, "\n", 1);
    } else if (strcmp(name, "enumerate") == 0) {
        latex_ensure_blank(out);
        latex_parse_list(ctx, s, content_lo, content_hi, 1, ctx->list_depth, out);
        (void)yamd_md_buf_append(out, "\n", 1);
    } else if (strcmp(name, "tabular") == 0 || strcmp(name, "tabular*") == 0 ||
               strcmp(name, "longtable") == 0) {
        latex_parse_tabular(ctx, s, content_lo, content_hi, out);
    } else if (strcmp(name, "document") == 0 || strcmp(name, "center") == 0 ||
               strcmp(name, "flushleft") == 0 || strcmp(name, "flushright") == 0 ||
               strcmp(name, "abstract") == 0 || strcmp(name, "table") == 0 ||
               strcmp(name, "figure") == 0 || strcmp(name, "minipage") == 0) {
        latex_parse(ctx, s, content_lo, content_hi, out);
    } else {
        /* Unknown environment: keep its text content. */
        latex_parse(ctx, s, content_lo, content_hi, out);
    }
}

static void latex_handle_command(latex_ctx *ctx, const char *s, size_t *pos, size_t hi,
                                 yamd_md_buf *out) {
    size_t p = *pos + 1, cs, ce;
    char name[48];
    size_t nlen;
    if (p >= hi) {
        *pos = p;
        return;
    }
    if (!latex_is_alpha((unsigned char)s[p])) {
        char c = s[p++];
        *pos = p;
        if (c == '\\') {
            (void)yamd_md_buf_puts(out, "  \n");
        } else if (c == '%' || c == '&' || c == '#' || c == '_' || c == '$' || c == '{' ||
                   c == '}') {
            latex_append_escaped(out, &c, 1);
        } else if (c == ' ' || c == ',' || c == ';' || c == ':' || c == '!') {
            latex_append_space(out, 0);
        } else if (c == '[') {
            /* \[ ... \] display math */
            size_t end = p;
            while (end + 1 < hi && !(s[end] == '\\' && s[end + 1] == ']')) end++;
            {
                size_t vl = p, vh = end;
                while (vl < vh && (s[vl] == '\n' || s[vl] == '\r')) vl++;
                while (vh > vl && (s[vh - 1] == '\n' || s[vh - 1] == '\r')) vh--;
                latex_ensure_blank(out);
                (void)yamd_md_buf_puts(out, "$$\n");
                (void)yamd_md_buf_append(out, s + vl, vh - vl);
                (void)yamd_md_buf_puts(out, "\n$$\n\n");
            }
            *pos = end + 2 <= hi ? end + 2 : hi;
        } else if (c == '(') {
            size_t end = p;
            while (end + 1 < hi && !(s[end] == '\\' && s[end + 1] == ')')) end++;
            (void)yamd_md_buf_append(out, "$", 1);
            (void)yamd_md_buf_append(out, s + p, end - p);
            (void)yamd_md_buf_append(out, "$", 1);
            *pos = end + 2 <= hi ? end + 2 : hi;
        } else if (c == '-' || c == '/') {
            /* discretionary hyphen / italic correction: nothing */
        } else {
            (void)yamd_md_buf_append(out, &c, 1);
        }
        return;
    }
    cs = p;
    while (p < hi && latex_is_alpha((unsigned char)s[p])) p++;
    nlen = p - cs;
    if (nlen >= sizeof name) nlen = sizeof name - 1;
    memcpy(name, s + cs, nlen);
    name[nlen] = '\0';
    if (p < hi && s[p] == '*') p++;
    *pos = p;

    if (strcmp(name, "begin") == 0) {
        latex_handle_env(ctx, s, pos, hi, out);
    } else if (strcmp(name, "end") == 0) {
        size_t gs, gl;
        (void)latex_read_group(s, hi, &p, &gs, &gl);
        *pos = p;
    } else if (strcmp(name, "section") == 0 || strcmp(name, "subsection") == 0 ||
               strcmp(name, "subsubsection") == 0 || strcmp(name, "paragraph") == 0 ||
               strcmp(name, "subparagraph") == 0) {
        int level = strcmp(name, "section") == 0 ? 1 : strcmp(name, "subsection") == 0 ? 2 :
                    strcmp(name, "subsubsection") == 0 ? 3 : strcmp(name, "paragraph") == 0 ? 4 : 5;
        size_t os, ol, gs, gl, q = p;
        yamd_md_buf title;
        char hashes[8];
        int k;
        (void)latex_read_optional(s, hi, &q, &os, &ol);
        if (latex_read_group(s, hi, &q, &gs, &gl)) {
            yamd_md_buf_init(&title);
            latex_parse_inline_group(ctx, s, gs, gs + gl, &title);
            while (title.len > 0 &&
                   (title.data[title.len - 1] == '\n' || title.data[title.len - 1] == ' '))
                title.len--;
            while (title.len > 0 && (title.data[0] == '\n' || title.data[0] == ' ')) {
                memmove(title.data, title.data + 1, title.len - 1);
                title.len--;
            }
            if (title.data) title.data[title.len] = '\0';
            latex_ensure_blank(out);
            for (k = 0; k < level; k++) hashes[k] = '#';
            hashes[level] = '\0';
            (void)yamd_md_buf_puts(out, hashes);
            (void)yamd_md_buf_append(out, " ", 1);
            (void)yamd_md_buf_append(out, title.data ? title.data : "", title.len);
            (void)yamd_md_buf_puts(out, "\n\n");
            yamd_md_buf_free(&title);
            *pos = q;
        }
    } else if (strcmp(name, "textbf") == 0 || strcmp(name, "bf") == 0) {
        size_t gs, gl, q = *pos;
        if (latex_read_group(s, hi, &q, &gs, &gl)) {
            yamd_md_buf inner;
            yamd_md_buf_init(&inner);
            latex_parse_inline_group(ctx, s, gs, gs + gl, &inner);
            while (inner.len > 0 && latex_is_space((unsigned char)inner.data[inner.len - 1]))
                inner.len--;
            if (inner.data) inner.data[inner.len] = '\0';
            if (inner.len) {
                (void)yamd_md_buf_puts(out, "**");
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                (void)yamd_md_buf_puts(out, "**");
            }
            yamd_md_buf_free(&inner);
            *pos = q;
        }
    } else if (strcmp(name, "emph") == 0 || strcmp(name, "textit") == 0 ||
               strcmp(name, "it") == 0) {
        size_t gs, gl, q = *pos;
        if (latex_read_group(s, hi, &q, &gs, &gl)) {
            yamd_md_buf inner;
            yamd_md_buf_init(&inner);
            latex_parse_inline_group(ctx, s, gs, gs + gl, &inner);
            while (inner.len > 0 && latex_is_space((unsigned char)inner.data[inner.len - 1]))
                inner.len--;
            if (inner.data) inner.data[inner.len] = '\0';
            if (inner.len) {
                (void)yamd_md_buf_append(out, "*", 1);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                (void)yamd_md_buf_append(out, "*", 1);
            }
            yamd_md_buf_free(&inner);
            *pos = q;
        }
    } else if (strcmp(name, "texttt") == 0) {
        size_t gs, gl, q = *pos;
        if (latex_read_group(s, hi, &q, &gs, &gl)) {
            yamd_md_buf raw;
            yamd_md_buf_init(&raw);
            latex_unescape_group(s, gs, gs + gl, &raw);
            latex_append_code_span(out, raw.data ? raw.data : "",
                                   raw.data ? raw.len : 0);
            yamd_md_buf_free(&raw);
            *pos = q;
        }
    } else if (strcmp(name, "sout") == 0 || strcmp(name, "hl") == 0 ||
               strcmp(name, "underline") == 0) {
        size_t gs, gl, q = *pos;
        const char *mark = strcmp(name, "sout") == 0 ? "~~" : strcmp(name, "hl") == 0 ? "==" : "*";
        if (latex_read_group(s, hi, &q, &gs, &gl)) {
            yamd_md_buf inner;
            yamd_md_buf_init(&inner);
            latex_parse_inline_group(ctx, s, gs, gs + gl, &inner);
            while (inner.len > 0 && latex_is_space((unsigned char)inner.data[inner.len - 1]))
                inner.len--;
            if (inner.data) inner.data[inner.len] = '\0';
            if (inner.len) {
                (void)yamd_md_buf_puts(out, mark);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                (void)yamd_md_buf_puts(out, mark);
            }
            yamd_md_buf_free(&inner);
            *pos = q;
        }
    } else if (strcmp(name, "textsubscript") == 0 || strcmp(name, "textsuperscript") == 0) {
        size_t gs, gl, q = *pos;
        const char *mark = strcmp(name, "textsubscript") == 0 ? "~" : "^";
        if (latex_read_group(s, hi, &q, &gs, &gl)) {
            yamd_md_buf inner;
            yamd_md_buf_init(&inner);
            latex_parse_inline_group(ctx, s, gs, gs + gl, &inner);
            while (inner.len > 0 && latex_is_space((unsigned char)inner.data[inner.len - 1]))
                inner.len--;
            if (inner.data) inner.data[inner.len] = '\0';
            if (inner.len) {
                (void)yamd_md_buf_puts(out, mark);
                (void)yamd_md_buf_append(out, inner.data ? inner.data : "", inner.len);
                (void)yamd_md_buf_puts(out, mark);
            }
            yamd_md_buf_free(&inner);
            *pos = q;
        }
    } else if (strcmp(name, "href") == 0) {
        size_t us, ul, ts, tl, q = *pos;
        if (latex_read_group(s, hi, &q, &us, &ul) && latex_read_group(s, hi, &q, &ts, &tl)) {
            yamd_md_buf url, text;
            yamd_md_buf_init(&url);
            yamd_md_buf_init(&text);
            latex_unescape_group(s, us, us + ul, &url);
            latex_parse_inline_group(ctx, s, ts, ts + tl, &text);
            while (text.len > 0 && latex_is_space((unsigned char)text.data[text.len - 1]))
                text.len--;
            if (text.data && url.data && url.len && yamd_export_url_safe(url.data)) {
                (void)yamd_md_buf_append(out, "[", 1);
                (void)yamd_md_buf_append(out, text.data, text.len);
                (void)yamd_md_buf_puts(out, "](");
                (void)yamd_md_buf_puts(out, url.data);
                (void)yamd_md_buf_append(out, ")", 1);
            } else if (text.len) {
                (void)yamd_md_buf_append(out, text.data, text.len);
            }
            yamd_md_buf_free(&url);
            yamd_md_buf_free(&text);
            *pos = q;
        }
    } else if (strcmp(name, "url") == 0) {
        size_t us, ul, q = *pos;
        if (latex_read_group(s, hi, &q, &us, &ul)) {
            yamd_md_buf url;
            yamd_md_buf_init(&url);
            latex_unescape_group(s, us, us + ul, &url);
            if (url.data && url.len && yamd_export_url_safe(url.data)) {
                (void)yamd_md_buf_append(out, "<", 1);
                (void)yamd_md_buf_append(out, url.data, url.len);
                (void)yamd_md_buf_append(out, ">", 1);
            } else if (url.len) {
                latex_append_escaped(out, url.data ? url.data : "", url.len);
            }
            yamd_md_buf_free(&url);
            *pos = q;
        }
    } else if (strcmp(name, "includegraphics") == 0) {
        size_t os, ol, gs, gl, q = *pos;
        (void)latex_read_optional(s, hi, &q, &os, &ol);
        if (latex_read_group(s, hi, &q, &gs, &gl)) {
            yamd_md_buf path;
            yamd_md_buf_init(&path);
            latex_unescape_group(s, gs, gs + gl, &path);
            if (path.data && path.len && yamd_export_url_safe(path.data)) {
                (void)yamd_md_buf_puts(out, "![");
                (void)yamd_md_buf_puts(out, "](");
                (void)yamd_md_buf_append(out, path.data, path.len);
                (void)yamd_md_buf_append(out, ")", 1);
            }
            yamd_md_buf_free(&path);
            *pos = q;
        }
    } else if (strcmp(name, "footnote") == 0) {
        size_t gs, gl, q = *pos;
        if (latex_read_group(s, hi, &q, &gs, &gl)) {
            yamd_md_buf inner;
            char label[32];
            ctx->footnote_count++;
            snprintf(label, sizeof label, "[^%d]", ctx->footnote_count);
            (void)yamd_md_buf_puts(out, label);
            yamd_md_buf_init(&inner);
            latex_parse_inline_group(ctx, s, gs, gs + gl, &inner);
            {
                size_t i;
                while (inner.len > 0 &&
                       (inner.data[inner.len - 1] == '\n' || inner.data[inner.len - 1] == ' '))
                    inner.len--;
                for (i = 0; i < inner.len; i++)
                    if (inner.data[i] == '\n') inner.data[i] = ' ';
            }
            (void)yamd_md_buf_puts(&ctx->footnotes, label);
            (void)yamd_md_buf_puts(&ctx->footnotes, ": ");
            (void)yamd_md_buf_append(&ctx->footnotes, inner.data ? inner.data : "", inner.len);
            (void)yamd_md_buf_append(&ctx->footnotes, "\n", 1);
            yamd_md_buf_free(&inner);
            *pos = q;
        }
    } else if (strcmp(name, "tableofcontents") == 0) {
        latex_ensure_blank(out);
        (void)yamd_md_buf_puts(out, "[TOC]\n\n");
    } else if (strcmp(name, "rule") == 0) {
        size_t gs, gl, q = *pos;
        while (latex_read_group(s, hi, &q, &gs, &gl)) {
        }
        latex_ensure_blank(out);
        (void)yamd_md_buf_puts(out, "---\n\n");
        *pos = q;
    } else if (strcmp(name, "noindent") == 0 || strcmp(name, "par") == 0) {
        if (strcmp(name, "par") == 0) latex_append_space(out, 2);
    } else if (strcmp(name, "newline") == 0) {
        (void)yamd_md_buf_puts(out, "  \n");
    } else if (strcmp(name, "label") == 0 || strcmp(name, "setcounter") == 0 ||
               strcmp(name, "vspace") == 0 || strcmp(name, "hspace") == 0 ||
               strcmp(name, "bibliography") == 0 || strcmp(name, "bibliographystyle") == 0 ||
               strcmp(name, "maketitle") == 0 || strcmp(name, "centering") == 0 ||
               strcmp(name, "smallskip") == 0 || strcmp(name, "medskip") == 0 ||
               strcmp(name, "bigskip") == 0 || strcmp(name, "hfill") == 0) {
        size_t gs, gl, q = *pos;
        if (strcmp(name, "setcounter") == 0) {
            (void)latex_read_group(s, hi, &q, &gs, &gl);
            (void)latex_read_group(s, hi, &q, &gs, &gl);
            *pos = q;
        } else if (strcmp(name, "vspace") == 0 || strcmp(name, "hspace") == 0 ||
                   strcmp(name, "label") == 0 || strcmp(name, "bibliography") == 0 ||
                   strcmp(name, "bibliographystyle") == 0) {
            if (latex_read_group(s, hi, &q, &gs, &gl)) *pos = q;
        }
        if (strcmp(name, "smallskip") == 0 || strcmp(name, "medskip") == 0 ||
            strcmp(name, "bigskip") == 0)
            latex_append_space(out, 2);
    } else if (strcmp(name, "textbackslash") == 0 || strcmp(name, "textasciitilde") == 0 ||
               strcmp(name, "textasciicircum") == 0) {
        size_t q = *pos;
        if (q < hi && s[q] == '{') {
            size_t gs, gl;
            if (latex_read_group(s, hi, &q, &gs, &gl)) *pos = q;
        }
        if (strcmp(name, "textbackslash") == 0) {
            const char *lit = "\\\\";
            (void)yamd_md_buf_puts(out, lit);
        } else if (strcmp(name, "textasciitilde") == 0) {
            (void)yamd_md_buf_puts(out, "\\~");
        } else {
            (void)yamd_md_buf_puts(out, "\\^");
        }
    } else {
        /* Unknown command: parse following brace groups inline so their text
         * is not lost. */
        size_t q = *pos;
        int guard = 0;
        while (guard++ < 4) {
            size_t gs, gl;
            if (!latex_read_group(s, hi, &q, &gs, &gl)) break;
            latex_parse_inline_group(ctx, s, gs, gs + gl, out);
            *pos = q;
        }
    }
    (void)ce;
}

static void latex_parse(latex_ctx *ctx, const char *s, size_t lo, size_t hi, yamd_md_buf *out) {
    size_t pos = lo;
    while (pos < hi) {
        unsigned char c = (unsigned char)s[pos];
        if (c == '\\') {
            latex_handle_command(ctx, s, &pos, hi, out);
        } else if (c == '{') {
            size_t gs, gl, q = pos;
            if (latex_read_group(s, hi, &q, &gs, &gl)) {
                latex_parse(ctx, s, gs, gs + gl, out);
                pos = q;
            } else {
                pos++;
            }
        } else if (c == '}') {
            pos++;
        } else if (c == '$') {
            if (pos + 1 < hi && s[pos + 1] == '$') {
                size_t end = pos + 2;
                while (end + 1 < hi && !(s[end] == '$' && s[end + 1] == '$')) end++;
                latex_ensure_blank(out);
                (void)yamd_md_buf_puts(out, "$$\n");
                (void)yamd_md_buf_append(out, s + pos + 2, end - (pos + 2));
                if (end > pos + 2 && s[end - 1] != '\n') (void)yamd_md_buf_append(out, "\n", 1);
                (void)yamd_md_buf_puts(out, "$$\n\n");
                pos = end + 2 <= hi ? end + 2 : hi;
            } else {
                size_t end = pos + 1;
                while (end < hi && s[end] != '$') {
                    if (s[end] == '\\' && end + 1 < hi) end++;
                    end++;
                }
                (void)yamd_md_buf_append(out, s + pos, end + 1 <= hi ? end + 1 - pos : hi - pos);
                pos = end < hi ? end + 1 : hi;
            }
        } else if (c == '~') {
            latex_append_space(out, 0);
            pos++;
        } else if (latex_is_space(c)) {
            int nl = 0;
            while (pos < hi && latex_is_space((unsigned char)s[pos])) {
                if (s[pos] == '\n') nl++;
                pos++;
            }
            latex_append_space(out, nl);
        } else {
            size_t st = pos;
            while (pos < hi) {
                unsigned char ch = (unsigned char)s[pos];
                if (ch == '\\' || ch == '{' || ch == '}' || ch == '$' || ch == '~' ||
                    latex_is_space(ch))
                    break;
                pos++;
            }
            latex_append_escaped(out, s + st, pos - st);
        }
    }
}

static char *latex_strip_comments(const char *s, size_t len, size_t *out_len) {
    char *out = (char *)malloc(len + 1);
    size_t i = 0, o = 0;
    if (!out) return NULL;
    while (i < len) {
        if (s[i] == '\\' && i + 1 < len) {
            if ((i + 16 <= len && strncmp(s + i, "\\begin{verbatim}", 16) == 0) ||
                (i + 16 <= len && strncmp(s + i, "\\begin{Verbatim}", 16) == 0) ||
                (i + 19 <= len && strncmp(s + i, "\\begin{lstlisting}", 19) == 0)) {
                const char *env = strncmp(s + i, "\\begin{verbatim}", 16) == 0 ? "verbatim" :
                                  strncmp(s + i, "\\begin{Verbatim}", 16) == 0 ? "Verbatim" :
                                                                              "lstlisting";
                size_t e = latex_find_env_end(s, i + 6, len, env, strlen(env));
                size_t copy_end = e == (size_t)-1 ? len : e + 7 + strlen(env);
                if (copy_end > len) copy_end = len;
                memcpy(out + o, s + i, copy_end - i);
                o += copy_end - i;
                i = copy_end;
                continue;
            }
            out[o++] = s[i++];
            if (i < len) out[o++] = s[i++];
            continue;
        }
        if (s[i] == '%') {
            while (i < len && s[i] != '\n') i++;
            continue;
        }
        out[o++] = s[i++];
    }
    out[o] = '\0';
    *out_len = o;
    return out;
}

int yamd_import_latex_to_markdown(const char *tex, size_t len, char **out, size_t *out_len,
                                  char *err, size_t err_cap) {
    char *clean;
    size_t clean_len = 0, start = 0, end;
    yamd_md_buf md;
    latex_ctx ctx;
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len || (!tex && len > 0)) {
        latex_error(err, err_cap, "invalid input");
        return 0;
    }
    clean = latex_strip_comments(tex ? tex : "", len, &clean_len);
    if (!clean) {
        latex_error(err, err_cap, "out of memory");
        return 0;
    }
    {
        size_t hit = (size_t)-1, i;
        for (i = 0; i + 16 <= clean_len; i++)
            if (strncmp(clean + i, "\\begin{document}", 16) == 0) {
                hit = i;
                break;
            }
        if (hit != (size_t)-1) {
            start = hit + 16;
            end = clean_len;
            for (i = start; i + 14 <= clean_len; i++)
                if (strncmp(clean + i, "\\end{document}", 14) == 0) {
                    end = i;
                    break;
                }
        } else {
            start = 0;
            end = clean_len;
        }
    }
    memset(&ctx, 0, sizeof ctx);
    yamd_md_buf_init(&ctx.footnotes);
    yamd_md_buf_init(&md);
    latex_parse(&ctx, clean, start, end, &md);
    if (ctx.footnotes.len > 0) {
        latex_ensure_blank(&md);
        (void)yamd_md_buf_append(&md, ctx.footnotes.data, ctx.footnotes.len);
    }
    while (md.len > 0 && (md.data[md.len - 1] == ' ' || md.data[md.len - 1] == '\n'))
        md.len--;
    if (md.data) md.data[md.len] = '\0';
    if (md.len > 0 || 1) {
        (void)yamd_md_buf_append(&md, "\n", 1);
    }
    *out = md.data;
    *out_len = md.len;
    md.data = NULL;
    yamd_md_buf_free(&md);
    yamd_md_buf_free(&ctx.footnotes);
    free(clean);
    return 1;
}
