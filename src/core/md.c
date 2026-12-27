/* The Markdown kernel: memory, buffers, text helpers and the document object.
 * Block parsing lives in md_block.c, inline parsing in md_inline.c and the
 * reference HTML renderer in md_html.c.
 */
#include "core/md_internal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "md_emoji.inc"
#include "md_entities.inc"
#include "md_unicode.inc"

/* ---- arena ---- */

#define MD_ARENA_BLOCK 16384u

static long md_test_alloc_fail_at = -1;

static int md_test_should_fail_alloc(void) {
    if (md_test_alloc_fail_at < 0) return 0;
    if (md_test_alloc_fail_at == 0) return 1;
    md_test_alloc_fail_at--;
    return 0;
}

void md_test_fail_alloc_after(long n) {
    md_test_alloc_fail_at = n;
}

/* Grow-path fault injection: the arena and buffer growth checks above cover
 * the arena and append paths, but realloc failures (segment arrays, the update
 * source buffer) are otherwise unreachable in tests. One counter is enough:
 * a caller arms it, every grow call consumes one slot. */
static long md_test_realloc_fail_at = -1;

void md_test_fail_realloc_after(long n) {
    md_test_realloc_fail_at = n;
}

void *md_test_realloc(void *ptr, size_t size) {
    if (md_test_realloc_fail_at == 0) return NULL;
    if (md_test_realloc_fail_at > 0) md_test_realloc_fail_at--;
    return realloc(ptr, size);
}

void *md_arena_alloc(md_arena *arena, size_t size) {
    if (md_test_should_fail_alloc()) return NULL;
    md_arena_block *block;
    size_t align = sizeof(md_align);
    size_t offset;
    void *result;

    if (size == 0) size = 1;
    size = (size + align - 1) & ~(align - 1);
    block = arena->head;
    if (!block || block->used + size > block->cap) {
        yamd_md_document *owner_doc = (yamd_md_document *)((char *)arena - offsetof(yamd_md_document, arena));
        size_t min_cap = owner_doc->source_len >= 4u * 1024u * 1024u ? 1048576u : (size_t)MD_ARENA_BLOCK;
        size_t cap = size > min_cap ? size : min_cap;
        block = (md_arena_block *)malloc(offsetof(md_arena_block, data) + cap);
        if (!block) return NULL;
        block->next = arena->head;
        block->used = 0;
        block->cap = cap;
        arena->head = block;
    }
    offset = block->used;
    block->used += size;
    result = (void *)((unsigned char *)block->data + offset);
    return result;
}

char *md_arena_strndup(md_arena *arena, const char *text, size_t len) {
    char *copy = (char *)md_arena_alloc(arena, len + 1);
    if (!copy) return NULL;
    if (len) memcpy(copy, text, len);
    copy[len] = '\0';
    return copy;
}

static void md_arena_free(md_arena *arena) {
    md_arena_block *block = arena->head;
    while (block) {
        md_arena_block *next = block->next;
        free(block);
        block = next;
    }
    arena->head = NULL;
}

/* ---- buffers ---- */

void yamd_md_buf_init(yamd_md_buf *buf) {
    buf->data = NULL;
    buf->len = 0;
    buf->cap = 0;
}

void yamd_md_buf_free(yamd_md_buf *buf) {
    free(buf->data);
    buf->data = NULL;
    buf->len = 0;
    buf->cap = 0;
}

int yamd_md_buf_append(yamd_md_buf *buf, const char *data, size_t len) {
    size_t need;
    if (len == 0) return 1;
    need = buf->len + len + 1;
    if (need > buf->cap) {
        if (md_test_should_fail_alloc()) return 0;
        size_t cap = buf->cap ? buf->cap : 256;
        char *grown;
        while (cap < need) cap *= 2;
        grown = (char *)md_test_realloc(buf->data, cap);
        if (!grown) return 0;
        buf->data = grown;
        buf->cap = cap;
    }
    memcpy(buf->data + buf->len, data, len);
    buf->len += len;
    buf->data[buf->len] = '\0';
    return 1;
}

int yamd_md_buf_puts(yamd_md_buf *buf, const char *text) {
    return yamd_md_buf_append(buf, text, strlen(text));
}

int md_buf_putc(yamd_md_buf *buf, char c) {
    return yamd_md_buf_append(buf, &c, 1);
}

int md_buf_put_uint(yamd_md_buf *buf, unsigned int value) {
    char text[16];
    int n = snprintf(text, sizeof text, "%u", value);
    if (n < 0) return 0;
    return yamd_md_buf_append(buf, text, (size_t)n);
}

int md_buf_put_escaped_html(yamd_md_buf *buf, const char *text, size_t len) {
    size_t i;
    for (i = 0; i < len; i++) {
        const char *replacement = NULL;
        switch (text[i]) {
        case '&': replacement = "&amp;"; break;
        case '<': replacement = "&lt;"; break;
        case '>': replacement = "&gt;"; break;
        case '"': replacement = "&quot;"; break;
        default: break;
        }
        if (replacement) {
            if (!yamd_md_buf_puts(buf, replacement)) return 0;
        } else if (!md_buf_putc(buf, text[i])) {
            return 0;
        }
    }
    return 1;
}

int md_buf_put_escaped_url(yamd_md_buf *buf, const char *text, size_t len) {
    size_t i;
    static const char hex[] = "0123456789ABCDEF";
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)text[i];
        if (c == '&') {
            if (!yamd_md_buf_puts(buf, "&amp;")) return 0;
        } else if (c == '\'') {
            if (!yamd_md_buf_puts(buf, "&#x27;")) return 0;
        } else if (c >= 0x80 || !(isalnum(c) || strchr("-_.+!*(),%#@?=;:/&$~", c))) {
            char esc[3];
            esc[0] = '%';
            esc[1] = hex[c >> 4];
            esc[2] = hex[c & 0x0F];
            if (!yamd_md_buf_append(buf, esc, 3)) return 0;
        } else if (!md_buf_putc(buf, (char)c)) {
            return 0;
        }
    }
    return 1;
}

/* ---- UTF-8 and Unicode classes ---- */

size_t md_utf8_decode(const char *text, size_t len, unsigned int *cp) {
    unsigned char c;
    unsigned int value;
    size_t need, i;
    if (len == 0) return 0;
    c = (unsigned char)text[0];
    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    if ((c & 0xE0) == 0xC0) {
        need = 1;
        value = c & 0x1F;
        if (value == 0) return 0; /* overlong */
    } else if ((c & 0xF0) == 0xE0) {
        need = 2;
        value = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        need = 3;
        value = c & 0x07;
    } else {
        return 0;
    }
    if (len < need + 1) return 0;
    for (i = 1; i <= need; i++) {
        unsigned char next = (unsigned char)text[i];
        if ((next & 0xC0) != 0x80) return 0;
        value = (value << 6) | (next & 0x3F);
    }
    if (need == 2 && value < 0x800) return 0;
    if (need == 3 && value < 0x10000) return 0;
    if (value > 0x10FFFF) return 0;
    if (value >= 0xD800 && value <= 0xDFFF) return 0;
    *cp = value;
    return need + 1;
}

static int md_in_ranges(const md_cp_range *ranges, size_t count, unsigned int cp) {
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (cp < ranges[mid].lo) {
            hi = mid;
        } else if (cp > ranges[mid].hi) {
            lo = mid + 1;
        } else {
            return 1;
        }
    }
    return 0;
}

int md_is_unicode_punct(unsigned int cp) {
    if (cp < 0x80) return md_is_ascii_punct(cp);
    return md_in_ranges(k_md_punct_ranges,
                        sizeof k_md_punct_ranges / sizeof k_md_punct_ranges[0], cp);
}

int md_is_unicode_space(unsigned int cp) {
    if (cp == '\t' || cp == '\n' || cp == '\f' || cp == '\r' || cp == ' ') return 1;
    if (cp < 0x80) return 0;
    return md_in_ranges(k_md_space_ranges,
                        sizeof k_md_space_ranges / sizeof k_md_space_ranges[0], cp);
}

int md_is_cjk_char(unsigned int cp) {
    if (cp < 0x80) return 0;
    return md_in_ranges(k_md_cjk_ranges,
                        sizeof k_md_cjk_ranges / sizeof k_md_cjk_ranges[0], cp);
}

int md_is_ascii_punct(unsigned int c) {
    return (c >= 0x21 && c <= 0x2F) || (c >= 0x3A && c <= 0x40) ||
           (c >= 0x5B && c <= 0x60) || (c >= 0x7B && c <= 0x7E);
}

int md_is_space_or_tab(int c) {
    return c == ' ' || c == '\t';
}

const char *md_emoji_lookup(const char *name, size_t name_len, size_t *len) {
    size_t lo = 0, hi = (size_t)MD_EMOJI_COUNT;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const char *other = k_md_emoji[mid].name;
        size_t other_len = strlen(other);
        size_t common = name_len < other_len ? name_len : other_len;
        int cmp = memcmp(name, other, common);
        if (cmp == 0) {
            if (name_len < other_len) cmp = -1;
            else if (name_len > other_len) cmp = 1;
        }
        if (cmp == 0) {
            *len = strlen(k_md_emoji[mid].utf8);
            return k_md_emoji[mid].utf8;
        }
        if (cmp < 0) hi = mid;
        else lo = mid + 1;
    }
    return NULL;
}

static int md_emoji_ascii_lower(int c) {
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

static int md_emoji_has_prefix(const char *name, const char *prefix, size_t prefix_len) {
    size_t i;
    for (i = 0; i < prefix_len; i++) {
        unsigned char nc = (unsigned char)name[i];
        if (nc == 0) return 0;
        if (md_emoji_ascii_lower((int)nc) !=
            md_emoji_ascii_lower((int)(unsigned char)prefix[i])) {
            return 0;
        }
    }
    return 1;
}

int yamd_md_emoji_count_prefix(const char *prefix, size_t prefix_len) {
    int count = 0;
    size_t i;
    if (!prefix && prefix_len > 0) return 0;
    for (i = 0; i < (size_t)MD_EMOJI_COUNT; i++) {
        if (md_emoji_has_prefix(k_md_emoji[i].name, prefix, prefix_len)) count++;
    }
    return count;
}

int yamd_md_emoji_prefix(const char *prefix, size_t prefix_len, int start_index,
                         const char **names, const char **utf8s, int max_out) {
    int skipped = 0;
    int written = 0;
    size_t i;
    if (max_out <= 0 || !names || !utf8s) return 0;
    if (!prefix && prefix_len > 0) return 0;
    if (start_index < 0) start_index = 0;
    for (i = 0; i < (size_t)MD_EMOJI_COUNT; i++) {
        if (!md_emoji_has_prefix(k_md_emoji[i].name, prefix, prefix_len)) continue;
        if (skipped < start_index) {
            skipped++;
            continue;
        }
        names[written] = k_md_emoji[i].name;
        utf8s[written] = k_md_emoji[i].utf8;
        written++;
        if (written >= max_out) break;
    }
    return written;
}

const char *md_entity_lookup(const char *name, size_t name_len, size_t *len) {
    size_t lo = 0, hi = (size_t)MD_ENTITY_COUNT;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const char *other = k_md_entities[mid].name;
        size_t other_len = strlen(other);
        size_t common = name_len < other_len ? name_len : other_len;
        int cmp = memcmp(name, other, common);
        if (cmp == 0) {
            if (name_len < other_len) cmp = -1;
            else if (name_len > other_len) cmp = 1;
        }
        if (cmp == 0) {
            *len = strlen(k_md_entities[mid].utf8);
            return k_md_entities[mid].utf8;
        }
        if (cmp < 0) hi = mid;
        else lo = mid + 1;
    }
    return NULL;
}

/* ---- tree ---- */

yamd_md_node *md_node_new(yamd_md_document *doc, yamd_md_type type, size_t start) {
    yamd_md_node *node = (yamd_md_node *)md_arena_alloc(&doc->arena, sizeof *node);
    if (!node) {
        doc->failed = 1;
        return NULL;
    }
    memset(node, 0, sizeof *node);
    node->type = type;
    node->id = doc->next_id++;
    node->start = start;
    node->end = start;
    node->content_start = start;
    node->content_end = start;
    node->open = 1;
    return node;
}

void md_node_append(yamd_md_node *parent, yamd_md_node *child) {
    child->parent = parent;
    child->prev = parent->last_child;
    child->next = NULL;
    if (parent->last_child) parent->last_child->next = child;
    else parent->first_child = child;
    parent->last_child = child;
}

void md_node_insert_after(yamd_md_node *node, yamd_md_node *sibling) {
    sibling->parent = node->parent;
    sibling->prev = node;
    sibling->next = node->next;
    if (node->next) node->next->prev = sibling;
    else if (node->parent) node->parent->last_child = sibling;
    node->next = sibling;
}

void md_node_unlink(yamd_md_node *node) {
    if (node->prev) node->prev->next = node->next;
    else if (node->parent) node->parent->first_child = node->next;
    if (node->next) node->next->prev = node->prev;
    else if (node->parent) node->parent->last_child = node->prev;
    node->parent = NULL;
    node->prev = NULL;
    node->next = NULL;
}

/* ---- options ---- */

void yamd_md_options_init(yamd_md_options *options) {
    memset(options, 0, sizeof *options);
}

void yamd_md_options_gfm(yamd_md_options *options) {
    yamd_md_options_init(options);
    options->tables = 1;
    options->strikethrough = 1;
    options->tasklists = 1;
    options->autolinks = 1;
    options->tagfilter = 1;
}

void yamd_md_options_typora(yamd_md_options *options) {
    yamd_md_options_gfm(options);
    options->front_matter = 1;
    options->admonitions = 1;
    options->highlight = 1;
    options->subscript = 1;
    options->superscript = 1;
    options->emoji = 1;
    options->footnotes = 1;
    options->toc = 1;
    options->math = 1;
    options->inline_math = 1;
    options->diagrams = 1;
    options->marker_space = 1;
    options->no_indented_code = 1;
}

/* ---- footnotes ---- */

void md_register_footnote(md_parser *parser, yamd_md_node *node, const char *label,
                          size_t label_len) {
    yamd_md_document *doc = parser->doc;
    struct md_footnote *entry;
    if (md_lookup_footnote(doc, label)) return;
    entry = (struct md_footnote *)md_arena_alloc(&doc->arena, sizeof *entry);
    if (!entry) {
        doc->failed = 1;
        return;
    }
    entry->label = md_arena_strndup(&doc->arena, label, label_len);
    if (!entry->label) {
        doc->failed = 1;
        return;
    }
    entry->node = node;
    entry->next = NULL;
    if (doc->footnotes_tail) doc->footnotes_tail->next = entry;
    else doc->footnotes = entry;
    doc->footnotes_tail = entry;
}

const struct md_footnote *md_lookup_footnote(const yamd_md_document *doc, const char *label) {
    const struct md_footnote *entry = doc->footnotes;
    while (entry) {
        if (strcmp(entry->label, label) == 0) return entry;
        entry = entry->next;
    }
    return NULL;
}

int md_footnote_number(const yamd_md_document *doc, const char *label) {
    const struct md_footnote *entry = doc->footnotes;
    int number = 1;
    while (entry) {
        if (strcmp(entry->label, label) == 0) return number;
        number++;
        entry = entry->next;
    }
    return 0;
}

/* ---- document ---- */

yamd_md_node *yamd_md_root(yamd_md_document *doc) {
    return doc ? doc->root : NULL;
}

const yamd_md_node *yamd_md_root_const(const yamd_md_document *doc) {
    return doc ? doc->root : NULL;
}

const char *yamd_md_source(const yamd_md_document *doc, size_t *len) {
    if (len) *len = doc ? doc->source_len : 0;
    return doc ? doc->source : NULL;
}

const char *yamd_md_type_name(yamd_md_type type) {
    switch (type) {
    case YAMD_MD_DOCUMENT: return "document";
    case YAMD_MD_BLOCK_QUOTE: return "block_quote";
    case YAMD_MD_LIST: return "list";
    case YAMD_MD_ITEM: return "item";
    case YAMD_MD_CODE_BLOCK: return "code_block";
    case YAMD_MD_HTML_BLOCK: return "html_block";
    case YAMD_MD_PARAGRAPH: return "paragraph";
    case YAMD_MD_HEADING: return "heading";
    case YAMD_MD_THEMATIC_BREAK: return "thematic_break";
    case YAMD_MD_FRONT_MATTER: return "front_matter";
    case YAMD_MD_FOOTNOTE_DEF: return "footnote_def";
    case YAMD_MD_TOC: return "toc";
    case YAMD_MD_MATH_BLOCK: return "math_block";
    case YAMD_MD_DIAGRAM_BLOCK: return "diagram_block";
    case YAMD_MD_TABLE: return "table";
    case YAMD_MD_TABLE_ROW: return "table_row";
    case YAMD_MD_TABLE_CELL: return "table_cell";
    case YAMD_MD_TEXT: return "text";
    case YAMD_MD_SOFTBREAK: return "softbreak";
    case YAMD_MD_LINEBREAK: return "linebreak";
    case YAMD_MD_CODE: return "code";
    case YAMD_MD_HTML_INLINE: return "html_inline";
    case YAMD_MD_EMPH: return "emph";
    case YAMD_MD_STRONG: return "strong";
    case YAMD_MD_DEL: return "del";
    case YAMD_MD_HIGHLIGHT: return "highlight";
    case YAMD_MD_SUB: return "subscript";
    case YAMD_MD_SUP: return "superscript";
    case YAMD_MD_FOOTNOTE_REF: return "footnote_ref";
    case YAMD_MD_MATH_INLINE: return "math_inline";
    case YAMD_MD_LINK: return "link";
    case YAMD_MD_IMAGE: return "image";
    default: return "?";
    }
}

static void md_build_top_index(yamd_md_document *doc) {
    const yamd_md_node *child;
    size_t count = 0;
    free(doc->top_blocks);
    free(doc->top_spans);
    free(doc->top_shift);
    doc->top_blocks = NULL;
    doc->top_spans = NULL;
    doc->top_shift = NULL;
    doc->top_count = 0;
    doc->top_cap = 0;
    for (child = doc->root->first_child; child; child = child->next) count++;
    if (count == 0) return;
    doc->top_blocks = (yamd_md_node **)malloc(count * sizeof *doc->top_blocks);
    doc->top_spans = (size_t *)malloc(count * 2 * sizeof *doc->top_spans);
    doc->top_shift = (ptrdiff_t *)calloc(count, sizeof *doc->top_shift);
    if (!doc->top_blocks || !doc->top_spans || !doc->top_shift) {
        free(doc->top_blocks);
        free(doc->top_spans);
        free(doc->top_shift);
        doc->top_blocks = NULL;
        doc->top_spans = NULL;
        doc->top_shift = NULL;
        return;
    }
    count = 0;
    for (child = doc->root->first_child; child; child = child->next) {
        yamd_md_node *node = (yamd_md_node *)child;
        doc->top_blocks[count] = node;
        doc->top_spans[count * 2] = node->start;
        doc->top_spans[count * 2 + 1] = node->end;
        node->top_index = (int)count;
        node->applied_shift = 0;
        count++;
    }
    doc->top_count = count;
    doc->top_cap = count;
}

int yamd_md_block_count(const yamd_md_document *doc) {
    return doc ? (int)doc->top_count : 0;
}

yamd_md_node *yamd_md_block_peek(yamd_md_document *doc, int index, size_t *start, size_t *end) {
    ptrdiff_t shift;
    if (!doc || index < 0 || (size_t)index >= doc->top_count || !doc->top_blocks) {
        if (start) *start = 0;
        if (end) *end = 0;
        return NULL;
    }
    shift = doc->top_shift ? doc->top_shift[index] : 0;
    if (start) *start = (size_t)((ptrdiff_t)doc->top_spans[index * 2] + shift);
    if (end) *end = (size_t)((ptrdiff_t)doc->top_spans[index * 2 + 1] + shift);
    return doc->top_blocks[index];
}

yamd_md_node *yamd_md_block_at(yamd_md_document *doc, int index, size_t *start, size_t *end) {
    yamd_md_node *node = yamd_md_block_peek(doc, index, start, end);
    if (node) yamd_md_settle_node(doc, node);
    return node;
}

void yamd_md_last_change(const yamd_md_document *doc, int *old_first, int *old_count,
                         int *new_count) {
    if (old_first) *old_first = doc ? doc->change_old_first : 0;
    if (old_count) *old_count = doc ? doc->change_old_count : 0;
    if (new_count) *new_count = doc ? doc->change_new_count : 0;
}

int yamd_md_last_update_full(const yamd_md_document *doc) {
    return doc ? doc->last_update_full : 0;
}

yamd_md_document *yamd_md_parse(const char *text, size_t len, const yamd_md_options *options) {
    yamd_md_document *doc;
    if (!text && len) return NULL;
    doc = (yamd_md_document *)calloc(1, sizeof *doc);
    if (!doc) return NULL;
    if (options) doc->options = *options;
    else yamd_md_options_init(&doc->options);
    if (doc->options.strict) {
        /* Strict mode keeps the GFM extensions and turns off the Typora
         * dialect additions; the caller's options remain untouched. */
        doc->options.front_matter = 0;
        doc->options.admonitions = 0;
        doc->options.highlight = 0;
        doc->options.subscript = 0;
        doc->options.superscript = 0;
        doc->options.emoji = 0;
        doc->options.footnotes = 0;
        doc->options.toc = 0;
        doc->options.math = 0;
        doc->options.inline_math = 0;
        doc->options.math_paren = 0;
        doc->options.diagrams = 0;
    }
    doc->source = (char *)malloc(len + 1);
    if (!doc->source) {
        yamd_md_free(doc);
        return NULL;
    }
    if (len) memcpy(doc->source, text, len);
    doc->source[len] = 0;
    doc->source_len = len;
    doc->source_cap = len + 1;
    doc->root = md_node_new(doc, YAMD_MD_DOCUMENT, 0);
    if (!doc->root) {
        yamd_md_free(doc);
        return NULL;
    }
    doc->root->end = len;
    doc->root->content_start = 0;
    doc->root->content_end = len;
    if (!md_parse_blocks(doc)) {
        yamd_md_free(doc);
        return NULL;
    }
    md_build_top_index(doc);
    doc->root->open = 0;
    doc->root->end = len;
    doc->root->content_end = len;
    return doc;
}

static void md_shift_node(yamd_md_node *node, ptrdiff_t delta) {
    yamd_md_node *child;
    node->start = (size_t)((ptrdiff_t)node->start + delta);
    node->end = (size_t)((ptrdiff_t)node->end + delta);
    node->content_start = (size_t)((ptrdiff_t)node->content_start + delta);
    node->content_end = (size_t)((ptrdiff_t)node->content_end + delta);
    if (node->fence_close_end) {
        node->fence_close_end = (size_t)((ptrdiff_t)node->fence_close_end + delta);
    }
    for (child = node->first_child; child; child = child->next) md_shift_node(child, delta);
}

void yamd_md_settle_node(yamd_md_document *doc, yamd_md_node *node) {
    ptrdiff_t target, delta;
    int index;
    if (!doc || !node) return;
    while (node->parent && node->parent->parent) node = node->parent;
    if (!node->parent) return;
    index = node->top_index;
    if (!doc->top_shift || index < 0 || (size_t)index >= doc->top_count ||
        doc->top_blocks[index] != node)
        return;
    target = doc->top_shift[index];
    delta = target - node->applied_shift;
    if (!delta) return;
    node->applied_shift = target;
    md_shift_node(node, delta);
}

void yamd_md_settle(yamd_md_document *doc) {
    size_t i;
    if (!doc || !doc->root || !doc->top_blocks) return;
    for (i = 0; i < doc->top_count; i++)
        yamd_md_settle_node(doc, doc->top_blocks[i]);
}

/* Non-zero when [from, to) holds a link reference definition marker. A
 * footnote definition is written `[^x]: …` and carries the same marker, and a
 * document with footnotes on takes the GLOBAL route, so this one marker covers
 * both forms. */
static int md_has_definition(const char *s, size_t from, size_t to) {
    size_t i = from;
    while (i + 1 < to) {
        const char *hit = (const char *)memchr(s + i, ']', to - 1 - i);
        if (!hit) return 0;
        i = (size_t)(hit - s);
        if (s[i + 1] == ':') return 1;
        i++;
    }
    return 0;
}

/* True when the document's first line is an opener md_start_front_matter()
 * would accept: `---`, then nothing but spaces or tabs. Only spaces are allowed
 * after the three dashes and the line must start at byte 0, because a Front
 * Matter cannot be indented or nested. */
static int md_opens_with_fence(const char *s, size_t len) {
    size_t i = 3;
    if (len < 3 || memcmp(s, "---", 3) != 0) return 0;
    while (i < len && s[i] != '\n' && s[i] != '\r') {
        if (s[i] != ' ' && s[i] != '\t') return 0;
        i++;
    }
    return 1;
}

/* True when the last block of a re-parsed region is a construct whose extent
 * depends on lines the region does not contain. `was_open` comes from
 * md_parse_region: it says a block was still open when the region's last line
 * had been read, so the edit may have moved that block's real end past the
 * boundary. A closed fence always ends before the boundary, because the region
 * reaches past its closing line.
 *
 * Only five kinds can be open at the boundary *and* end somewhere else if they
 * stayed open: front matter, a fenced code block, a math block, a diagram
 * block, and an HTML block of type 1 to 5, whose terminator may have been
 * broken by the edit and which then runs on to the end of the document. Types
 * 6 and 7 end on a blank line, and a table ends on its last row: for those the
 * boundary byte is the true end either way.
 *
 * A construct nested in a quote or a list is not descended into: the container
 * itself ends on its own marker or on the region boundary, which bounds how far
 * the nested block can reach. */
static int md_region_tail_open(const yamd_md_node *container, size_t end, int was_open) {
    const yamd_md_node *node = container->last_child;
    if (!was_open || !node || node->end != end) return 0;
    switch (node->type) {
    case YAMD_MD_FRONT_MATTER:
    case YAMD_MD_MATH_BLOCK:
    case YAMD_MD_DIAGRAM_BLOCK:
        return 1;
    case YAMD_MD_HTML_BLOCK:
        return node->html_type >= 1 && node->html_type <= 5;
    case YAMD_MD_CODE_BLOCK:
        return node->fenced;
    default:
        return 0;
    }
}

static int md_full_reparse(yamd_md_document *doc, const char *text, size_t len) {
    yamd_md_options options = doc->options;
    yamd_md_document *fresh = yamd_md_parse(text, len, &options);
    if (!fresh) return 0;
    free(doc->source);
    free(doc->top_blocks);
    free(doc->top_spans);
    free(doc->top_shift);
    md_arena_free(&doc->arena);
    *doc = *fresh;
    free(fresh);
    doc->last_update_full = 1;
    doc->change_old_first = 0;
    doc->change_old_count = 0;
    doc->change_new_count = (int)doc->top_count;
    return 1;
}

int yamd_md_update(yamd_md_document *doc, const char *text, size_t len, size_t edit_start,
                   size_t edit_end) {
    size_t old_len;
    ptrdiff_t delta;
    yamd_md_node *first = NULL, *last = NULL, *before, *after;
    yamd_md_node *child;
    size_t region_start, region_end, new_start, new_end;
    yamd_md_node temp;
    yamd_md_node *inserted, *inserted_last;
    size_t first_idx = 0, last_idx = 0;
    size_t new_count = 0, tail_count = 0, needed = 0;

    if (!doc || (!text && len) || edit_start > edit_end) return 0;
    md_test_route_reset(); old_len = doc->source_len;
    doc->last_update_full = 0;
    if (edit_end > old_len) return 0;
    delta = (ptrdiff_t)len - (ptrdiff_t)old_len;

    /* Front matter is the only block that can carry document-wide metadata,
     * and it can only exist on the document's first line: an edit that touches
     * the first three bytes can create or destroy it, and no region re-parse can
     * see the document from the start of the file while it is there. Every other
     * feature the parser keeps outside the tree is either position-local (a
     * [TOC] block holds no children, a heading's anchor id is derived by the
     * renderer) or guarded where it is used (a link reference or footnote
     * definition marker inside the region takes the full parser). */
    if (doc->options.front_matter && edit_start < 3) {
        return md_test_route(MD_ROUTE_GLOBAL, doc, text, len);
    }
    if (old_len < 1024 || !doc->root || !doc->root->first_child || doc->truncated) {
        return md_test_route(MD_ROUTE_TRUNCATED, doc, text, len);
    }

    if (!doc->top_blocks || doc->top_count == 0) return md_full_reparse(doc, text, len);
    {
        size_t lo, hi;
        if (edit_start == edit_end) {
            lo = 0;
            hi = doc->top_count;
            while (lo < hi) {
                size_t mid = lo + (hi - lo) / 2;
                if ((ptrdiff_t)doc->top_spans[mid * 2] + doc->top_shift[mid] <
                    (ptrdiff_t)edit_start) lo = mid + 1;
                else hi = mid;
            }
            first_idx = lo < doc->top_count ? lo : doc->top_count - 1;
            last_idx = first_idx;
        } else {
            lo = 0;
            hi = doc->top_count;
            while (lo < hi) {
                size_t mid = lo + (hi - lo) / 2;
                if ((ptrdiff_t)doc->top_spans[mid * 2 + 1] + doc->top_shift[mid] <=
                    (ptrdiff_t)edit_start) lo = mid + 1;
                else hi = mid;
            }
            first_idx = lo;
            lo = 0;
            hi = doc->top_count;
            while (lo < hi) {
                size_t mid = lo + (hi - lo) / 2;
                if ((ptrdiff_t)doc->top_spans[mid * 2] + doc->top_shift[mid] <
                    (ptrdiff_t)edit_end) lo = mid + 1;
                else hi = mid;
            }
            if (first_idx >= doc->top_count) return md_test_route(MD_ROUTE_PAST_END, doc, text, len);
            last_idx = lo > 0 ? lo - 1 : 0;
            if (last_idx < first_idx) last_idx = first_idx;
        }
        {
            /* Both neighbours always join the region. An edit inside a block
             * can destroy it — `</div>` becoming `</biv>` stops being an HTML
             * block, `---` losing a dash stops being a thematic break, a fence
             * losing a backtick stops being code — and whatever is left can
             * merge into the block before it (a paragraph swallows the line) or
             * into the one after it. Re-parsing only the edited block would
             * leave the neighbour on its old end. The region stays local either
             * way: it is three top-level blocks, not the document. */
            if (first_idx > 0) first_idx--;
            if (last_idx + 1 < doc->top_count) last_idx++;
        }
        first = doc->top_blocks[first_idx];
        last = doc->top_blocks[last_idx];
    }
    if (!first || !last) return md_full_reparse(doc, text, len);

    region_start = (size_t)((ptrdiff_t)doc->top_spans[first_idx * 2] +
                            doc->top_shift[first_idx]);
    while (region_start > 0 && doc->source[region_start - 1] != '\n') region_start--;
    /* A closing fence belongs to no block, so the region has to reach past it:
     * otherwise the re-parse sees a fence that never closed. The last block
     * may carry a deferred shift from an earlier edit; settle just it so its
     * closing fence offset is current. */
    yamd_md_settle_node(doc, last);
    {
        size_t last_end = (size_t)((ptrdiff_t)doc->top_spans[last_idx * 2 + 1] +
                                   doc->top_shift[last_idx]);
        region_end = last == doc->root->last_child
                         ? old_len
                         : (last->fence_close_end > last_end ? last->fence_close_end : last_end);
    }
    if (region_end - region_start > (2u << 20)) return md_test_route(MD_ROUTE_REGION, doc, text, len);
    md_test_region_note(region_start, region_end);

    if (region_end < edit_end) return md_full_reparse(doc, text, len);
    new_start = region_start;
    {
        ptrdiff_t shifted = (ptrdiff_t)region_end + delta;
        if (shifted < (ptrdiff_t)new_start) return md_full_reparse(doc, text, len);
        new_end = (size_t)shifted;
        if (new_end > len) new_end = len;
    }

    /* A definition edited in the region can affect nodes outside it, so those
     * edits take the full parser. Both versions of the region have to be
     * inspected: a new marker means a definition appeared, and an old one means
     * one may have disappeared — deleting a whole definition line leaves no
     * trace in the new text, but doc->refs keeps the stale entry and every
     * later inline would resolve against a destination the source no longer
     * has. */
    if (md_has_definition(text, new_start, new_end) ||
        md_has_definition(doc->source, region_start, region_end)) {
        return md_test_route(MD_ROUTE_DEFINITION, doc, text, len);
    }

    /* A document opening with `---` is Front Matter only if a closing fence
     * follows somewhere further down, so the meaning of byte 0 depends on a
     * line that may be far below it. When the document opens with a fence but
     * has no Front Matter, the old text holds no close fence at all - otherwise
     * the block would exist - so any close the region now contains is a new one,
     * and the full parser would turn byte 0 into a block that swallows
     * everything above the edit. A region re-parse that starts below byte 0
     * cannot see that; typing `---` on a line under an unterminated opener is
     * exactly how it happens. Nothing outside the region changed, so a close
     * outside it is impossible and one scan of the new region is enough. When
     * the region does start at byte 0 the re-parse runs the same lookahead over
     * the whole source, so nothing is hidden from it and this guard is not
     * needed; the guard on edit_start < 3 above covers the other direction,
     * where the edit reaches the first line itself. */
    if (new_start > 0 && doc->options.front_matter && md_opens_with_fence(text, len) &&
        doc->root->first_child->type != YAMD_MD_FRONT_MATTER &&
        md_region_has_close_fence(text, new_start, new_end)) {
        return md_test_route(MD_ROUTE_GLOBAL, doc, text, len);
    }

    {
        size_t removed = edit_end - edit_start;
        size_t insert_len = removed + (size_t)delta;
        size_t tail = old_len - edit_end;
        size_t source_needed = len + 1;
        if (source_needed > doc->source_cap) {
            char *grown = (char *)md_test_realloc(doc->source, source_needed);
            if (!grown) return 0;
            doc->source = grown;
            doc->source_cap = source_needed;
        }
        memmove(doc->source + edit_start + insert_len, doc->source + edit_end, tail);
        if (insert_len) memcpy(doc->source + edit_start, text + edit_start, insert_len);
        doc->source[len] = 0;
        doc->source_len = len;
    }
    doc->failed = 0;
    memset(&temp, 0, sizeof temp);
    temp.type = YAMD_MD_DOCUMENT;
    temp.start = new_start;
    temp.end = new_end;
    temp.open = 1;
    if (!md_parse_region(doc, new_start, new_end, &temp)) {
        doc->failed = 0;
        return md_full_reparse(doc, text, len);
    }
    /* A block that is still open at the end of the region may have had its real
     * end moved past it by the edit, and only the full parser can see how far
     * it reaches. */
    if (md_region_tail_open(&temp, new_end, doc->region_open_at_end)) {
        doc->failed = 0;
        return md_test_route(MD_ROUTE_TAIL, doc, text, len);
    }

    {
        yamd_md_node *n;
        for (n = temp.first_child; n; n = n->next) new_count++;
        tail_count = doc->top_count - (last_idx + 1);
        needed = first_idx + new_count + tail_count;
        if (needed > doc->top_cap) {
            size_t cap = doc->top_cap ? doc->top_cap : 16;
            yamd_md_node **grown;
            size_t *spans;
            ptrdiff_t *shifts;
            while (cap < needed) cap *= 2;
            grown = (yamd_md_node **)realloc(doc->top_blocks, cap * sizeof *grown);
            if (!grown) return md_full_reparse(doc, text, len);
            doc->top_blocks = grown;
            spans = (size_t *)realloc(doc->top_spans, cap * 2 * sizeof *spans);
            if (!spans) return md_full_reparse(doc, text, len);
            doc->top_spans = spans;
            shifts = (ptrdiff_t *)realloc(doc->top_shift, cap * sizeof *shifts);
            if (!shifts) return md_full_reparse(doc, text, len);
            doc->top_shift = shifts;
            doc->top_cap = cap;
        }
    }

    before = first->prev;
    after = last->next;
    if (before) before->next = after;
    else doc->root->first_child = after;
    if (after) after->prev = before;
    else doc->root->last_child = before;

    inserted = temp.first_child;
    inserted_last = NULL;
    for (child = inserted; child; child = child->next) {
        child->parent = doc->root;
        inserted_last = child;
    }
    if (inserted) {
        inserted->prev = before;
        if (before) before->next = inserted;
        else doc->root->first_child = inserted;
        inserted_last->next = after;
        if (after) after->prev = inserted_last;
        else doc->root->last_child = inserted_last;
    } else {
        if (before) before->next = after;
        else doc->root->first_child = after;
        if (after) after->prev = before;
        else doc->root->last_child = before;
    }

    {
        yamd_md_node *n = temp.first_child;
        size_t k;
        int index_shift = (int)new_count - (int)(last_idx - first_idx + 1);
        if (index_shift != 0) {
            memmove(doc->top_blocks + first_idx + new_count,
                    doc->top_blocks + last_idx + 1, tail_count * sizeof *doc->top_blocks);
            memmove(doc->top_spans + (first_idx + new_count) * 2,
                    doc->top_spans + (last_idx + 1) * 2, tail_count * 2 * sizeof *doc->top_spans);
            memmove(doc->top_shift + first_idx + new_count,
                    doc->top_shift + last_idx + 1, tail_count * sizeof *doc->top_shift);
            for (k = first_idx + new_count; k < needed; k++)
                doc->top_blocks[k]->top_index = (int)k;
        }
        for (k = 0; k < new_count && n; k++, n = n->next) {
            doc->top_blocks[first_idx + k] = n;
            doc->top_spans[(first_idx + k) * 2] = n->start;
            doc->top_spans[(first_idx + k) * 2 + 1] = n->end;
            doc->top_shift[first_idx + k] = 0;
            n->top_index = (int)(first_idx + k);
            n->applied_shift = 0;
        }
        doc->top_count = needed;
    }
    if (after && delta != 0) {
        size_t k;
        size_t tail_lo = first_idx + new_count;
        for (k = tail_lo; k < needed; k++) doc->top_shift[k] += delta;
    }
    doc->change_old_first = (int)first_idx;
    doc->change_old_count = (int)(last_idx - first_idx + 1);
    doc->change_new_count = (int)new_count;
    doc->root->end = len;
    doc->root->content_end = len;
    return 1;
}

int yamd_md_truncated(const yamd_md_document *doc) {
    return doc ? doc->truncated : 0;
}

void yamd_md_free(yamd_md_document *doc) {
    if (!doc) return;
    free(doc->source);
    free(doc->top_blocks);
    free(doc->top_spans);
    free(doc->top_shift);
    md_arena_free(&doc->arena);
    free(doc);
}

/* ---- diagnostics ---- */

static void md_dump_node(const yamd_md_node *node, yamd_md_buf *out, int depth) {
    int i;
    for (i = 0; i < depth; i++) yamd_md_buf_puts(out, "  ");
    yamd_md_buf_puts(out, yamd_md_type_name(node->type));
    md_buf_putc(out, '[');
    md_buf_put_uint(out, (unsigned int)node->start);
    md_buf_putc(out, ',');
    md_buf_put_uint(out, (unsigned int)node->end);
    md_buf_putc(out, ')');
    if (node->literal) {
        size_t j;
        yamd_md_buf_puts(out, " \"");
        for (j = 0; j < node->literal_len; j++) {
            char c = node->literal[j];
            if (c == '\n') yamd_md_buf_puts(out, "\\n");
            else if (c == '\r') yamd_md_buf_puts(out, "\\r");
            else if (c == '\t') yamd_md_buf_puts(out, "\\t");
            else if (c == '"') yamd_md_buf_puts(out, "\\\"");
            else if (c == '\\') yamd_md_buf_puts(out, "\\\\");
            else md_buf_putc(out, c);
        }
        md_buf_putc(out, '"');
    }
    md_buf_putc(out, '\n');
    for (node = node->first_child; node; node = node->next) {
        md_dump_node(node, out, depth + 1);
    }
}

void yamd_md_dump(const yamd_md_document *doc, yamd_md_buf *out) {
    if (!doc || !doc->root) return;
    yamd_md_settle((yamd_md_document *)doc);
    md_dump_node(doc->root, out, 0);
}

/* ---- test-only update route observer ----
 *
 * yamd_md_update() records the route it took so the tests can see the two
 * fallbacks that leave no trace in the produced tree; see md_internal.h for
 * the codes. `md_test_route` notes the code and then does the full re-parse,
 * so a guard can stay a single `return` on one line. */

static int md_test_route_code = MD_ROUTE_NONE;
static size_t md_test_region_span = 0;

void md_test_route_reset(void) {
    md_test_route_code = MD_ROUTE_NONE;
    md_test_region_span = 0;
}

int md_test_route(int code, yamd_md_document *doc, const char *text, size_t len) {
    md_test_route_code = code;
    return md_full_reparse(doc, text, len);
}

int md_test_update_route(void) {
    return md_test_route_code;
}

void md_test_region_note(size_t start, size_t end) {
    md_test_region_span = end - start;
}

size_t md_test_region(void) {
    return md_test_region_span;
}
