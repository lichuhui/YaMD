/* Inline parsing: emphasis, code spans, links, images, autolinks, raw HTML
 * and line breaks, following CommonMark 0.31.2's delimiter and bracket
 * algorithm. Ranges are mapped back to source offsets through the content
 * segments recorded by the block parser.
 */
#include "core/md_internal.h"

#include <string.h>

typedef struct md_delim md_delim;
typedef struct md_bracket md_bracket;

struct md_delim {
    yamd_md_node *node;
    char ch;
    int len;
    int orig_len;
    int can_open;
    int can_close;
    md_delim *prev;
    md_delim *next;
};

struct md_bracket {
    yamd_md_node *node;
    size_t label_start;
    int image;
    int active;
    md_delim *delim_bottom;
    md_bracket *prev;
};

typedef struct md_inline {
    md_parser *p;
    yamd_md_node *block;
    const char *text;
    size_t len;
    size_t base;
    const md_seg *segs;
    size_t seg_count;
    size_t pos;
    yamd_md_buf buf;
    size_t buf_start;
    md_delim *delims_first;
    md_delim *delims_last;
    md_bracket *brackets;
    int failed;
} md_inline;

static size_t md_map(const md_inline *c, size_t raw) {
    return md_raw_to_source(c->segs, c->seg_count, c->base + raw, c->base + c->len);
}

static yamd_md_node *md_new_inline(md_inline *c, yamd_md_type type, size_t start_raw,
                                   size_t end_raw) {
    yamd_md_node *node = md_node_new(c->p->doc, type, md_map(c, start_raw));
    if (!node) {
        c->failed = 1;
        return NULL;
    }
    node->end = md_map(c, end_raw);
    node->content_start = node->start;
    node->content_end = node->end;
    node->open = 0;
    md_node_append(c->block, node);
    return node;
}

static int md_set_literal(md_inline *c, yamd_md_node *node, const char *text, size_t len) {
    char *copy = md_arena_strndup(&c->p->doc->arena, text ? text : "", len);
    if (!copy) {
        c->failed = 1;
        return 0;
    }
    node->literal = copy;
    node->literal_len = len;
    return 1;
}

static int md_ctx_append(md_inline *c, const char *text, size_t len) {
    if (len == 0) return 1;
    if (c->buf.len == 0) c->buf_start = c->pos;
    if (!yamd_md_buf_append(&c->buf, text, len)) {
        c->failed = 1;
        return 0;
    }
    return 1;
}

static int md_ctx_putc(md_inline *c, char ch) {
    return md_ctx_append(c, &ch, 1);
}

static int md_flush_text(md_inline *c) {
    yamd_md_node *node;
    if (c->buf.len == 0) return 1;
    node = md_node_new(c->p->doc, YAMD_MD_TEXT, md_map(c, c->buf_start));
    if (!node) {
        c->failed = 1;
        return 0;
    }
    node->end = md_map(c, c->pos);
    node->content_start = node->start;
    node->content_end = node->end;
    node->open = 0;
    if (!md_set_literal(c, node, c->buf.data, c->buf.len)) return 0;
    md_node_append(c->block, node);
    c->buf.len = 0;
    return 1;
}

static unsigned int md_prev_cp(const char *text, size_t pos) {
    size_t i;
    unsigned int cp = '\n';
    if (pos == 0) return '\n';
    i = pos - 1;
    while (i > 0 && ((unsigned char)text[i] & 0xC0) == 0x80) i--;
    if (!md_utf8_decode(text + i, pos - i, &cp)) return '\n';
    return cp;
}

static unsigned int md_next_cp(const char *text, size_t len, size_t pos) {
    unsigned int cp = '\n';
    if (pos >= len) return '\n';
    if (!md_utf8_decode(text + pos, len - pos, &cp)) return '\n';
    return cp;
}

static int md_is_ws_cp(unsigned int cp) {
    return md_is_unicode_space(cp);
}

static int md_is_punct_cp(unsigned int cp) {
    return md_is_unicode_punct(cp);
}

static void md_delim_remove(md_inline *c, md_delim *d) {
    if (d->prev) d->prev->next = d->next;
    else c->delims_first = d->next;
    if (d->next) d->next->prev = d->prev;
    else c->delims_last = d->prev;
    d->prev = NULL;
    d->next = NULL;
}

static md_delim *md_delim_add(md_inline *c, yamd_md_node *node, char ch, int len, int can_open,
                              int can_close) {
    md_delim *d = (md_delim *)md_arena_alloc(&c->p->doc->arena, sizeof *d);
    if (!d) {
        c->failed = 1;
        return NULL;
    }
    d->node = node;
    d->ch = ch;
    d->len = len;
    d->orig_len = len;
    d->can_open = can_open;
    d->can_close = can_close;
    d->prev = c->delims_last;
    d->next = NULL;
    if (c->delims_last) c->delims_last->next = d;
    else c->delims_first = d;
    c->delims_last = d;
    return d;
}

static int md_handle_footnote_ref(md_inline *c) {
    size_t start = c->pos;
    size_t i = start + 2;
    size_t label_start = i;
    char *label;
    int number;
    yamd_md_node *node;
    while (i < c->len && c->text[i] != ']' && c->text[i] != '[' &&
           c->text[i] != '\n' && c->text[i] != ' ' && c->text[i] != '\t') {
        i++;
    }
    if (i >= c->len || c->text[i] != ']' || i == label_start) return 0;
    label = md_arena_strndup(&c->p->doc->arena, c->text + label_start, i - label_start);
    if (!label) return 0;
    number = md_footnote_number(c->p->doc, label);
    if (number == 0) return 0;
    if (!md_flush_text(c)) return 0;
    node = md_new_inline(c, YAMD_MD_FOOTNOTE_REF, start, i + 1);
    if (!node) return 0;
    node->label = label;
    node->label_len = i - label_start;
    node->level = number;
    c->pos = i + 1;
    return 1;
}

static int md_handle_math_inline(md_inline *c) {
    size_t start = c->pos;
    size_t i = start + 1;
    yamd_md_node *node;
    if (start + 1 >= c->len || c->text[start + 1] == '$') return 0;
    while (i < c->len) {
        if (c->text[i] == 92 && i + 1 < c->len) {
            i += 2;
            continue;
        }
        if (c->text[i] == '$') break;
        if (c->text[i] == 10 || c->text[i] == 13) return 0;
        i++;
    }
    if (i >= c->len || c->text[i] != '$' || i == start + 1) return 0;
    if (!md_flush_text(c)) return 0;
    node = md_new_inline(c, YAMD_MD_MATH_INLINE, start, i + 1);
    if (!node) return 0;
    if (!md_set_literal(c, node, c->text + start + 1, i - start - 1)) return 0;
    c->pos = i + 1;
    return 1;
}

/* `\(...\)` inline math (FR-MATH-002): same node type and literal field as
 * `$...$`. Returns 0 without touching output or `c->pos` when unclosed or
 * empty, so the caller's ordinary backslash-escape path handles `\(` as text. */
static int md_handle_math_paren_inline(md_inline *c) {
    size_t start = c->pos;
    size_t i = start + 2;
    yamd_md_node *node;
    if (start + 2 >= c->len || c->text[start] != '\\' || c->text[start + 1] != '(') return 0;
    while (i < c->len) {
        if (c->text[i] == '\\') {
            if (i + 1 >= c->len) return 0;
            if (c->text[i + 1] == ')') break;
            i += 2;
            continue;
        }
        if (c->text[i] == '\n' || c->text[i] == '\r') return 0;
        i++;
    }
    if (i + 1 >= c->len || c->text[i] != '\\' || c->text[i + 1] != ')') return 0;
    if (i == start + 2) return 0;
    if (!md_flush_text(c)) return 0;
    node = md_new_inline(c, YAMD_MD_MATH_INLINE, start, i + 2);
    if (!node) return 0;
    if (!md_set_literal(c, node, c->text + start + 2, i - (start + 2))) return 0;
    c->pos = i + 2;
    return 1;
}

static int md_handle_emoji(md_inline *c) {
    size_t start = c->pos;
    size_t i = start + 1;
    size_t name_len;
    size_t emoji_len = 0;
    const char *emoji;
    yamd_md_node *node;
    while (i < c->len && i - start <= 64 &&
           ((c->text[i] >= 'a' && c->text[i] <= 'z') ||
            (c->text[i] >= '0' && c->text[i] <= '9') || c->text[i] == '_' ||
            c->text[i] == '+' || c->text[i] == '-')) {
        i++;
    }
    if (i >= c->len || c->text[i] != ':') return 0;
    name_len = i - start - 1;
    if (name_len == 0) return 0;
    emoji = md_emoji_lookup(c->text + start + 1, name_len, &emoji_len);
    if (!emoji) return 0;
    if (!md_flush_text(c)) return 0;
    node = md_new_inline(c, YAMD_MD_TEXT, start, i + 1);
    if (!node) return 0;
    if (!md_set_literal(c, node, emoji, emoji_len)) return 0;
    c->pos = i + 1;
    return 1;
}

static int md_handle_script(md_inline *c, char delim, yamd_md_type type) {
    size_t start = c->pos;
    size_t i = start + 1;
    yamd_md_node *node;
    while (i < c->len && c->text[i] != delim && c->text[i] != ' ' && c->text[i] != '\t' &&
           c->text[i] != '\n' && c->text[i] != '\r') {
        i++;
    }
    if (i >= c->len || c->text[i] != delim || i == start + 1) return 0;
    if (i + 1 < c->len && c->text[i + 1] == delim) return 0;
    if (!md_flush_text(c)) return 0;
    node = md_new_inline(c, type, start, i + 1);
    if (!node) return 0;
    if (!md_set_literal(c, node, c->text + start + 1, i - start - 1)) return 0;
    c->pos = i + 1;
    return 1;
}

static void md_process_emphasis(md_inline *c, md_delim *bottom) {
    md_delim *closer = bottom ? bottom->next : c->delims_first;
    while (closer) {
        md_delim *opener;
        int found = 0;
        if (!closer->can_close) {
            closer = closer->next;
            continue;
        }
        opener = closer->prev;
        while (opener && opener != bottom) {
            if (opener->ch == closer->ch && opener->can_open) {
                int odd = (closer->ch == '*' || closer->ch == '_') &&
                          (closer->can_open || opener->can_close) &&
                          (closer->orig_len % 3) != 0 &&
                          ((opener->orig_len + closer->orig_len) % 3) == 0;
                if (closer->ch == '=' && (opener->len < 2 || closer->len < 2)) odd = 1;
                if (!odd) {
                    found = 1;
                    break;
                }
            }
            opener = opener->prev;
        }
        if (found) {
            int use = (opener->len >= 2 && closer->len >= 2) ? 2 : 1;
            yamd_md_node *on = opener->node;
            yamd_md_node *cn = closer->node;
            yamd_md_node *emph;
            yamd_md_node *child;
            md_delim *between;
            size_t emph_start = on->start + (size_t)(opener->len - use);
            size_t emph_end = cn->start + (size_t)use;

            opener->len -= use;
            on->literal_len -= (size_t)use;
            on->end -= (size_t)use;
            closer->len -= use;
            cn->literal += use;
            cn->literal_len -= (size_t)use;
            cn->start += (size_t)use;

            emph = md_node_new(c->p->doc,
                               closer->ch == '~'
                                   ? YAMD_MD_DEL
                                   : (closer->ch == '='
                                          ? YAMD_MD_HIGHLIGHT
                                          : (use == 2 ? YAMD_MD_STRONG : YAMD_MD_EMPH)),
                               emph_start);
            if (!emph) {
                c->failed = 1;
                return;
            }
            emph->end = emph_end;
            emph->content_start = emph_start;
            emph->content_end = emph_end;
            emph->open = 0;

            child = on->next;
            while (child && child != cn) {
                yamd_md_node *next = child->next;
                md_node_unlink(child);
                md_node_append(emph, child);
                child = next;
            }
            md_node_insert_after(on, emph);

            between = opener->next;
            while (between && between != closer) {
                md_delim *next = between->next;
                md_delim_remove(c, between);
                between = next;
            }
            if (opener->len == 0) {
                md_node_unlink(on);
                md_delim_remove(c, opener);
            }
            if (closer->len == 0) {
                md_delim *next = closer->next;
                md_node_unlink(cn);
                md_delim_remove(c, closer);
                closer = next;
            }
        } else {
            closer = closer->next;
        }
    }
    if (bottom) {
        while (bottom->next) md_delim_remove(c, bottom->next);
    } else {
        while (c->delims_first) md_delim_remove(c, c->delims_first);
    }
}

static void md_handle_delimiter(md_inline *c, char ch) {
    size_t start = c->pos;
    size_t count = 0;
    unsigned int before, after;
    int before_ws, after_ws, before_punct, after_punct;
    int can_open, can_close;
    yamd_md_node *node;

    while (c->pos + count < c->len && c->text[c->pos + count] == ch) count++;
    if (ch == '=' && count < 2) {
        size_t k;
        for (k = 0; k < count; k++) {
            if (!md_ctx_putc(c, '=')) return;
        }
        c->pos += count;
        return;
    }
    if (!md_flush_text(c)) return;
    node = md_node_new(c->p->doc, YAMD_MD_TEXT, md_map(c, start));
    if (!node) {
        c->failed = 1;
        return;
    }
    node->end = md_map(c, start + count);
    node->content_start = node->start;
    node->content_end = node->end;
    node->open = 0;
    if (!md_set_literal(c, node, c->text + start, count)) return;
    md_node_append(c->block, node);

    before = md_prev_cp(c->text, start);
    after = md_next_cp(c->text, c->len, start + count);
    before_ws = md_is_ws_cp(before);
    after_ws = md_is_ws_cp(after);
    before_punct = md_is_punct_cp(before);
    after_punct = md_is_punct_cp(after);

    /* CJK-friendly emphasis amendment (CommonMark issue 650): flanking tests
     * only count non-CJK punctuation as punctuation, and a CJK neighbour lets
     * a delimiter next to non-CJK punctuation flank on the other side. This
     * keeps CommonMark's behaviour for ASCII/Latin text while letting common
     * Chinese forms like "**结论：**后文" and "中文**（重点）**后文" render. */
    {
        int before_cjk = md_is_cjk_char(before);
        int after_cjk = md_is_cjk_char(after);
        int before_nonpunct = before_punct && !before_cjk;
        int after_nonpunct = after_punct && !after_cjk;
        int before_ivs = before >= 0xE0100 && before <= 0xE01EF;

        can_open = !after_ws && (!after_nonpunct || before_ws || before_nonpunct ||
                                 before_cjk || before_ivs);
        can_close = !before_ws && (!before_nonpunct || after_ws || after_nonpunct ||
                                   after_cjk);
    }
    if (ch == '_') {
        int left = can_open;
        int right = can_close;
        can_open = left && (!right || before_punct);
        can_close = right && (!left || after_punct);
    }
    if (!md_delim_add(c, node, ch, (int)count, can_open, can_close)) return;
    c->pos += count;
}

static void md_handle_code_span(md_inline *c) {
    size_t start = c->pos;
    size_t count = 0;
    size_t i;
    size_t close = 0;
    int found = 0;

    while (start + count < c->len && c->text[start + count] == '`') count++;
    i = start + count;
    while (i < c->len) {
        if (c->text[i] == '`') {
            size_t run = 0;
            while (i + run < c->len && c->text[i + run] == '`') run++;
            if (run == count) {
                close = i;
                found = 1;
                break;
            }
            i += run;
        } else {
            i++;
        }
    }
    if (!found) {
        size_t k;
        for (k = 0; k < count; k++) {
            if (!md_ctx_putc(c, '`')) return;
        }
        c->pos += count;
        return;
    }
    if (!md_flush_text(c)) return;
    {
        yamd_md_node *node;
        yamd_md_buf content;
        size_t from = start + count;
        size_t to = close;
        size_t k;
        int all_space = 1;
        yamd_md_buf_init(&content);
        for (k = from; k < to; k++) {
            char ch = c->text[k];
            if (ch == '\n' || ch == '\r') ch = ' ';
            if (ch != ' ') all_space = 0;
            if (!md_buf_putc(&content, ch)) {
                yamd_md_buf_free(&content);
                c->failed = 1;
                return;
            }
        }
        if (!all_space && content.len > 0 && content.data[0] == ' ' &&
            content.data[content.len - 1] == ' ') {
            memmove(content.data, content.data + 1, content.len - 2);
            content.len -= 2;
        }
        node = md_new_inline(c, YAMD_MD_CODE, start, close + count);
        if (!node) {
            yamd_md_buf_free(&content);
            return;
        }
        if (!md_set_literal(c, node, content.data ? content.data : "", content.len)) {
            yamd_md_buf_free(&content);
            return;
        }
        yamd_md_buf_free(&content);
    }
    c->pos = close + count;
}
static size_t md_skip_ws(const char *text, size_t i, size_t len) {
    while (i < len && (text[i] == ' ' || text[i] == '\t' || text[i] == '\n' || text[i] == '\r')) {
        i++;
    }
    return i;
}

static int md_scan_label(const char *text, size_t pos, size_t len, size_t *label_start,
                         size_t *label_end, size_t *after) {
    size_t i;
    if (pos >= len || text[pos] != '[') return 0;
    i = pos + 1;
    *label_start = i;
    while (i < len) {
        if (text[i] == '\\' && i + 1 < len) {
            i += 2;
            continue;
        }
        if (text[i] == '[') return 0;
        if (text[i] == ']') {
            if (i - *label_start > 999) return 0;
            *label_end = i;
            *after = i + 1;
            return 1;
        }
        i++;
    }
    return 0;
}

static void md_deactivate_links(md_bracket *b) {
    while (b) {
        if (!b->image) b->active = 0;
        b = b->prev;
    }
}

/* Moves the nodes between the opener and the current end into a new link or
 * image node and removes the opener text node. */
static int md_make_link(md_inline *c, md_bracket *b, size_t end_raw, char *url, char *title) {
    yamd_md_node *node;
    yamd_md_node *child;
    md_process_emphasis(c, b->delim_bottom);
    node = md_node_new(c->p->doc, b->image ? YAMD_MD_IMAGE : YAMD_MD_LINK, b->node->start);
    if (!node) {
        c->failed = 1;
        return 0;
    }
    node->end = md_map(c, end_raw);
    node->content_start = node->start;
    node->content_end = node->end;
    node->open = 0;
    node->url = url;
    node->title = title;
    child = b->node->next;
    while (child) {
        yamd_md_node *next = child->next;
        md_node_unlink(child);
        md_node_append(node, child);
        child = next;
    }
    md_node_insert_after(b->node, node);
    md_node_unlink(b->node);
    if (!b->image) md_deactivate_links(b->prev);
    c->brackets = b->prev;
    return 1;
}

static int md_parse_inline_link(md_inline *c, size_t open_paren, size_t *after, char **url,
                                char **title) {
    size_t i = open_paren + 1;
    size_t dest_from, dest_to;
    size_t dest_end;
    size_t k;
    size_t title_from = 0, title_to = 0;
    int has_title = 0;
    char *u;
    char *t = NULL;
    size_t tlen;

    i = md_skip_ws(c->text, i, c->len);
    if (i < c->len && c->text[i] == ')') {
        u = md_arena_strndup(&c->p->doc->arena, "", 0);
        if (!u) return 0;
        *after = i + 1;
        *url = u;
        *title = NULL;
        return 1;
    }
    if (!md_scan_destination(c->text, &i, c->len, &dest_from, &dest_to)) return 0;
    dest_end = i;
    k = md_skip_ws(c->text, i, c->len);
    if (k < c->len && (c->text[k] == '"' || c->text[k] == '\'' || c->text[k] == '(')) {
        size_t title_pos = k;
        if (md_scan_title(c->text, &title_pos, c->len, &title_from, &title_to)) {
            size_t tail = md_skip_ws(c->text, title_pos, c->len);
            if (tail < c->len && c->text[tail] == ')') {
                has_title = 1;
                i = tail + 1;
            }
        }
    }
    if (!has_title) {
        size_t tail = md_skip_ws(c->text, dest_end, c->len);
        if (tail >= c->len || c->text[tail] != ')') return 0;
        i = tail + 1;
    }
    u = md_unescape_text(c->p, c->text + dest_from, dest_to - dest_from, &tlen);
    if (!u) return 0;
    if (has_title) {
        t = md_unescape_text(c->p, c->text + title_from, title_to - title_from, &tlen);
        if (!t) return 0;
    }
    *after = i;
    *url = u;
    *title = t;
    return 1;
}

static int md_scan_uri_autolink(const md_inline *c, size_t *end, char **url) {
    size_t i = c->pos + 1;
    size_t scheme_start = i;
    size_t k;
    size_t text_len;
    char *value;
    if (i >= c->len) return 0;
    if (!((c->text[i] >= 'a' && c->text[i] <= 'z') || (c->text[i] >= 'A' && c->text[i] <= 'Z'))) {
        return 0;
    }
    i++;
    while (i < c->len && i - scheme_start < 32 &&
           ((c->text[i] >= 'a' && c->text[i] <= 'z') ||
            (c->text[i] >= 'A' && c->text[i] <= 'Z') ||
            (c->text[i] >= '0' && c->text[i] <= '9') || c->text[i] == '+' ||
            c->text[i] == '.' || c->text[i] == '-')) {
        i++;
    }
    if (i - scheme_start < 2) return 0;
    if (i >= c->len || c->text[i] != ':') return 0;
    k = i + 1;
    while (k < c->len && c->text[k] != '>' && c->text[k] != '<' &&
           (unsigned char)c->text[k] > 0x20) {
        k++;
    }
    if (k >= c->len || c->text[k] != '>') return 0;
    text_len = k - (c->pos + 1);
    value = md_arena_strndup(&c->p->doc->arena, c->text + c->pos + 1, text_len);
    if (!value) return 0;
    *end = k + 1;
    *url = value;
    return 1;
}

static int md_is_email_local(int c) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return 1;
    return c == '.' || c == '!' || c == '#' || c == '$' || c == '%' || c == '&' ||
           c == '\'' || c == '*' || c == '+' || c == '/' || c == '=' || c == '?' ||
           c == '^' || c == '_' || c == '`' || c == '{' || c == '|' || c == '}' ||
           c == '~' || c == '-';
}

static int md_scan_email_autolink(const md_inline *c, size_t *end, char **url) {
    size_t i = c->pos + 1;
    size_t at = 0;
    size_t k;
    size_t text_len;
    char *value;
    if (i >= c->len || !md_is_email_local((unsigned char)c->text[i])) return 0;
    while (i < c->len && c->text[i] != '>' && c->text[i] != '<' &&
           (unsigned char)c->text[i] > 0x20) {
        if (c->text[i] == '@') {
            if (at) return 0;
            at = i;
        } else if (!at && !md_is_email_local((unsigned char)c->text[i])) {
            return 0;
        }
        i++;
    }
    if (i >= c->len || c->text[i] != '>' || !at || at == c->pos + 1 || at + 1 >= i) return 0;
    for (k = at + 1; k < i; k++) {
        unsigned char ch = (unsigned char)c->text[k];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '-' || ch == '.')) {
            return 0;
        }
    }
    text_len = i - (c->pos + 1);
    value = (char *)md_arena_alloc(&c->p->doc->arena, text_len + 8);
    if (!value) return 0;
    memcpy(value, "mailto:", 7);
    memcpy(value + 7, c->text + c->pos + 1, text_len);
    value[7 + text_len] = '\0';
    *end = i + 1;
    *url = value;
    return 1;
}

static int md_is_html_space(int c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static int md_is_tag_name_char(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
}

static size_t md_scan_html_tag_text(const char *text, size_t at, size_t len, int closing) {
    size_t i = at + 1;
    if (closing) {
        if (i >= len || text[i] != '/') return 0;
        i++;
    }
    if (i >= len || !((text[i] >= 'a' && text[i] <= 'z') || (text[i] >= 'A' && text[i] <= 'Z'))) {
        return 0;
    }
    i++;
    while (i < len && md_is_tag_name_char((unsigned char)text[i])) i++;
    if (closing) {
        while (i < len && md_is_html_space((unsigned char)text[i])) i++;
        return (i < len && text[i] == '>') ? i + 1 : 0;
    }
    for (;;) {
        size_t space_start = i;
        while (i < len && md_is_html_space((unsigned char)text[i])) i++;
        if (i >= len) return 0;
        if (text[i] == '>') return i + 1;
        if (text[i] == '/' && i + 1 < len && text[i + 1] == '>') return i + 2;
        if (i == space_start) return 0;
        if (!((text[i] >= 'a' && text[i] <= 'z') || (text[i] >= 'A' && text[i] <= 'Z') ||
              text[i] == '_' || text[i] == ':')) {
            return 0;
        }
        i++;
        while (i < len &&
               (md_is_tag_name_char((unsigned char)text[i]) || text[i] == '_' ||
                text[i] == '.' || text[i] == ':')) {
            i++;
        }
        {
            size_t save = i;
            while (i < len && md_is_html_space((unsigned char)text[i])) i++;
            if (i < len && text[i] == '=') {
                i++;
                while (i < len && md_is_html_space((unsigned char)text[i])) i++;
                if (i >= len) return 0;
                if (text[i] == '"' || text[i] == '\'') {
                    char quote = text[i++];
                    while (i < len && text[i] != quote) i++;
                    if (i >= len) return 0;
                    i++;
                } else {
                    if (text[i] == '<' || text[i] == '"' || text[i] == '\'' || text[i] == '=' ||
                        text[i] == '`') {
                        return 0;
                    }
                    while (i < len && !md_is_html_space((unsigned char)text[i]) &&
                           text[i] != '"' && text[i] != '\'' && text[i] != '=' &&
                           text[i] != '<' && text[i] != '>' && text[i] != '`') {
                        i++;
                    }
                }
            } else {
                i = save;
            }
        }
    }
}

static size_t md_find_text(const char *text, size_t from, size_t len, const char *needle) {
    size_t n = strlen(needle);
    size_t i;
    if (n == 0 || from + n > len) return 0;
    for (i = from; i + n <= len; i++) {
        if (memcmp(text + i, needle, n) == 0) return i + n;
    }
    return 0;
}

static int md_try_raw_html(md_inline *c, size_t *end) {
    size_t i = c->pos;
    size_t after = 0;
    if (i + 4 <= c->len && memcmp(c->text + i, "<!--", 4) == 0) {
        if (i + 5 <= c->len && c->text[i + 4] == '>') {
            *end = i + 5;
            return 1;
        }
        if (i + 6 <= c->len && c->text[i + 4] == '-' && c->text[i + 5] == '>') {
            *end = i + 6;
            return 1;
        }
        after = md_find_text(c->text, i + 4, c->len, "-->");
        if (!after) return 0;
        *end = after;
        return 1;
    }
    if (i + 2 <= c->len && c->text[i + 1] == '?') {
        after = md_find_text(c->text, i + 2, c->len, "?>");
        if (!after) return 0;
        *end = after;
        return 1;
    }
    if (i + 9 <= c->len && memcmp(c->text + i, "<![CDATA[", 9) == 0) {
        after = md_find_text(c->text, i + 9, c->len, "]]>");
        if (!after) return 0;
        *end = after;
        return 1;
    }
    if (i + 2 < c->len && c->text[i + 1] == '!' &&
        ((c->text[i + 2] >= 'A' && c->text[i + 2] <= 'Z') ||
         (c->text[i + 2] >= 'a' && c->text[i + 2] <= 'z'))) {
        size_t k = i + 2;
        while (k < c->len && c->text[k] != '>') k++;
        if (k >= c->len) return 0;
        *end = k + 1;
        return 1;
    }
    after = md_scan_html_tag_text(c->text, i, c->len, i + 1 < c->len && c->text[i + 1] == '/');
    if (after) {
        *end = after;
        return 1;
    }
    return 0;
}

static void md_push_bracket(md_inline *c, int image) {
    size_t start = c->pos;
    yamd_md_node *node;
    md_bracket *b;
    if (!md_flush_text(c)) return;
    node = md_node_new(c->p->doc, YAMD_MD_TEXT, md_map(c, start));
    if (!node) {
        c->failed = 1;
        return;
    }
    if (image) {
        c->pos += 2;
        if (!md_set_literal(c, node, "![", 2)) return;
    } else {
        c->pos += 1;
        if (!md_set_literal(c, node, "[", 1)) return;
    }
    node->end = md_map(c, c->pos);
    node->content_start = node->start;
    node->content_end = node->end;
    node->open = 0;
    md_node_append(c->block, node);
    b = (md_bracket *)md_arena_alloc(&c->p->doc->arena, sizeof *b);
    if (!b) {
        c->failed = 1;
        return;
    }
    b->node = node;
    b->label_start = c->pos;
    b->image = image;
    b->active = 1;
    b->delim_bottom = c->delims_last;
    b->prev = c->brackets;
    c->brackets = b;
}

static void md_handle_close_bracket(md_inline *c) {
    md_bracket *b = c->brackets;
    size_t close_pos = c->pos;
    size_t after = close_pos + 1;
    size_t end_raw = 0;
    char *url = NULL;
    char *title = NULL;
    int linked = 0;
    int explicit_label = 0;

    if (!md_flush_text(c)) return;
    if (!b) {
        if (!md_ctx_putc(c, ']')) return;
        c->pos++;
        return;
    }
    if (!b->active) {
        c->brackets = b->prev;
        if (!md_ctx_putc(c, ']')) return;
        c->pos++;
        return;
    }

    if (after < c->len && c->text[after] == '(') {
        if (md_parse_inline_link(c, after, &end_raw, &url, &title)) linked = 1;
    } else if (after < c->len && c->text[after] == '[') {
        size_t lstart, lend, lafter;
        if (md_scan_label(c->text, after, c->len, &lstart, &lend, &lafter)) {
            explicit_label = 1;
            char *label;
            size_t label_from = b->label_start;
            size_t label_len = close_pos - b->label_start;
            if (lend > lstart) {
                label_from = lstart;
                label_len = lend - lstart;
            }
            label = md_normalize_label(c->p, c->text + label_from, label_len);
            if (label) {
                const struct md_ref *ref = md_lookup_ref(c->p->doc, label);
                if (ref) {
                    url = md_arena_strndup(&c->p->doc->arena, ref->url, strlen(ref->url));
                    if (ref->title) {
                        title = md_arena_strndup(&c->p->doc->arena, ref->title,
                                                 strlen(ref->title));
                    }
                    end_raw = lafter;
                    linked = url != NULL;
                }
            }
        }
    }
    if (!linked && !explicit_label) {
        char *label = md_normalize_label(c->p, c->text + b->label_start,
                                         close_pos - b->label_start);
        if (label) {
            const struct md_ref *ref = md_lookup_ref(c->p->doc, label);
            if (ref) {
                url = md_arena_strndup(&c->p->doc->arena, ref->url, strlen(ref->url));
                if (ref->title) {
                    title = md_arena_strndup(&c->p->doc->arena, ref->title, strlen(ref->title));
                }
                end_raw = close_pos + 1;
                linked = url != NULL;
            }
        }
    }
    if (linked) {
        if (!md_make_link(c, b, end_raw, url, title)) return;
        c->pos = end_raw;
        return;
    }
    c->brackets = b->prev;
    if (!md_ctx_putc(c, ']')) return;
    c->pos++;
}

static void md_handle_newline(md_inline *c) {
    size_t spaces = 0;
    yamd_md_node *node;
    while (c->buf.len > 0 && c->buf.data[c->buf.len - 1] == ' ') {
        c->buf.len--;
        spaces++;
    }
    if (!md_flush_text(c)) return;
    node = md_new_inline(c, spaces >= 2 ? YAMD_MD_LINEBREAK : YAMD_MD_SOFTBREAK, c->pos,
                         c->pos + 1);
    if (!node) return;
    c->pos++;
}

static void md_handle_entity(md_inline *c) {
    yamd_md_buf decoded;
    size_t used;
    yamd_md_buf_init(&decoded);
    used = md_decode_entity(c->text, c->pos, c->len, &decoded);
    if (used == 0) {
        yamd_md_buf_free(&decoded);
        if (!md_ctx_putc(c, '&')) return;
        c->pos++;
        return;
    }
    if (!md_ctx_append(c, decoded.data ? decoded.data : "", decoded.len)) {
        yamd_md_buf_free(&decoded);
        return;
    }
    c->pos += used;
    yamd_md_buf_free(&decoded);
}

static void md_handle_lt(md_inline *c) {
    size_t end = 0;
    char *url = NULL;
    if (md_scan_uri_autolink(c, &end, &url)) {
        yamd_md_node *link;
        yamd_md_node *text;
        size_t inner_start = c->pos + 1;
        size_t inner_end = end - 1;
        if (!md_flush_text(c)) return;
        link = md_new_inline(c, YAMD_MD_LINK, c->pos, end);
        if (!link) return;
        link->url = url;
        text = md_node_new(c->p->doc, YAMD_MD_TEXT, md_map(c, inner_start));
        if (!text) {
            c->failed = 1;
            return;
        }
        text->end = md_map(c, inner_end);
        text->content_start = text->start;
        text->content_end = text->end;
        text->open = 0;
        if (!md_set_literal(c, text, c->text + inner_start, inner_end - inner_start)) return;
        md_node_append(link, text);
        c->pos = end;
        return;
    }
    if (md_scan_email_autolink(c, &end, &url)) {
        yamd_md_node *link;
        yamd_md_node *text;
        size_t inner_start = c->pos + 1;
        size_t inner_end = end - 1;
        if (!md_flush_text(c)) return;
        link = md_new_inline(c, YAMD_MD_LINK, c->pos, end);
        if (!link) return;
        link->url = url;
        text = md_node_new(c->p->doc, YAMD_MD_TEXT, md_map(c, inner_start));
        if (!text) {
            c->failed = 1;
            return;
        }
        text->end = md_map(c, inner_end);
        text->content_start = text->start;
        text->content_end = text->end;
        text->open = 0;
        if (!md_set_literal(c, text, c->text + inner_start, inner_end - inner_start)) return;
        md_node_append(link, text);
        c->pos = end;
        return;
    }
    if (md_try_raw_html(c, &end)) {
        yamd_md_node *node;
        if (!md_flush_text(c)) return;
        node = md_new_inline(c, YAMD_MD_HTML_INLINE, c->pos, end);
        if (!node) return;
        if (!md_set_literal(c, node, c->text + c->pos, end - c->pos)) return;
        c->pos = end;
        return;
    }
    if (!md_ctx_putc(c, '<')) return;
    c->pos++;
}

static int md_ext_boundary(const char *text, size_t pos) {
    unsigned char c;
    if (pos == 0) return 1;
    c = (unsigned char)text[pos - 1];
    return !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
             (c >= '0' && c <= '9') || c == '_' || c == '-');
}

static int md_is_domain_char(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '-' || c == '.';
}

static size_t md_autolink_trim(const char *s, size_t start, size_t end) {
    while (end > start) {
        char c = s[end - 1];
        if (c == '.' || c == ',' || c == ';' || c == ':' || c == '!' || c == '?' ||
            c == '*' || c == '_' || c == '~') {
            end--;
            continue;
        }
        if (c == ')') {
            size_t i, opens = 0, closes = 0;
            for (i = start; i < end; i++) {
                if (s[i] == '(') opens++;
                else if (s[i] == ')') closes++;
            }
            if (closes > opens) {
                end--;
                continue;
            }
        }
        break;
    }
    return end;
}

static int md_entity_name_valid(const char *s, size_t start, size_t end) {
    size_t len = 0;
    if (start >= end) return 0;
    if (s[start] == '#') {
        size_t i = start + 1;
        int hex = 0, digits = 0;
        if (i < end && (s[i] == 'x' || s[i] == 'X')) {
            hex = 1;
            i++;
        }
        while (i < end) {
            int c = (unsigned char)s[i];
            if ((hex && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                         (c >= 'A' && c <= 'F'))) ||
                (!hex && c >= '0' && c <= '9')) {
                digits++;
                i++;
            } else {
                break;
            }
        }
        return i == end && digits > 0 && digits <= (hex ? 6 : 7);
    }
    return md_entity_lookup(s + start, end - start, &len) != NULL;
}

static int md_scan_extended_autolink(md_inline *c, size_t *end_out, char **url_out) {
    const char *s = c->text;
    size_t pos = c->pos;
    size_t end, k;
    int is_www = 0;
    int is_email = 0;
    char *url;

    if (!md_ext_boundary(s, pos)) return 0;

    if (pos + 4 <= c->len && memcmp(s + pos, "www.", 4) == 0) {
        size_t host_end = pos + 4;
        is_www = 1;
        if (host_end >= c->len || !((s[host_end] >= 'a' && s[host_end] <= 'z') ||
                                    (s[host_end] >= 'A' && s[host_end] <= 'Z') ||
                                    (s[host_end] >= '0' && s[host_end] <= '9'))) {
            return 0;
        }
        while (host_end < c->len && md_is_domain_char((unsigned char)s[host_end])) host_end++;
        if (memchr(s + pos + 4, '.', host_end - (pos + 4)) == NULL) return 0;
        end = host_end;
    } else if (pos + 8 <= c->len && memcmp(s + pos, "https://", 8) == 0) {
        end = pos + 8;
    } else if (pos + 7 <= c->len && memcmp(s + pos, "http://", 7) == 0) {
        end = pos + 7;
    } else if (pos + 6 <= c->len && memcmp(s + pos, "ftp://", 6) == 0) {
        end = pos + 6;
    } else {
        size_t at;
        k = pos;
        while (k < c->len && md_is_email_local((unsigned char)s[k])) k++;
        if (k == pos || k >= c->len || s[k] != '@') return 0;
        at = k;
        k = at + 1;
        while (k < c->len && md_is_domain_char((unsigned char)s[k])) k++;
        if (k == at + 1 || memchr(s + at + 1, '.', k - (at + 1)) == NULL) return 0;
        if (s[k - 1] == '-') return 0;
        if (s[k - 1] == '.') k--;
        if (k < c->len && (s[k] == '_' || s[k] == '-')) return 0;
        end = k;
        is_email = 1;
    }

    if (!is_email) {
        size_t start_scan = end;
        while (end < c->len && s[end] != ' ' && s[end] != '\t' && s[end] != '\n' &&
               s[end] != '\r' && s[end] != '<') {
            if (s[end] == '&') {
                size_t semi = end + 1;
                while (semi < c->len &&
                       (((s[semi] >= 'a' && s[semi] <= 'z') ||
                         (s[semi] >= 'A' && s[semi] <= 'Z') ||
                         (s[semi] >= '0' && s[semi] <= '9')) || s[semi] == '#')) {
                    semi++;
                }
                if (semi < c->len && s[semi] == ';') {
                    if (!md_entity_name_valid(s, end + 1, semi)) break;
                    end = semi + 1;
                    continue;
                }
            }
            end++;
        }
        if (!is_www && end <= start_scan) return 0;
    }

    end = md_autolink_trim(s, pos, end);
    if (end <= pos) return 0;
    if (is_www) {
        url = (char *)md_arena_alloc(&c->p->doc->arena, (end - pos) + 8);
        if (!url) return 0;
        memcpy(url, "http://", 7);
        memcpy(url + 7, s + pos, end - pos);
        url[7 + end - pos] = '\0';
    } else if (is_email) {
        url = (char *)md_arena_alloc(&c->p->doc->arena, (end - pos) + 8);
        if (!url) return 0;
        memcpy(url, "mailto:", 7);
        memcpy(url + 7, s + pos, end - pos);
        url[7 + end - pos] = '\0';
    } else {
        url = md_arena_strndup(&c->p->doc->arena, s + pos, end - pos);
        if (!url) return 0;
    }
    *end_out = end;
    *url_out = url;
    return 1;
}

static int md_handle_extended_autolink(md_inline *c) {
    size_t end = 0;
    char *url = NULL;
    yamd_md_node *link;
    yamd_md_node *text;
    if (!md_scan_extended_autolink(c, &end, &url)) return 0;
    if (!md_flush_text(c)) return 0;
    link = md_new_inline(c, YAMD_MD_LINK, c->pos, end);
    if (!link) return 0;
    link->url = url;
    text = md_node_new(c->p->doc, YAMD_MD_TEXT, md_map(c, c->pos));
    if (!text) {
        c->failed = 1;
        return 0;
    }
    text->end = md_map(c, end);
    text->content_start = text->start;
    text->content_end = text->end;
    text->open = 0;
    if (!md_set_literal(c, text, c->text + c->pos, end - c->pos)) return 0;
    md_node_append(link, text);
    c->pos = end;
    return 1;
}

int md_parse_inlines(md_parser *p, yamd_md_node *block, const char *text, size_t len,
                     size_t base, const md_seg *segs, size_t seg_count) {
    md_inline c;
    memset(&c, 0, sizeof c);
    c.p = p;
    c.block = block;
    c.text = text;
    c.len = len;
    c.base = base;
    c.segs = segs;
    c.seg_count = seg_count;
    yamd_md_buf_init(&c.buf);

    while (c.pos < c.len && !c.failed) {
        char ch = text[c.pos];
        if (ch == '\\') {
            if (c.pos + 1 < c.len && text[c.pos + 1] == '\n') {
                yamd_md_node *node;
                if (!md_flush_text(&c)) break;
                node = md_new_inline(&c, YAMD_MD_LINEBREAK, c.pos, c.pos + 2);
                if (!node) break;
                c.pos += 2;
            } else if (p->doc->options.math_paren && c.pos + 1 < c.len &&
                       text[c.pos + 1] == '(' && md_handle_math_paren_inline(&c)) {
                /* inline math node is complete */
            } else if (c.pos + 1 < c.len && md_is_ascii_punct((unsigned char)text[c.pos + 1])) {
                if (!md_ctx_putc(&c, text[c.pos + 1])) break;
                c.pos += 2;
            } else {
                if (!md_ctx_putc(&c, '\\')) break;
                c.pos++;
            }
        } else if (ch == '`') {
            md_handle_code_span(&c);
        } else if (ch == '&') {
            md_handle_entity(&c);
        } else if (ch == '<') {
            md_handle_lt(&c);
        } else if (ch == '!' && c.pos + 1 < c.len && text[c.pos + 1] == '[') {
            md_push_bracket(&c, 1);
        } else if (ch == '[' && p->doc->options.footnotes && c.pos + 2 < c.len &&
                   text[c.pos + 1] == '^' && md_handle_footnote_ref(&c)) {
            /* footnote reference node is complete */
        } else if (ch == '[') {
            md_push_bracket(&c, 0);
        } else if (ch == ']') {
            md_handle_close_bracket(&c);
        } else if (ch == '*' || ch == '_') {
            md_handle_delimiter(&c, ch);
        } else if (ch == '=' && p->doc->options.highlight) {
            md_handle_delimiter(&c, ch);
        } else if (ch == '~' && p->doc->options.subscript &&
                   (c.pos + 1 >= c.len || text[c.pos + 1] != '~') &&
                   md_handle_script(&c, '~', YAMD_MD_SUB)) {
            /* subscript node is complete */
        } else if (ch == '^' && p->doc->options.superscript &&
                   md_handle_script(&c, '^', YAMD_MD_SUP)) {
            /* superscript node is complete */
        } else if (ch == ':' && p->doc->options.emoji && md_handle_emoji(&c)) {
            /* emoji node is complete */
        } else if (ch == '$' && p->doc->options.inline_math && md_handle_math_inline(&c)) {
            /* inline math node is complete */
        } else if (ch == '~' && p->doc->options.strikethrough) {
            md_handle_delimiter(&c, ch);
        } else if (ch == '\n') {
            md_handle_newline(&c);
        } else if (p->doc->options.autolinks && md_handle_extended_autolink(&c)) {
            /* the link node is complete */
        } else {
            if (!md_ctx_putc(&c, ch)) break;
            c.pos++;
        }
    }
    while (!c.failed && c.buf.len > 0 && c.buf.data[c.buf.len - 1] == ' ') c.buf.len--;
    if (!c.failed) md_flush_text(&c);
    if (!c.failed) md_process_emphasis(&c, NULL);
    yamd_md_buf_free(&c.buf);
    return !c.failed;
}

int md_test_ctx_append_empty(void) {
    md_inline c;
    memset(&c, 0, sizeof c);
    return md_ctx_append(&c, "", 0) == 1 && c.buf.len == 0 && !c.failed;
}

/* Test-only probe for the allocation-failure returns of the inline parser.
 * Each site drives the handler that owns one `if (!alloc) return 0;` and
 * returns the handler's own result, so a flipped 0/1 is observable instead of
 * being hidden behind the document-level failure. Site numbers follow the
 * source order of the checks:
 *
 *   1 set_literal          2 ctx_append          3,4 flush_text
 *   5,7 footnote_ref       6 footnote_ref       8 math_inline
 *   9,10 math_inline       11 emoji              12,13 emoji
 *   14 script              15,16 script          17 empty destination
 *   18 destination         19 title              20 URI autolink
 *   21 email autolink      22,23,24 extended     25,26,27,28 extended handler
 *   29 make_link
 *
 * Sites grouped on one case share a scenario; the caller's `fail_after`
 * selects which allocation inside it fails. */
int md_test_inline_alloc_site(int site, long fail_after) {
    yamd_md_options options;
    yamd_md_document *doc;
    md_parser p;
    md_inline c;
    yamd_md_node *node;
    md_bracket b;
    const char *s;
    size_t after = 0;
    size_t end = 0;
    char *url = NULL;
    char *title = NULL;
    int rc = -1;

    md_test_fail_alloc_after(-1);
    yamd_md_options_typora(&options);
    doc = yamd_md_parse("", 0, &options);
    if (!doc) return rc;
    memset(&p, 0, sizeof p);
    p.doc = doc;
    memset(&c, 0, sizeof c);
    c.p = &p;
    c.block = doc->root;
    yamd_md_buf_init(&c.buf);

    switch (site) {
    case 1:
        node = md_node_new(doc, YAMD_MD_TEXT, 0);
        md_test_fail_alloc_after(fail_after);
        rc = md_set_literal(&c, node, "x", 1);
        break;
    case 2:
        md_test_fail_alloc_after(fail_after);
        rc = md_ctx_append(&c, "x", 1);
        break;
    case 3:
    case 4:
        yamd_md_buf_append(&c.buf, "x", 1);
        md_test_fail_alloc_after(fail_after);
        rc = md_flush_text(&c);
        break;
    case 5:
    case 7:
        md_register_footnote(&p, doc->root, "n", 1);
        s = "[^n]";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_handle_footnote_ref(&c);
        break;
    case 6:
        md_register_footnote(&p, doc->root, "n", 1);
        s = "[^n]";
        c.text = s;
        c.len = strlen(s);
        yamd_md_buf_append(&c.buf, "x", 1);
        md_test_fail_alloc_after(fail_after);
        rc = md_handle_footnote_ref(&c);
        break;
    case 8:
        s = "$x$";
        c.text = s;
        c.len = strlen(s);
        yamd_md_buf_append(&c.buf, "x", 1);
        md_test_fail_alloc_after(fail_after);
        rc = md_handle_math_inline(&c);
        break;
    case 9:
    case 10:
        s = "$x$";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_handle_math_inline(&c);
        break;
    case 11:
        s = ":smile:";
        c.text = s;
        c.len = strlen(s);
        yamd_md_buf_append(&c.buf, "x", 1);
        md_test_fail_alloc_after(fail_after);
        rc = md_handle_emoji(&c);
        break;
    case 12:
    case 13:
        s = ":smile:";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_handle_emoji(&c);
        break;
    case 14:
        s = "~x~";
        c.text = s;
        c.len = strlen(s);
        yamd_md_buf_append(&c.buf, "x", 1);
        md_test_fail_alloc_after(fail_after);
        rc = md_handle_script(&c, '~', YAMD_MD_SUB);
        break;
    case 15:
    case 16:
        s = "~x~";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_handle_script(&c, '~', YAMD_MD_SUB);
        break;
    case 17:
        s = "()";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_parse_inline_link(&c, 0, &after, &url, &title);
        break;
    case 18:
        s = "(x)";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_parse_inline_link(&c, 0, &after, &url, &title);
        break;
    case 19:
        s = "(x \"t\")";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_parse_inline_link(&c, 0, &after, &url, &title);
        break;
    case 20:
        s = "<http://x>";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_scan_uri_autolink(&c, &end, &url);
        break;
    case 21:
        s = "<a@b.co>";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_scan_email_autolink(&c, &end, &url);
        break;
    case 22:
        s = "www.x.co";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_scan_extended_autolink(&c, &end, &url);
        break;
    case 23:
        s = "a@b.co";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_scan_extended_autolink(&c, &end, &url);
        break;
    case 24:
        s = "http://x.co";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_scan_extended_autolink(&c, &end, &url);
        break;
    case 25:
        s = "www.x.co";
        c.text = s;
        c.len = strlen(s);
        yamd_md_buf_append(&c.buf, "x", 1);
        md_test_fail_alloc_after(fail_after);
        rc = md_handle_extended_autolink(&c);
        break;
    case 26:
    case 27:
    case 28:
        s = "www.x.co";
        c.text = s;
        c.len = strlen(s);
        md_test_fail_alloc_after(fail_after);
        rc = md_handle_extended_autolink(&c);
        break;
    case 29:
        node = md_node_new(doc, YAMD_MD_TEXT, 0);
        memset(&b, 0, sizeof b);
        b.node = node;
        md_test_fail_alloc_after(fail_after);
        rc = md_make_link(&c, &b, 1, NULL, NULL);
        break;
    default:
        rc = -1;
        break;
    }

    md_test_fail_alloc_after(-1);
    yamd_md_buf_free(&c.buf);
    yamd_md_free(doc);
    return rc;
}

/* Test-only probe for the inline handler guards that the document-level checks
 * cannot separate: each site drives the handler on a crafted input and returns
 * its own result, so a flipped 0/1 or boundary is observable directly.
 *
 *   1 emoji with an empty name      2 script without the closing delimiter
 *   3 script with a double delimiter 4 unclosed link label
 *   5 find_text with the needle past the end */
int md_test_inline_guard_site(int site) {
    yamd_md_options options;
    yamd_md_document *doc;
    md_parser p;
    md_inline c;
    size_t lstart = 0, lend = 0, lafter = 0;
    const char *s;
    int rc = -1;

    md_test_fail_alloc_after(-1);
    yamd_md_options_typora(&options);
    doc = yamd_md_parse("", 0, &options);
    if (!doc) return rc;
    memset(&p, 0, sizeof p);
    p.doc = doc;
    memset(&c, 0, sizeof c);
    c.p = &p;
    c.block = doc->root;
    yamd_md_buf_init(&c.buf);

    switch (site) {
    case 1:
        s = "::";
        c.text = s;
        c.len = strlen(s);
        rc = md_handle_emoji(&c);
        break;
    case 2:
        /* text[c.len] is the delimiter, so the "reached the end" guard is the
         * only thing that can stop the handler. */
        s = "~a~";
        c.text = s;
        c.len = 2;
        rc = md_handle_script(&c, '~', YAMD_MD_SUB);
        break;
    case 3:
        s = "~a~~";
        c.text = s;
        c.len = strlen(s);
        rc = md_handle_script(&c, '~', YAMD_MD_SUB);
        break;
    case 4:
        s = "[abc";
        c.text = s;
        c.len = strlen(s);
        rc = md_scan_label(s, 0, c.len, &lstart, &lend, &lafter);
        break;
    case 5:
        s = "<!--";
        rc = (int)md_find_text(s, 2, 4, "-->");
        break;
    default:
        rc = -1;
        break;
    }

    yamd_md_buf_free(&c.buf);
    yamd_md_free(doc);
    return rc;
}

/* ---- second batch of inline guard probes (see md_internal.h) ----
 *
 * The scanners below read c->text[i] only while i < c->len, so the guards at
 * `i >= c->len` can only be told apart when the caller looks at the byte just
 * past the slice. These sites hand the scanner a buffer whose first byte past
 * c->len is exactly the character the next test would accept. */

int md_test_inline_guard_site2(int site) {
    yamd_md_options options;
    yamd_md_document *doc;
    md_parser p;
    md_inline c;
    size_t end = 0;
    char *url = NULL;
    int rc = -1;

    md_test_fail_alloc_after(-1);
    yamd_md_options_typora(&options);
    doc = yamd_md_parse("", 0, &options);
    if (!doc) return rc;
    memset(&p, 0, sizeof p);
    p.doc = doc;
    memset(&c, 0, sizeof c);
    c.p = &p;
    c.block = doc->root;
    yamd_md_buf_init(&c.buf);

    switch (site) {
    case 1:
        /* URI autolink：pos 指向切片最后一个字节，切片外是字母。 */
        c.text = "<@a>";
        c.len = 1;
        c.pos = 0;
        rc = md_scan_uri_autolink(&c, &end, &url);
        break;
    case 2:
        /* email autolink：首字符不是合法 local 字符，必须拒绝。 */
        c.text = "<@a>";
        c.len = 4;
        c.pos = 0;
        rc = md_scan_email_autolink(&c, &end, &url);
        break;
    default:
        rc = -1;
        break;
    }

    yamd_md_buf_free(&c.buf);
    yamd_md_free(doc);
    return rc;
}
