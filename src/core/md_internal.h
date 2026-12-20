/* Shared internals of the Markdown kernel. Not part of the public API. */
#ifndef YAMD_CORE_MD_INTERNAL_H
#define YAMD_CORE_MD_INTERNAL_H

#include "core/md.h"

#include <stddef.h>
#include <stdint.h>

struct md_parser;

/* Test-only white-box hook for md_inline.c's internal append path. */
int md_test_ctx_append_empty(void);

/* Test-only white-box probe for the inline allocation-failure returns: runs
 * the handler that allocates at `site` and returns its result. `fail_after`
 * lets that many allocations succeed and fails the rest; -1 is the control. */
int md_test_inline_alloc_site(int site, long fail_after);

/* Test-only white-box probe for the inline handler guards (empty emoji name,
 * missing/double script delimiter, unclosed label, find_text past the end). */
int md_test_inline_guard_site(int site);

/* Test-only white-box probe for the block scanners' defensive boundaries:
 * slice ends that land exactly on a guard, segment-to-source mapping at a gap,
 * and the grow failures inside md_add_line and the table segment array. */
int md_test_block_guard_site(int site);
int md_test_block_guard_site2(int site);
int md_test_inline_guard_site2(int site);

/* Test-only white-box view of the container/child predicate, so the type range
 * edges (BLOCK_QUOTE..TABLE_CELL) can be checked pair by pair. */
int md_test_can_contain(int parent, int child);

/* Test-only allocation fault injection: fail the nth allocation (1-based);
 * a negative value disables injection. */
void md_test_fail_alloc_after(long n);

/* Test-only fault injection for the grow paths that call realloc directly
 * (buffer growth, segment arrays, the update source buffer). Fails the nth
 * such realloc (1-based); a negative value disables injection. */
void md_test_fail_realloc_after(long n);
void *md_test_realloc(void *ptr, size_t size);

/* Test-only observer for the route yamd_md_update() takes. Guards that decide
 * between the incremental re-parse and a full one leave no trace in the tree
 * when they are bypassed — the result stays correct, the update only takes a
 * path it was not meant for — so the mutation runner cannot see them through
 * the public API. Two of them become visible once the tests look at the route
 * itself: the truncated-input guard only shows as a stale yamd_md_truncated()
 * flag, and the past-the-last-block guard only as an out-of-bounds read.
 *
 *   md_test_route_reset()     forget the previous route
 *   md_test_route(code, ...)  record `code` and re-parse the document in full
 *   md_test_update_route()    the code recorded by the last update
 *   md_test_region()          the byte span the update chose to re-parse */
#define MD_ROUTE_NONE 0      /* no classified fallback: incremental, or an unclassified one */
#define MD_ROUTE_TRUNCATED 1 /* full: truncated / shorter than 1 KiB / no top blocks */
#define MD_ROUTE_PAST_END 2  /* full: the edit starts past the last top-level block */
#define MD_ROUTE_GLOBAL 3    /* full: the edit can create or destroy front matter */
#define MD_ROUTE_REGION 4    /* full: the region is larger than the 2 MiB cap */
#define MD_ROUTE_TAIL 5      /* full: the re-parsed tail is a construct that never closed */
#define MD_ROUTE_DEFINITION 6 /* full: the region can add or drop a link reference definition */
void md_test_route_reset(void);
int md_test_route(int code, yamd_md_document *doc, const char *text, size_t len);
int md_test_update_route(void);
size_t md_test_region(void);

/* The region the last update chose, in bytes of the *old* document. Every
 * fallback leaves the choice unobservable, so the tests need to see it to pin
 * down which blocks pull their neighbours into the region. */
void md_test_region_note(size_t start, size_t end);

/* ---- memory ---- */

typedef union md_align {
    long double ld;
    void *ptr;
    long l;
    double d;
} md_align;

typedef struct md_arena_block {
    struct md_arena_block *next;
    size_t used;
    size_t cap;
    md_align data[1];
} md_arena_block;

typedef struct md_arena {
    md_arena_block *head;
} md_arena;

void *md_arena_alloc(md_arena *arena, size_t size);
char *md_arena_strndup(md_arena *arena, const char *text, size_t len);

struct md_ref {
    char *label; /* normalized: case-folded, whitespace collapsed */
    char *url;
    char *title;
    struct md_ref *next;
};

struct md_footnote {
    char *label;
    yamd_md_node *node;
    struct md_footnote *next;
};

struct yamd_md_document {
    md_arena arena;
    yamd_md_node *root;
    yamd_md_options options;
    char *source;
    size_t source_len;
    size_t source_cap;
    size_t next_id;
    struct md_ref *refs;
    struct md_footnote *footnotes;
    struct md_footnote *footnotes_tail;
    yamd_md_node **top_blocks;
    /* The same blocks' source ranges, two numbers each, in the same order: a
     * reader that walks every block (the lazy index does, at open) reads them
     * sequentially instead of following 118,000 `next` pointers through the
     * arena (TC-LAY-014). */
    size_t *top_spans;
    /* Deferred byte shift per top-level block (insert/delete changes every
     * following block's ranges by the same delta; adding it here is one
     * contiguous loop instead of walking every node in the suffix). */
    ptrdiff_t *top_shift;
    size_t top_count;
    size_t top_cap;
    int failed;
    int truncated;
    /* Set by md_parse_region: a block was still open when the region's last
     * line had been read. A region always closes what it opened, so the update
     * needs to know this before the blocks are finalized — a block that ends
     * exactly on the region boundary because it never closed may really end
     * further on. */
    int region_open_at_end;
    /* Reported by the last yamd_md_update for incremental index consumers. */
    int last_update_full;
    int change_old_first;
    int change_old_count;
    int change_new_count;
};

/* ---- buffers ---- */

int md_buf_putc(yamd_md_buf *buf, char c);
int md_buf_put_uint(yamd_md_buf *buf, unsigned int value);
int md_buf_put_escaped_html(yamd_md_buf *buf, const char *text, size_t len);
int md_buf_put_escaped_url(yamd_md_buf *buf, const char *text, size_t len);

/* ---- text helpers ---- */

/* Decodes one UTF-8 code point. Returns its byte length, or 0 on an invalid or
 * truncated sequence. */
size_t md_utf8_decode(const char *text, size_t len, unsigned int *cp);
int md_is_unicode_punct(unsigned int cp);
int md_is_unicode_space(unsigned int cp);
int md_is_cjk_char(unsigned int cp);
int md_is_ascii_punct(unsigned int c);
int md_is_space_or_tab(int c);

/* Finds a named character reference (without the leading '&' and trailing
 * ';'). Returns the UTF-8 bytes and sets *len, or NULL. */
const char *md_entity_lookup(const char *name, size_t name_len, size_t *len);
const char *md_emoji_lookup(const char *name, size_t name_len, size_t *len);

/* Decodes one entity starting at '&' into `out`. Returns bytes consumed, or 0. */
size_t md_decode_entity(const char *s, size_t i, size_t end, yamd_md_buf *out);

/* Scanners shared with inline links; both work on raw content, not source. */
int md_scan_destination(const char *s, size_t *pos, size_t end, size_t *from, size_t *to);
int md_scan_title(const char *s, size_t *pos, size_t end, size_t *from, size_t *to);

/* Processes backslash escapes and entities; returns an arena string. */
char *md_unescape_text(struct md_parser *p, const char *s, size_t len, size_t *out_len);

/* ---- tree ---- */

yamd_md_node *md_node_new(yamd_md_document *doc, yamd_md_type type, size_t start);
void md_node_append(yamd_md_node *parent, yamd_md_node *child);
void md_node_unlink(yamd_md_node *node);
void md_node_insert_after(yamd_md_node *node, yamd_md_node *sibling);

/* ---- parser ---- */

/* One run of leaf content bytes that maps 1:1 onto the source. Virtual spaces
 * from a partially consumed tab map to the tab's source byte. */
typedef struct md_seg {
    size_t raw_start;
    size_t src_start;
    size_t len;
} md_seg;

typedef struct md_parser {
    yamd_md_document *doc;
    yamd_md_node *root;
    size_t line_start;
    size_t line_end;   /* one past the last byte before the line ending */
    size_t next_line;  /* one past the line ending */
    size_t pos;        /* current byte offset in the line */
    size_t column;     /* current visual column, 0-based */
    int partially_consumed_tab;
    size_t next_nonspace;
    size_t next_nonspace_column;
    size_t indent;
    int blank;
    yamd_md_node *tip;
    yamd_md_node *oldtip;
    yamd_md_node *last_matched;
    int all_closed;
    yamd_md_buf content;      /* pending leaf content, one line at a time */
    yamd_md_node *content_node;
    md_seg *segs;             /* content byte -> source byte, built with content */
    size_t seg_count;
    size_t seg_cap;
    /* Set by yamd_md_ensure_inlines: parse only the blocks whose inlines are
     * still pending, and leave the rest alone. The block pass leaves it 0, so
     * a plain parse walks every leaf exactly as before. */
    int only_pending;
} md_parser;

int md_parse_blocks(yamd_md_document *doc);
int md_parse_region(yamd_md_document *doc, size_t from, size_t to, yamd_md_node *root);

/* Non-zero when [from, to) holds a line that would close a Front Matter: three
 * dashes or three dots, then nothing but spaces or tabs. `from` must be a line
 * start. Shared by the parser's forward lookahead (which decides whether a
 * leading `---` opens a block at all) and the update path (which needs to know
 * whether an edit created such a line, since that changes what byte 0 means).
 * Both sides must agree byte for byte: a scan that accepts a line the block
 * loop will not leaves a block open to the end of the document. */
int md_region_has_close_fence(const char *s, size_t from, size_t to);

/* Maps a byte offset in the pending content to a source offset. */
size_t md_raw_to_source(const md_seg *segs, size_t seg_count, size_t raw, size_t raw_len);

/* Parses inlines from `text` (pending content at `base`), appending child
 * nodes to `block`. Ranges are mapped to source offsets through `segs`. */
int md_parse_inlines(md_parser *parser, yamd_md_node *block, const char *text, size_t len,
                     size_t base, const md_seg *segs, size_t seg_count);

/* Parses link reference definitions at the start of a paragraph's raw content.
 * Returns the number of bytes consumed and may turn the paragraph into an
 * empty node (which the caller then removes). */
size_t md_parse_reference_definitions(md_parser *parser, yamd_md_node *paragraph);
size_t md_parse_reference_definitions_text(md_parser *parser, const char *text, size_t len);

/* Normalizes a link label as CommonMark does: trim, collapse internal
 * whitespace, case-fold ASCII. Returns an arena copy. */
char *md_normalize_label(md_parser *parser, const char *text, size_t len);
const struct md_ref *md_lookup_ref(const yamd_md_document *doc, const char *label);

/* Footnote definitions, in document order. */
void md_register_footnote(md_parser *parser, yamd_md_node *node, const char *label,
                          size_t label_len);
const struct md_footnote *md_lookup_footnote(const yamd_md_document *doc, const char *label);
int md_footnote_number(const yamd_md_document *doc, const char *label);

#endif /* YAMD_CORE_MD_INTERNAL_H */
