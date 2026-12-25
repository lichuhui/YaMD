#include "service/import_html.h"
#include "service/i18n.h"

#include "core/md.h"
#include "service/export_util.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HTML_MAX_DEPTH 512
#define HTML_MAX_NODES 200000

typedef struct hnode {
    struct hnode *parent;
    struct hnode *first;
    struct hnode *last;
    struct hnode *next;
    int is_text;
    char *tag;
    char *text;
    size_t text_len;
    char *href;
    char *src;
    char *alt;
    char *title;
    char *style;
    char *klass;
    int start;
} hnode;

typedef struct hctx {
    hnode *root;
    hnode *stack[HTML_MAX_DEPTH];
    int depth;
    int nodes;
} hctx;

static void html_error(char *err, size_t cap, const char *fmt, ...) {
    va_list ap;
    if (!err || cap == 0) return;
    va_start(ap, fmt);
    (void)vsnprintf(err, cap, YAMD_TE(fmt), ap);
    va_end(ap);
}

static void html_free_node(hnode *n) {
    hnode *c, *next;
    if (!n) return;
    for (c = n->first; c; c = next) {
        next = c->next;
        html_free_node(c);
    }
    free(n->tag);
    free(n->text);
    free(n->href);
    free(n->src);
    free(n->alt);
    free(n->title);
    free(n->style);
    free(n->klass);
    free(n);
}

static char *html_strndup(const char *s, size_t len) {
    char *copy = (char *)malloc(len + 1);
    if (!copy) return NULL;
    if (len) memcpy(copy, s, len);
    copy[len] = '\0';
    return copy;
}

static int html_is_space(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

static int html_ci_starts(const char *s, size_t len, size_t pos, const char *pat) {
    size_t i, n = strlen(pat);
    if (pos + n > len) return 0;
    for (i = 0; i < n; i++) {
        unsigned char a = (unsigned char)s[pos + i];
        unsigned char b = (unsigned char)pat[i];
        if (a >= 'A' && a <= 'Z') a = (unsigned char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (unsigned char)(b + 32);
        if (a != b) return 0;
    }
    return 1;
}

static size_t html_find_ci(const char *s, size_t len, size_t pos, const char *pat) {
    size_t i, n = strlen(pat);
    if (pos > len) return (size_t)-1;
    for (i = pos; i + n <= len; i++)
        if (html_ci_starts(s, len, i, pat)) return i;
    return (size_t)-1;
}

static void html_put_utf8(yamd_md_buf *b, unsigned cp) {
    char bytes[4];
    if (cp == 0 || cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu)) return;
    if (cp < 0x80u) {
        bytes[0] = (char)cp;
        (void)yamd_md_buf_append(b, bytes, 1);
    } else if (cp < 0x800u) {
        bytes[0] = (char)(0xc0u | (cp >> 6));
        bytes[1] = (char)(0x80u | (cp & 0x3fu));
        (void)yamd_md_buf_append(b, bytes, 2);
    } else if (cp < 0x10000u) {
        bytes[0] = (char)(0xe0u | (cp >> 12));
        bytes[1] = (char)(0x80u | ((cp >> 6) & 0x3fu));
        bytes[2] = (char)(0x80u | (cp & 0x3fu));
        (void)yamd_md_buf_append(b, bytes, 3);
    } else {
        bytes[0] = (char)(0xf0u | (cp >> 18));
        bytes[1] = (char)(0x80u | ((cp >> 12) & 0x3fu));
        bytes[2] = (char)(0x80u | ((cp >> 6) & 0x3fu));
        bytes[3] = (char)(0x80u | (cp & 0x3fu));
        (void)yamd_md_buf_append(b, bytes, 4);
    }
}

static int html_named_entity(const char *name, size_t len, unsigned *cp) {
    static const struct {
        const char *name;
        unsigned cp;
    } k_entities[] = {
        {"amp", '&'},     {"lt", '<'},      {"gt", '>'},      {"quot", '"'},
        {"apos", '\''},   {"nbsp", ' '},    {"mdash", 0x2014}, {"ndash", 0x2013},
        {"hellip", 0x2026}, {"copy", 0xa9}, {"reg", 0xae},    {"trade", 0x2122},
        {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201c}, {"rdquo", 0x201d},
        {"laquo", 0xab},  {"raquo", 0xbb},  {"times", 0xd7},  {"divide", 0xf7},
        {"deg", 0xb0},    {"plusmn", 0xb1}, {"middot", 0xb7}, {"bull", 0x2022},
        {"euro", 0x20ac}, {"pound", 0xa3},  {"yen", 0xa5},    {"cent", 0xa2},
        {"sect", 0xa7},   {"para", 0xb6},   {"larr", 0x2190}, {"rarr", 0x2192},
        {"uarr", 0x2191}, {"darr", 0x2193}, {"harr", 0x2194}, {"shy", 0xad},
        {"ensp", ' '},    {"emsp", ' '},    {"thinsp", ' '},  {"zwnj", 0x200c},
        {"zwj", 0x200d},  {"minus", 0x2212}, {"le", 0x2264},  {"ge", 0x2265},
        {"ne", 0x2260},   {"infin", 0x221e}, {"larr", 0x2190},
    };
    size_t i;
    for (i = 0; i < sizeof k_entities / sizeof k_entities[0]; i++) {
        if (strlen(k_entities[i].name) == len && strncmp(k_entities[i].name, name, len) == 0) {
            *cp = k_entities[i].cp;
            return 1;
        }
    }
    return 0;
}

/* Decodes entities in `s[0..len)` into `out`; returns 1 unless out of memory. */
static int html_decode(const char *s, size_t len, yamd_md_buf *out) {
    size_t i = 0;
    while (i < len) {
        if (s[i] == '&') {
            size_t j = i + 1;
            unsigned cp = 0;
            int ok = 0;
            if (j < len && s[j] == '#') {
                int base = 10;
                size_t k = j + 1;
                j++;
                if (j < len && (s[j] == 'x' || s[j] == 'X')) {
                    base = 16;
                    j++;
                    k = j;
                }
                while (k < len && k - j < 8 && !ok) {
                    int d = -1;
                    unsigned char c = (unsigned char)s[k];
                    if (c >= '0' && c <= '9') d = c - '0';
                    else if (base == 16 && c >= 'a' && c <= 'f') d = c - 'a' + 10;
                    else if (base == 16 && c >= 'A' && c <= 'F') d = c - 'A' + 10;
                    if (d < 0) break;
                    cp = cp * (unsigned)base + (unsigned)d;
                    k++;
                    if (k < len && s[k] == ';') ok = 1;
                }
                if (ok) {
                    html_put_utf8(out, cp);
                    i = k + 1;
                    continue;
                }
            } else {
                size_t k = j;
                while (k < len && k - j < 24 && ((s[k] >= 'a' && s[k] <= 'z') ||
                                                 (s[k] >= 'A' && s[k] <= 'Z') ||
                                                 (s[k] >= '0' && s[k] <= '9')))
                    k++;
                if (k < len && s[k] == ';' && html_named_entity(s + j, k - j, &cp)) {
                    html_put_utf8(out, cp);
                    i = k + 1;
                    continue;
                }
            }
        }
        (void)yamd_md_buf_append(out, s + i, 1);
        i++;
    }
    return 1;
}

static hnode *html_new_node(hctx *ctx, int is_text) {
    hnode *n;
    if (ctx->nodes >= HTML_MAX_NODES) return NULL;
    n = (hnode *)calloc(1, sizeof *n);
    if (!n) return NULL;
    n->is_text = is_text;
    ctx->nodes++;
    return n;
}

static void html_append_child(hnode *parent, hnode *child) {
    child->parent = parent;
    if (parent->last) {
        parent->last->next = child;
        parent->last = child;
    } else {
        parent->first = parent->last = child;
    }
}

static void html_add_text(hctx *ctx, hnode *parent, const char *s, size_t len, int decode) {
    hnode *n;
    yamd_md_buf buf;
    if (len == 0) return;
    n = html_new_node(ctx, 1);
    if (!n) return;
    yamd_md_buf_init(&buf);
    if (decode)
        (void)html_decode(s, len, &buf);
    else
        (void)yamd_md_buf_append(&buf, s, len);
    n->text = buf.data ? buf.data : html_strndup("", 0);
    n->text_len = buf.len;
    if (!n->text) {
        yamd_md_buf_free(&buf);
        free(n);
        return;
    }
    buf.data = NULL;
    yamd_md_buf_free(&buf);
    html_append_child(parent, n);
}

static void html_set_attr(hnode *n, const char *name, const char *val) {
    char **slot = NULL;
    if (strcmp(name, "href") == 0) slot = &n->href;
    else if (strcmp(name, "src") == 0) slot = &n->src;
    else if (strcmp(name, "alt") == 0) slot = &n->alt;
    else if (strcmp(name, "title") == 0) slot = &n->title;
    else if (strcmp(name, "style") == 0) slot = &n->style;
    else if (strcmp(name, "class") == 0) slot = &n->klass;
    else if (strcmp(name, "start") == 0) {
        int v = atoi(val);
        if (v > 0) n->start = v;
        return;
    }
    if (!slot) return;
    free(*slot);
    *slot = html_strndup(val, strlen(val));
}

static int html_skip_to_close(const char *s, size_t len, size_t *pos, const char *tag) {
    char pat[96];
    size_t hit;
    snprintf(pat, sizeof pat, "</%s", tag);
    hit = html_find_ci(s, len, *pos, pat);
    if (hit == (size_t)-1) {
        *pos = len;
        return 0;
    }
    while (hit < len && s[hit] != '>') hit++;
    *pos = hit < len ? hit + 1 : len;
    return 1;
}

static void html_parse(hctx *ctx, const char *s, size_t len) {
    size_t pos = 0;
    while (pos < len) {
        hnode *parent, *node;
        if (s[pos] != '<') {
            size_t start = pos;
            while (pos < len && s[pos] != '<') pos++;
            parent = ctx->depth > 0 ? ctx->stack[ctx->depth - 1] : ctx->root;
            html_add_text(ctx, parent, s + start, pos - start, 1);
            continue;
        }
        if (pos + 4 <= len && strncmp(s + pos, "<!--", 4) == 0) {
            size_t end = pos + 4;
            while (end + 2 < len && !(s[end] == '-' && s[end + 1] == '-' && s[end + 2] == '>'))
                end++;
            pos = end + 2 < len ? end + 3 : len;
            continue;
        }
        if (pos + 9 <= len && strncmp(s + pos, "<![CDATA[", 9) == 0) {
            size_t end = pos + 9;
            parent = ctx->depth > 0 ? ctx->stack[ctx->depth - 1] : ctx->root;
            while (end + 2 < len && !(s[end] == ']' && s[end + 1] == ']' && s[end + 2] == '>'))
                end++;
            html_add_text(ctx, parent, s + pos + 9, end - (pos + 9), 0);
            pos = end + 2 < len ? end + 3 : len;
            continue;
        }
        if (pos + 1 < len && (s[pos + 1] == '!' || s[pos + 1] == '?')) {
            while (pos < len && s[pos] != '>') pos++;
            if (pos < len) pos++;
            continue;
        }
        if (pos + 1 < len && s[pos + 1] == '/') {
            size_t start = pos + 2, end;
            char name[64];
            size_t nlen;
            while (start < len && html_is_space((unsigned char)s[start])) start++;
            end = start;
            while (end < len && !html_is_space((unsigned char)s[end]) && s[end] != '>') end++;
            nlen = end - start;
            if (nlen >= sizeof name) nlen = sizeof name - 1;
            {
                size_t i;
                for (i = 0; i < nlen; i++) {
                    unsigned char c = (unsigned char)s[start + i];
                    if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
                    name[i] = (char)c;
                }
                name[nlen] = '\0';
            }
            while (end < len && s[end] != '>') end++;
            pos = end < len ? end + 1 : len;
            if (nlen) {
                int i;
                for (i = ctx->depth - 1; i >= 0; i--) {
                    if (ctx->stack[i]->tag && strcmp(ctx->stack[i]->tag, name) == 0) {
                        ctx->depth = i;
                        break;
                    }
                }
            }
            continue;
        }
        if (pos + 1 >= len ||
            !((s[pos + 1] >= 'a' && s[pos + 1] <= 'z') ||
              (s[pos + 1] >= 'A' && s[pos + 1] <= 'Z'))) {
            parent = ctx->depth > 0 ? ctx->stack[ctx->depth - 1] : ctx->root;
            html_add_text(ctx, parent, s + pos, 1, 0);
            pos++;
            continue;
        }
        {
            size_t p = pos + 1, name_start, name_end;
            char tag[64];
            size_t tlen;
            int self_close = 0, i;
            while (p < len && html_is_space((unsigned char)s[p])) p++;
            name_start = p;
            while (p < len && !html_is_space((unsigned char)s[p]) && s[p] != '>' && s[p] != '/')
                p++;
            name_end = p;
            tlen = name_end - name_start;
            if (tlen >= sizeof tag) tlen = sizeof tag - 1;
            for (i = 0; i < (int)tlen; i++) {
                unsigned char c = (unsigned char)s[name_start + (size_t)i];
                if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
                tag[i] = (char)c;
            }
            tag[tlen] = '\0';
            node = html_new_node(ctx, 0);
            if (node) node->tag = html_strndup(tag, tlen);
            if (!node || !node->tag) {
                if (node) html_free_node(node);
                return;
            }
            while (p < len) {
                char aname[32];
                size_t alen = 0, astart;
                while (p < len && html_is_space((unsigned char)s[p])) p++;
                if (p >= len) break;
                if (s[p] == '>') {
                    p++;
                    break;
                }
                if (s[p] == '/') {
                    self_close = 1;
                    p++;
                    if (p < len && s[p] == '>') {
                        p++;
                        break;
                    }
                    continue;
                }
                astart = p;
                while (p < len && !html_is_space((unsigned char)s[p]) && s[p] != '=' && s[p] != '>' &&
                       s[p] != '/')
                    p++;
                alen = p - astart;
                if (alen >= sizeof aname) alen = sizeof aname - 1;
                for (i = 0; i < (int)alen; i++) {
                    unsigned char c = (unsigned char)s[astart + (size_t)i];
                    if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32);
                    aname[i] = (char)c;
                }
                aname[alen] = '\0';
                while (p < len && html_is_space((unsigned char)s[p])) p++;
                if (p < len && s[p] == '=') {
                    size_t vstart, vend;
                    yamd_md_buf dec;
                    p++;
                    while (p < len && html_is_space((unsigned char)s[p])) p++;
                    if (p < len && (s[p] == '"' || s[p] == '\'')) {
                        char q = s[p++];
                        vstart = p;
                        while (p < len && s[p] != q) p++;
                        vend = p;
                        if (p < len) p++;
                    } else {
                        vstart = p;
                        while (p < len && !html_is_space((unsigned char)s[p]) && s[p] != '>') p++;
                        vend = p;
                    }
                    yamd_md_buf_init(&dec);
                    (void)html_decode(s + vstart, vend - vstart, &dec);
                    if (alen) html_set_attr(node, aname, dec.data ? dec.data : "");
                    yamd_md_buf_free(&dec);
                } else if (alen == 0) {
                    p++;
                }
            }
            pos = p;
            if (strcmp(tag, "script") == 0 || strcmp(tag, "style") == 0 ||
                strcmp(tag, "head") == 0 || strcmp(tag, "noscript") == 0 ||
                strcmp(tag, "template") == 0 || strcmp(tag, "title") == 0 ||
                strcmp(tag, "svg") == 0) {
                html_free_node(node);
                if (!self_close) (void)html_skip_to_close(s, len, &pos, tag);
                continue;
            }
            if (strcmp(tag, "p") == 0 || strcmp(tag, "li") == 0 || strcmp(tag, "tr") == 0 ||
                strcmp(tag, "td") == 0 || strcmp(tag, "th") == 0) {
                int j;
                for (j = ctx->depth - 1; j >= 0; j--) {
                    if (strcmp(ctx->stack[j]->tag, tag) == 0) {
                        ctx->depth = j;
                        break;
                    }
                    if ((strcmp(tag, "td") == 0 || strcmp(tag, "th") == 0) &&
                        (strcmp(ctx->stack[j]->tag, "td") == 0 ||
                         strcmp(ctx->stack[j]->tag, "th") == 0)) {
                        ctx->depth = j;
                        break;
                    }
                    if (strcmp(ctx->stack[j]->tag, "ul") == 0 ||
                        strcmp(ctx->stack[j]->tag, "ol") == 0)
                        break;
                }
            }
            parent = ctx->depth > 0 ? ctx->stack[ctx->depth - 1] : ctx->root;
            html_append_child(parent, node);
            if (!self_close && strcmp(tag, "br") != 0 && strcmp(tag, "hr") != 0 &&
                strcmp(tag, "img") != 0 && strcmp(tag, "meta") != 0 &&
                strcmp(tag, "link") != 0 && strcmp(tag, "input") != 0 &&
                strcmp(tag, "area") != 0 && strcmp(tag, "base") != 0 &&
                strcmp(tag, "col") != 0 && strcmp(tag, "embed") != 0 &&
                strcmp(tag, "param") != 0 && strcmp(tag, "source") != 0 &&
                strcmp(tag, "track") != 0 && strcmp(tag, "wbr") != 0) {
                if (ctx->depth < HTML_MAX_DEPTH)
                    ctx->stack[ctx->depth++] = node;
            }
        }
    }
}

/* ---- Markdown emission -------------------------------------------------- */

static void md_trim_right(yamd_md_buf *b) {
    while (b->len > 0 && (b->data[b->len - 1] == ' ' || b->data[b->len - 1] == '\t' ||
                          b->data[b->len - 1] == '\r' || b->data[b->len - 1] == '\n'))
        b->len--;
    if (b->data) b->data[b->len] = '\0';
}

static void md_ensure_blank(yamd_md_buf *out) {
    size_t newlines = 0;
    if (!out || out->len == 0) return;
    md_trim_right(out);
    while (out->len > newlines && out->data[out->len - 1 - newlines] == '\n' && newlines < 2)
        newlines++;
    while (newlines < 2) {
        (void)yamd_md_buf_append(out, "\n", 1);
        newlines++;
    }
}

static void md_append_block(yamd_md_buf *out, const char *s, size_t len) {
    size_t i = 0;
    if (!s || len == 0) return;
    while (i < len && html_is_space((unsigned char)s[i])) i++;
    while (len > i && html_is_space((unsigned char)s[len - 1])) len--;
    if (len <= i) return;
    md_ensure_blank(out);
    (void)yamd_md_buf_append(out, s + i, len - i);
    (void)yamd_md_buf_append(out, "\n", 1);
    (void)yamd_md_buf_append(out, "\n", 1);
}

static void md_append_space(yamd_md_buf *out) {
    if (!out || !out->data || out->len == 0) return;
    if (out->data[out->len - 1] == ' ' || out->data[out->len - 1] == '\n') return;
    (void)yamd_md_buf_append(out, " ", 1);
}

static void md_append_collapsed(yamd_md_buf *out, const char *s, size_t len) {
    size_t i = 0;
    if (!s || len == 0) return;
    while (i < len) {
        if (html_is_space((unsigned char)s[i])) {
            while (i < len && html_is_space((unsigned char)s[i])) i++;
            md_append_space(out);
        } else {
            size_t start = i;
            while (i < len && !html_is_space((unsigned char)s[i])) i++;
            (void)yamd_md_buf_append(out, s + start, i - start);
        }
    }
}

static void html_render_inline(const hnode *n, yamd_md_buf *out);
static void html_render_flow(const hnode *node, yamd_md_buf *out);

static void html_render_inline_children(const hnode *n, yamd_md_buf *out) {
    const hnode *c;
    for (c = n ? n->first : NULL; c; c = c->next) html_render_inline(c, out);
}

static size_t html_raw_text(const hnode *n, yamd_md_buf *out) {
    const hnode *c;
    if (!n) return 0;
    if (n->is_text) {
        if (n->text && n->text_len) {
            (void)yamd_md_buf_append(out, n->text, n->text_len);
            return n->text_len;
        }
        return 0;
    }
    if (n->tag && strcmp(n->tag, "br") == 0) {
        (void)yamd_md_buf_append(out, "\n", 1);
        return 1;
    }
    {
        size_t total = 0;
        for (c = n->first; c; c = c->next) total += html_raw_text(c, out);
        return total;
    }
}

static void md_append_code_span(yamd_md_buf *out, const char *s, size_t len) {
    size_t i, max_run = 0, run = 0, fence, k;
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
    if (len > 0 && (s[0] == '`' || s[len - 1] == '`' || s[0] == ' ' || s[len - 1] == ' '))
        (void)yamd_md_buf_append(out, " ", 1);
    (void)yamd_md_buf_append(out, s, len);
    if (len > 0 && (s[0] == '`' || s[len - 1] == '`' || s[0] == ' ' || s[len - 1] == ' '))
        (void)yamd_md_buf_append(out, " ", 1);
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
}

static void html_wrap_inline(const hnode *n, yamd_md_buf *out, const char *open, const char *close) {
    yamd_md_buf inner;
    size_t len;
    yamd_md_buf_init(&inner);
    html_render_inline_children(n, &inner);
    len = inner.len;
    while (len > 0 && html_is_space((unsigned char)inner.data[len - 1])) len--;
    {
        size_t start = 0;
        while (start < len && html_is_space((unsigned char)inner.data[start])) start++;
        if (start < len) {
            if (start > 0) md_append_space(out);
            (void)yamd_md_buf_puts(out, open);
            (void)yamd_md_buf_append(out, inner.data + start, len - start);
            (void)yamd_md_buf_puts(out, close);
            if (len < inner.len) md_append_space(out);
        }
    }
    yamd_md_buf_free(&inner);
}

static int html_url_ok(const char *url) {
    return url && url[0] && yamd_export_url_safe(url);
}

static void html_render_inline(const hnode *n, yamd_md_buf *out) {
    const char *tag;
    if (!n) return;
    if (n->is_text) {
        md_append_collapsed(out, n->text, n->text_len);
        return;
    }
    tag = n->tag ? n->tag : "";
    if (strcmp(tag, "br") == 0) {
        (void)yamd_md_buf_puts(out, "  \n");
    } else if (strcmp(tag, "img") == 0) {
        const char *alt = n->alt ? n->alt : n->title ? n->title : "";
        if (html_url_ok(n->src)) {
            (void)yamd_md_buf_puts(out, "![");
            for (; *alt; alt++) {
                if (*alt == ']' || *alt == '[' || *alt == '\\')
                    (void)yamd_md_buf_append(out, "\\", 1);
                (void)yamd_md_buf_append(out, alt, 1);
            }
            (void)yamd_md_buf_puts(out, "](");
            yamd_md_buf_puts(out, n->src);
            (void)yamd_md_buf_append(out, ")", 1);
        } else {
            (void)yamd_md_buf_puts(out, "[Image");
            if (alt[0]) {
                (void)yamd_md_buf_puts(out, ": ");
                (void)yamd_md_buf_puts(out, alt);
            }
            (void)yamd_md_buf_append(out, "]", 1);
        }
    } else if (strcmp(tag, "a") == 0) {
        yamd_md_buf inner;
        size_t len;
        yamd_md_buf_init(&inner);
        html_render_inline_children(n, &inner);
        len = inner.len;
        while (len > 0 && html_is_space((unsigned char)inner.data[len - 1])) len--;
        if (html_url_ok(n->href) && len > 0) {
            (void)yamd_md_buf_append(out, "[", 1);
            (void)yamd_md_buf_append(out, inner.data ? inner.data : "", len);
            (void)yamd_md_buf_puts(out, "](");
            (void)yamd_md_buf_puts(out, n->href);
            (void)yamd_md_buf_append(out, ")", 1);
        } else if (len > 0) {
            (void)yamd_md_buf_append(out, inner.data, len);
        }
        yamd_md_buf_free(&inner);
    } else if (strcmp(tag, "strong") == 0 || strcmp(tag, "b") == 0) {
        html_wrap_inline(n, out, "**", "**");
    } else if (strcmp(tag, "em") == 0 || strcmp(tag, "i") == 0) {
        html_wrap_inline(n, out, "*", "*");
    } else if (strcmp(tag, "del") == 0 || strcmp(tag, "s") == 0 ||
               strcmp(tag, "strike") == 0) {
        html_wrap_inline(n, out, "~~", "~~");
    } else if (strcmp(tag, "mark") == 0) {
        html_wrap_inline(n, out, "==", "==");
    } else if (strcmp(tag, "sub") == 0) {
        html_wrap_inline(n, out, "~", "~");
    } else if (strcmp(tag, "sup") == 0) {
        html_wrap_inline(n, out, "^", "^");
    } else if (strcmp(tag, "code") == 0) {
        yamd_md_buf raw;
        yamd_md_buf_init(&raw);
        (void)html_raw_text(n, &raw);
        if (n->klass && strstr(n->klass, "math")) {
            size_t len = raw.len, st = 0;
            while (len > 0 && html_is_space((unsigned char)raw.data[len - 1])) len--;
            while (st < len && html_is_space((unsigned char)raw.data[st])) st++;
            (void)yamd_md_buf_append(out, "$", 1);
            (void)yamd_md_buf_append(out, raw.data ? raw.data + st : "", len - st);
            (void)yamd_md_buf_append(out, "$", 1);
        } else {
            md_append_code_span(out, raw.data ? raw.data : "", raw.len);
        }
        yamd_md_buf_free(&raw);
    } else {
        html_render_inline_children(n, out);
    }
}

static int html_tag_is(const hnode *n, const char *tag) {
    return n && !n->is_text && n->tag && strcmp(n->tag, tag) == 0;
}

static int html_is_block_tag(const char *tag) {
    static const char *const k_blocks[] = {
        "html", "body", "div", "section", "article", "main", "header", "footer", "nav",
        "aside", "figure", "figcaption", "p", "h1", "h2", "h3", "h4", "h5", "h6",
        "ul", "ol", "li", "blockquote", "pre", "table", "thead", "tbody", "tfoot", "tr",
        "td", "th", "hr", "form", "fieldset", "address", "dl", "dt", "dd", "center",
        "details", "summary"};
    size_t i;
    if (!tag) return 0;
    for (i = 0; i < sizeof k_blocks / sizeof k_blocks[0]; i++)
        if (strcmp(tag, k_blocks[i]) == 0) return 1;
    return 0;
}

static size_t html_max_backticks(const char *s, size_t len) {
    size_t i, run = 0, max_run = 0;
    for (i = 0; i < len; i++) {
        if (s[i] == '`') {
            run++;
            if (run > max_run) max_run = run;
        } else {
            run = 0;
        }
    }
    return max_run;
}

static void md_fence(yamd_md_buf *out, const char *lit, size_t len, const char *lang) {
    size_t fence = html_max_backticks(lit, len) + 1;
    size_t k;
    if (fence < 3) fence = 3;
    md_ensure_blank(out);
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
    if (lang && lang[0]) {
        (void)yamd_md_buf_puts(out, lang);
    }
    (void)yamd_md_buf_append(out, "\n", 1);
    if (lit && len) (void)yamd_md_buf_append(out, lit, len);
    if (len == 0 || lit[len - 1] != '\n') (void)yamd_md_buf_append(out, "\n", 1);
    for (k = 0; k < fence; k++) (void)yamd_md_buf_append(out, "`", 1);
    (void)yamd_md_buf_puts(out, "\n\n");
}

static const char *html_class_lang(const hnode *n, char *buf, size_t cap) {
    const char *c;
    if (!n) return NULL;
    for (c = n->klass; c && *c;) {
        const char *start = c;
        while (*c && !html_is_space((unsigned char)*c)) c++;
        {
            size_t len = (size_t)(c - start);
            if (len > 9 && strncmp(start, "language-", 9) == 0) {
                size_t take = len - 9;
                if (take >= cap) take = cap - 1;
                memcpy(buf, start + 9, take);
                buf[take] = '\0';
                return buf;
            }
            if (len > 5 && strncmp(start, "lang-", 5) == 0) {
                size_t take = len - 5;
                if (take >= cap) take = cap - 1;
                memcpy(buf, start + 5, take);
                buf[take] = '\0';
                return buf;
            }
        }
        while (*c && html_is_space((unsigned char)*c)) c++;
    }
    if (n->klass && (strcmp(n->klass, "mermaid") == 0)) return "mermaid";
    if (n->klass && (strcmp(n->klass, "html") == 0)) return "html";
    return NULL;
}

static void html_render_pre(const hnode *pre, yamd_md_buf *out) {
    yamd_md_buf raw;
    char langbuf[48];
    const char *lang = NULL;
    const hnode *c;
    yamd_md_buf_init(&raw);
    (void)html_raw_text(pre, &raw);
    lang = html_class_lang(pre, langbuf, sizeof langbuf);
    if (!lang) {
        for (c = pre->first; c; c = c->next) {
            if (!c->is_text) {
                lang = html_class_lang(c, langbuf, sizeof langbuf);
                if (lang) break;
            }
        }
    }
    md_fence(out, raw.data ? raw.data : "", raw.len, lang ? lang : "");
    yamd_md_buf_free(&raw);
}

static void md_prefix_lines(yamd_md_buf *out, const char *s, size_t len, const char *prefix,
                            const char *cont) {
    size_t start = 0;
    while (start <= len) {
        size_t end = start;
        while (end < len && s[end] != '\n') end++;
        if (end > start) {
            (void)yamd_md_buf_puts(out, prefix);
            (void)yamd_md_buf_append(out, s + start, end - start);
        } else {
            (void)yamd_md_buf_puts(out, cont);
        }
        (void)yamd_md_buf_append(out, "\n", 1);
        if (end >= len) break;
        start = end + 1;
    }
}

static void html_render_block(const hnode *n, yamd_md_buf *out);

static void html_render_list(const hnode *list, int indent, yamd_md_buf *out) {
    int ordered = html_tag_is(list, "ol");
    int num = list->start > 0 ? list->start : 1;
    const hnode *item;
    for (item = list->first; item; item = item->next) {
        char marker[32];
        size_t mlen, i;
        yamd_md_buf inner;
        if (!html_tag_is(item, "li")) continue;
        if (ordered) snprintf(marker, sizeof marker, "%d. ", num++);
        else snprintf(marker, sizeof marker, "%s", "- ");
        mlen = strlen(marker);
        yamd_md_buf_init(&inner);
        {
            const hnode *c;
            yamd_md_buf acc;
            yamd_md_buf_init(&acc);
            for (c = item->first; c; c = c->next) {
                if (!c->is_text && html_is_block_tag(c->tag) &&
                    !html_tag_is(c, "ul") && !html_tag_is(c, "ol")) {
                    yamd_md_buf tmp;
                    yamd_md_buf_init(&tmp);
                    html_render_inline_children(c, &tmp);
                    while (tmp.len > 0 && html_is_space((unsigned char)tmp.data[tmp.len - 1]))
                        tmp.len--;
                    if (tmp.len > 0) {
                        if (acc.len > 0) md_append_space(&acc);
                        (void)yamd_md_buf_append(&acc, tmp.data ? tmp.data : "", tmp.len);
                    }
                    yamd_md_buf_free(&tmp);
                } else if (c->is_text || (!html_is_block_tag(c->tag) &&
                                          !html_tag_is(c, "ul") && !html_tag_is(c, "ol"))) {
                    html_render_inline(c, &acc);
                }
            }
            while (acc.len > 0 && html_is_space((unsigned char)acc.data[acc.len - 1]))
                acc.len--;
            if (acc.data) acc.data[acc.len] = '\0';
            (void)yamd_md_buf_append(&inner, acc.data ? acc.data : "", acc.len);
            yamd_md_buf_free(&acc);
        }
        for (i = 0; i < (size_t)indent; i++) (void)yamd_md_buf_append(out, " ", 1);
        (void)yamd_md_buf_puts(out, marker);
        {
            size_t start = 0, len = inner.data ? inner.len : 0;
            const char *s = inner.data ? inner.data : "";
            int first_line = 1;
            while (start <= len) {
                size_t end = start;
                while (end < len && s[end] != '\n') end++;
                if (!first_line) {
                    for (i = 0; i < (size_t)indent + mlen; i++)
                        (void)yamd_md_buf_append(out, " ", 1);
                }
                (void)yamd_md_buf_append(out, s + start, end - start);
                (void)yamd_md_buf_append(out, "\n", 1);
                first_line = 0;
                if (end >= len) break;
                start = end + 1;
            }
        }
        yamd_md_buf_free(&inner);
        {
            const hnode *c;
            for (c = item->first; c; c = c->next) {
                if (html_tag_is(c, "ul") || html_tag_is(c, "ol")) {
                    html_render_list(c, indent + (int)mlen, out);
                }
            }
        }
    }
}

static void html_render_table_cell(const hnode *cell, yamd_md_buf *out) {
    yamd_md_buf tmp;
    size_t i;
    yamd_md_buf_init(&tmp);
    html_render_inline_children(cell, &tmp);
    while (tmp.len > 0 && html_is_space((unsigned char)tmp.data[tmp.len - 1])) tmp.len--;
    for (i = 0; i < tmp.len; i++) {
        char ch = tmp.data[i];
        if (ch == '|') (void)yamd_md_buf_puts(out, "\\|");
        else if (ch == '\n') (void)yamd_md_buf_puts(out, "<br>");
        else (void)yamd_md_buf_append(out, &ch, 1);
    }
    yamd_md_buf_free(&tmp);
}

static int html_cell_align(const hnode *cell) {
    const char *style = cell && cell->style ? cell->style : "";
    if (strstr(style, "text-align:center") || strstr(style, "text-align: center")) return 2;
    if (strstr(style, "text-align:right") || strstr(style, "text-align: right")) return 3;
    if (strstr(style, "text-align:left") || strstr(style, "text-align: left")) return 1;
    return 0;
}

typedef struct htabrow {
    const hnode *tr;
    struct htabrow *next;
} htabrow;

static void html_collect_rows(const hnode *n, htabrow **head, htabrow **tail) {
    const hnode *c;
    for (c = n ? n->first : NULL; c; c = c->next) {
        if (html_tag_is(c, "tr")) {
            htabrow *row = (htabrow *)calloc(1, sizeof *row);
            if (row) {
                row->tr = c;
                if (*tail) (*tail)->next = row;
                else *head = row;
                *tail = row;
            }
        } else if (!c->is_text &&
                   (html_tag_is(c, "thead") || html_tag_is(c, "tbody") ||
                    html_tag_is(c, "tfoot"))) {
            html_collect_rows(c, head, tail);
        }
    }
}

static void html_render_table(const hnode *table, yamd_md_buf *out) {
    htabrow *head = NULL, *tail = NULL, *row;
    int col_count = 0, r = 0;
    int *aligns = NULL;
    size_t i;
    html_collect_rows(table, &head, &tail);
    for (row = head; row; row = row->next) {
        const hnode *c;
        int n = 0;
        for (c = row->tr->first; c; c = c->next)
            if (html_tag_is(c, "td") || html_tag_is(c, "th")) n++;
        if (n > col_count) col_count = n;
    }
    if (col_count <= 0) {
        while (head) {
            row = head->next;
            free(head);
            head = row;
        }
        return;
    }
    aligns = (int *)calloc((size_t)col_count, sizeof *aligns);
    if (!aligns) {
        while (head) {
            row = head->next;
            free(head);
            head = row;
        }
        return;
    }
    md_ensure_blank(out);
    for (row = head; row; row = row->next) {
        const hnode *c;
        int col = 0;
        if (r == 0) {
            for (c = row->tr->first; c && col < col_count; c = c->next) {
                if (!html_tag_is(c, "td") && !html_tag_is(c, "th")) continue;
                aligns[col] = html_cell_align(c);
                col++;
            }
        }
        (void)yamd_md_buf_puts(out, "|");
        col = 0;
        for (c = row->tr->first; c && col < col_count; c = c->next) {
            if (!html_tag_is(c, "td") && !html_tag_is(c, "th")) continue;
            (void)yamd_md_buf_append(out, " ", 1);
            html_render_table_cell(c, out);
            (void)yamd_md_buf_puts(out, " |");
            col++;
        }
        while (col < col_count) {
            (void)yamd_md_buf_puts(out, "  |");
            col++;
        }
        (void)yamd_md_buf_append(out, "\n", 1);
        if (r == 0) {
            (void)yamd_md_buf_puts(out, "|");
            for (i = 0; i < (size_t)col_count; i++) {
                if (aligns[i] == 2) (void)yamd_md_buf_puts(out, " :---: |");
                else if (aligns[i] == 3) (void)yamd_md_buf_puts(out, " ---: |");
                else if (aligns[i] == 1) (void)yamd_md_buf_puts(out, " :--- |");
                else (void)yamd_md_buf_puts(out, " --- |");
            }
            (void)yamd_md_buf_append(out, "\n", 1);
        }
        r++;
    }
    (void)yamd_md_buf_append(out, "\n", 1);
    free(aligns);
    while (head) {
        row = head->next;
        free(head);
        head = row;
    }
}

static void html_render_block(const hnode *n, yamd_md_buf *out) {
    const char *tag = n && !n->is_text && n->tag ? n->tag : "";
    if (strcmp(tag, "hr") == 0) {
        md_append_block(out, "---", 3);
    } else if (strcmp(tag, "pre") == 0) {
        html_render_pre(n, out);
    } else if (strcmp(tag, "ul") == 0 || strcmp(tag, "ol") == 0) {
        md_ensure_blank(out);
        html_render_list(n, 0, out);
        (void)yamd_md_buf_append(out, "\n", 1);
    } else if (strcmp(tag, "table") == 0) {
        html_render_table(n, out);
    } else if (strcmp(tag, "blockquote") == 0) {
        yamd_md_buf inner;
        yamd_md_buf_init(&inner);
        html_render_flow(n, &inner);
        while (inner.len > 0 && html_is_space((unsigned char)inner.data[inner.len - 1]))
            inner.len--;
        if (inner.len > 0) {
            md_ensure_blank(out);
            md_prefix_lines(out, inner.data, inner.len, "> ", ">");
            (void)yamd_md_buf_append(out, "\n", 1);
        }
        yamd_md_buf_free(&inner);
    } else if (tag[0] == 'h' && tag[1] >= '1' && tag[1] <= '6' && tag[2] == '\0') {
        yamd_md_buf inner;
        int level = tag[1] - '0', k;
        yamd_md_buf_init(&inner);
        html_render_inline_children(n, &inner);
        while (inner.len > 0 && html_is_space((unsigned char)inner.data[inner.len - 1]))
            inner.len--;
        if (inner.len > 0) {
            md_ensure_blank(out);
            for (k = 0; k < level; k++) (void)yamd_md_buf_append(out, "#", 1);
            (void)yamd_md_buf_append(out, " ", 1);
            (void)yamd_md_buf_append(out, inner.data, inner.len);
            (void)yamd_md_buf_puts(out, "\n\n");
        }
        yamd_md_buf_free(&inner);
    } else if (strcmp(tag, "div") == 0 && n->klass && strstr(n->klass, "math")) {
        yamd_md_buf raw;
        size_t len, st = 0;
        yamd_md_buf_init(&raw);
        (void)html_raw_text(n, &raw);
        len = raw.len;
        while (len > 0 && html_is_space((unsigned char)raw.data[len - 1])) len--;
        while (st < len && html_is_space((unsigned char)raw.data[st])) st++;
        if (st < len) {
            md_ensure_blank(out);
            (void)yamd_md_buf_puts(out, "$$\n");
            (void)yamd_md_buf_append(out, raw.data + st, len - st);
            (void)yamd_md_buf_puts(out, "\n$$\n\n");
        }
        yamd_md_buf_free(&raw);
    } else if (strcmp(tag, "p") == 0 || html_is_block_tag(tag)) {
        html_render_flow(n, out);
    } else {
        yamd_md_buf inner;
        yamd_md_buf_init(&inner);
        html_render_inline(n, &inner);
        md_append_block(out, inner.data, inner.len);
        yamd_md_buf_free(&inner);
    }
}

static void html_render_flow(const hnode *node, yamd_md_buf *out) {
    const hnode *c;
    yamd_md_buf acc;
    yamd_md_buf_init(&acc);
    for (c = node ? node->first : NULL; c; c = c->next) {
        if (!c->is_text && html_is_block_tag(c->tag)) {
            if (acc.len > 0) {
                md_append_block(out, acc.data, acc.len);
                acc.len = 0;
                if (acc.data) acc.data[0] = '\0';
            }
            html_render_block(c, out);
        } else {
            html_render_inline(c, &acc);
        }
    }
    if (acc.len > 0) md_append_block(out, acc.data, acc.len);
    yamd_md_buf_free(&acc);
}

static hnode *html_find_tag(const hnode *n, const char *tag) {
    const hnode *c;
    if (!n || n->is_text) return NULL;
    if (n->tag && strcmp(n->tag, tag) == 0) return (hnode *)n;
    for (c = n->first; c; c = c->next) {
        hnode *hit = html_find_tag(c, tag);
        if (hit) return hit;
    }
    return NULL;
}

int yamd_import_html_to_markdown(const char *html, size_t len, char **out, size_t *out_len,
                                 char *err, size_t err_cap) {
    hctx ctx;
    hnode *body;
    yamd_md_buf md;
    char *empty;
    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (err && err_cap) err[0] = '\0';
    if (!out || !out_len || (!html && len > 0)) {
        html_error(err, err_cap, "invalid input");
        return 0;
    }
    memset(&ctx, 0, sizeof ctx);
    ctx.root = html_new_node(&ctx, 0);
    if (!ctx.root) {
        html_error(err, err_cap, "out of memory");
        return 0;
    }
    ctx.root->tag = html_strndup("#root", 5);
    if (!ctx.root->tag) {
        html_free_node(ctx.root);
        html_error(err, err_cap, "out of memory");
        return 0;
    }
    html_parse(&ctx, html ? html : "", len);
    yamd_md_buf_init(&md);
    body = html_find_tag(ctx.root, "body");
    if (body) html_render_flow(body, &md);
    else html_render_flow(ctx.root, &md);
    while (md.len > 0 && (html_is_space((unsigned char)md.data[md.len - 1]) || md.data[md.len - 1] == '\n'))
        md.len--;
    if (md.data) md.data[md.len] = '\0';
    if (md.len == 0) {
        yamd_md_buf_free(&md);
        empty = (char *)malloc(1);
        if (!empty) {
            html_free_node(ctx.root);
            html_error(err, err_cap, "out of memory");
            return 0;
        }
        empty[0] = '\0';
        *out = empty;
        *out_len = 0;
        html_free_node(ctx.root);
        return 1;
    }
    (void)yamd_md_buf_append(&md, "\n", 1);
    *out = md.data;
    *out_len = md.len;
    md.data = NULL;
    yamd_md_buf_free(&md);
    html_free_node(ctx.root);
    return 1;
}
