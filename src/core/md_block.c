/* Block parsing: the line-by-line container stack of docs/06 §6.5.3 and
 * CommonMark 0.31.2. Each line is matched against the open containers, then
 * new block starts are tried in the order the spec defines.
 */
#include "core/md_internal.h"

#define MD_MAX_BLOCK_DEPTH 128
#define MD_MAX_LINE_BYTES (1u << 20)

#include <stdlib.h>
#include <string.h>

#define MD_TABLE_MAX_COLUMNS 64

static int md_make_table_row(md_parser *p, yamd_md_node *table, const char *s, size_t len,
                             size_t base, const md_seg *segs, size_t seg_count, int header,
                             const int *aligns);

typedef struct md_list_data {
    int ordered;
    int start;
    int blank;
    char delim;
    char bullet;
    size_t marker_offset;
    size_t padding;
} md_list_data;

static const char *const k_block_tags[] = {
    "address", "article", "aside", "base", "basefont", "blockquote", "body",
    "caption", "center", "col", "colgroup", "dd", "details", "dialog", "dir",
    "div", "dl", "dt", "fieldset", "figcaption", "figure", "footer", "form",
    "frame", "frameset", "h1", "h2", "h3", "h4", "h5", "h6", "head",
    "header", "hr", "html", "iframe", "legend", "li", "link", "main", "menu",
    "menuitem", "nav", "noframes", "ol", "optgroup", "option", "p", "param",
    "section", "source", "summary", "table", "tbody", "td", "tfoot", "th",
    "thead", "title", "tr", "track", "ul"
};

static int md_peek(const md_parser *p) {
    if (p->pos >= p->line_end) return -1;
    return (unsigned char)p->doc->source[p->pos];
}

static int md_peek_at(const md_parser *p, size_t at) {
    if (at >= p->line_end) return -1;
    return (unsigned char)p->doc->source[at];
}

static void md_advance_offset(md_parser *p, size_t count, int columns) {
    const char *src = p->doc->source;
    while (count > 0 && p->pos < p->line_end) {
        unsigned char c = (unsigned char)src[p->pos];
        if (c == '\t') {
            size_t chars_to_tab = 4 - (p->column % 4);
            if (columns) {
                size_t take = chars_to_tab > count ? count : chars_to_tab;
                p->partially_consumed_tab = chars_to_tab > count;
                p->column += take;
                if (!p->partially_consumed_tab) p->pos++;
                count -= take;
            } else {
                p->partially_consumed_tab = 0;
                p->column += chars_to_tab;
                p->pos++;
                count--;
            }
        } else {
            p->partially_consumed_tab = 0;
            p->pos++;
            p->column++;
            count--;
        }
    }
}

static void md_advance_next_nonspace(md_parser *p) {
    p->pos = p->next_nonspace;
    p->column = p->next_nonspace_column;
    p->partially_consumed_tab = 0;
}

static void md_find_next_nonspace(md_parser *p) {
    const char *src = p->doc->source;
    size_t i = p->pos;
    size_t cols = p->column;
    while (i < p->line_end) {
        char c = src[i];
        if (c == ' ') {
            i++;
            cols++;
        } else if (c == '\t') {
            i++;
            cols += 4 - (cols % 4);
        } else {
            break;
        }
    }
    p->blank = (i >= p->line_end);
    p->next_nonspace = i;
    p->next_nonspace_column = cols;
    p->indent = cols - p->column;
}

static int md_accepts_lines(yamd_md_type type) {
    return type == YAMD_MD_PARAGRAPH || type == YAMD_MD_CODE_BLOCK ||
           type == YAMD_MD_HTML_BLOCK || type == YAMD_MD_TABLE ||
           type == YAMD_MD_FRONT_MATTER || type == YAMD_MD_FOOTNOTE_DEF ||
           type == YAMD_MD_MATH_BLOCK;
}

static int md_can_contain(yamd_md_type parent, yamd_md_type child) {
    if (parent == YAMD_MD_DOCUMENT || parent == YAMD_MD_BLOCK_QUOTE ||
        parent == YAMD_MD_ITEM) {
        return child >= YAMD_MD_BLOCK_QUOTE && child <= YAMD_MD_TABLE_CELL;
    }
    if (parent == YAMD_MD_LIST) return child == YAMD_MD_ITEM;
    return 0;
}

static int md_starts_ci(const char *src, size_t end, size_t at, const char *literal);

static int md_info_is(const char *info, size_t len, const char *word) {
    size_t word_len = strlen(word);
    if (!info || len < word_len) return 0;
    if (!md_starts_ci(info, len, 0, word)) return 0;
    return len == word_len || info[word_len] == ' ' || info[word_len] == '\t';
}

static size_t md_strip_trailing_blank_lines(const char *text, size_t len) {
    while (len > 0 && text[len - 1] == '\n') {
        size_t line_start = len - 1;
        size_t i;
        int blank = 1;
        while (line_start > 0 && text[line_start - 1] != '\n') line_start--;
        for (i = line_start; i + 1 < len; i++) {
            if (text[i] != ' ' && text[i] != '\t') {
                blank = 0;
                break;
            }
        }
        if (!blank) break;
        len = line_start;
    }
    return len;
}

static int md_add_seg(md_parser *p, size_t raw_start, size_t src_start, size_t len) {
    md_seg *seg;
    if (len == 0) return 1;
    if (p->seg_count == p->seg_cap) {
        size_t cap = p->seg_cap ? p->seg_cap * 2 : 16;
        md_seg *grown = (md_seg *)md_test_realloc(p->segs, cap * sizeof *grown);
        if (!grown) return 0;
        p->segs = grown;
        p->seg_cap = cap;
    }
    seg = &p->segs[p->seg_count++];
    seg->raw_start = raw_start;
    seg->src_start = src_start;
    seg->len = len;
    return 1;
}

static int md_add_line(md_parser *p) {
    const char *src = p->doc->source;
    if (p->content_node != p->tip) {
        p->content.len = 0;
        p->seg_count = 0;
        p->content_node = p->tip;
        p->tip->content_start = p->pos;
    }
    if (p->partially_consumed_tab) {
        size_t chars = 4 - (p->column % 4);
        size_t i;
        size_t raw_start = p->content.len;
        size_t src_start = p->pos;
        p->pos++;
        for (i = 0; i < chars; i++) {
            if (!md_buf_putc(&p->content, ' ')) return 0;
        }
        if (!md_add_seg(p, raw_start, src_start, chars)) return 0;
    }
    if (p->pos < p->line_end) {
        size_t raw_start = p->content.len;
        size_t len = p->line_end - p->pos;
        if (!yamd_md_buf_append(&p->content, src + p->pos, len)) return 0;
        if (!md_add_seg(p, raw_start, p->pos, len)) return 0;
    }
    {
        size_t raw_start = p->content.len;
        if (!md_buf_putc(&p->content, '\n')) return 0;
        if (!md_add_seg(p, raw_start, p->line_end, 1)) return 0;
    }
    p->tip->content_end = p->next_line;
    p->tip->end = p->next_line;
    return 1;
}

size_t md_raw_to_source(const md_seg *segs, size_t seg_count, size_t raw, size_t raw_len) {
    size_t i;
    for (i = 0; i < seg_count; i++) {
        size_t end = segs[i].raw_start + segs[i].len;
        if (raw < end) {
            if (raw < segs[i].raw_start) return segs[i].src_start;
            return segs[i].src_start + (raw - segs[i].raw_start);
        }
        if (raw == end && i + 1 < seg_count) continue;
        if (raw == end) return segs[i].src_start + segs[i].len;
    }
    if (seg_count) return segs[seg_count - 1].src_start + segs[seg_count - 1].len;
    return raw_len;
}

static int md_ends_with_blank_line(const yamd_md_node *node) {
    while (node) {
        if (node->last_line_blank) return 1;
        if ((node->type == YAMD_MD_LIST || node->type == YAMD_MD_ITEM) && node->last_child) {
            node = node->last_child;
            continue;
        }
        return 0;
    }
    return 0;
}

size_t yamd_md_source_to_raw(const yamd_md_node *node, size_t src) {
    const md_seg *segs;
    size_t n, i;
    if (!node) return (size_t)-1;
    if (src < node->content_start || src > node->content_end) return (size_t)-1;
    segs = (const md_seg *)node->inline_segs;
    n = node->inline_seg_count;
    if (!segs || n == 0) {
        return src >= node->content_start ? src - node->content_start : (size_t)-1;
    }
    for (i = 0; i < n; i++) {
        size_t s0 = segs[i].src_start;
        size_t e0 = s0 + segs[i].len;
        if (src < s0) return segs[i].raw_start;
        if (src < e0) return segs[i].raw_start + (src - s0);
    }
    return segs[n - 1].raw_start + segs[n - 1].len;
}

/* Finalizes `node`: flushes its accumulated lines, parses inlines for leaf
 * text blocks, and makes its parent the new tip. */
static void md_finalize(md_parser *p, yamd_md_node *node) {
    yamd_md_node *parent = node->parent;
    char *raw = NULL;
    size_t raw_len = 0;

    if (p->content_node == node) {
        size_t seg_bytes = p->seg_count * sizeof(md_seg);
        size_t total = seg_bytes + p->content.len + 1;
        char *block_mem = (char *)md_arena_alloc(&p->doc->arena, total);
        raw_len = p->content.len;
        if (!block_mem) {
            p->doc->failed = 1;
            raw = (char *)"";
            raw_len = 0;
        } else {
            raw = block_mem + seg_bytes;
            if (raw_len) memcpy(raw, p->content.data ? p->content.data : "", raw_len);
            raw[raw_len] = '\0';
            if (p->seg_count) {
                memcpy(block_mem, p->segs, seg_bytes);
                node->inline_segs = block_mem;
                node->inline_seg_count = p->seg_count;
            }
        }
        p->content_node = NULL;
        p->content.len = 0;
    }
    node->literal = raw;
    node->literal_len = raw_len;
    /* A deferred document parses this block's inlines when a box needs them.
     * Marking here, while the node is being written and is in cache, is one
     * assignment; a separate pass over the finished tree costs 42 ms on the
     * 10 MB document because it chases 350,000 nodes scattered over the arena
     * (TC-LAY-014). */
    if (p->doc->options.defer_inlines &&
        (node->type == YAMD_MD_PARAGRAPH || node->type == YAMD_MD_HEADING ||
         node->type == YAMD_MD_FOOTNOTE_DEF)) {
        node->inlines_pending = 1;
    }

    switch (node->type) {
    case YAMD_MD_CODE_BLOCK:
        if (!node->fenced && raw) {
            node->literal_len = md_strip_trailing_blank_lines(raw, raw_len);
        }
        if (node->fenced && p->doc->options.diagrams &&
            (md_info_is(node->info, node->info_len, "mermaid") ||
             md_info_is(node->info, node->info_len, "flow") ||
             md_info_is(node->info, node->info_len, "sequence"))) {
            node->type = YAMD_MD_DIAGRAM_BLOCK;
        }
        break;
    case YAMD_MD_HTML_BLOCK:
        break;
    case YAMD_MD_LIST: {
        const yamd_md_node *item;
        node->tight = 1;
        for (item = node->first_child; item; item = item->next) {
            const yamd_md_node *subitem;
            if (md_ends_with_blank_line(item) && item->next) {
                node->tight = 0;
                break;
            }
            for (subitem = item->first_child; subitem; subitem = subitem->next) {
                if (md_ends_with_blank_line(subitem) && (item->next || subitem->next)) {
                    node->tight = 0;
                    break;
                }
            }
            if (!node->tight) break;
        }
        break;
    }
    case YAMD_MD_FOOTNOTE_DEF:
        if (raw) {
            node->literal_len = md_strip_trailing_blank_lines(raw, raw_len);
            node->inline_offset = 0;
            md_register_footnote(p, node, node->label, node->label_len);
        }
        break;
    case YAMD_MD_TABLE: {
        int aligns[MD_TABLE_MAX_COLUMNS] = {0};
        size_t c;
        for (c = 0; c < (size_t)node->columns && c < MD_TABLE_MAX_COLUMNS; c++) aligns[c] = 0;
        if (node->first_child) {
            const yamd_md_node *cell = node->first_child->first_child;
            for (c = 0; c < (size_t)node->columns && c < MD_TABLE_MAX_COLUMNS && cell;
                 c++, cell = cell->next) {
                aligns[c] = cell->align;
            }
        }
        if (raw && raw_len) {
            size_t pos = 0;
            while (pos < raw_len) {
                size_t line_start = pos;
                size_t line_len;
                while (pos < raw_len && raw[pos] != 10) pos++;
                line_len = pos - line_start;
                if (pos < raw_len) pos++;
                if (line_len == 0) continue;
                if (!md_make_table_row(p, node, raw + line_start, line_len, line_start, p->segs,
                                       p->seg_count, 0, aligns)) {
                    p->doc->failed = 1;
                    break;
                }
            }
        }
        break;
    }
    case YAMD_MD_PARAGRAPH:
        if (raw) {
            size_t consumed = 0;
            size_t ri = 0, rsp = 0;
            /* md_parse_one_definition returns 0 at once unless the paragraph
             * opens with up to 3 spaces and '['. Skip the two cross-TU calls
             * (and label scan setup) for ordinary paragraphs. */
            while (ri < raw_len && raw[ri] == ' ' && rsp < 4) { ri++; rsp++; }
            if (rsp <= 3 && ri < raw_len && raw[ri] == '[')
                consumed = md_parse_reference_definitions(p, node);
            node->inline_offset = consumed;
            if (consumed >= raw_len) md_node_unlink(node);
        }
        break;
    case YAMD_MD_HEADING:
        node->inline_offset = 0;
        break;
    default:
        break;
    }
    p->seg_count = 0;
    /* A fenced code block's closing fence belongs to the block. The block loop
     * records where the fence ended when it closed the block, but the line
     * accumulator had already stopped at the fence's first byte, so without
     * this the last three bytes of every fenced block would have no owner: a
     * caret could never reach them (docs/04 §4.4.3 - a node's range includes
     * its markers). */
    if (node->fence_close_end > node->end) node->end = node->fence_close_end;
    if (node->first_child && node->end < node->last_child->end) {
        node->end = node->last_child->end;
    }
    if (node->content_end < node->end) node->content_end = node->end;
    node->open = 0;
    if (p->tip == node) p->tip = parent;
}

static void md_close_unmatched(md_parser *p) {
    if (p->all_closed) return;
    while (p->tip != p->last_matched && p->tip && p->tip->parent) {
        md_finalize(p, p->tip);
    }
    p->all_closed = 1;
}

static yamd_md_node *md_add_child(md_parser *p, yamd_md_type type, size_t start) {
    yamd_md_node *node;
    while (!md_can_contain(p->tip->type, type)) {
        md_finalize(p, p->tip);
    }
    node = md_node_new(p->doc, type, start);
    if (!node) return NULL;
    md_node_append(p->tip, node);
    p->tip = node;
    return node;
}

static int md_table_line_ends_block(md_parser *p);

static int md_continue(md_parser *p, yamd_md_node *node) {
    switch (node->type) {
    case YAMD_MD_BLOCK_QUOTE:
        if (p->indent < 4 && md_peek_at(p, p->next_nonspace) == '>') {
            md_advance_next_nonspace(p);
            md_advance_offset(p, 1, 0);
            if (md_peek(p) == ' ' || md_peek(p) == '\t') md_advance_offset(p, 1, 1);
            /* A quote line with no content (an empty "> " line after a
             * paragraph, or a quote holding only "> ") never reaches
             * md_add_line: without this its bytes would belong to no block and
             * the rendered caret would fall below the quote. */
            node->end = p->next_line;
            return 0;
        }
        return 1;
    case YAMD_MD_ITEM:
        if (p->blank) {
            if (!node->first_child) return 1;
            md_advance_next_nonspace(p);
            return 0;
        }
        if (p->indent >= (size_t)(node->marker_offset + node->padding)) {
            md_advance_offset(p, (size_t)(node->marker_offset + node->padding), 1);
            return 0;
        }
        return 1;
    case YAMD_MD_CODE_BLOCK:
        if (node->fenced) {
            if (p->indent < 4) {
                size_t i = p->next_nonspace;
                size_t count = 0;
                while (i < p->line_end && p->doc->source[i] == node->fence_char) {
                    count++;
                    i++;
                }
                if (count >= (size_t)node->fence_len) {
                    while (i < p->line_end &&
                           (p->doc->source[i] == ' ' || p->doc->source[i] == '\t')) {
                        i++;
                    }
                    if (i >= p->line_end) {
                        node->fence_close_end = p->next_line;
                        md_finalize(p, node);
                        return 2;
                    }
                }
            }
            if (p->indent > 0) {
                size_t n = p->indent < (size_t)node->fence_offset
                               ? p->indent
                               : (size_t)node->fence_offset;
                if (n) md_advance_offset(p, n, 1);
            }
            return 0;
        }
        if (p->indent >= 4) {
            md_advance_offset(p, 4, 1);
            return 0;
        }
        if (p->blank) {
            md_advance_next_nonspace(p);
            return 0;
        }
        return 1;
    case YAMD_MD_HTML_BLOCK:
        if (p->blank && node->html_type >= 6) return 1;
        return 0;
    case YAMD_MD_PARAGRAPH:
        return p->blank ? 1 : 0;
    case YAMD_MD_LIST:
        return 0;
    case YAMD_MD_TABLE:
        if (p->blank) return 1;
        return md_table_line_ends_block(p) ? 1 : 0;
    case YAMD_MD_FRONT_MATTER:
        return 0;
    case YAMD_MD_MATH_BLOCK:
        if (p->indent < 4) {
            size_t i = p->next_nonspace;
            size_t k;
            if (node->fence_char == '\\') {
                if (i + 2 <= p->line_end && p->doc->source[i] == '\\' &&
                    p->doc->source[i + 1] == ']') {
                    k = i + 2;
                    while (k < p->line_end && (p->doc->source[k] == ' ' ||
                                                p->doc->source[k] == '\t')) {
                        k++;
                    }
                    if (k >= p->line_end) {
                        node->fence_close_end = p->next_line;
                        md_finalize(p, node);
                        return 2;
                    }
                }
                return 0;
            }
            if (i + 2 <= p->line_end && p->doc->source[i] == '$' &&
                p->doc->source[i + 1] == '$') {
                k = i + 2;
                while (k < p->line_end && (p->doc->source[k] == ' ' ||
                                            p->doc->source[k] == '\t')) {
                    k++;
                }
                if (k >= p->line_end) {
                    node->fence_close_end = p->next_line;
                    md_finalize(p, node);
                    return 2;
                }
            }
        }
        return 0;
    case YAMD_MD_FOOTNOTE_DEF:
        if (p->blank) return 0;
        if (p->indent >= 4) {
            md_advance_offset(p, 4, 1);
            return 0;
        }
        return 1;
    default:
        return 1;
    }
}

/* ---- HTML block recognition ---- */

static int md_lower(int c) {
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

static int md_is_alpha(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int md_is_digit(int c) {
    return c >= '0' && c <= '9';
}

static int md_is_alnum(int c) {
    return md_is_alpha(c) || md_is_digit(c);
}

static int md_starts_ci(const char *src, size_t end, size_t at, const char *literal) {
    size_t i = 0;
    while (literal[i]) {
        if (at + i >= end || md_lower((unsigned char)src[at + i]) != literal[i]) return 0;
        i++;
    }
    return 1;
}

static size_t md_contains(const char *src, size_t from, size_t to, const char *literal) {
    size_t len = strlen(literal);
    size_t i;
    if (len == 0 || to - from < len) return 0;
    for (i = from; i + len <= to; i++) {
        if (memcmp(src + i, literal, len) == 0) return 1;
    }
    return 0;
}

static size_t md_contains_ci(const char *src, size_t from, size_t to, const char *literal) {
    size_t len = strlen(literal);
    size_t i;
    if (len == 0 || to - from < len) return 0;
    for (i = from; i + len <= to; i++) {
        size_t j = 0;
        while (j < len && md_lower((unsigned char)src[i + j]) == md_lower((unsigned char)literal[j])) {
            j++;
        }
        if (j == len) return 1;
    }
    return 0;
}

static size_t md_tag_name_end(const char *src, size_t end, size_t i) {
    if (i >= end || !md_is_alpha((unsigned char)src[i])) return 0;
    i++;
    while (i < end && (md_is_alnum((unsigned char)src[i]) || src[i] == '-')) i++;
    return i;
}

static int md_is_block_tag(const char *name, size_t len) {
    size_t i;
    for (i = 0; i < sizeof k_block_tags / sizeof k_block_tags[0]; i++) {
        size_t j = strlen(k_block_tags[i]);
        if (j != len) continue;
        if (md_starts_ci(name, len, 0, k_block_tags[i])) return 1;
    }
    return 0;
}

/* Scans an open tag starting at '<'. Returns one past '>', or 0. */
static size_t md_scan_open_tag(const char *src, size_t end, size_t at) {
    size_t i = at + 1;
    i = md_tag_name_end(src, end, i);
    if (!i) return 0;
    for (;;) {
        size_t space_start = i;
        while (i < end && (src[i] == ' ' || src[i] == '\t')) i++;
        if (i >= end) return 0;
        if (src[i] == '>') return i + 1;
        if (src[i] == '/' && i + 1 < end && src[i + 1] == '>') return i + 2;
        if (i == space_start) return 0;
        if (!(md_is_alpha((unsigned char)src[i]) || src[i] == '_' || src[i] == ':')) return 0;
        i++;
        while (i < end &&
               (md_is_alnum((unsigned char)src[i]) || src[i] == '_' || src[i] == '.' ||
                src[i] == ':' || src[i] == '-')) {
            i++;
        }
        {
            size_t save = i;
            while (i < end && (src[i] == ' ' || src[i] == '\t')) i++;
            if (i < end && src[i] == '=') {
                i++;
                while (i < end && (src[i] == ' ' || src[i] == '\t')) i++;
                if (i >= end) return 0;
                if (src[i] == '"' || src[i] == '\'') {
                    char quote = src[i++];
                    while (i < end && src[i] != quote) i++;
                    if (i >= end) return 0;
                    i++;
                } else {
                    if (src[i] == '<' || src[i] == '"' || src[i] == '\'' || src[i] == '=') return 0;
                    while (i < end && src[i] != ' ' && src[i] != '\t' && src[i] != '"' &&
                           src[i] != '\'' && src[i] != '=' && src[i] != '<' && src[i] != '>' &&
                           src[i] != '`') {
                        i++;
                    }
                }
            } else {
                i = save;
            }
        }
    }
}

/* Scans a closing tag starting at "</". Returns one past '>', or 0. */
static size_t md_scan_close_tag(const char *src, size_t end, size_t at) {
    size_t i = at + 2;
    i = md_tag_name_end(src, end, i);
    if (!i) return 0;
    while (i < end && (src[i] == ' ' || src[i] == '\t')) i++;
    if (i < end && src[i] == '>') return i + 1;
    return 0;
}

static int md_html_type1_name(const md_parser *p, const char **name) {
    static const char *const names[] = { "script", "pre", "style", "textarea" };
    size_t i = p->next_nonspace + 1;
    size_t k;
    for (k = 0; k < sizeof names / sizeof names[0]; k++) {
        size_t len = strlen(names[k]);
        if (!md_starts_ci(p->doc->source, p->line_end, i, names[k])) continue;
        if (i + len >= p->line_end || p->doc->source[i + len] == ' ' ||
            p->doc->source[i + len] == '\t' || p->doc->source[i + len] == '>') {
            *name = names[k];
            return 1;
        }
    }
    return 0;
}

static int md_html_block_type(md_parser *p, const yamd_md_node *container, const char **name) {
    const char *src = p->doc->source;
    size_t end = p->line_end;
    size_t i = p->next_nonspace;
    size_t j;
    size_t name_end;

    *name = NULL;
    if (p->indent >= 4) return 0;
    if (i >= end || src[i] != '<') return 0;
    if (md_html_type1_name(p, name)) return 1;
    if (i + 4 <= end && memcmp(src + i, "<!--", 4) == 0) return 2;
    if (i + 2 <= end && src[i + 1] == '?') return 3;
    if (i + 2 <= end && src[i + 1] == '!' && md_is_alpha((unsigned char)src[i + 2])) return 4;
    if (i + 9 <= end && memcmp(src + i, "<![CDATA[", 9) == 0) return 5;

    j = i + 1;
    if (j < end && src[j] == '/') j++;
    name_end = md_tag_name_end(src, end, j);
    if (name_end) {
        size_t len = name_end - j;
        int boundary = name_end >= end || src[name_end] == ' ' || src[name_end] == '\t' ||
                       src[name_end] == '>';
        if (!boundary && src[name_end] == '/' && name_end + 1 < end && src[name_end + 1] == '>') {
            boundary = 1;
        }
        if (boundary && md_is_block_tag(src + j, len)) return 6;
    }

    if (container->type != YAMD_MD_PARAGRAPH) {
        size_t tag_end = 0;
        if (src[i + 1] == '/') tag_end = md_scan_close_tag(src, end, i);
        else tag_end = md_scan_open_tag(src, end, i);
        if (tag_end) {
            size_t k = tag_end;
            while (k < end && (src[k] == ' ' || src[k] == '\t')) k++;
            if (k >= end) return 7;
        }
    }
    return 0;
}

static int md_html_block_ends(const yamd_md_node *node, const char *src, size_t from, size_t to) {
    char close[16];
    switch (node->html_type) {
    case 1: {
        size_t len = node->info ? node->info_len : 0;
        if (len + 4 >= sizeof close) return 0;
        close[0] = '<';
        close[1] = '/';
        if (len) memcpy(close + 2, node->info, len);
        close[2 + len] = '>';
        close[3 + len] = '\0';
        return (int)md_contains_ci(src, from, to, close);
    }
    case 2: return (int)md_contains(src, from, to, "-->");
    case 3: return (int)md_contains(src, from, to, "?>");
    case 4: return (int)md_contains(src, from, to, ">");
    case 5: return (int)md_contains(src, from, to, "]]>");
    default: return 0;
    }
}

/* ---- block starts ---- */

static int md_is_front_matter_close(const md_parser *p) {
    const char *src = p->doc->source;
    size_t i = p->next_nonspace;
    size_t k;
    if (i + 3 > p->line_end) return 0;
    if (!((src[i] == '-' && src[i + 1] == '-' && src[i + 2] == '-') ||
          (src[i] == '.' && src[i + 1] == '.' && src[i + 2] == '.'))) {
        return 0;
    }
    k = i + 3;
    while (k < p->line_end && (src[k] == ' ' || src[k] == '\t')) k++;
    return k >= p->line_end;
}

/* Is there a closing fence anywhere below? Typora only reads the leading `---` as
 * Front Matter when the block is actually closed; an unterminated one is a
 * thematic break. Without this lookahead the block ran to the end of the document
 * and the renderer drew nothing at all - a document starting with `---` simply
 * disappeared. The scan is O(n) but only runs once, at the very start of a
 * document whose first line is a fence, and editing near byte 0 already forces a
 * full reparse (md.c's guard), so it cannot land on the typing path.
 *
 * Where an edit far from byte 0 can still create the fence, the update path has
 * its own guard on the same helper - see the front matter note in md_update. */
static int md_front_matter_has_close(const md_parser *p) {
    return md_region_has_close_fence(p->doc->source, p->next_line, p->doc->source_len);
}

/* Line splitting and close matching are copies of md_parse_region() and
 * md_is_front_matter_close() on purpose: if this scan accepted a line the block
 * loop will not, the block would start and never close, which is the defect the
 * lookahead exists to prevent. That is why the terminator is `\r` as well as
 * `\n` - the block parser ends a line at either, so a lone-CR document has
 * closes this must see. */
int md_region_has_close_fence(const char *s, size_t from, size_t to) {
    size_t line = from;
    while (line < to) {
        size_t end = line;
        size_t k;
        while (end < to && s[end] != '\n' && s[end] != '\r') end++;
        k = line;
        while (k < end && (s[k] == ' ' || s[k] == '\t')) k++;
        if (k + 3 <= end) {
            char c = s[k];
            if ((c == '-' || c == '.') && s[k + 1] == c && s[k + 2] == c) {
                size_t t = k + 3;
                while (t < end && (s[t] == ' ' || s[t] == '\t')) t++;
                if (t >= end) return 1;
            }
        }
        if (end >= to) return 0;
        line = (s[end] == '\r' && end + 1 < to && s[end + 1] == '\n') ? end + 2 : end + 1;
    }
    return 0;
}

static int md_start_front_matter(md_parser *p) {
    const char *src = p->doc->source;
    size_t i = p->next_nonspace;
    size_t k;
    yamd_md_node *node;

    if (!p->doc->options.front_matter) return 0;
    if (p->line_start != 0 || p->root->first_child != NULL) return 0;
    if (p->indent >= 4) return 0;
    if (i + 3 > p->line_end || memcmp(src + i, "---", 3) != 0) return 0;
    for (k = i + 3; k < p->line_end; k++) {
        if (src[k] != ' ' && src[k] != '\t') return 0;
    }
    if (!md_front_matter_has_close(p)) return 0;
    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_FRONT_MATTER, i);
    if (!node) return -1;
    node->end = p->next_line;
    node->content_start = p->next_line;
    node->content_end = p->next_line;
    p->pos = p->line_end;
    return 2;
}

static int md_admonition_kind(const md_parser *p) {
    static const char *const names[] = { "note", "tip", "important", "warning", "caution" };
    const char *src = p->doc->source;
    size_t i = p->pos;
    size_t k;
    if (!p->doc->options.admonitions) return 0;
    if (i + 2 >= p->line_end || src[i] != '[' || src[i + 1] != '!') return 0;
    i += 2;
    for (k = 0; k < sizeof names / sizeof names[0]; k++) {
        size_t len = strlen(names[k]);
        size_t after;
        if (!md_starts_ci(src, p->line_end, i, names[k])) continue;
        if (i + len >= p->line_end || src[i + len] != ']') continue;
        after = i + len + 1;
        while (after < p->line_end && (src[after] == ' ' || src[after] == '\t')) after++;
        if (after >= p->line_end) return (int)k + 1;
    }
    return 0;
}

/* Single-line `$$...$$` and `\[...\]` closing delimiter on the same line. Only
 * spaces/tabs may follow it, so `$$ x` or `\[x\] tail` stay ordinary text. An
 * escaped delimiter or a backslash pair (`\\`) does not close early. Returns
 * `end` when no standalone closing delimiter is found. */
static size_t md_find_dollar_block_close(const char *src, size_t start, size_t end) {
    size_t j = start;
    while (j + 1 < end) {
        size_t k;
        if (src[j] == '\\') {
            j += 2;
            continue;
        }
        if (src[j] != '$' || src[j + 1] != '$') {
            j++;
            continue;
        }
        k = j + 2;
        while (k < end && (src[k] == ' ' || src[k] == '\t')) k++;
        return k >= end ? j : end;
    }
    return end;
}

static size_t md_find_bracket_block_close(const char *src, size_t start, size_t end) {
    size_t j = start;
    while (j + 1 < end) {
        if (src[j] != '\\') {
            j++;
            continue;
        }
        if (src[j + 1] == ']') {
            size_t k = j + 2;
            while (k < end && (src[k] == ' ' || src[k] == '\t')) k++;
            return k >= end ? j : end;
        }
        j += 2;
    }
    return end;
}

/* A display math block that opens and closes on one line: same
 * YAMD_MD_MATH_BLOCK node and TeX literal field as `$$\n...\n$$`, already
 * closed so it never consumes following lines. `content_start`/`content_end`
 * bracket the TeX bytes in the source so source<->literal mapping is 1:1. */
static int md_add_closed_math_block(md_parser *p, size_t start, size_t inner_start,
                                    size_t inner_end, int bracket) {
    const char *src = p->doc->source;
    char *tex = md_arena_strndup(&p->doc->arena, src + inner_start, inner_end - inner_start);
    yamd_md_node *node;
    if (!tex) {
        p->doc->failed = 1;
        return -1;
    }
    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_MATH_BLOCK, start);
    if (!node) return -1;
    node->end = p->next_line;
    node->fence_close_end = p->next_line;
    if (bracket) node->fence_char = '\\';
    md_finalize(p, node);
    node->literal = tex;
    node->literal_len = inner_end - inner_start;
    node->content_start = inner_start;
    node->content_end = inner_end;
    p->pos = p->line_end;
    return 2;
}

static int md_start_math_block(md_parser *p) {
    const char *src = p->doc->source;
    size_t i = p->next_nonspace;
    size_t k;
    yamd_md_node *node;
    if (!p->doc->options.math || p->indent >= 4) return 0;
    if (i + 2 > p->line_end || src[i] != '$' || src[i + 1] != '$') return 0;
    k = i + 2;
    while (k < p->line_end && (src[k] == ' ' || src[k] == '\t')) k++;
    if (k < p->line_end) {
        size_t close = md_find_dollar_block_close(src, i + 2, p->line_end);
        if (close < p->line_end)
            return md_add_closed_math_block(p, i, i + 2, close, 0);
        return 0;
    }
    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_MATH_BLOCK, i);
    if (!node) return -1;
    node->end = p->next_line;
    node->content_start = p->next_line;
    node->content_end = p->next_line;
    p->pos = p->line_end;
    return 2;
}

/* `\[...\]` display math block (FR-MATH-002): gated by `math_paren` alone.
 * Single-line `\[x\]` closes immediately; a lone `\[` line opens a multi-line
 * block closed by a `\]` line. An unclosed `\[text` line stays paragraph text. */
static int md_start_math_paren_block(md_parser *p) {
    const char *src = p->doc->source;
    size_t i = p->next_nonspace;
    size_t k, close;
    yamd_md_node *node;
    if (!p->doc->options.math_paren || p->indent >= 4) return 0;
    if (i + 2 > p->line_end || src[i] != '\\' || src[i + 1] != '[') return 0;
    close = md_find_bracket_block_close(src, i + 2, p->line_end);
    if (close < p->line_end)
        return md_add_closed_math_block(p, i, i + 2, close, 1);
    k = i + 2;
    while (k < p->line_end && (src[k] == ' ' || src[k] == '\t')) k++;
    if (k < p->line_end) return 0;
    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_MATH_BLOCK, i);
    if (!node) return -1;
    node->fence_char = '\\';
    node->end = p->next_line;
    node->content_start = p->next_line;
    node->content_end = p->next_line;
    p->pos = p->line_end;
    return 2;
}

static int md_start_toc(md_parser *p) {
    const char *src = p->doc->source;
    size_t i = p->next_nonspace;
    size_t k;
    yamd_md_node *node;
    if (!p->doc->options.toc || p->indent >= 4) return 0;
    if (i + 5 > p->line_end || src[i] != '[') return 0;
    if (!md_starts_ci(src, p->line_end, i + 1, "toc")) return 0;
    if (src[i + 4] != ']') return 0;
    k = i + 5;
    while (k < p->line_end && (src[k] == ' ' || src[k] == '\t')) k++;
    if (k < p->line_end) return 0;
    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_TOC, i);
    if (!node) return -1;
    node->end = p->next_line;
    md_finalize(p, node);
    p->pos = p->line_end;
    return 2;
}

static int md_start_footnote_def(md_parser *p) {
    const char *src = p->doc->source;
    size_t i = p->next_nonspace;
    size_t label_start, j;
    yamd_md_node *node;

    if (!p->doc->options.footnotes || p->indent >= 4) return 0;
    if (i + 2 >= p->line_end || src[i] != '[' || src[i + 1] != '^') return 0;
    p->pos = i;
    p->column = p->next_nonspace_column;
    p->partially_consumed_tab = 0;
    label_start = i + 2;
    j = label_start;
    while (j < p->line_end && src[j] != ']' && src[j] != '[' && src[j] != ' ' &&
           src[j] != '\t') {
        j++;
    }
    if (j >= p->line_end || src[j] != ']' || j == label_start) return 0;
    if (j + 1 >= p->line_end || src[j + 1] != ':') return 0;
    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_FOOTNOTE_DEF, i);
    if (!node) return -1;
    node->label = md_arena_strndup(&p->doc->arena, src + label_start, j - label_start);
    if (!node->label) return -1;
    node->label_len = j - label_start;
    node->marker_offset = (int)p->indent;
    node->padding = 4;
    p->pos = j + 2;
    p->column += (j + 2) - i;
    if (md_peek(p) == ' ' || md_peek(p) == '\t') md_advance_offset(p, 1, 1);
    node->content_start = p->pos;
    node->end = p->next_line;
    return 1;
}

static int md_start_block_quote(md_parser *p) {
    size_t start;
    int kind;
    yamd_md_node *node;
    if (p->indent >= 4 || md_peek_at(p, p->next_nonspace) != '>') return 0;
    /* Typora-style editing: ">" alone or ">x" is plain text until "> " is
     * typed. Continuation of an open quote (md_continue) still accepts a bare
     * ">" line, which is the blank quoted line between quoted paragraphs. */
    if (p->doc->options.marker_space &&
        (p->next_nonspace + 1 >= p->line_end ||
         (p->doc->source[p->next_nonspace + 1] != ' ' &&
          p->doc->source[p->next_nonspace + 1] != '\t')))
        return 0;
    start = p->next_nonspace;
    md_advance_next_nonspace(p);
    md_advance_offset(p, 1, 0);
    if (md_peek(p) == ' ' || md_peek(p) == '\t') md_advance_offset(p, 1, 1);
    kind = md_admonition_kind(p);
    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_BLOCK_QUOTE, start);
    if (!node) return -1;
    /* The opening line belongs to the quote even when it holds only the
     * marker: an empty "> " quote has no paragraph to carry the range. */
    node->end = p->next_line;
    if (kind) {
        node->admonition = kind;
        p->pos = p->line_end;
        return 2;
    }
    return 1;
}

static int md_start_atx_heading(md_parser *p) {
    const char *src = p->doc->source;
    size_t end = p->line_end;
    size_t i;
    size_t level = 0;
    size_t cstart, cend, hashes;
    yamd_md_node *node;
    if (p->indent >= 4) return 0;
    i = p->next_nonspace;
    while (i < end && src[i] == '#' && level < 7) {
        level++;
        i++;
    }
    if (level < 1 || level > 6) return 0;
    if (i < end && src[i] != ' ' && src[i] != '\t') return 0;
    cstart = i;
    while (cstart < end && (src[cstart] == ' ' || src[cstart] == '\t')) cstart++;
    cend = end;
    while (cend > cstart && (src[cend - 1] == ' ' || src[cend - 1] == '\t')) cend--;
    hashes = cend;
    while (hashes > cstart && src[hashes - 1] == '#') hashes--;
    if (hashes < cend &&
        (hashes == cstart || src[hashes - 1] == ' ' || src[hashes - 1] == '\t')) {
        cend = hashes;
        while (cend > cstart && (src[cend - 1] == ' ' || src[cend - 1] == '\t')) cend--;
    }

    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_HEADING, p->next_nonspace);
    if (!node) return -1;
    node->level = (int)level;
    node->end = p->next_line;
    p->content.len = 0;
    p->seg_count = 0;
    p->content_node = node;
    node->content_start = cstart;
    node->content_end = cend;
    if (cend > cstart) {
        if (!yamd_md_buf_append(&p->content, src + cstart, cend - cstart)) return -1;
        if (!md_add_seg(p, 0, cstart, cend - cstart)) return -1;
    }
    md_finalize(p, node);
    p->pos = end;
    return 2;
}

static int md_start_fenced_code(md_parser *p) {
    const char *src = p->doc->source;
    size_t end = p->line_end;
    size_t i = p->next_nonspace;
    char fence;
    size_t count = 0;
    size_t info_start, info_end;
    yamd_md_node *node;
    if (p->indent >= 4) return 0;
    if (i >= end) return 0;
    fence = src[i];
    if (fence != '`' && fence != '~') return 0;
    while (i + count < end && src[i + count] == fence) count++;
    if (count < 3) return 0;
    if (fence == '`') {
        size_t k;
        for (k = i + count; k < end; k++) {
            if (src[k] == '`') return 0;
        }
    }
    info_start = i + count;
    info_end = end;
    while (info_start < info_end && (src[info_start] == ' ' || src[info_start] == '\t')) info_start++;
    while (info_end > info_start && (src[info_end - 1] == ' ' || src[info_end - 1] == '\t')) info_end--;

    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_CODE_BLOCK, p->next_nonspace);
    if (!node) return -1;
    node->fenced = 1;
    node->fence_char = fence;
    node->fence_len = (int)count;
    node->fence_offset = (int)p->indent;
    node->end = p->next_line;
    node->content_start = end;
    node->content_end = end;
    if (info_end > info_start) {
        node->info = md_arena_strndup(&p->doc->arena, src + info_start, info_end - info_start);
        if (!node->info) return -1;
        node->info_len = info_end - info_start;
    }
    p->pos = end;
    return 2;
}

static int md_start_thematic_break(md_parser *p) {
    const char *src = p->doc->source;
    size_t i;
    char marker;
    size_t count = 0;
    yamd_md_node *node;
    if (p->indent >= 4) return 0;
    i = p->next_nonspace;
    if (i >= p->line_end) return 0;
    marker = src[i];
    if (marker != '*' && marker != '-' && marker != '_') return 0;
    while (i < p->line_end) {
        if (src[i] == marker) count++;
        else if (src[i] != ' ' && src[i] != '\t') return 0;
        i++;
    }
    if (count < 3) return 0;
    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_THEMATIC_BREAK, p->next_nonspace);
    if (!node) return -1;
    node->end = p->next_line;
    md_finalize(p, node);
    p->pos = p->line_end;
    return 2;
}

/* ---- GFM tables ---- */


static size_t md_cell_trim(const char *s, size_t start, size_t end, size_t *out_start,
                           size_t *out_end) {
    while (start < end && (s[start] == ' ' || s[start] == '\t')) start++;
    while (end > start && (s[end - 1] == ' ' || s[end - 1] == '\t')) end--;
    *out_start = start;
    *out_end = end;
    return end - start;
}

/* Splits one table row into cell ranges. Pipes inside code spans and escaped
 * pipes do not split. */
static int md_split_cells(const char *s, size_t len, size_t *starts, size_t *ends,
                          size_t max, size_t *count) {
    size_t i = 0, cell_start = 0, n = 0;
    int had_pipe = 0;
    if (len > 0 && s[0] == '|') {
        i = 1;
        cell_start = 1;
    }
    while (i < len) {
        if (s[i] == '\\' && i + 1 < len) {
            i += 2;
            continue;
        }
        if (s[i] == '`') {
            size_t run = 0;
            size_t j;
            int found = 0;
            while (i + run < len && s[i + run] == '`') run++;
            j = i + run;
            while (j < len) {
                if (s[j] == '`') {
                    size_t run2 = 0;
                    while (j + run2 < len && s[j + run2] == '`') run2++;
                    if (run2 == run) {
                        j += run2;
                        found = 1;
                        break;
                    }
                    j += run2;
                } else {
                    j++;
                }
            }
            i = found ? j : i + run;
            continue;
        }
        if (s[i] == '|') {
            if (n < max) {
                md_cell_trim(s, cell_start, i, &starts[n], &ends[n]);
                n++;
            }
            had_pipe = 1;
            i++;
            cell_start = i;
            continue;
        }
        i++;
    }
    if (cell_start < len || !had_pipe || (len > 0 && s[len - 1] != '|')) {
        if (n < max) {
            md_cell_trim(s, cell_start, len, &starts[n], &ends[n]);
            n++;
        }
    }
    *count = n;
    return 1;
}

/* Reads the delimiter row: the alignment of each column and how many dashes it
 * used. The dash count is kept because FR-TBL-005 makes it the column's width -
 * a table is laid out from what the user wrote, not from what the content
 * measures, so typing in a cell does not reflow the columns. */
static int md_parse_delimiter_row(const char *s, size_t len, int *aligns, int *dashes,
                                  size_t *count) {
    size_t starts[MD_TABLE_MAX_COLUMNS];
    size_t ends[MD_TABLE_MAX_COLUMNS];
    size_t n = 0, i;
    int has_pipe = 0;
    for (i = 0; i < len; i++) {
        if (s[i] == '|') has_pipe = 1;
    }
    if (!has_pipe) return 0;
    md_split_cells(s, len, starts, ends, MD_TABLE_MAX_COLUMNS, &n);
    if (n == 0) return 0;
    for (i = 0; i < n; i++) {
        size_t a = starts[i], b = ends[i];
        int left = 0, right = 0, run = 0;
        if (a < b && s[a] == ':') {
            left = 1;
            a++;
        }
        if (b > a && s[b - 1] == ':') {
            right = 1;
            b--;
        }
        while (a < b && s[a] == '-') {
            run++;
            a++;
        }
        if (a != b || run == 0) return 0;
        dashes[i] = run;
        if (left && right) aligns[i] = 2;
        else if (left) aligns[i] = 1;
        else if (right) aligns[i] = 3;
        else aligns[i] = 0;
    }
    *count = n;
    return 1;
}

static int md_table_add_seg(md_seg **segs, size_t *count, size_t *cap, size_t raw_start,
                            size_t src_start) {
    if (*count > 0) {
        md_seg *last = &(*segs)[*count - 1];
        if (last->raw_start + last->len == raw_start &&
            last->src_start + last->len == src_start) {
            last->len++;
            return 1;
        }
    }
    if (*count == *cap) {
        size_t next = *cap ? *cap * 2 : 16;
        md_seg *grown = (md_seg *)md_test_realloc(*segs, next * sizeof *grown);
        if (!grown) return 0;
        *segs = grown;
        *cap = next;
    }
    (*segs)[*count].raw_start = raw_start;
    (*segs)[*count].src_start = src_start;
    (*segs)[*count].len = 1;
    (*count)++;
    return 1;
}

static int md_parse_table_cell_slow(md_parser *p, yamd_md_node *cell, const char *s, size_t start,
                               size_t end, size_t base, const md_seg *segs,
                               size_t seg_count) {
    yamd_md_buf text;
    md_seg *local = NULL;
    size_t local_count = 0, local_cap = 0;
    size_t i = start;
    int ok = 1;
    cell->start = md_raw_to_source(segs, seg_count, base + start, base + end);
    cell->end = md_raw_to_source(segs, seg_count, base + end, base + end);
    yamd_md_buf_init(&text);
    while (i < end) {
        size_t src = md_raw_to_source(segs, seg_count, base + i, base + end);
        if (s[i] == '\\' && i + 1 < end && s[i + 1] == '|') {
            if (!md_buf_putc(&text, '|')) {
                ok = 0;
                break;
            }
            if (!md_table_add_seg(&local, &local_count, &local_cap, text.len - 1, src)) {
                ok = 0;
                break;
            }
            i += 2;
        } else {
            if (!md_buf_putc(&text, s[i])) {
                ok = 0;
                break;
            }
            if (!md_table_add_seg(&local, &local_count, &local_cap, text.len - 1, src)) {
                ok = 0;
                break;
            }
            i++;
        }
    }
    if (ok) {
        /* The cell's inlines wait for md_walk_inlines, like a paragraph's: a
         * link reference definition may come after the table, and only the
         * walker runs once the whole block pass has collected them all. */
        char *copy = md_arena_strndup(&p->doc->arena, text.data ? text.data : "", text.len);
        md_seg *segs_copy = NULL;
        if (copy && local_count) {
            segs_copy = (md_seg *)md_arena_alloc(&p->doc->arena,
                                                 local_count * sizeof *segs_copy);
            if (segs_copy) memcpy(segs_copy, local, local_count * sizeof *segs_copy);
        }
        if (!copy || (local_count && !segs_copy)) {
            ok = 0;
        } else {
            cell->literal = copy;
            cell->literal_len = text.len;
            cell->inline_segs = segs_copy;
            cell->inline_seg_count = local_count;
        }
    }
    yamd_md_buf_free(&text);
    free(local);
    if (!ok) p->doc->failed = 1;
    return ok;
}

/* Fast path for the common unescaped cell: direct slice copy and source runs
 * from intersecting input segments, avoiding per-byte lookups and temporary
 * heap buffers. Escaped cells fall back to md_parse_table_cell_slow. */
#define MD_CELL_STACK_SEGS 128
static int md_parse_table_cell(md_parser *p, yamd_md_node *cell, const char *s, size_t start,
                               size_t end, size_t base, const md_seg *segs,
                               size_t seg_count) {
    md_seg stack_segs[MD_CELL_STACK_SEGS];
    size_t count = 0, k, n;
    size_t raw_lo, raw_hi;
    size_t seg_bytes, total;
    char *mem;
    md_seg *segs_copy;
    char *copy;

    if (end < start || (end - start) > 65536 ||
        (end > start && memchr(s + start, '\\', end - start) != NULL)) {
        return md_parse_table_cell_slow(p, cell, s, start, end, base, segs, seg_count);
    }

    raw_lo = base + start;
    raw_hi = base + end;
    n = end - start;
    /* Most cells lie inside one contiguous segment: check that first, then
     * only intersect segments overlapping [raw_lo, raw_hi) (skip before, stop after). */
    if (raw_lo < raw_hi) {
        for (k = 0; k < seg_count; k++) {
            size_t sr0 = segs[k].raw_start, sr1 = sr0 + segs[k].len;
            if (sr1 <= raw_lo) continue;
            if (sr0 >= raw_hi) break;
            if (sr0 <= raw_lo && sr1 >= raw_hi) {
                stack_segs[0].raw_start = 0;
                stack_segs[0].src_start = segs[k].src_start + (raw_lo - sr0);
                stack_segs[0].len = n;
                count = 1;
                break;
            }
        }
    }
    if (count == 0) {
        size_t covered = raw_lo;
        for (k = 0; k < seg_count; k++) {
            size_t sr0 = segs[k].raw_start;
            size_t sr1 = sr0 + segs[k].len;
            size_t lo, hi;
            if (sr1 <= covered) continue;
            if (sr0 >= raw_hi) break;
            lo = sr0 > covered ? sr0 : covered;
            hi = sr1 < raw_hi ? sr1 : raw_hi;
            if (lo < hi) {
                size_t cell_raw = lo - base;
                size_t src0 = segs[k].src_start + (lo - sr0);
                if (count > 0 &&
                    stack_segs[count - 1].raw_start + stack_segs[count - 1].len == cell_raw &&
                    stack_segs[count - 1].src_start + stack_segs[count - 1].len == src0) {
                    stack_segs[count - 1].len += hi - lo;
                } else {
                    if (count == MD_CELL_STACK_SEGS)
                        return md_parse_table_cell_slow(p, cell, s, start, end, base, segs, seg_count);
                    stack_segs[count].raw_start = cell_raw;
                    stack_segs[count].src_start = src0;
                    stack_segs[count].len = hi - lo;
                    count++;
                }
                covered = hi;
            }
        }
        if (covered != raw_hi)
            return md_parse_table_cell_slow(p, cell, s, start, end, base, segs, seg_count);
    }

    seg_bytes = count * sizeof(md_seg);
    total = seg_bytes + n + 1;
    mem = (char *)md_arena_alloc(&p->doc->arena, total);
    if (!mem) {
        p->doc->failed = 1;
        return 0;
    }
    segs_copy = (md_seg *)mem;
    copy = mem + seg_bytes;
    if (count) memcpy(segs_copy, stack_segs, seg_bytes);
    if (n) memcpy(copy, s + start, n);
    copy[n] = '\0';
    cell->start = md_raw_to_source(segs, seg_count, raw_lo, raw_hi);
    cell->end = md_raw_to_source(segs, seg_count, raw_hi, raw_hi);
    cell->literal = copy;
    cell->literal_len = n;
    cell->inline_segs = count ? segs_copy : NULL;
    cell->inline_seg_count = count;
    return 1;
}

static int md_make_table_row(md_parser *p, yamd_md_node *table, const char *s, size_t len,
                             size_t base, const md_seg *segs, size_t seg_count, int header,
                             const int *aligns) {
    size_t starts[MD_TABLE_MAX_COLUMNS];
    size_t ends[MD_TABLE_MAX_COLUMNS];
    size_t count = 0, c;
    yamd_md_node *row;
    int columns = table->columns;
    if (columns < 0) columns = 0;
    if (columns > MD_TABLE_MAX_COLUMNS) columns = MD_TABLE_MAX_COLUMNS;
    if (!md_split_cells(s, len, starts, ends, MD_TABLE_MAX_COLUMNS, &count)) return 0;
    row = md_node_new(p->doc, YAMD_MD_TABLE_ROW,
                      md_raw_to_source(segs, seg_count, base, base + len));
    if (!row) return 0;
    row->end = md_raw_to_source(segs, seg_count, base + len, base + len);
    row->content_start = row->start;
    row->content_end = row->end;
    row->header = header;
    row->open = 0;
    md_node_append(table, row);
    for (c = 0; c < (size_t)columns; c++) {
        yamd_md_node *cell = md_node_new(p->doc, YAMD_MD_TABLE_CELL, row->start);
        size_t a = len, b = len;
        if (!cell) return 0;
        if (c < count) {
            a = starts[c];
            b = ends[c];
        }
        cell->align = aligns[c];
        cell->open = 0;
        /* Same deferral as a paragraph's: the cell holds text, not children. */
        cell->inlines_pending = p->doc->options.defer_inlines ? 1 : 0;
        md_node_append(row, cell);
        if (!md_parse_table_cell(p, cell, s, a, b, base, segs, seg_count)) return 0;
        if (cell->end > row->end) row->end = cell->end;
    }
    return 1;
}

static int md_table_line_ends_block(md_parser *p) {
    int c;
    size_t i, j;
    if (p->indent >= 4) return 0;
    c = md_peek_at(p, p->next_nonspace);
    if (c == '>' || c == '#' || c == '<' || c == '`' || c == '~') return 1;
    i = p->next_nonspace;
    if (i >= p->line_end) return 1;
    if (p->doc->source[i] == '*' || p->doc->source[i] == '-' || p->doc->source[i] == '_') {
        char marker = p->doc->source[i];
        size_t count = 0, k = i;
        while (k < p->line_end) {
            if (p->doc->source[k] == marker) count++;
            else if (p->doc->source[k] != ' ' && p->doc->source[k] != '\t') break;
            k++;
        }
        if (k >= p->line_end && count >= 3) return 1;
    }
    if (p->doc->source[i] == '-' || p->doc->source[i] == '+' || p->doc->source[i] == '*' ||
        md_is_digit((unsigned char)p->doc->source[i])) {
        j = i;
        if (md_is_digit((unsigned char)p->doc->source[j])) {
            while (j < p->line_end && md_is_digit((unsigned char)p->doc->source[j])) j++;
            if (j < p->line_end && (p->doc->source[j] == '.' || p->doc->source[j] == ')')) {
                j++;
                if (j >= p->line_end || p->doc->source[j] == ' ' || p->doc->source[j] == '\t') {
                    return 1;
                }
            }
        } else if (j + 1 >= p->line_end || p->doc->source[j + 1] == ' ' ||
                   p->doc->source[j + 1] == '\t') {
            return 1;
        }
    }
    return 0;
}

static int md_start_table(md_parser *p, yamd_md_node *container) {
    const char *src = p->doc->source;
    const char *header;
    size_t header_len, header_count, delimiter_count;
    size_t hstarts[MD_TABLE_MAX_COLUMNS];
    size_t hends[MD_TABLE_MAX_COLUMNS];
    int aligns[MD_TABLE_MAX_COLUMNS] = {0};
    int dashes[MD_TABLE_MAX_COLUMNS];
    yamd_md_node *node;
    size_t i;

    if (!p->doc->options.tables) return 0;
    if (container->type != YAMD_MD_PARAGRAPH || p->indent >= 4) return 0;
    if (!p->content.data || p->content.len < 2) return 0;
    header_len = p->content.len;
    if (header_len > 0 && p->content.data[header_len - 1] == 10) header_len--;
    if (memchr(p->content.data, 10, header_len) != NULL) return 0;
    if (!md_parse_delimiter_row(src + p->next_nonspace, p->line_end - p->next_nonspace,
                                aligns, dashes, &delimiter_count)) {
        return 0;
    }
    header = p->content.data;
    md_split_cells(header, header_len, hstarts, hends, MD_TABLE_MAX_COLUMNS, &header_count);
    if (header_count != delimiter_count || header_count == 0) return 0;

    node = container;
    node->type = YAMD_MD_TABLE;
    node->columns = (int)delimiter_count;
    node->end = p->next_line;
    node->content_end = p->next_line;
    node->col_dashes = (int *)md_arena_alloc(&p->doc->arena, delimiter_count * sizeof(int));
    if (!node->col_dashes) return -1;
    for (i = 0; i < delimiter_count; i++) node->col_dashes[i] = dashes[i];
    if (!md_make_table_row(p, node, header, header_len, 0, p->segs, p->seg_count, 1,
                           aligns)) {
        return -1;
    }
    p->content.len = 0;
    p->seg_count = 0;
    p->content_node = NULL;
    p->pos = p->line_end;
    return 2;
}

static int md_start_setext_heading(md_parser *p, yamd_md_node *container) {
    const char *src = p->doc->source;
    size_t i;
    char marker;
    size_t count = 0;
    size_t consumed;
    yamd_md_node *node;

    if (container->type != YAMD_MD_PARAGRAPH) return 0;
    if (p->indent >= 4) return 0;
    i = p->next_nonspace;
    if (i >= p->line_end) return 0;
    marker = src[i];
    if (marker != '=' && marker != '-') return 0;
    while (i < p->line_end && src[i] == marker) {
        count++;
        i++;
    }
    while (i < p->line_end && (src[i] == ' ' || src[i] == '\t')) i++;
    if (i < p->line_end || count < 1) return 0;

    /* Link reference definitions at the start of the paragraph are removed
     * before the setext underline decides whether this is a heading. */
    consumed = md_parse_reference_definitions_text(p, p->content.data, p->content.len);
    if (consumed > 0) {
        size_t new_count = 0;
        size_t k;
        if (consumed >= p->content.len) {
            p->content.len = 0;
            p->seg_count = 0;
            p->content_node = NULL;
            return 0;
        }
        node = container;
        node->content_start =
            md_raw_to_source(p->segs, p->seg_count, consumed, p->content.len);
        memmove(p->content.data, p->content.data + consumed, p->content.len - consumed);
        p->content.len -= consumed;
        for (k = 0; k < p->seg_count; k++) {
            md_seg seg = p->segs[k];
            if (seg.raw_start + seg.len <= consumed) continue;
            if (seg.raw_start < consumed) {
                seg.src_start += consumed - seg.raw_start;
                seg.len -= consumed - seg.raw_start;
                seg.raw_start = 0;
            } else {
                seg.raw_start -= consumed;
            }
            p->segs[new_count++] = seg;
        }
        p->seg_count = new_count;
    }
    node = container;
    node->type = YAMD_MD_HEADING;
    node->level = marker == '=' ? 1 : 2;
    node->end = p->next_line;
    md_finalize(p, node);
    p->pos = p->line_end;
    return 2;
}

static int md_start_html_block(md_parser *p) {
    const char *name = NULL;
    int type = md_html_block_type(p, p->tip, &name);
    yamd_md_node *node;
    if (!type) return 0;
    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_HTML_BLOCK, p->next_nonspace);
    if (!node) return -1;
    node->html_type = type;
    if (name) {
        node->info = md_arena_strndup(&p->doc->arena, name, strlen(name));
        if (!node->info) return -1;
        node->info_len = strlen(name);
    }
    if (!md_add_line(p)) return -1;
    node->end = p->next_line;
    if (type >= 1 && type <= 5 &&
        md_html_block_ends(node, p->doc->source, p->line_start, p->line_end)) {
        md_finalize(p, node);
    }
    p->pos = p->line_end;
    return 2;
}

static int md_scan_list_marker(md_parser *p, md_list_data *data) {
    const char *src = p->doc->source;
    size_t end = p->line_end;
    size_t i = p->next_nonspace;
    size_t marker_width = 0;
    size_t spaces_start_col, spaces_start_offset, spaces;
    int blank_item;

    memset(data, 0, sizeof *data);
    if (p->indent >= 4 || i >= end) return 0;
    if (src[i] == '*' || src[i] == '+' || src[i] == '-') {
        if (p->doc->options.marker_space) {
            /* "-" alone is paragraph text; only "- " / "-\t" is a list. */
            if (i + 1 >= end || (src[i + 1] != ' ' && src[i + 1] != '\t')) return 0;
        } else if (i + 1 < end && src[i + 1] != ' ' && src[i + 1] != '\t') {
            return 0;
        }
        data->ordered = 0;
        data->bullet = src[i];
        marker_width = 1;
    } else if (md_is_digit((unsigned char)src[i])) {
        size_t digits = 0;
        unsigned long value = 0;
        while (i + digits < end && md_is_digit((unsigned char)src[i + digits]) && digits < 9) {
            value = value * 10 + (unsigned long)(src[i + digits] - '0');
            digits++;
        }
        if (digits < 1 || digits > 9) return 0;
        if (i + digits >= end || (src[i + digits] != '.' && src[i + digits] != ')')) return 0;
        if (p->doc->options.marker_space) {
            /* "1." alone is paragraph text; only "1. " / "1.\t" is a list. */
            if (i + digits + 1 >= end || (src[i + digits + 1] != ' ' &&
                                          src[i + digits + 1] != '\t'))
                return 0;
        } else if (i + digits + 1 < end && src[i + digits + 1] != ' ' &&
                   src[i + digits + 1] != '\t') {
            return 0;
        }
        data->ordered = 1;
        data->start = (int)value;
        data->delim = src[i + digits];
        marker_width = digits + 1;
    } else {
        return 0;
    }

    p->pos = p->next_nonspace + marker_width;
    p->column = p->next_nonspace_column + marker_width;
    p->partially_consumed_tab = 0;
    spaces_start_col = p->column;
    spaces_start_offset = p->pos;
    do {
        md_advance_offset(p, 1, 1);
    } while (p->column - spaces_start_col < 5 && md_is_space_or_tab(md_peek(p)));
    blank_item = md_peek(p) < 0;
    data->blank = blank_item;
    spaces = p->column - spaces_start_col;
    if (spaces >= 5 || spaces < 1 || blank_item) {
        data->padding = marker_width + 1;
        p->pos = spaces_start_offset;
        p->column = spaces_start_col;
        p->partially_consumed_tab = 0;
        if (md_is_space_or_tab(md_peek(p))) md_advance_offset(p, 1, 1);
    } else {
        data->padding = marker_width + spaces;
    }
    data->marker_offset = p->indent;
    return 1;
}

static int md_lists_match(const yamd_md_node *list, const md_list_data *data) {
    if (list->ordered != data->ordered) return 0;
    if (data->ordered) return list->list_delim == data->delim;
    return list->bullet == data->bullet;
}

static int md_start_list_item(md_parser *p, yamd_md_node *container) {
    md_list_data data;
    size_t save_pos = p->pos;
    size_t save_col = p->column;
    int save_partial = p->partially_consumed_tab;
    size_t marker_start;
    yamd_md_node *list;
    yamd_md_node *item;
    if (!md_scan_list_marker(p, &data)) return 0;
    if (container->type == YAMD_MD_PARAGRAPH &&
        ((data.ordered && data.start != 1) || data.blank)) {
        p->pos = save_pos;
        p->column = save_col;
        p->partially_consumed_tab = save_partial;
        return 0;
    }
    marker_start = p->next_nonspace;
    md_close_unmatched(p);
    list = p->tip;
    if (list->type != YAMD_MD_LIST || !md_lists_match(list, &data)) {
        list = md_add_child(p, YAMD_MD_LIST, marker_start);
        if (!list) return -1;
        list->list_start = data.ordered ? data.start : 0;
        list->ordered = data.ordered;
        list->list_delim = data.delim;
        list->bullet = data.bullet;
        list->tight = 1;
    }
    item = md_add_child(p, YAMD_MD_ITEM, marker_start);
    if (!item) return -1;
    /* The marker line is the item's bytes even when nothing follows it on the
     * line: an empty "- " or "1." item has no paragraph, so md_add_line never
     * runs for it and the range would otherwise stay empty (or stop at the
     * previous item, hiding the third item from caret and hit mapping). */
    list->end = p->next_line;
    item->end = p->next_line;
    item->marker_offset = (int)data.marker_offset;
    item->padding = (int)data.padding;
    item->list_start = data.ordered ? data.start : 0;
    item->ordered = data.ordered;
    item->list_delim = data.delim;
    item->bullet = data.bullet;
    if (p->doc->options.tasklists && p->pos + 2 < p->line_end &&
        p->doc->source[p->pos] == '[' && p->doc->source[p->pos + 2] == ']' &&
        (p->doc->source[p->pos + 1] == ' ' || p->doc->source[p->pos + 1] == 'x' ||
         p->doc->source[p->pos + 1] == 'X')) {
        size_t after = p->pos + 3;
        if (after >= p->line_end || p->doc->source[after] == ' ' ||
            p->doc->source[after] == '	') {
            item->task = p->doc->source[p->pos + 1] == ' ' ? 1 : 2;
            p->column += after - p->pos;
            p->pos = after;
            if (p->pos < p->line_end &&
                (p->doc->source[p->pos] == ' ' || p->doc->source[p->pos] == '	')) {
                md_advance_offset(p, 1, 1);
            }
        }
    }
    return 1;
}

static int md_start_indented_code(md_parser *p) {
    yamd_md_node *node;
    size_t start = p->pos;
    if (p->doc->options.no_indented_code) return 0;
    if (p->indent < 4 || p->blank || p->tip->type == YAMD_MD_PARAGRAPH) return 0;
    md_close_unmatched(p);
    node = md_add_child(p, YAMD_MD_CODE_BLOCK, start);
    if (!node) return -1;
    node->fenced = 0;
    md_advance_offset(p, 4, 1);
    return 1;
}

static int md_maybe_special(const md_parser *p) {
    int c = md_peek_at(p, p->next_nonspace);
    if (c < 0) return 0;
    return c == '#' || c == '`' || c == '~' || c == '*' || c == '+' || c == '_' ||
           c == '=' || c == '<' || c == '>' || c == '-' || c == '|' || c == ':' || c == '[' ||
           c == '$' || (c == '\\' && p->doc->options.math_paren) || md_is_digit(c);
}

/* Per-first-byte bitmask of the block-start scanners that can possibly accept
 * the line (each scanner's first-byte guard verified in its entry check).
 * Indented code is enabled separately only when indent >= 4, since all other
 * non-HTML scanners and list items return 0 immediately at indent >= 4. */
#define MD_ST_FRONT_MATTER 0x0001u
#define MD_ST_TOC          0x0002u
#define MD_ST_MATH         0x0004u
#define MD_ST_FOOTNOTE     0x0008u
#define MD_ST_QUOTE        0x0010u
#define MD_ST_ATX          0x0020u
#define MD_ST_FENCE        0x0040u
#define MD_ST_HTML         0x0080u
#define MD_ST_TABLE        0x0100u
#define MD_ST_SETEXT       0x0200u
#define MD_ST_TB           0x0400u
#define MD_ST_LIST         0x0800u
#define MD_ST_INDENTED     0x1000u
#define MD_ST_MATH_PAREN   0x2000u

static const unsigned short k_md_start_mask[256] = {
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0020u, 0x0004u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0c00u, 0x0800u, 0x0000u, 0x0f01u, 0x0000u, 0x0000u,
    0x0800u, 0x0800u, 0x0800u, 0x0800u, 0x0800u, 0x0800u, 0x0800u, 0x0800u, 0x0800u, 0x0800u, 0x0100u, 0x0000u, 0x0080u, 0x0200u, 0x0010u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x000au, 0x2000u, 0x0000u, 0x0000u, 0x0400u,
    0x0040u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0100u, 0x0000u, 0x0040u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
    0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u, 0x0000u,
};

static int md_try_starts(md_parser *p, yamd_md_node *container) {
    unsigned int m = p->next_nonspace < p->line_end
        ? k_md_start_mask[(unsigned char)p->doc->source[p->next_nonspace]]
        : 0x0FFFu;
    int result;
    if (p->indent >= 4)
        m = MD_ST_INDENTED | (m & MD_ST_HTML);
    if (container->type != YAMD_MD_PARAGRAPH) m &= ~(MD_ST_TABLE | MD_ST_SETEXT);
    if (p->line_start != 0 || p->root->first_child != NULL) m &= ~MD_ST_FRONT_MATTER;
    if ((m & MD_ST_FRONT_MATTER) && (result = md_start_front_matter(p)) != 0) return result;
    if ((m & MD_ST_TOC) && (result = md_start_toc(p)) != 0) return result;
    if ((m & MD_ST_MATH) && (result = md_start_math_block(p)) != 0) return result;
    if ((m & MD_ST_MATH_PAREN) && (result = md_start_math_paren_block(p)) != 0) return result;
    if ((m & MD_ST_FOOTNOTE) && (result = md_start_footnote_def(p)) != 0) return result;
    if ((m & MD_ST_QUOTE) && (result = md_start_block_quote(p)) != 0) return result;
    if ((m & MD_ST_ATX) && (result = md_start_atx_heading(p)) != 0) return result;
    if ((m & MD_ST_FENCE) && (result = md_start_fenced_code(p)) != 0) return result;
    if ((m & MD_ST_HTML) && (result = md_start_html_block(p)) != 0) return result;
    if ((m & MD_ST_TABLE) && (result = md_start_table(p, container)) != 0) return result;
    if ((m & MD_ST_SETEXT) && (result = md_start_setext_heading(p, container)) != 0) return result;
    if ((m & MD_ST_TB) && (result = md_start_thematic_break(p)) != 0) return result;
    if ((m & MD_ST_LIST) && (result = md_start_list_item(p, container)) != 0) return result;
    if ((m & MD_ST_INDENTED) && (result = md_start_indented_code(p)) != 0) return result;
    return 0;
}

/* ---- line and document ---- */

static void md_process_line(md_parser *p, size_t line_start, size_t line_end, size_t next_line) {
    yamd_md_node *container = p->root;
    int all_matched = 1;
    int matched_leaf;
    int result;

    p->line_start = line_start;
    p->line_end = line_end;
    p->next_line = next_line;
    p->pos = line_start;
    p->column = 0;
    p->partially_consumed_tab = 0;
    p->blank = 0;
    p->oldtip = p->tip;

    while (container->last_child && container->last_child->open) {
        container = container->last_child;
        md_find_next_nonspace(p);
        result = md_continue(p, container);
        if (result == 1) {
            all_matched = 0;
            container = container->parent;
            break;
        }
        if (result == 2) return;
    }
    (void)all_matched;
    p->all_closed = (container == p->oldtip);
    p->last_matched = container;
    matched_leaf = container->type != YAMD_MD_PARAGRAPH && md_accepts_lines(container->type);

    while (!matched_leaf) {
        md_find_next_nonspace(p);
        if (p->indent < 4 && !md_maybe_special(p)) {
            md_advance_next_nonspace(p);
            break;
        }
        {
            size_t before_try = p->pos;
            size_t before_col = p->column;
            int before_tab = p->partially_consumed_tab;
            result = md_try_starts(p, container);
            if (result == 2) return;
            if (result < 0) {
                p->doc->failed = 1;
                return;
            }
            if (result == 0) {
                /* Typora-mode: a deeply indented line is a paragraph whose text
                 * starts with those spaces, not an indented code block. Keep the
                 * leading spaces in the paragraph's source range so they stay
                 * visible and the caret can sit inside them. */
                if (p->doc->options.no_indented_code && p->indent >= 4) {
                    p->pos = before_try;
                    p->column = before_col;
                    p->partially_consumed_tab = before_tab;
                } else {
                    md_advance_next_nonspace(p);
                }
                break;
            }
        }
        container = p->tip;
        if (container->type == YAMD_MD_PARAGRAPH || md_accepts_lines(container->type)) {
            matched_leaf = 1;
        }
    }

    if (!p->all_closed && !p->blank && p->tip->type == YAMD_MD_PARAGRAPH) {
        /* Lazy paragraph continuation: the line does not start with the
         * container markers but still belongs to the open paragraph. */
        if (!md_add_line(p)) p->doc->failed = 1;
    } else {
        md_close_unmatched(p);
        if (p->blank && container->last_child) container->last_child->last_line_blank = 1;
        if (md_accepts_lines(container->type)) {
            if (container->type == YAMD_MD_FRONT_MATTER && md_is_front_matter_close(p)) {
                container->end = p->next_line;
                md_finalize(p, container);
            } else if (!md_add_line(p)) {
                p->doc->failed = 1;
            }
            if (container->type == YAMD_MD_HTML_BLOCK && container->html_type >= 1 &&
                container->html_type <= 5 &&
                md_html_block_ends(container, p->doc->source, p->line_start, p->line_end)) {
                md_finalize(p, container);
            }
        } else if (p->pos < p->line_end && !p->blank) {
            size_t pstart = p->next_nonspace;
            if (p->doc->options.no_indented_code && p->indent >= 4) pstart = p->pos;
            yamd_md_node *paragraph = md_add_child(p, YAMD_MD_PARAGRAPH, pstart);
            if (!paragraph) {
                p->doc->failed = 1;
                return;
            }
            if (!(p->doc->options.no_indented_code && p->indent >= 4))
                md_advance_next_nonspace(p);
            if (!md_add_line(p)) p->doc->failed = 1;
        }
    }
}

/* Parses one leaf block's inlines. The literal holds the block's content
 * followed by the newline that ended it; a heading's is trimmed of the spaces
 * before that newline. `consumed` is how much of the literal the block markers
 * used (a footnote definition's `[^x]: `), and `segs` maps content bytes back
 * to source bytes. */
static int md_parse_leaf_inlines(md_parser *p, yamd_md_node *node) {
    const char *literal = node->literal;
    size_t consumed = node->inline_offset;
    size_t len = 0;
    const char *text = "";
    if (literal) {
        if (consumed > node->literal_len) consumed = node->literal_len;
        len = node->literal_len - consumed;
        if (len > 0 && literal[node->literal_len - 1] == 10) len--;
        if (node->type == YAMD_MD_HEADING) {
            while (len > consumed &&
                   (literal[consumed + len - 1] == ' ' || literal[consumed + len - 1] == '\t'))
                len--;
        }
        text = literal + consumed;
    }
    /* Cleared before parsing, not after: md_parse_inlines appends children to
     * the same node it takes its text from, and a second call would append a
     * second set. */
    node->inlines_pending = 0;
    if (!md_parse_inlines(p, node, text, len, consumed, (const md_seg *)node->inline_segs,
                          node->inline_seg_count)) {
        p->doc->failed = 1;
        return 0;
    }
    return 1;
}

static void md_walk_table_inlines(md_parser *p, yamd_md_node *table) {
    yamd_md_node *row;
    for (row = table->first_child; row; row = row->next) {
        yamd_md_node *cell;
        for (cell = row->first_child; cell; cell = cell->next) {
            if (p->only_pending && !cell->inlines_pending) continue;
            cell->inlines_pending = 0;
            if (!md_parse_inlines(p, cell, cell->literal ? cell->literal : "", cell->literal_len,
                                  0, (const md_seg *)cell->inline_segs,
                                  cell->inline_seg_count)) {
                p->doc->failed = 1;
                return;
            }
        }
    }
}

static void md_walk_inlines(md_parser *p, yamd_md_node *node) {
    yamd_md_node *child;
    for (child = node->first_child; child; child = child->next) {
        if (child->type == YAMD_MD_TABLE) {
            md_walk_table_inlines(p, child);
            if (p->doc->failed) return;
            continue;
        }
        if (child->type == YAMD_MD_FRONT_MATTER || child->type == YAMD_MD_TOC ||
            child->type == YAMD_MD_MATH_BLOCK || child->type == YAMD_MD_DIAGRAM_BLOCK) {
            continue;
        }
        if (child->type == YAMD_MD_PARAGRAPH || child->type == YAMD_MD_HEADING ||
            child->type == YAMD_MD_FOOTNOTE_DEF) {
            if (p->only_pending && !child->inlines_pending) continue;
            if (!md_parse_leaf_inlines(p, child)) return;
        } else {
            md_walk_inlines(p, child);
        }
    }
}

int yamd_md_inlines_pending(const yamd_md_node *node) {
    const yamd_md_node *child;
    if (!node) return 0;
    if (node->inlines_pending) return 1;
    for (child = node->first_child; child; child = child->next) {
        if (yamd_md_inlines_pending(child)) return 1;
    }
    return 0;
}

int yamd_md_ensure_inlines(yamd_md_document *doc, yamd_md_node *node) {
    md_parser parser;
    if (!doc) return -1;
    if (!node) node = doc->root;
    if (!node) return -1;
    if (node == doc->root) yamd_md_settle(doc);
    else yamd_md_settle_node(doc, node);
    if (!yamd_md_inlines_pending(node)) return 0;
    memset(&parser, 0, sizeof parser);
    parser.doc = doc;
    parser.root = doc->root;
    parser.tip = doc->root;
    parser.oldtip = doc->root;
    parser.last_matched = doc->root;
    parser.all_closed = 1;
    parser.only_pending = 1;
    yamd_md_buf_init(&parser.content);
    /* `node` may be the leaf that is pending (a paragraph asked for on its own),
     * in which case the walk below would only look at children that do not
     * exist yet. A table is the same shape of problem from the other side: its
     * text lives in its *cells*, not in its children the way a paragraph's does,
     * so walking from the table would walk rows and never reach a cell's text. */
    if (node->inlines_pending) (void)md_parse_leaf_inlines(&parser, node);
    else if (node->type == YAMD_MD_TABLE) md_walk_table_inlines(&parser, node);
    else md_walk_inlines(&parser, node);
    yamd_md_buf_free(&parser.content);
    free(parser.segs);
    return doc->failed ? -1 : 0;
}

int md_parse_region(yamd_md_document *doc, size_t from, size_t to, yamd_md_node *root) {
    md_parser parser;
    size_t i = from;

    if (!doc || !root) return 0;
    memset(&parser, 0, sizeof parser);
    parser.doc = doc;
    parser.root = root;
    parser.tip = root;
    parser.oldtip = root;
    parser.last_matched = root;
    parser.all_closed = 1;
    yamd_md_buf_init(&parser.content);

    while (i < to) {
        size_t start = i;
        size_t end;
        /* The line break is looked for by the library, not a byte loop: this
         * runs over every byte of the document once, and on 10 MB the loop is
         * 9 ms of the open while the vectorized scan is 1 (TC-LAY-014). A lone
         * CR is still handled here - memchr only knows how to find one byte. */
        {
            const char *at = doc->source + i;
            const char *stop = doc->source + to;
            const char *lf = (const char *)memchr(at, '\n', (size_t)(stop - at));
            /* Either one ends the line, so the line ends at whichever comes
             * first. Looking only for the newline would make every CR-only
             * document one line long (found by the `cr` mutation).
             *
             * The carriage return is looked for only up to the newline, and to
             * the end of the region only when there is no newline at all. Both
             * searches over the whole buffer would be a full-document scan per
             * line - 10 MB times 180,000 lines - and a file with no carriage
             * return anywhere, which is every ordinary file, pays it in full. */
            {
                const char *limit = lf ? lf : stop;
                const char *cr = (const char *)memchr(at, '\r', (size_t)(limit - at));
                if (cr) i = (size_t)(cr - doc->source);
                else if (lf) i = (size_t)(lf - doc->source);
                else i = to;
            }
        }
        end = i;
        if (i < to) {
            if (doc->source[i] == '\r' && i + 1 < to && doc->source[i + 1] == '\n') i += 2;
            else i++;
        }
        {
            const yamd_md_node *scan = parser.tip;
            int depth = 0;
            while (scan && scan != root) {
                depth++;
                scan = scan->parent;
            }
            if (depth > MD_MAX_BLOCK_DEPTH || end - start > MD_MAX_LINE_BYTES) {
                doc->truncated = 1;
                break;
            }
        }
        md_process_line(&parser, start, end, i);
        if (doc->failed) break;
    }
    if (!doc->failed) {
        doc->region_open_at_end = parser.tip != root;
        while (parser.tip != root) md_finalize(&parser, parser.tip);
    }
    if (!doc->failed) {
        /* A deferred document leaves each block's inlines for the box that
         * needs them (md_finalize marked the leaves as it closed them, so this
         * is the same work done later, not a second set of children). A region
         * re-parse is always eager: it has the text in hand and the update path
         * expects a finished subtree. */
        if (!doc->options.defer_inlines || root != doc->root) md_walk_inlines(&parser, root);
    }
    root->end = to;
    root->content_end = to;
    yamd_md_buf_free(&parser.content);
    free(parser.segs);
    return !doc->failed;
}

int md_parse_blocks(yamd_md_document *doc) {
    if (!doc) return 0;
    return md_parse_region(doc, 0, doc->source_len, doc->root);
}

/* ---- test-only white-box probes ----
 *
 * The scanners below are static and only reachable from a block start; most of
 * their guards fire on truncated input, where the byte past the slice is '\0'
 * or '\n' and every following check rejects it, so the public API cannot tell
 * the guarded path from the unguarded one. These probes call the scanner with
 * a slice end that lands exactly on the guard and return the scanner's own
 * result, which is what the mutation score needs to see. */

static md_parser md_test_probe_parser(yamd_md_document *doc, size_t line_start, size_t line_end,
                                      size_t next_line) {
    md_parser p;
    memset(&p, 0, sizeof p);
    p.doc = doc;
    p.root = doc->root;
    p.tip = doc->root;
    p.oldtip = doc->root;
    p.last_matched = doc->root;
    p.all_closed = 1;
    p.line_start = line_start;
    p.line_end = line_end;
    p.next_line = next_line;
    p.pos = line_start;
    yamd_md_buf_init(&p.content);
    return p;
}

static int md_test_probe_add_line(int mode, const char *text, size_t len, size_t line_end,
                                  size_t next_line) {
    yamd_md_document *doc;
    md_parser p;
    int rc;

    doc = yamd_md_parse(text, len, NULL);
    if (!doc) return -1;
    p = md_test_probe_parser(doc, 0, line_end, next_line);
    switch (mode) {
    case 1: /* 行字节的缓冲区扩容失败 */
        md_test_fail_alloc_after(0);
        rc = md_add_line(&p);
        md_test_fail_alloc_after(-1);
        break;
    case 2: /* 行字节的段数组扩容失败（缓冲区扩容已消耗第 1 个计数） */
        md_test_fail_realloc_after(1);
        rc = md_add_line(&p);
        md_test_fail_realloc_after(-1);
        break;
    case 3: /* 部分消费的制表符：空格段扩容失败 */
        p.partially_consumed_tab = 1;
        p.column = 0;
        md_test_fail_realloc_after(1);
        rc = md_add_line(&p);
        md_test_fail_realloc_after(-1);
        break;
    default: /* 空行的换行符段扩容失败 */
        md_test_fail_realloc_after(1);
        rc = md_add_line(&p);
        md_test_fail_realloc_after(-1);
        break;
    }
    free(p.segs);
    yamd_md_buf_free(&p.content);
    yamd_md_free(doc);
    return rc;
}

int md_test_block_guard_site(int site) {
    static const md_seg gap_segs[] = { { 0, 10, 2 }, { 3, 20, 2 } };
    static const md_seg join_segs[] = { { 0, 10, 2 }, { 1, 10, 1 }, { 2, 10, 1 } };
    md_seg *segs = NULL;
    size_t count = 0, cap = 0;
    yamd_md_document *doc;
    md_parser p;
    size_t starts[4], ends[4], cells = 0;
    int rc = -1;

    md_test_fail_alloc_after(-1);
    md_test_fail_realloc_after(-1);

    /* Sites 1..18 are pure scanners. */
    switch (site) {
    case 1:
        doc = yamd_md_parse("ab\n", 3, NULL);
        if (!doc) return rc;
        p = md_test_probe_parser(doc, 0, 2, 3);
        rc = md_peek_at(&p, p.line_end);
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        return rc;
    case 2: return md_info_is("mer", 3, "mermaid");
    case 3: return md_starts_ci("ab", 2, 0, "abc");
    case 4: return md_starts_ci("ABC", 3, 0, "abc");
    case 5: return (int)md_contains("abc", 0, 3, "");
    case 6: return (int)md_contains_ci("ABC", 0, 3, "");
    case 7: return (int)md_tag_name_end("a", 0, 0);
    case 8: return (int)md_tag_name_end("1a", 2, 0);
    case 9: return (int)md_scan_open_tag("<1", 2, 0);
    case 10: return (int)md_scan_open_tag("<a ", 3, 0);
    case 11: return (int)md_scan_open_tag("<a!b>", 5, 0);
    case 12: return (int)md_scan_open_tag("<a href=", 8, 0);
    case 13: return (int)md_scan_open_tag("<a href=\"x", 9, 0);
    case 14: return (int)md_scan_open_tag("<a href='x", 9, 0);
    case 15: return (int)md_scan_open_tag("<a href=x>", 10, 0);
    case 16: return (int)md_scan_close_tag("</", 2, 0);
    case 17: return (int)md_scan_close_tag("</a", 3, 0);
    case 18: return (int)md_scan_close_tag("</a>", 4, 0);
    case 19: return (int)md_raw_to_source(gap_segs, 2, 2, 6);
    case 20: return (int)md_raw_to_source(join_segs, 3, 2, 3);
    case 21:
        memset(&p, 0, sizeof p);
        md_test_fail_realloc_after(0);
        rc = md_add_seg(&p, 0, 0, 1);
        md_test_fail_realloc_after(-1);
        free(p.segs);
        return rc;
    case 22:
        md_test_fail_realloc_after(0);
        rc = md_table_add_seg(&segs, &count, &cap, 0, 0);
        md_test_fail_realloc_after(-1);
        free(segs);
        return rc;
    case 23:
        rc = md_table_add_seg(&segs, &count, &cap, 0, 0);
        if (!rc) { free(segs); return rc; }
        rc = md_table_add_seg(&segs, &count, &cap, 1, 1);
        if (!rc) { free(segs); return rc; }
        /* 合并成功时只有一个段、长度 2：测得 1 * 16 + 2 */
        rc = (int)count * 16 + (int)(count > 1 ? segs[1].len : segs[0].len);
        free(segs);
        return rc;
    case 24:
        rc = md_table_add_seg(&segs, &count, &cap, 0, 0);
        if (!rc) { free(segs); return rc; }
        /* 同一行内的制表符把源位置挪开：不连续，必须新增一个段 */
        rc = md_table_add_seg(&segs, &count, &cap, 1, 4);
        if (!rc) { free(segs); return rc; }
        rc = (int)count * 16 + (int)(count > 1 ? segs[1].src_start : 0);
        free(segs);
        return rc;
    case 25:
        if (!md_split_cells("`a|b`", 5, starts, ends, 4, &cells)) return -1;
        /* 长度 1 的反引号串在 `` 处不闭合，整段是一格：cells == 1 */
        return (int)cells;
    case 31:
        /* 开标签的切片上界正好落在 '>' 上：上界之外的字节不属于本行。 */
        return (int)md_scan_open_tag("<a>", 2, 0);
    case 32:
        /* 没有信息串时 info 为 NULL，长度也只可能是 0。 */
        return md_info_is(NULL, 8, "mermaid");
    case 33:
        /* 段长度为 0 是"无需记录"的成功，不是失败。 */
        memset(&p, 0, sizeof p);
        rc = md_add_seg(&p, 0, 0, 0);
        free(p.segs);
        return rc;
    case 34:
        /* 空节点没有"以空行结尾"这回事。 */
        return md_ends_with_blank_line(NULL);
    case 35: {
        /* type 1 的闭合标签名恰好 12 字节：缓冲区刚好放得下。 */
        yamd_md_node node;
        memset(&node, 0, sizeof node);
        node.type = YAMD_MD_HTML_BLOCK;
        node.html_type = 1;
        node.info = "abcdefghijkl";
        node.info_len = 12;
        return md_html_block_ends(&node, "</abcdefghijkl>", 0, 15);
    }
    case 36: {
        /* 同上，但正文里没有闭合标签：结果只能是 0。 */
        yamd_md_node node;
        memset(&node, 0, sizeof node);
        node.type = YAMD_MD_HTML_BLOCK;
        node.html_type = 1;
        node.info = "abcdefghijkl";
        node.info_len = 12;
        return md_html_block_ends(&node, "body", 0, 4);
    }
    case 37: {
        /* type 6/7 的 HTML 块没有"闭合标签"概念：默认分支必须返回 0。 */
        yamd_md_node node;
        memset(&node, 0, sizeof node);
        node.type = YAMD_MD_HTML_BLOCK;
        node.html_type = 6;
        return md_html_block_ends(&node, "x>", 0, 2);
    }
    case 38: {
        /* 未知的开放节点类型（页首/标题等在下一行就收尾的块）：按"可继续"
         * 处理，交给后续行重新判定。 */
        yamd_md_node *node;
        doc = yamd_md_parse("", 0, NULL);
        if (!doc) return -1;
        node = md_node_new(doc, YAMD_MD_HEADING, 0);
        if (!node) {
            yamd_md_free(doc);
            return -1;
        }
        node->open = 1;
        p = md_test_probe_parser(doc, 0, 0, 0);
        rc = md_continue(&p, node);
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        return rc;
    }
    case 39:
        /* 切片上界正好落在"下一个要匹配的字面量字符"上：比较必须在 end 处
         * 停下，不能读进缓冲区，也不能把截断的切片当成匹配成功。 */
        return md_starts_ci("abcz", 2, 0, "abc");
    case 40: {
        /* 没有竖线的行永远不是分隔行；提前返回时 count 也不该被使用。 */
        int probe_aligns[MD_TABLE_MAX_COLUMNS];
        int probe_dashes[MD_TABLE_MAX_COLUMNS];
        size_t probe_count = 0;
        return md_parse_delimiter_row(":-:", 3, probe_aligns, probe_dashes, &probe_count);
    }
    case 41: {
        /* 空白行必须结束表格（这一行没有可读字节）。 */
        yamd_md_node *node2;
        doc = yamd_md_parse("x\n", 2, NULL);
        if (!doc) return -1;
        p = md_test_probe_parser(doc, 0, 1, 2);
        p.next_nonspace = 1;
        rc = md_table_line_ends_block(&p);
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        (void)node2;
        return rc;
    }
    case 30: {
        /* 表格行的三处分配返回：行、单元格、单元格行内解析。逐次注入，
         * 每一步都必须报告失败。 */
        yamd_md_node *table;
        int aligns[MD_TABLE_MAX_COLUMNS] = {0};
        int n, fails = 0, seen_ok = 0;
        memset(&p, 0, sizeof p);
        doc = yamd_md_parse("", 0, NULL);
        if (!doc) return -1;
        p.doc = doc;
        p.root = doc->root;
        p.tip = doc->root;
        table = md_node_new(doc, YAMD_MD_TABLE, 0);
        if (!table) {
            yamd_md_free(doc);
            return -1;
        }
        table->columns = 2;
        aligns[0] = 0;
        aligns[1] = 0;
        rc = 1;
        for (n = 0; n < 16; n++) {
            int got;
            md_test_fail_alloc_after(n);
            got = md_make_table_row(&p, table, "a|b", 3, 0, p.segs, 0, 0, aligns);
            md_test_fail_alloc_after(-1);
            if (got) {
                seen_ok = 1;
            } else {
                /* 失败必须出现在连续的失败前缀里；失败之后再成功说明
                 * 某个分配返回点把失败吞掉了。 */
                if (seen_ok) rc = 0;
                fails++;
            }
            doc->failed = 0;
        }
        if (!fails) rc = 0;
        yamd_md_free(doc);
        return rc;
    }
    default:
        /* 26..29: md_add_line 的分配失败路径 */
        switch (site) {
        case 26: return md_test_probe_add_line(1, "ab\n", 3, 2, 3);
        case 27: return md_test_probe_add_line(2, "ab\n", 3, 2, 3);
        case 28: return md_test_probe_add_line(3, "ab\n", 3, 2, 3);
        default: return md_test_probe_add_line(4, "\n", 1, 0, 1);
        }
    }
}

int md_test_can_contain(int parent, int child) {
    return md_can_contain((yamd_md_type)parent, (yamd_md_type)child);
}



/* ---- second batch of white-box probes (see md_internal.h) ----
 *
 * Each site drives one scanner into the state its defensive guard exists for:
 * an empty slice whose first byte past the end is the very character the
 * scanner is looking for, a node with fewer cells than the table declares, and
 * so on. The public parser can never reach those states, so the return value
 * is the only thing that separates the guarded path from the unguarded one. */

int md_test_block_guard_site2(int site) {
    static const md_seg gap_segs[] = { { 0, 10, 2 }, { 3, 20, 2 } };
    yamd_md_document *doc;
    md_parser p;
    const yamd_md_node *container;
    md_list_data data;
    int rc = -1;

    md_test_fail_alloc_after(-1);
    md_test_fail_realloc_after(-1);
    memset(&data, 0, sizeof data);

    switch (site) {
    case 1: /* 围栏代码：空行，切片后第一个字节是反引号 */
        doc = yamd_md_parse("```\n", 4, NULL);
        if (!doc) return rc;
        p = md_test_probe_parser(doc, 0, 0, 1);
        rc = md_start_fenced_code(&p);
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        return rc;
    case 2: /* 分隔线：空行，切片后第一个字节是 '*' */
        doc = yamd_md_parse("***\n", 4, NULL);
        if (!doc) return rc;
        p = md_test_probe_parser(doc, 0, 0, 1);
        rc = md_start_thematic_break(&p);
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        return rc;
    case 3: /* setext：空行，容器是段落，切片后第一个字节是 '=' */
        doc = yamd_md_parse("a\n\n", 3, NULL);
        if (!doc) return rc;
        container = doc->root->first_child;
        if (!container) {
            yamd_md_free(doc);
            return rc;
        }
        p = md_test_probe_parser(doc, 2, 2, 3);
        p.next_nonspace = 2;
        rc = md_start_setext_heading(&p, (yamd_md_node *)container);
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        return rc;
    case 4: /* 列表标记：空行，切片后第一个字节是 '-' */
        doc = yamd_md_parse("-\n", 2, NULL);
        if (!doc) return rc;
        p = md_test_probe_parser(doc, 0, 0, 1);
        rc = md_scan_list_marker(&p, &data);
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        return rc;
    case 5: /* md_maybe_special：行内没有字节，peek 返回 -1 */
        doc = yamd_md_parse("\n", 1, NULL);
        if (!doc) return rc;
        p = md_test_probe_parser(doc, 0, 0, 1);
        rc = md_maybe_special(&p);
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        return rc;
    case 6: {
        /* 有序标记 "2." 落在已有段落里：起始值不是 1，必须撤销并返回 0。 */
        yamd_md_options options;
        yamd_md_options_init(&options);
        doc = yamd_md_parse("p\n\n2. x\n", 9, &options);
        if (!doc) return rc;
        container = doc->root->first_child;
        if (!container) {
            yamd_md_free(doc);
            return rc;
        }
        p = md_test_probe_parser(doc, 3, 7, 9);
        p.next_nonspace = 3;
        p.pos = 3;
        rc = md_start_list_item(&p, (yamd_md_node *)container);
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        return rc;
    }
    case 7: {
        /* 空行上跑完一整行处理：pos == line_end 且 blank == 0，不能凭空建段落。 */
        yamd_md_node *tip;
        doc = yamd_md_parse("", 0, NULL);
        if (!doc) return rc;
        p = md_test_probe_parser(doc, 0, 0, 1);
        p.blank = 0;
        p.pos = 0;
        md_process_line(&p, 0, 0, 1);
        tip = p.tip;
        rc = (int)tip->type;
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        return rc;
    }
    case 8:
        /* 段映射：raw 落在第一段内部，而后面还有段。 */
        return (int)md_raw_to_source(gap_segs, 2, 1, 0);
    case 9:
        /* 开标签：空白跑到切片末尾，切片外正好是 '>'。 */
        return (int)md_scan_open_tag("<a >", 3, 0);
    case 10: {
        /* 表头内容只有 1 个字节（公共路径不可能短于 2），下一行是合法分隔行。 */
        yamd_md_options options;
        yamd_md_options_gfm(&options);
        doc = yamd_md_parse("|-|\n\n", 5, &options);
        if (!doc) return rc;
        container = doc->root->first_child;
        if (!container) {
            yamd_md_free(doc);
            return rc;
        }
        p = md_test_probe_parser(doc, 0, 3, 4);
        p.next_nonspace = 0;
        if (!yamd_md_buf_append(&p.content, "x", 1)) {
            yamd_md_buf_free(&p.content);
            yamd_md_free(doc);
            return rc;
        }
        rc = md_start_table(&p, (yamd_md_node *)container);
        yamd_md_buf_free(&p.content);
        yamd_md_free(doc);
        return rc;
    }
    default:
        return -1;
    }
}
