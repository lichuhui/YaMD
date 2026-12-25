#include "core/math.h"

#include "core/font.h"
#include "core/font_chain.h"
#include "core/utf8.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct math_parser {
    const char *s;
    size_t len;
    size_t pos;
    yamd_math_error *error;
} math_parser;

typedef struct text_buf {
    char *data;
    size_t len;
    size_t cap;
} text_buf;

static int g_math_fail_after = -1;

void yamd_math_test_fail_alloc_after(int n) { g_math_fail_after = n; }

static int math_test_alloc_fails(void) {
    if (g_math_fail_after < 0) return 0;
    if (g_math_fail_after == 0) {
        g_math_fail_after = -1;
        return 1;
    }
    g_math_fail_after--;
    return 0;
}

static void *math_alloc(size_t size) {
    return math_test_alloc_fails() ? NULL : calloc(1, size);
}

static char *math_strndup(const char *s, size_t len) {
    char *copy = (char *)(math_test_alloc_fails() ? NULL : malloc(len + 1));
    if (!copy) return NULL;
    if (len) memcpy(copy, s, len);
    copy[len] = '\0';
    return copy;
}

static int buf_append(text_buf *buf, const char *text) {
    size_t n = strlen(text);
    if (buf->len + n + 1 > buf->cap) {
        size_t cap = buf->cap ? buf->cap : 256;
        char *grown;
        while (cap < buf->len + n + 1) cap *= 2;
        grown = (char *)realloc(buf->data, cap);
        if (!grown) return 0;
        buf->data = grown;
        buf->cap = cap;
    }
    memcpy(buf->data + buf->len, text, n);
    buf->len += n;
    buf->data[buf->len] = '\0';
    return 1;
}

static int buf_printf(text_buf *buf, const char *fmt, ...) {
    char line[512];
    va_list ap;
    int n;
    va_start(ap, fmt);
    n = vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    if (n < 0) return 0;
    return buf_append(buf, line);
}

static yamd_math_node *node_new(yamd_math_type type) {
    yamd_math_node *node = (yamd_math_node *)math_alloc(sizeof *node);
    if (node) node->type = type;
    return node;
}

static void node_append(yamd_math_node *parent, yamd_math_node *child) {
    yamd_math_node *last;
    if (!parent || !child) return;
    child->next = NULL;
    if (!parent->first_child) {
        parent->first_child = child;
        return;
    }
    last = parent->first_child;
    while (last->next) last = last->next;
    last->next = child;
}

void yamd_math_free(yamd_math_node *node) {
    while (node) {
        yamd_math_node *next = node->next;
        int i;
        yamd_math_free(node->first_child);
        yamd_math_free(node->base);
        yamd_math_free(node->sup);
        yamd_math_free(node->sub);
        if (node->cells) {
            for (i = 0; i < node->rows * node->cols; i++) yamd_math_free(node->cells[i]);
            free(node->cells);
        }
        free(node->text);
        free(node);
        node = next;
    }
}

const char *yamd_math_type_name(yamd_math_type type) {
    switch (type) {
    case YAMD_MATH_ROW: return "row";
    case YAMD_MATH_SYMBOL: return "symbol";
    case YAMD_MATH_FRAC: return "frac";
    case YAMD_MATH_SQRT: return "sqrt";
    case YAMD_MATH_SCRIPT: return "script";
    case YAMD_MATH_BIGOP: return "bigop";
    case YAMD_MATH_DELIM: return "delim";
    case YAMD_MATH_MATRIX: return "matrix";
    case YAMD_MATH_LABEL: return "label";
    case YAMD_MATH_SPACE: return "space";
    case YAMD_MATH_TEXT: return "text";
    default: return "?";
    }
}

static void fail(math_parser *p, size_t position, const char *message) {
    if (p->error && !p->error->set) {
        p->error->set = 1;
        p->error->position = position;
        p->error->message = message;
    }
    if (p->pos < p->len) p->pos = p->len;
}

static void skip_ws(math_parser *p) {
    while (p->pos < p->len && (p->s[p->pos] == ' ' || p->s[p->pos] == '\t' ||
                               p->s[p->pos] == '\n' || p->s[p->pos] == '\r')) {
        p->pos++;
    }
}

static int math_is_alpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int starts_with(const math_parser *p, const char *text) {
    size_t n = strlen(text);
    if (p->pos + n > p->len || memcmp(p->s + p->pos, text, n) != 0) return 0;
    /* A command name ends where a non-letter begins. Without this, `\right`
     * matches the prefix of `\rightarrow`, so `\left( x \rightarrow y \right)`
     * closes the group at the arrow and reports "unclosed \left"; `\label`
     * would likewise swallow `\labelsep`. */
    if (n > 0 && math_is_alpha(text[n - 1]) && p->pos + n < p->len &&
        math_is_alpha(p->s[p->pos + n])) {
        return 0;
    }
    return 1;
}

static yamd_math_node *parse_row(math_parser *p, int stop_right);

static yamd_math_node *parse_group(math_parser *p) {
    yamd_math_node *row;
    size_t open;
    skip_ws(p);
    if (p->pos < p->len && p->s[p->pos] == '{') {
        open = p->pos;
        p->pos++;
        row = parse_row(p, 0);
        skip_ws(p);
        if (p->pos >= p->len || p->s[p->pos] != '}') {
            fail(p, open, "unclosed group");
            yamd_math_free(row);
            return NULL;
        }
        p->pos++;
        return row;
    }
    {
        yamd_math_node *atom;
        /* A single atom: let parse_row do the work but stop at one node. */
        atom = parse_row(p, 0);
        return atom;
    }
}

static const char *symbol_command(const char *name, size_t len) {
    static const struct {
        const char *name;
        const char *text;
    } symbols[] = {
        { "alpha", "α" }, { "beta", "β" }, { "gamma", "γ" }, { "delta", "δ" },
        { "epsilon", "ε" }, { "theta", "θ" }, { "lambda", "λ" }, { "mu", "μ" },
        { "pi", "π" }, { "rho", "ρ" }, { "sigma", "σ" }, { "tau", "τ" },
        { "phi", "φ" }, { "omega", "ω" }, { "Gamma", "Γ" }, { "Delta", "Δ" },
        { "Theta", "Θ" }, { "Lambda", "Λ" }, { "Pi", "Π" }, { "Sigma", "Σ" },
        { "Phi", "Φ" }, { "Omega", "Ω" }, { "infty", "∞" }, { "cdot", "·" },
        { "times", "×" }, { "div", "÷" }, { "pm", "±" }, { "le", "≤" },
        { "ge", "≥" }, { "ne", "≠" }, { "to", "→" }, { "rightarrow", "→" },
        { "leftarrow", "←" }, { "sum", "∑" }, { "int", "∫" }, { "prod", "∏" }
    };
    size_t i;
    for (i = 0; i < sizeof symbols / sizeof symbols[0]; i++) {
        if (strlen(symbols[i].name) == len && memcmp(symbols[i].name, name, len) == 0) {
            return symbols[i].text;
        }
    }
    return NULL;
}

static int read_command_name(math_parser *p, size_t *start, size_t *len) {
    size_t i = p->pos;
    while (i < p->len && ((p->s[i] >= 'a' && p->s[i] <= 'z') ||
                          (p->s[i] >= 'A' && p->s[i] <= 'Z'))) {
        i++;
    }
    if (i == p->pos) return 0;
    *start = p->pos;
    *len = i - p->pos;
    p->pos = i;
    return 1;
}

static size_t count_top_level_amps(const char *s, size_t from, size_t to);

static void split_matrix_rows(const char *s, size_t len, size_t ***row_starts,
                              size_t ***row_ends, size_t **row_counts, int *rows_out) {
    size_t *starts = NULL, *ends = NULL;
    size_t *counts = NULL;
    size_t row_count = 0, row_cap = 0;
    size_t i = 0, cell_start = 0;
    int depth = 0;
    size_t **rs = NULL, **re = NULL;

    while (i < len) {
        if (s[i] == '\\' && i + 1 < len) {
            if (depth == 0 && s[i + 1] == '\\') {
                size_t *grown_s = (size_t *)realloc(starts, (row_count + 1) * sizeof *grown_s);
                size_t *grown_e;
                size_t *grown_c;
                if (!grown_s) break;
                starts = grown_s;
                grown_e = (size_t *)realloc(ends, (row_count + 1) * sizeof *grown_e);
                if (!grown_e) break;
                ends = grown_e;
                grown_c = (size_t *)realloc(counts, (row_count + 1) * sizeof *grown_c);
                if (!grown_c) break;
                counts = grown_c;
                starts[row_count] = cell_start;
                ends[row_count] = i;
                counts[row_count] = 1 + count_top_level_amps(s, cell_start, i);
                row_count++;
                i += 2;
                cell_start = i;
                continue;
            }
            i += 2;
            continue;
        }
        if (s[i] == '{') depth++;
        else if (s[i] == '}' && depth > 0) depth--;
        i++;
    }
    if (cell_start <= len) {
        size_t *grown_s = (size_t *)realloc(starts, (row_count + 1) * sizeof *grown_s);
        size_t *grown_e;
        size_t *grown_c;
        if (grown_s) starts = grown_s;
        grown_e = (size_t *)realloc(ends, (row_count + 1) * sizeof *grown_e);
        if (grown_e) ends = grown_e;
        grown_c = (size_t *)realloc(counts, (row_count + 1) * sizeof *grown_c);
        if (grown_c) counts = grown_c;
        if (grown_s && grown_e && grown_c) {
            starts[row_count] = cell_start;
            ends[row_count] = len;
            counts[row_count] = 1 + count_top_level_amps(s, cell_start, len);
            row_count++;
        }
    }
    (void)row_cap;
    rs = (size_t **)math_alloc(sizeof *rs);
    re = (size_t **)math_alloc(sizeof *re);
    if (!rs || !re) {
        /* Free directly instead of orphaning buffers behind NULL box pointers. */
        free(rs);
        free(re);
        free(starts);
        free(ends);
        free(counts);
        *row_starts = NULL;
        *row_ends = NULL;
        *row_counts = NULL;
        *rows_out = 0;
        return;
    }
    *rs = starts;
    *re = ends;
    *row_starts = rs;
    *row_ends = re;
    *row_counts = counts;
    *rows_out = (int)row_count;
}

static int math_env_supported(const char *name) {
    static const char *const envs[] = { "matrix",  "pmatrix", "bmatrix", "Bmatrix",
                                        "vmatrix", "Vmatrix", "aligned", "cases" };
    size_t i;
    for (i = 0; i < sizeof envs / sizeof envs[0]; i++) {
        if (strcmp(name, envs[i]) == 0) return 1;
    }
    return 0;
}

/* Number of `&` cell separators at brace depth 0: an `&` inside `{...}` (a
 * nested matrix or `\text{a & b}`) or written `\&` belongs to the cell. */
static size_t count_top_level_amps(const char *s, size_t from, size_t to) {
    size_t count = 0, i = from;
    int depth = 0;
    while (i < to) {
        if (s[i] == '\\' && i + 1 < to) {
            i += 2;
            continue;
        }
        if (s[i] == '{') depth++;
        else if (s[i] == '}' && depth > 0) depth--;
        else if (s[i] == '&' && depth == 0) count++;
        i++;
    }
    return count;
}

/* `\text{...}` keeps its brace content verbatim as one text atom: spaces,
 * punctuation and `&` are text, not TeX syntax. */
static yamd_math_node *parse_text_command(math_parser *p, size_t command_start) {
    size_t open, start, q;
    int depth = 1;
    yamd_math_node *node;
    skip_ws(p);
    if (p->pos >= p->len || p->s[p->pos] != '{') {
        fail(p, command_start, "\\text needs text in braces");
        return NULL;
    }
    open = p->pos;
    start = open + 1;
    q = start;
    while (q < p->len && depth > 0) {
        if (p->s[q] == '\\' && q + 1 < p->len) {
            q += 2;
            continue;
        }
        if (p->s[q] == '{') depth++;
        else if (p->s[q] == '}') depth--;
        q++;
    }
    if (depth != 0) {
        p->pos = q;
        fail(p, open, "unclosed \\text");
        return NULL;
    }
    node = node_new(YAMD_MATH_TEXT);
    if (!node) return NULL;
    node->text = math_strndup(p->s + start, q - 1 - start);
    if (!node->text) {
        free(node);
        return NULL;
    }
    p->pos = q;
    return node;
}

static yamd_math_node *parse_matrix(math_parser *p, size_t command_start) {
    size_t end_start;
    size_t content_start, content_len;
    size_t **row_starts = NULL, **row_ends = NULL;
    size_t *row_counts = NULL;
    int rows = 0, cols = 0, r;
    yamd_math_node *matrix;
    char env[32];
    size_t env_len = 0;
    char begin_tag[64], end_tag[64];
    size_t begin_len, end_len;

    skip_ws(p);
    if (p->pos >= p->len || p->s[p->pos] != '{') {
        fail(p, command_start, "matrix environment without a name");
        return NULL;
    }
    p->pos++;
    skip_ws(p);
    while (p->pos < p->len && math_is_alpha(p->s[p->pos]) && env_len + 1 < sizeof env) {
        env[env_len++] = p->s[p->pos++];
    }
    env[env_len] = '\0';
    skip_ws(p);
    if (p->pos >= p->len || p->s[p->pos] != '}') {
        fail(p, command_start, "matrix environment without a closing brace");
        return NULL;
    }
    p->pos++;
    if (!math_env_supported(env)) {
        fail(p, command_start, "unsupported environment");
        return NULL;
    }

    begin_len = (size_t)snprintf(begin_tag, sizeof begin_tag, "\\begin{%s}", env);
    end_len = (size_t)snprintf(end_tag, sizeof end_tag, "\\end{%s}", env);
    content_start = p->pos;
    end_start = p->pos;
    {
        int nest = 0;
        while (end_start < p->len) {
            if (p->s[end_start] == '\\') {
                if (end_start + begin_len <= p->len &&
                    memcmp(p->s + end_start, begin_tag, begin_len) == 0) {
                    nest++;
                    end_start += begin_len;
                    continue;
                }
                if (end_start + end_len <= p->len &&
                    memcmp(p->s + end_start, end_tag, end_len) == 0) {
                    if (nest == 0) break;
                    nest--;
                    end_start += end_len;
                    continue;
                }
            }
            end_start++;
        }
    }
    if (end_start >= p->len) {
        fail(p, command_start, "unclosed matrix environment");
        return NULL;
    }
    content_len = end_start - content_start;
    split_matrix_rows(p->s + content_start, content_len, &row_starts, &row_ends, &row_counts,
                      &rows);
    for (r = 0; r < rows; r++) {
        if (row_counts && (int)row_counts[r] > cols) cols = (int)row_counts[r];
    }
    matrix = node_new(YAMD_MATH_MATRIX);
    if (!matrix) {
        free(row_starts ? *row_starts : NULL);
        free(row_starts);
        free(row_ends ? *row_ends : NULL);
        free(row_ends);
        free(row_counts);
        return NULL;
    }
    matrix->rows = rows;
    matrix->cols = cols;
    if (strcmp(env, "matrix") != 0) {
        matrix->text = math_strndup(env, env_len);
        if (!matrix->text) {
            yamd_math_free(matrix);
            matrix = NULL;
        }
    }
    if (matrix && rows > 0 && cols > 0) {
        matrix->cells = (yamd_math_node **)math_alloc((size_t)rows * (size_t)cols *
                                                      sizeof *matrix->cells);
        if (!matrix->cells) {
            yamd_math_free(matrix);
            matrix = NULL;
        }
    }
    for (r = 0; matrix && r < rows; r++) {
        size_t cell_start = row_starts && *row_starts ? (*row_starts)[r] : 0;
        size_t cell_end = row_ends && *row_ends ? (*row_ends)[r] : 0;
        size_t k = 0;
        size_t i;
        size_t start = cell_start;
        int depth = 0;
        for (i = cell_start; i <= cell_end; i++) {
            char ch = i < cell_end ? p->s[content_start + i] : '\0';
            if (i < cell_end && ch == '\\' && i + 1 < cell_end) {
                i++;
                continue;
            }
            if (ch == '{') depth++;
            else if (ch == '}' && depth > 0) depth--;
            if (i == cell_end || (ch == '&' && depth == 0)) {
                yamd_math_error error;
                yamd_math_node *cell;
                memset(&error, 0, sizeof error);
                if (k < (size_t)cols) {
                    cell = yamd_math_parse(p->s + content_start + start, i - start, &error);
                    if (!cell || error.set) {
                        size_t pos = content_start + start + (error.set ? error.position : 0);
                        yamd_math_free(cell);
                        fail(p, pos, error.message ? error.message : "invalid matrix cell");
                        yamd_math_free(matrix);
                        matrix = NULL;
                        break;
                    }
                    matrix->cells[r * cols + (int)k] = cell;
                }
                k++;
                start = i + 1;
            }
        }
    }
    free(row_starts ? *row_starts : NULL);
    free(row_starts);
    free(row_ends ? *row_ends : NULL);
    free(row_ends);
    free(row_counts);
    if (!matrix) return NULL;
    p->pos = end_start + end_len;
    return matrix;
}

/* `\label{name}` records a name and nothing else. The node stays in the tree so
 * the renderer can find it while walking the block, but it has no width: the
 * layout returns NULL for it and the formula keeps the shape it had without the
 * label. */
static yamd_math_node *parse_label(math_parser *p, size_t command_start) {
    yamd_math_node *node;
    size_t name_start, name_len;
    skip_ws(p);
    if (p->pos >= p->len || p->s[p->pos] != '{') {
        fail(p, command_start, "\\label needs a name in braces");
        return NULL;
    }
    p->pos++;
    name_start = p->pos;
    while (p->pos < p->len && p->s[p->pos] != '}' && p->s[p->pos] != '{') p->pos++;
    name_len = p->pos - name_start;
    if (p->pos >= p->len || p->s[p->pos] != '}') {
        fail(p, command_start, "unclosed \\label");
        return NULL;
    }
    p->pos++;
    if (name_len == 0) {
        fail(p, command_start, "empty \\label");
        return NULL;
    }
    node = node_new(YAMD_MATH_LABEL);
    if (!node) return NULL;
    node->text = math_strndup(p->s + name_start, name_len);
    if (!node->text) {
        free(node);
        return NULL;
    }
    return node;
}

static yamd_math_node *parse_atom(math_parser *p) {
    yamd_math_node *node;
    skip_ws(p);
    if (p->pos >= p->len) return NULL;
    if (p->s[p->pos] == '{') return parse_group(p);
    if (p->s[p->pos] == '\\') {
        size_t name_start, name_len;
        size_t command_start = p->pos;
        p->pos++;
        if (p->pos < p->len && (p->s[p->pos] == ',' || p->s[p->pos] == ':' ||
                                p->s[p->pos] == ';' || p->s[p->pos] == '!')) {
            char sc = p->s[p->pos++];
            node = node_new(YAMD_MATH_SPACE);
            if (!node) return NULL;
            node->space_em = sc == ',' ? 0.1667 : sc == ':' ? 0.2222 : sc == ';' ? 0.2778 : 0.0;
            return node;
        }
        if (!read_command_name(p, &name_start, &name_len)) {
            node = node_new(YAMD_MATH_SYMBOL);
            if (!node) return NULL;
            if (p->pos < p->len) {
                char ch = p->s[p->pos++];
                node->text = math_strndup(&ch, 1);
            } else {
                node->text = math_strndup("\\", 1);
            }
            return node;
        }
        if (name_len == 4 && memcmp(p->s + name_start, "frac", 4) == 0) {
            yamd_math_node *num = parse_group(p);
            yamd_math_node *den = parse_group(p);
            node = node_new(YAMD_MATH_FRAC);
            if (!node) {
                yamd_math_free(num);
                yamd_math_free(den);
                return NULL;
            }
            node_append(node, num);
            node_append(node, den);
            return node;
        }
        if (name_len == 4 && memcmp(p->s + name_start, "text", 4) == 0) {
            return parse_text_command(p, command_start);
        }
        if (name_len == 4 && memcmp(p->s + name_start, "sqrt", 4) == 0) {
            yamd_math_node *content = parse_group(p);
            node = node_new(YAMD_MATH_SQRT);
            if (!node) {
                yamd_math_free(content);
                return NULL;
            }
            node_append(node, content);
            return node;
        }
        if (name_len == 4 && memcmp(p->s + name_start, "left", 4) == 0) {
            char delim[2] = { '(', 0 };
            yamd_math_node *content;
            skip_ws(p);
            if (p->pos < p->len) {
                if (p->s[p->pos] == '\\' && p->pos + 1 < p->len) {
                    delim[0] = p->s[p->pos + 1];
                    p->pos += 2;
                } else {
                    delim[0] = p->s[p->pos++];
                }
            }
            content = parse_row(p, 1);
            skip_ws(p);
            if (starts_with(p, "\\right")) {
                char right = ')';
                p->pos += 6;
                skip_ws(p);
                if (p->pos < p->len) {
                    if (p->s[p->pos] == '\\' && p->pos + 1 < p->len) {
                        right = p->s[p->pos + 1];
                        p->pos += 2;
                    } else {
                        right = p->s[p->pos++];
                    }
                }
                {
                    char pair[2];
                    pair[0] = delim[0];
                    pair[1] = right;
                    node = node_new(YAMD_MATH_DELIM);
                    if (!node) {
                        yamd_math_free(content);
                        return NULL;
                    }
                    node->text = math_strndup(pair, 2);
                }
            } else {
                fail(p, command_start, "unclosed \\left");
                yamd_math_free(content);
                return NULL;
            }
            node_append(node, content);
            return node;
        }
        if ((name_len == 4 && memcmp(p->s + name_start, "quad", 4) == 0) ||
            (name_len == 5 && memcmp(p->s + name_start, "qquad", 5) == 0)) {
            node = node_new(YAMD_MATH_SPACE);
            if (node) node->space_em = name_len == 4 ? 1.0 : 2.0;
            return node;
        }
        if (name_len == 5 && memcmp(p->s + name_start, "label", 5) == 0) {
            return parse_label(p, command_start);
        }
        if (name_len == 5 && memcmp(p->s + name_start, "begin", 5) == 0) {
            return parse_matrix(p, command_start);
        }
        if ((name_len == 3 && memcmp(p->s + name_start, "sum", 3) == 0) ||
            (name_len == 3 && memcmp(p->s + name_start, "int", 3) == 0) ||
            (name_len == 4 && memcmp(p->s + name_start, "prod", 4) == 0)) {
            node = node_new(YAMD_MATH_BIGOP);
            if (node) node->text = math_strndup(p->s + name_start, name_len);
            return node;
        }
        {
            const char *mapped = symbol_command(p->s + name_start, name_len);
            node = node_new(YAMD_MATH_SYMBOL);
            if (!node) return NULL;
            if (mapped) {
                node->text = math_strndup(mapped, strlen(mapped));
            } else {
                char *literal = (char *)malloc(name_len + 2);
                if (!literal) {
                    free(node);
                    return NULL;
                }
                literal[0] = '\\';
                memcpy(literal + 1, p->s + name_start, name_len);
                literal[name_len + 1] = '\0';
                node->text = literal;
            }
            return node;
        }
    }
    {
        uint32_t cp = 0;
        int n = yamd_utf8_decode(p->s, p->len, p->pos, &cp);
        if (n <= 0) n = 1;
        node = node_new(YAMD_MATH_SYMBOL);
        if (!node) return NULL;
        node->text = math_strndup(p->s + p->pos, (size_t)n);
        p->pos += (size_t)n;
        return node;
    }
}

static yamd_math_node *parse_script_arg(math_parser *p) {
    skip_ws(p);
    if (p->pos < p->len && p->s[p->pos] == '{') return parse_group(p);
    return parse_atom(p);
}

static yamd_math_node *parse_row(math_parser *p, int stop_right) {
    yamd_math_node *row = node_new(YAMD_MATH_ROW);
    if (!row) return NULL;
    for (;;) {
        yamd_math_node *atom;
        skip_ws(p);
        if (p->pos >= p->len) break;
        if (p->s[p->pos] == '}') break;
        if (p->s[p->pos] == '&') break;
        if (p->pos + 1 < p->len && p->s[p->pos] == '\\' && p->s[p->pos + 1] == '\\') break;
        if (stop_right && starts_with(p, "\\right")) break;
        if (starts_with(p, "\\end")) break;
        atom = parse_atom(p);
        if (!atom) break;
        {
            /* One script node per atom: `\sum_{i=1}^{n}` has both limits on the
             * same node, and `x^2_1` likewise. Creating the node inside the
             * loop nested a second SCRIPT around the first, which hid the sub
             * from the layout and made the dump read inside-out. */
            yamd_math_node *script = NULL;
            while (1) {
                skip_ws(p);
                if (p->pos < p->len && (p->s[p->pos] == '^' || p->s[p->pos] == '_')) {
                    char which = p->s[p->pos++];
                    yamd_math_node *arg = parse_script_arg(p);
                    if (!script) {
                        script = node_new(YAMD_MATH_SCRIPT);
                        if (!script) break;
                        script->base = atom;
                    }
                    if (which == '^') {
                        if (script->sup) yamd_math_free(script->sup);
                        script->sup = arg;
                    } else {
                        if (script->sub) yamd_math_free(script->sub);
                        script->sub = arg;
                    }
                    atom = script;
                } else {
                    break;
                }
            }
        }
        node_append(row, atom);
    }
    return row;
}

yamd_math_node *yamd_math_parse(const char *tex, size_t len, yamd_math_error *error) {
    math_parser p;
    yamd_math_node *row;
    if (error) memset(error, 0, sizeof *error);
    if (!tex) len = 0;
    memset(&p, 0, sizeof p);
    p.s = tex ? tex : "";
    p.len = len;
    p.error = error;
    row = parse_row(&p, 0);
    skip_ws(&p);
    if (p.pos < p.len) {
        fail(&p, p.pos, "unexpected token");
        yamd_math_free(row);
        return NULL;
    }
    if (error && error->set) {
        yamd_math_free(row);
        return NULL;
    }
    return row;
}
static void dump_node(const yamd_math_node *node, text_buf *buf, int depth) {
    int i;
    for (i = 0; i < depth; i++) buf_append(buf, "  ");
    buf_append(buf, yamd_math_type_name(node->type));
    if (node->text) {
        buf_append(buf, " \"");
        buf_append(buf, node->text);
        buf_append(buf, "\"");
    }
    if (node->type == YAMD_MATH_MATRIX) {
        buf_printf(buf, " %dx%d", node->rows, node->cols);
    }
    buf_append(buf, "\n");
    if (node->type == YAMD_MATH_SCRIPT) {
        if (node->base) {
            for (i = 0; i <= depth; i++) buf_append(buf, "  ");
            buf_append(buf, "base\n");
            dump_node(node->base, buf, depth + 2);
        }
        if (node->sup) {
            for (i = 0; i <= depth; i++) buf_append(buf, "  ");
            buf_append(buf, "sup\n");
            dump_node(node->sup, buf, depth + 2);
        }
        if (node->sub) {
            for (i = 0; i <= depth; i++) buf_append(buf, "  ");
            buf_append(buf, "sub\n");
            dump_node(node->sub, buf, depth + 2);
        }
        return;
    }
    if (node->type == YAMD_MATH_MATRIX) {
        int r, c;
        for (r = 0; r < node->rows; r++) {
            for (c = 0; c < node->cols; c++) {
                yamd_math_node *cell = node->cells ? node->cells[r * node->cols + c] : NULL;
                for (i = 0; i < depth + 1; i++) buf_append(buf, "  ");
                buf_printf(buf, "cell %d,%d\n", r, c);
                if (cell) dump_node(cell, buf, depth + 2);
            }
        }
        return;
    }
    {
        const yamd_math_node *child;
        for (child = node->first_child; child; child = child->next) {
            dump_node(child, buf, depth + 1);
        }
    }
}

char *yamd_math_dump(const yamd_math_node *node) {
    text_buf buf;
    memset(&buf, 0, sizeof buf);
    if (node) dump_node(node, &buf, 0);
    return buf.data;
}

static void scale_box(yamd_box *box, double scale) {
    double base = box->size > 0.0 ? box->size : YAMD_BOX_FONT_SIZE;
    box->w *= scale;
    box->h *= scale;
    box->baseline *= scale;
    box->size = base * scale;
}

/* A text cell measured with the faces the formula will be drawn in. The
 * reference metric inside yamd_box_text is only the right width when there is
 * no font chain (tests, headless layout): the editor draws real glyphs, and a
 * symbol the reference calls half an em wide - "m" is nearly a full em in
 * YaHei - would otherwise be placed at half its drawn width and sit on top of
 * the symbol after it. With `fonts` NULL, or a chain with no faces, the
 * reference width stays. */
static yamd_box *math_text_box(const char *text, const yamd_font_chain *fonts) {
    yamd_box *box = yamd_box_text(text);
    double w;
    if (!box || !fonts || !text || !text[0]) return box;
    w = yamd_font_advance(fonts, text, strlen(text), YAMD_FONT_REGULAR, YAMD_BOX_FONT_SIZE);
    if (w > 0.0) box->w = w;
    return box;
}

/* `fonts` is optional: NULL measures every symbol with the reference metric,
 * which is what the structural tests and SVG export (a standalone viewer
 * measures its own text) ask for. A caller that paints with a real chain passes
 * it so row positions match the glyph advances the renderer uses. */
static yamd_box *layout_node(const yamd_math_node *node, double scale,
                             const yamd_font_chain *fonts, yamd_math_style style);
static yamd_box *bigop_box(const char *symbol, const yamd_math_node *sup_node,
                           const yamd_math_node *sub_node, double scale,
                           const yamd_font_chain *fonts, yamd_math_style style);

static int math_is_rel(const char *s) {
    if (!s || !s[0]) return 0;
    return strcmp(s, "=") == 0 || strcmp(s, "<") == 0 || strcmp(s, ">") == 0 ||
           strcmp(s, "≤") == 0 || strcmp(s, "≥") == 0 || strcmp(s, "≠") == 0 ||
           strcmp(s, "→") == 0 || strcmp(s, "←") == 0;
}

static int math_is_bin(const char *s) {
    if (!s || !s[0]) return 0;
    return strcmp(s, "+") == 0 || strcmp(s, "-") == 0 || strcmp(s, "×") == 0 ||
           strcmp(s, "÷") == 0 || strcmp(s, "·") == 0 || strcmp(s, "±") == 0;
}

static int math_is_open_or_sep(const char *s) {
    if (!s || !s[0]) return 0;
    return strcmp(s, "(") == 0 || strcmp(s, "[") == 0 || strcmp(s, "{") == 0 ||
           strcmp(s, ",") == 0;
}

/* TeX-style inter-atom spacing: a relation or binary operator separates from its
 * neighbours (except a unary leading sign right after an open or relation), and
 * an explicit \quad/\, space never gets an extra automatic gap on top of it. */
static double math_gap_between(const yamd_box *prev, const yamd_box *cur, double scale) {
    const char *pt = prev && prev->type == YAMD_BOX_TEXT ? prev->text : NULL;
    const char *ct = cur && cur->type == YAMD_BOX_TEXT ? cur->text : NULL;
    if (!prev || !cur) return 0.0;
    if ((prev->type == YAMD_BOX_ROW && !prev->first_child && prev->w > 0.0) ||
        (cur->type == YAMD_BOX_ROW && !cur->first_child && cur->w > 0.0))
        return 0.0;
    if (math_is_rel(ct) || math_is_rel(pt)) return 4.5 * scale;
    if (math_is_bin(ct)) return math_is_bin(pt) || math_is_rel(pt) || math_is_open_or_sep(pt)
                                   ? 0.0 : 3.5 * scale;
    if (math_is_bin(pt)) return 3.5 * scale;
    return 0.0;
}

static yamd_box *layout_row(const yamd_math_node *node, double scale,
                            const yamd_font_chain *fonts, yamd_math_style style) {
    yamd_box *box = yamd_box_new(YAMD_BOX_ROW);
    const yamd_math_node *mchild;
    yamd_box *bchild, *prev = NULL;
    double x = 0.0, above = 0.0, below = 0.0;
    if (!box) return NULL;
    for (mchild = node->first_child; mchild; mchild = mchild->next) {
        yamd_box *part = layout_node(mchild, scale, fonts, style);
        if (!part) continue;
        yamd_box_append(box, part);
        if (part->baseline > above) above = part->baseline;
        if (part->h - part->baseline > below) below = part->h - part->baseline;
    }
    for (bchild = box->first_child; bchild; prev = bchild, bchild = bchild->next) {
        x += math_gap_between(prev, bchild, scale);
        bchild->x = x;
        x += bchild->w;
    }
    box->w = x;
    box->h = above + below;
    box->baseline = above;
    for (bchild = box->first_child; bchild; bchild = bchild->next) {
        bchild->y = above - bchild->baseline;
    }
    return box;
}

static yamd_box *layout_script(const yamd_math_node *node, double scale,
                               const yamd_font_chain *fonts, yamd_math_style style) {
    yamd_box *box;
    yamd_box *base;
    yamd_box *sup;
    yamd_box *sub;
    double above, below;
    /* A big operator in display style stacks its limits on the glyph (except
     * \int, which keeps right limits in TeX too). In text style every large
     * operator puts its limits to the right. Ordinary atoms (`x^2`) always use
     * a right-hand script. */
    if (node->base && node->base->type == YAMD_MATH_BIGOP) {
        yamd_box *stacked = bigop_box(node->base->text, node->sup, node->sub, scale, fonts, style);
        if (stacked) return stacked;
    }
    box = yamd_box_new(YAMD_BOX_SCRIPT);
    base = node->base ? layout_node(node->base, scale, fonts, style) : NULL;
    sup = node->sup ? layout_node(node->sup, scale * 0.7, fonts, style) : NULL;
    sub = node->sub ? layout_node(node->sub, scale * 0.7, fonts, style) : NULL;
    if (!box) return NULL;
    if (base) yamd_box_append(box, base);
    if (sup) yamd_box_append(box, sup);
    if (sub) yamd_box_append(box, sub);
    above = base ? base->baseline : YAMD_BOX_FONT_SIZE * 0.75;
    below = base ? base->h - base->baseline : YAMD_BOX_FONT_SIZE * 0.25;
    if (sup && sup->h + 2.0 > above) above = sup->h + 2.0;
    if (sub && sub->h + 2.0 > below) below = sub->h + 2.0;
    box->h = above + below;
    box->baseline = above;
    box->w = base ? base->w : 0.0;
    if (sup && sup->w > box->w - (base ? base->w : 0.0)) box->w = (base ? base->w : 0.0) + sup->w;
    if (sub && sub->w > box->w - (base ? base->w : 0.0)) box->w = (base ? base->w : 0.0) + sub->w;
    if (base) {
        base->x = 0.0;
        base->y = above - base->baseline;
    }
    if (sup) {
        sup->x = base ? base->w : 0.0;
        sup->y = 0.0;
    }
    if (sub) {
        sub->x = base ? base->w : 0.0;
        sub->y = above + 2.0;
    }
    return box;
}

static yamd_box *layout_frac(const yamd_math_node *node, double scale,
                             const yamd_font_chain *fonts, yamd_math_style style) {
    yamd_box *box = yamd_box_new(YAMD_BOX_FRAC);
    const yamd_math_node *child = node->first_child;
    yamd_box *num = child ? layout_node(child, scale * 0.85, fonts, style) : NULL;
    yamd_box *den = child && child->next ? layout_node(child->next, scale * 0.85, fonts, style) : NULL;
    yamd_box *rule;
    double width, above, below, gap = 5.0 * scale, thickness = 1.5 * scale;
    if (!box) return NULL;
    width = num ? num->w : 0.0;
    if (den && den->w > width) width = den->w;
    above = num ? num->h + gap : gap;
    below = den ? den->h + gap : gap;
    box->h = above + thickness + below;
    box->baseline = above + thickness / 2.0;
    box->w = width;
    if (num) {
        num->x = (width - num->w) / 2.0;
        num->y = 0.0;
        yamd_box_append(box, num);
    }
    rule = yamd_box_rule(width, thickness);
    if (rule) {
        rule->x = 0.0;
        rule->y = above;
        yamd_box_append(box, rule);
    }
    if (den) {
        den->x = (width - den->w) / 2.0;
        den->y = above + thickness + gap;
        yamd_box_append(box, den);
    }
    return box;
}

/* Radical size variants, mirroring a math font's radical character ladder:
 * pick the smallest variant whose glyph box covers the radicand (plus the
 * overline gap), and draw that variant's glyph size rather than rescaling one
 * fixed glyph. Beyond the table the size grows continuously with the content. */
static const struct {
    double max_rad_em;
    double glyph_em;
} k_radical_variants[] = {
    { 1.25, 1.30 },
    { 2.40, 2.30 },
    { 4.00, 3.60 }
};

static yamd_box *layout_sqrt(const yamd_math_node *node, double scale,
                             const yamd_font_chain *fonts, yamd_math_style style) {
    yamd_box *box = yamd_box_new(YAMD_BOX_SQRT);
    yamd_box *content =
        node->first_child ? layout_node(node->first_child, scale, fonts, style) : NULL;
    const double thickness = 1.2 * scale, gap = 2.0 * scale;
    double target_h = (content ? content->h : YAMD_BOX_FONT_SIZE * scale) + thickness + gap;
    double rad_h = target_h + (thickness * 0.5);
    double glyph_size = 0.0, radical_w;
    size_t i;
    yamd_box *radical = NULL, *rule = NULL;
    if (!box) {
        yamd_box_free(content);
        return NULL;
    }
    for (i = 0; i < sizeof k_radical_variants / sizeof k_radical_variants[0]; i++) {
        if (rad_h / YAMD_BOX_FONT_SIZE <= k_radical_variants[i].max_rad_em * scale) {
            double vs = YAMD_BOX_FONT_SIZE * scale * k_radical_variants[i].glyph_em;
            glyph_size = vs > target_h * 1.15 ? vs : target_h * 1.15;
            break;
        }
    }
    if (glyph_size <= 0.0) glyph_size = target_h * 1.2;

    radical = yamd_box_text("√");
    if (radical) {
        radical_w = 0.0;
        if (fonts) {
            radical_w = yamd_font_char_advance(fonts, 0x221A, YAMD_FONT_REGULAR, glyph_size);
        }
        /* Reference radical advance is ~0.5 em at the variant's font size, not
         * the flat 1-em non-ASCII character cell. */
        radical->w = radical_w > 0.0 ? radical_w : glyph_size * 0.5;
        radical->size = glyph_size;
        radical->h = target_h;
        radical->baseline = target_h * 0.8;
        radical->x = 0.0;
        radical->y = 0.0;
        yamd_box_append(box, radical);
    }
    if (content) {
        content->x = radical ? radical->w : 0.0;
        content->y = thickness + gap;
        yamd_box_append(box, content);
    }
    rule = yamd_box_rule(content ? content->w : 0.0, thickness);
    if (rule) {
        rule->role = YAMD_BOX_ROLE_NONE;
        rule->x = radical ? radical->w : 0.0;
        rule->y = 0.0;
        yamd_box_append(box, rule);
    }
    box->w = (radical ? radical->w : 0.0) + (content ? content->w : 0.0);
    box->h = target_h;
    box->baseline = content ? content->y + content->baseline : target_h * 0.8;
    return box;
}

/* A big operator's glyph size / limit placement table (math font family 3:
 * text variant and display variant). In display style \sum and \prod stack
 * limits above/below while \int places them to the right (TeX convention); in
 * text style all three place limits to the right at the text-variant glyph size. */
static yamd_box *bigop_box(const char *symbol, const yamd_math_node *sup_node,
                           const yamd_math_node *sub_node, double scale,
                           const yamd_font_chain *fonts, yamd_math_style style) {
    yamd_box *box = yamd_box_new(YAMD_BOX_BIGOP);
    const char *name = symbol ? symbol : "sum";
    int is_sum = strcmp(name, "sum") == 0;
    int is_int = strcmp(name, "int") == 0;
    int side_limits = style == YAMD_MATH_STYLE_TEXT || is_int;
    double glyph_mult = style == YAMD_MATH_STYLE_TEXT
                            ? (is_sum ? 1.2 : is_int ? 1.25 : 1.2)
                            : (is_int ? 1.55 : 1.45);
    double script_mult = style == YAMD_MATH_STYLE_TEXT
                             ? 0.68
                             : (is_int ? 0.68 : 0.72);
    const char *glyph_text = is_int ? "∫" : is_sum ? "∑" : "∏";
    yamd_box *main;
    yamd_box *sup = NULL;
    yamd_box *sub = NULL;
    double above, below;
    if (!box) return NULL;
    main = math_text_box(glyph_text, fonts);
    if (main) {
        if (fonts) {
            double glyph_size = YAMD_BOX_FONT_SIZE * scale * glyph_mult;
            double w = yamd_font_advance(fonts, glyph_text, strlen(glyph_text),
                                         YAMD_FONT_REGULAR, glyph_size);
            main->size = glyph_size;
            main->h = glyph_size;
            main->baseline = glyph_size * 0.75;
            if (w > 0.0) main->w = w;
        } else {
            scale_box(main, scale * glyph_mult);
        }
    }
    if (sup_node) sup = layout_node(sup_node, scale * script_mult, fonts, style);
    if (sub_node) sub = layout_node(sub_node, scale * script_mult, fonts, style);
    if (side_limits && main) {
        double side_x = main->w + 2.0 * scale;
        double script_w = 0.0;
        above = main->baseline;
        below = main->h - main->baseline;
        if (sup && sup->h + 2.0 * scale > above) above = sup->h + 2.0 * scale;
        if (sub && sub->h + 2.0 * scale > below) below = sub->h + 2.0 * scale;
        main->x = 0.0;
        main->y = above - main->baseline;
        yamd_box_append(box, main);
        if (sup) {
            sup->x = side_x;
            sup->y = 0.0;
            yamd_box_append(box, sup);
            if (sup->w > script_w) script_w = sup->w;
        }
        if (sub) {
            sub->x = side_x;
            sub->y = above + 1.5 * scale;
            yamd_box_append(box, sub);
            if (sub->w > script_w) script_w = sub->w;
            if (sub->y + sub->h > above + below) below = sub->y + sub->h - above;
        }
        box->w = side_x + script_w;
        box->h = above + below;
        box->baseline = above;
        return box;
    }
    above = sup ? sup->h + 1.5 * scale : 0.0;
    below = sub ? sub->h + 1.5 * scale : 0.0;
    if (main) {
        main->x = 0.0; /* centred after width is known */
        main->y = above;
        yamd_box_append(box, main);
    }
    if (sup) {
        sup->y = 0.0;
        yamd_box_append(box, sup);
    }
    if (sub) {
        sub->y = above + (main ? main->h : 0.0) + 1.5 * scale;
        yamd_box_append(box, sub);
    }
    box->w = main ? main->w : 0.0;
    if (sup && sup->w > box->w) box->w = sup->w;
    if (sub && sub->w > box->w) box->w = sub->w;
    if (main) main->x = (box->w - main->w) * 0.5;
    if (sup) sup->x = (box->w - sup->w) * 0.5;
    if (sub) sub->x = (box->w - sub->w) * 0.5;
    box->h = sub ? sub->y + sub->h : above + (main ? main->h : YAMD_BOX_FONT_SIZE);
    box->baseline = above + (main ? main->baseline : YAMD_BOX_FONT_SIZE * 0.75);
    return box;
}

static yamd_box *layout_bigop(const yamd_math_node *node, double scale,
                              const yamd_font_chain *fonts, yamd_math_style style) {
    return bigop_box(node->text, node->sup, node->sub, scale, fonts, style);
}

static double delim_ref_em_width(const char *text) {
    if (!text || !text[0]) return 0.30;
    if (strcmp(text, "|") == 0 || strcmp(text, ".") == 0) return 0.22;
    if (strcmp(text, "{") == 0 || strcmp(text, "}") == 0) return 0.34;
    if (strcmp(text, "||") == 0) return 0.44;
    return 0.30; /* ( ) [ ] */
}

/* One stretched delimiter glyph: `size` is the font size the renderer draws at
 * so the glyph ink spans `box_h`, and `w` is that glyph's advance at that font
 * size (real font advance when a chain is given). */
static const double k_delim_size_variants[] = { 1.25, 1.8, 2.75, 3.6 };

static yamd_box *stretch_delim_box(const char *delim_text, double box_h, double scale,
                                   const yamd_font_chain *fonts) {
    yamd_box *box = yamd_box_text(delim_text && delim_text[0] ? delim_text : "(");
    double base = YAMD_BOX_FONT_SIZE * scale;
    double glyph_size = 0.0;
    size_t i;
    if (!box) return NULL;
    /* Pick the smallest delimiter size variant whose em box covers box_h
     * (a font's size1..size4 delimiters), rather than scaling one glyph freely. */
    for (i = 0; i < sizeof k_delim_size_variants / sizeof k_delim_size_variants[0]; i++) {
        if (base * k_delim_size_variants[i] >= box_h) {
            glyph_size = base * k_delim_size_variants[i];
            break;
        }
    }
    if (glyph_size <= 0.0) glyph_size = box_h * 1.15;
    if (glyph_size < YAMD_BOX_FONT_SIZE * scale) glyph_size = YAMD_BOX_FONT_SIZE * scale;
    if (fonts) {
        double w = yamd_font_advance(fonts, box->text, strlen(box->text),
                                     YAMD_FONT_REGULAR, glyph_size);
        box->w = w > 0.0 ? w : glyph_size * delim_ref_em_width(box->text);
    } else {
        box->w = glyph_size * delim_ref_em_width(box->text);
    }
    box->size = glyph_size;
    box->h = box_h;
    box->baseline = box_h * 0.8;
    return box;
}

static yamd_box *wrap_matrix_delims(const char *l, const char *r, yamd_box *grid, double scale,
                                    const yamd_font_chain *fonts) {
    yamd_box *box = yamd_box_new(YAMD_BOX_DELIM);
    double box_h = grid->h > YAMD_BOX_FONT_SIZE * scale ? grid->h : YAMD_BOX_FONT_SIZE * scale;
    yamd_box *left = l && l[0] ? stretch_delim_box(l, box_h, scale, fonts) : NULL;
    yamd_box *right = r && r[0] ? stretch_delim_box(r, box_h, scale, fonts) : NULL;
    double lw = left ? left->w : 0.0, rw = right ? right->w : 0.0;
    if (!box) {
        yamd_box_free(grid);
        yamd_box_free(left);
        yamd_box_free(right);
        return NULL;
    }
    if (left) {
        left->x = 0.0;
        left->y = 0.0;
        yamd_box_append(box, left);
    }
    grid->x = lw;
    grid->y = (box_h - grid->h) * 0.5;
    yamd_box_append(box, grid);
    if (right) {
        right->x = lw + grid->w;
        right->y = 0.0;
        yamd_box_append(box, right);
    }
    box->w = lw + grid->w + rw;
    box->h = box_h;
    box->baseline = grid->y + grid->baseline;
    return box;
}

static yamd_box *layout_delim(const yamd_math_node *node, double scale,
                              const yamd_font_chain *fonts, yamd_math_style style) {
    yamd_box *box = yamd_box_new(YAMD_BOX_DELIM);
    yamd_box *content = node->first_child ? layout_node(node->first_child, scale, fonts, style) : NULL;
    char left_s[2] = {node->text && node->text[0] ? node->text[0] : '(', 0};
    char right_s[2] = {node->text && node->text[1] ? node->text[1] : ')', 0};
    double h = content ? content->h + 4.0 : YAMD_BOX_FONT_SIZE * scale;
    yamd_box *left = stretch_delim_box(left_s, h, scale, fonts);
    yamd_box *right = stretch_delim_box(right_s, h, scale, fonts);
    if (!box) {
        yamd_box_free(content);
        yamd_box_free(left);
        yamd_box_free(right);
        return NULL;
    }
    if (left) {
        left->x = 0.0;
        left->y = 0.0;
        yamd_box_append(box, left);
    }
    if (content) {
        content->x = left ? left->w : 0.0;
        content->y = 2.0;
        yamd_box_append(box, content);
    }
    if (right) {
        right->w = right->w > 0.0 ? right->w : 8.0 * scale;
        right->x = (left ? left->w : 0.0) + (content ? content->w : 0.0);
        right->y = 0.0;
        yamd_box_append(box, right);
    }
    box->w = (left ? left->w : 0.0) + (content ? content->w : 0.0) + (right ? right->w : 0.0);
    box->h = h;
    box->baseline = content ? content->baseline + 2.0 : h * 0.75;
    return box;
}

/* Layout for the named environments (pmatrix..Vmatrix, cases, aligned). Plain
 * `matrix` keeps its historical box geometry in layout_matrix below. */
static yamd_box *layout_named_matrix(const yamd_math_node *node, double scale,
                                     const yamd_font_chain *fonts, yamd_math_style style) {
    const char *env = node->text ? node->text : "matrix";
    int is_cases = strcmp(env, "cases") == 0;
    int is_aligned = strcmp(env, "aligned") == 0;
    yamd_box *grid = yamd_box_new(YAMD_BOX_MATRIX);
    double *col_width = NULL, *col_x = NULL, *row_above = NULL, *row_below = NULL, *row_y = NULL;
    yamd_box **cells = NULL;
    double total_h = 0.0, col_gap = 6.0 * scale, row_gap = 4.0 * scale;
    int r, c;
    if (!grid) return NULL;
    grid->rows = node->rows;
    grid->cols = node->cols;
    if (node->rows <= 0 || node->cols <= 0) return grid;
    col_width = (double *)calloc((size_t)node->cols, sizeof *col_width);
    col_x = (double *)calloc((size_t)node->cols, sizeof *col_x);
    row_above = (double *)calloc((size_t)node->rows, sizeof *row_above);
    row_below = (double *)calloc((size_t)node->rows, sizeof *row_below);
    row_y = (double *)calloc((size_t)node->rows, sizeof *row_y);
    cells = (yamd_box **)calloc((size_t)node->rows * (size_t)node->cols, sizeof *cells);
    if (!col_width || !col_x || !row_above || !row_below || !row_y || !cells) {
        free(col_width);
        free(col_x);
        free(row_above);
        free(row_below);
        free(row_y);
        free(cells);
        yamd_box_free(grid);
        return NULL;
    }
    for (r = 0; r < node->rows; r++) {
        for (c = 0; c < node->cols; c++) {
            yamd_math_node *cell_node = node->cells ? node->cells[r * node->cols + c] : NULL;
            yamd_box *cell = cell_node ? layout_node(cell_node, scale, fonts, style) : NULL;
            cells[r * node->cols + c] = cell;
            if (cell) {
                if (cell->w > col_width[c]) col_width[c] = cell->w;
                if (cell->baseline > row_above[r]) row_above[r] = cell->baseline;
                if (cell->h - cell->baseline > row_below[r]) row_below[r] = cell->h - cell->baseline;
            }
        }
    }
    {
        double cx = 0.0;
        for (c = 0; c < node->cols; c++) {
            col_x[c] = cx;
            cx += col_width[c] + col_gap;
        }
        grid->w = node->cols > 0 ? cx - col_gap : 0.0;
    }
    for (r = 0; r < node->rows; r++) {
        row_y[r] = total_h;
        total_h += row_above[r] + row_below[r] + (r + 1 < node->rows ? row_gap : 0.0);
    }
    grid->h = total_h;
    grid->baseline = total_h * 0.5;

    for (r = 0; r < node->rows; r++) {
        for (c = 0; c < node->cols; c++) {
            yamd_box *cell = cells[r * node->cols + c];
            double x;
            if (!cell) continue;
            /* amsmath alignment: `aligned` columns alternate r,l,r,l (column 0
             * holds the left-hand side and aligns right against `&`; column 1
             * starts at `&`'s right neighbour). `cases` aligns both columns
             * left (`ll`). Other matrices centre each column. */
            if (is_aligned) {
                x = (c % 2 == 0) ? col_x[c] + col_width[c] - cell->w : col_x[c];
            } else if (is_cases) {
                x = col_x[c];
            } else {
                x = col_x[c] + (col_width[c] - cell->w) * 0.5;
            }
            cell->x = x;
            cell->y = row_y[r] + (row_above[r] - cell->baseline);
            yamd_box_append(grid, cell);
        }
    }
    free(col_width);
    free(col_x);
    free(row_above);
    free(row_below);
    free(row_y);
    free(cells);

    if (strcmp(env, "pmatrix") == 0) return wrap_matrix_delims("(", ")", grid, scale, fonts);
    if (strcmp(env, "bmatrix") == 0) return wrap_matrix_delims("[", "]", grid, scale, fonts);
    if (strcmp(env, "Bmatrix") == 0) return wrap_matrix_delims("{", "}", grid, scale, fonts);
    if (strcmp(env, "vmatrix") == 0) return wrap_matrix_delims("|", "|", grid, scale, fonts);
    if (strcmp(env, "Vmatrix") == 0) return wrap_matrix_delims("||", "||", grid, scale, fonts);
    if (is_cases) return wrap_matrix_delims("{", NULL, grid, scale, fonts);
    return grid; /* aligned */
}

static yamd_box *layout_matrix(const yamd_math_node *node, double scale,
                               const yamd_font_chain *fonts, yamd_math_style style) {
    yamd_box *box;
    double *col_width = NULL, *row_height = NULL;
    double x, y;
    int r, c;
    if (node->text && node->text[0]) return layout_named_matrix(node, scale, fonts, style);
    box = yamd_box_new(YAMD_BOX_MATRIX);
    if (!box) return NULL;
    box->rows = node->rows;
    box->cols = node->cols;
    if (node->rows <= 0 || node->cols <= 0) return box;
    col_width = (double *)calloc((size_t)node->cols, sizeof *col_width);
    row_height = (double *)calloc((size_t)node->rows, sizeof *row_height);
    if (!col_width || !row_height) {
        free(col_width);
        free(row_height);
        yamd_box_free(box);
        return NULL;
    }
    for (r = 0; r < node->rows; r++) {
        for (c = 0; c < node->cols; c++) {
            yamd_math_node *cell_node = node->cells ? node->cells[r * node->cols + c] : NULL;
            yamd_box *cell = cell_node ? layout_node(cell_node, scale * 0.85, fonts, style) : NULL;
            if (!cell) continue;
            if (cell->w > col_width[c]) col_width[c] = cell->w;
            if (cell->h > row_height[r]) row_height[r] = cell->h;
            yamd_box_append(box, cell);
        }
    }
    x = 0.0;
    for (c = 0; c < node->cols; c++) x += col_width[c] + 6.0;
    y = 0.0;
    for (r = 0; r < node->rows; r++) y += row_height[r] + 4.0;
    box->w = x;
    box->h = y;
    box->baseline = y * 0.75;
    {
        yamd_box *cell = box->first_child;
        y = 0.0;
        for (r = 0; r < node->rows; r++) {
            x = 0.0;
            for (c = 0; c < node->cols; c++) {
                if (cell) {
                    cell->x = x;
                    cell->y = y;
                    cell = cell->next;
                }
                x += col_width[c] + 6.0;
            }
            y += row_height[r] + 4.0;
        }
    }
    free(col_width);
    free(row_height);
    return box;
}

static yamd_box *layout_node(const yamd_math_node *node, double scale,
                             const yamd_font_chain *fonts, yamd_math_style style) {
    if (!node) return NULL;
    switch (node->type) {
    case YAMD_MATH_SYMBOL:
    case YAMD_MATH_TEXT: {
        yamd_box *box = math_text_box(node->text ? node->text : "", fonts);
        if (box) scale_box(box, scale);
        return box;
    }
    case YAMD_MATH_ROW: return layout_row(node, scale, fonts, style);
    case YAMD_MATH_SCRIPT: return layout_script(node, scale, fonts, style);
    case YAMD_MATH_FRAC: return layout_frac(node, scale, fonts, style);
    case YAMD_MATH_SQRT: return layout_sqrt(node, scale, fonts, style);
    case YAMD_MATH_BIGOP: return layout_bigop(node, scale, fonts, style);
    case YAMD_MATH_DELIM: return layout_delim(node, scale, fonts, style);
    case YAMD_MATH_MATRIX: return layout_matrix(node, scale, fonts, style);
    case YAMD_MATH_SPACE: {
        yamd_box *box = yamd_box_new(YAMD_BOX_ROW);
        double h = YAMD_BOX_FONT_SIZE * scale;
        if (!box) return NULL;
        box->w = node->space_em * YAMD_BOX_FONT_SIZE * scale;
        box->h = h > 0.0 ? h : YAMD_BOX_FONT_SIZE;
        box->baseline = box->h * 0.75;
        return box;
    }
    /* A label has no width: layout_row skips the NULL it gets back, so the
     * formula's shape is the same with or without `\label`. */
    case YAMD_MATH_LABEL: return NULL;
    default: return NULL;
    }
}

yamd_box *yamd_math_layout(const yamd_math_node *node) {
    return layout_node(node, 1.0, NULL, YAMD_MATH_STYLE_DISPLAY);
}

yamd_box *yamd_math_layout_fonts(const yamd_math_node *node, const struct yamd_font_chain *fonts) {
    return layout_node(node, 1.0, fonts, YAMD_MATH_STYLE_DISPLAY);
}

yamd_box *yamd_math_layout_style(const yamd_math_node *node, yamd_math_style style) {
    return layout_node(node, 1.0, NULL, style);
}

yamd_box *yamd_math_layout_fonts_style(const yamd_math_node *node,
                                       const struct yamd_font_chain *fonts,
                                       yamd_math_style style) {
    return layout_node(node, 1.0, fonts, style);
}

/* The tree has two ways to hold a child - the `first_child` list, and the
 * dedicated base/sup/sub and cells pointers - so a plain list walk would miss a
 * label written inside `x^2_{\label{a}}` or a matrix cell. Walk both. */
static const char *find_label(const yamd_math_node *node) {
    const yamd_math_node *child;
    const char *found;
    int i;
    if (!node) return NULL;
    if (node->type == YAMD_MATH_LABEL) return node->text;
    if (node->type == YAMD_MATH_SCRIPT) {
        found = find_label(node->base);
        if (found) return found;
        found = find_label(node->sup);
        if (found) return found;
        return find_label(node->sub);
    }
    if (node->type == YAMD_MATH_MATRIX) {
        for (i = 0; node->cells && i < node->rows * node->cols; i++) {
            found = find_label(node->cells[i]);
            if (found) return found;
        }
        return NULL;
    }
    for (child = node->first_child; child; child = child->next) {
        found = find_label(child);
        if (found) return found;
    }
    return NULL;
}

const char *yamd_math_label(const yamd_math_node *node) {
    return find_label(node);
}
