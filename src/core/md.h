/* The Markdown parsing kernel: blocks, inlines, source ranges (docs/04 §4.4.3,
 * docs/06 §6.5.3).
 *
 * The tree keeps byte offsets into the parsed source. Every node's range
 * contains its children's ranges, and siblings are ordered and do not overlap
 * (invariant I2). Callers get the source back through the node ranges; the
 * parser keeps its own copy of the text, so the caller's buffer may be freed
 * after yamd_md_parse returns.
 */
#ifndef YAMD_CORE_MD_H
#define YAMD_CORE_MD_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum yamd_md_type {
    YAMD_MD_DOCUMENT = 0,
    YAMD_MD_BLOCK_QUOTE,
    YAMD_MD_LIST,
    YAMD_MD_ITEM,
    YAMD_MD_CODE_BLOCK,
    YAMD_MD_HTML_BLOCK,
    YAMD_MD_PARAGRAPH,
    YAMD_MD_HEADING,
    YAMD_MD_THEMATIC_BREAK,
    YAMD_MD_FRONT_MATTER,
    YAMD_MD_FOOTNOTE_DEF,
    YAMD_MD_TOC,
    YAMD_MD_MATH_BLOCK,
    YAMD_MD_DIAGRAM_BLOCK,
    YAMD_MD_TABLE,
    YAMD_MD_TABLE_ROW,
    YAMD_MD_TABLE_CELL,
    YAMD_MD_TEXT,
    YAMD_MD_SOFTBREAK,
    YAMD_MD_LINEBREAK,
    YAMD_MD_CODE,
    YAMD_MD_HTML_INLINE,
    YAMD_MD_EMPH,
    YAMD_MD_STRONG,
    YAMD_MD_DEL,
    YAMD_MD_HIGHLIGHT,
    YAMD_MD_SUB,
    YAMD_MD_SUP,
    YAMD_MD_FOOTNOTE_REF,
    YAMD_MD_MATH_INLINE,
    YAMD_MD_LINK,
    YAMD_MD_IMAGE
} yamd_md_type;

typedef struct yamd_md_node {
    yamd_md_type type;
    size_t id; /* stable across an incremental update */
    struct yamd_md_node *parent;
    struct yamd_md_node *first_child;
    struct yamd_md_node *last_child;
    struct yamd_md_node *prev;
    struct yamd_md_node *next;

    /* The node's full range, including its markers, and the range of its
     * content without markers (docs/04 §4.4.3). Byte offsets into the source
     * passed to yamd_md_parse. A top-level block can carry a deferred range
     * shift after an incremental insert/delete (see yamd_md_settle); the
     * block's spans are always current through yamd_md_block_at. */
    size_t start;
    size_t end;
    size_t content_start;
    size_t content_end;
    /* Top-level blocks only: their index in the dense block array, and how
     * much of the document's deferred suffix shift is already in these ranges
     * (see yamd_md_settle). */
    ptrdiff_t applied_shift;
    int top_index;

    /* Leaf content: paragraph text, code block text, HTML block text, or the
     * decoded text of a text/code inline. NULL for container nodes. */
    const char *literal;
    size_t literal_len;

    /* Links and images. */
    const char *url;
    const char *title;
    const char *label;
    size_t label_len;

    /* Headings 1 to 6; list start number; fence character and length. */
    int level;
    int list_start;
    int ordered;
    int tight;
    int admonition; /* 0 none, 1 note, 2 tip, 3 important, 4 warning, 5 caution */
    int columns;
    int align; /* table cell: 0 none, 1 left, 2 center, 3 right */
    int header; /* table row */
    /* Table: the delimiter row's dash count per column, `columns` entries.
     * FR-TBL-005 puts a column's width in those dashes, so the layout takes the
     * width from the source instead of measuring the content - which also means
     * typing inside a table never reflows its columns. Arena memory, freed with
     * the document; NULL for a table with no delimiter row to read. */
    int *col_dashes;
    int fenced;
    int html_type;
    char bullet;
    char list_delim;
    char fence_char;
    int fence_len;
    int fence_offset; /* how far the opening fence was indented */

    /* The info string of a fenced code block (raw; the renderer unescapes it),
     * and the list marker geometry the continuation rule needs. */
    const char *info;
    size_t info_len;
    int marker_offset;
    int padding;

    /* Internal parser state; callers should not rely on it. */
    int open;
    int last_line_blank;
    int task; /* 0: not a task item, 1: unchecked, 2: checked */

    /* Deferred inline parsing: the raw content and the mapping from content
     * bytes back to source bytes, kept until every reference definition in
     * the document has been collected. */
    const void *inline_segs;
    size_t inline_seg_count;
    size_t inline_offset;

    /* Where the closing fence line ends, for code, math and diagram blocks.
     * A block's own range stops *before* its closing fence, so the incremental
     * update needs this to include that line in the region it re-parses; zero
     * means the fence never closed. */
    size_t fence_close_end;

    /* Non-zero while this block's inlines have not been parsed yet: the
     * document was parsed with `defer_inlines` and nobody has asked for them
     * (yamd_md_ensure_inlines). A leaf with this set has its literal but no
     * children, so a reader that lays the block out must ask first. */
    int inlines_pending;
} yamd_md_node;

/* Parser options. The CommonMark reader leaves every extension off; the GFM
 * reader turns on the GitHub extensions, and the Typora reader adds the
 * dialect's Front Matter, admonitions, highlight, sub/superscript, Emoji,
 * footnotes and the [TOC] block.
 * `strict` is Typora's stricter GFM mode (FR-WYS-020); it is accepted now and
 * takes effect with the extensions it constrains. */
/* How display formulas are numbered (FR-MATH-004).
 *
 * The numbers are not part of the tree: yamd_md_render_html hands them out in
 * document order, the same way it hands out heading anchors and footnote
 * numbers. Keeping them out of the tree means the parser's output is a function
 * of the text alone, so switching the mode does not invalidate a parse and an
 * edit in the middle of a document does not renumber nodes. It is a rendering
 * option, so `strict` leaves it alone. */
typedef enum yamd_md_math_numbering {
    /* No numbers, no `\ref` resolution: the current output, byte for byte. */
    YAMD_MD_MATH_NUMBER_NONE = 0,
    /* Only formulas carrying a `\label`, the AMS `equation` rule. */
    YAMD_MD_MATH_NUMBER_LABELLED = 1,
    /* Every display formula. */
    YAMD_MD_MATH_NUMBER_ALL = 2
} yamd_md_math_numbering;

typedef struct yamd_md_options {
    int strict;
    int tables;
    int strikethrough;
    int tasklists;
    int autolinks;
    int tagfilter;
    int front_matter;
    int admonitions;
    int highlight;
    int subscript;
    int superscript;
    int emoji;
    int footnotes;
    int toc;
    int math;
    int diagrams;
    /* One of yamd_md_math_numbering. */
    int math_numbering;
    /* Parse the block structure now, and each block's inlines the first time
     * somebody asks (yamd_md_ensure_inlines). Off by default: an eager parse is
     * what every other caller and every spec example expects.
     *
     * The reading view turns it on because inline parsing is most of a parse
     * and a screen needs a few dozen blocks, not 118,000: on the 10 MB document
     * the inlines are 350 ms of the 520 ms the parser spends, and all but a
     * hundredth of them are for paragraphs nobody is looking at yet. */
    int defer_inlines;
    /* A list or quote marker only starts a block when a space or tab follows
     * it ("- ", "1. ", "> "); a bare "-", "1." or ">" stays paragraph text.
     * Off for CommonMark spec parsing, on for Typora-mode editing/rendering.
     * Inside an already open quote a bare ">" line still continues it, which
     * is how Enter separates quoted paragraphs. */
    int marker_space;
    /* Four leading spaces never open an indented code block in Typora-mode
     * editing/rendering: the spaces stay ordinary paragraph text and code
     * blocks come from fences (Ctrl+Shift+K or ```). Off for CommonMark spec
     * parsing so the reference examples still pass. */
    int no_indented_code;
    /* Inline `$...$` math switch (FR-MATH-002). `math` controls `$$...$$` and
     * other display blocks; this flag alone controls `$...$`. Off in init/gfm,
     * on in typora. */
    int inline_math;
    /* `\(...\)` inline and `\[...\]` block math delimiters (FR-MATH-002).
     * Enables both delimiters regardless of `inline_math` and `math`. Off in
     * every preset, including typora. */
    int math_paren;
    /* Preserve soft line breaks in HTML from yamd_md_render_html as `<br>\n`
     * instead of `\n` (FR-MD-004). HTML export uses the export options instead,
     * so the two never affect each other. Off in every preset. */
    int preserve_softbreak;
    /* Preserve runs of 2+ ASCII spaces in text runs in HTML from
     * yamd_md_render_html (alternating space and `&nbsp;`, FR-MD-004). Off in
     * every preset. */
    int preserve_spaces;
} yamd_md_options;

void yamd_md_options_init(yamd_md_options *options);
void yamd_md_options_gfm(yamd_md_options *options);
void yamd_md_options_typora(yamd_md_options *options);

typedef struct yamd_md_document yamd_md_document;

/* Parses `len` bytes of UTF-8. Returns NULL when the input cannot be parsed
 * because memory ran out. An empty input is a document with no children. */
yamd_md_document *yamd_md_parse(const char *text, size_t len, const yamd_md_options *options);
void yamd_md_free(yamd_md_document *doc);

/* Non-zero when the parser stopped early because the input exceeded a safety
 * limit (nesting depth or a single line's length). The returned tree is a
 * valid prefix; the caller should show a "content too complex" placeholder
 * rather than presenting it as complete. */
int yamd_md_truncated(const yamd_md_document *doc);

/* Parses the inlines of `node` and its descendants if `defer_inlines` left them
 * unparsed, and does nothing at all where they are already there - calling it
 * twice is not a second set of children. `node` may be any block, not just a
 * top-level one; NULL means the whole document.
 *
 * This is the other half of `defer_inlines`: the tree is a valid prefix until
 * somebody asks, and the reader that lays a block out is the one that asks.
 * Returns 0, or -1 when out of memory (the document is marked failed). */
int yamd_md_ensure_inlines(yamd_md_document *doc, yamd_md_node *node);

/* Non-zero when some block under `node` (or `node` itself) still has deferred
 * inlines. A document parsed without `defer_inlines` answers 0 for free. */
int yamd_md_inlines_pending(const yamd_md_node *node);

/* Applies one edit to `doc` in place. `edit_start` and `edit_end` are offsets
 * in the old source; `text` is the full new source. Returns false when the
 * edit or the new source cannot be applied. */
int yamd_md_update(yamd_md_document *doc, const char *text, size_t len,
                   size_t edit_start, size_t edit_end);

/* Applies any deferred range shift to the subtree that `node` belongs to
 * (after an incremental edit that changed the document's length). Ranges of
 * the edited region are current immediately; untouched blocks that follow it
 * carry the length delta lazily so an insert/delete does not walk every node in
 * the document. Most readers get this automatically: yamd_md_block_at settles
 * the block it returns and yamd_md_ensure_inlines settles the block before
 * parsing its inlines. A caller that walks the tree from the root itself
 * (dumps, HTML reference output) calls yamd_md_settle first. */
void yamd_md_settle(yamd_md_document *doc);
void yamd_md_settle_node(yamd_md_document *doc, yamd_md_node *node);

/* The dense block array without settling the block: the lazy index's pointer
 * comparison and its span estimates do not need the child ranges, and settling
 * every block during an edit would undo the point of the deferred shift. */
yamd_md_node *yamd_md_block_peek(yamd_md_document *doc, int index, size_t *start, size_t *end);

/* Which blocks the last successful yamd_md_update re-parsed: old indices
 * [old_first, old_first + old_count) became new indices
 * [old_first, old_first + new_count). Spans outside them stay valid. */
void yamd_md_last_change(const yamd_md_document *doc, int *old_first, int *old_count,
                         int *new_count);
/* Non-zero when the last update fell back to a full re-parse (node pointers
 * changed everywhere; an index built on the old tree must be rebuilt). */
int yamd_md_last_update_full(const yamd_md_document *doc);

yamd_md_node *yamd_md_root(yamd_md_document *doc);
const yamd_md_node *yamd_md_root_const(const yamd_md_document *doc);

/* The top-level blocks, in document order. `yamd_md_block_at` hands back the
 * block's node and the source range it covers, both read from the dense arrays
 * the parser builds after parsing - a caller that walks every block reads them
 * in order instead of following 118,000 `next` pointers through the arena
 * (TC-LAY-014). It returns NULL for an index out of range and writes 0 to the
 * ranges. The document is not const because the node is the caller's to use
 * for layout, which may materialize its inlines (yamd_md_ensure_inlines). */
int yamd_md_block_count(const yamd_md_document *doc);
yamd_md_node *yamd_md_block_at(yamd_md_document *doc, int index, size_t *start, size_t *end);

/* Maps a source byte offset inside a leaf's content to the corresponding byte
 * offset in its literal (`node->literal`). For a top-level block the two are
 * the same offset; a fenced code block inside a quote or list has its prefix
 * ("> ", list indentation) stripped from the literal, so its raw line starts
 * are shorter than the source line starts. Returns (size_t)-1 when `src` is
 * outside the node's content range. */
size_t yamd_md_source_to_raw(const yamd_md_node *node, size_t src);

/* The parsed bytes that node ranges index into, and their length. Valid until
 * the document is updated or freed. The lazy layout reads it to estimate a
 * block's height from the number of source lines before laying it out
 * (core/lazy.h). */
const char *yamd_md_source(const yamd_md_document *doc, size_t *len);

/* The stable name used in diagnostics and tests, e.g. "paragraph". */
const char *yamd_md_type_name(yamd_md_type type);

/* Emoji name prefix search for completion (FR-WYS-018). Matching is ASCII
 * case-insensitive and follows the table's lexicographic order. Both return
 * 0 when `prefix` is NULL with `prefix_len > 0`; `prefix_len == 0` matches all
 * names (even when `prefix` is NULL). */
int yamd_md_emoji_count_prefix(const char *prefix, size_t prefix_len);
/* Skips the first `start_index` matches (negative treated as 0) and writes up
 * to `max_out` static string pointers to `names` and `utf8s` (never NULL on a
 * non-zero return; caller does not free them). Returns the number written
 * (0..max_out), or 0 when `max_out <= 0` or either output array is NULL. */
int yamd_md_emoji_prefix(const char *prefix, size_t prefix_len, int start_index,
                         const char **names, const char **utf8s, int max_out);

/* A growable byte buffer, used by the renderer and by tests. */
typedef struct yamd_md_buf {
    char *data;
    size_t len;
    size_t cap;
} yamd_md_buf;

void yamd_md_buf_init(yamd_md_buf *buf);
void yamd_md_buf_free(yamd_md_buf *buf);
int yamd_md_buf_append(yamd_md_buf *buf, const char *data, size_t len);
int yamd_md_buf_puts(yamd_md_buf *buf, const char *text);

/* Renders the tree as CommonMark's HTML, the reference output the spec tests
 * compare against (docs/06 §6.5.3, TC-MD-001/002). */
void yamd_md_render_html(const yamd_md_document *doc, yamd_md_buf *out);

/* Export-time rendering options (docs/06 §6.5.10, FR-IO-002). Export output
 * never lets document content become executable (NFR-SEC-004): raw HTML blocks
 * and inline tags are escaped as text and unsafe URL schemes on links/images
 * are replaced with "#". */
struct yamd_theme;

typedef struct yamd_md_html_export_options {
    /* Emit a <nav class="outline"> before the body with nested links to every
     * heading. Headings always receive id attributes in export mode. */
    int outline;
    /* Theme palette for formula/diagram SVG colours; NULL uses the built-in
     * light theme. */
    const struct yamd_theme *theme;
    /* Optional image URL rewrite (used to inline local images as data URIs).
     * Called with the raw markdown image URL; return 1 when a replacement was
     * appended to `out` (unescaped raw URL), 0 to keep the original. */
    int (*image_url)(void *user, const char *url, size_t len, yamd_md_buf *out);
    void *image_user;
    /* Export-time FR-MD-004 switches, independent of doc->options: soft breaks
     * render as `<br>\n` (hard breaks stay `<br />\n`) and runs of 2+ ASCII
     * spaces in text runs alternate `' '` and `&nbsp;` (code/pre untouched).
     * Both default to 0. */
    int preserve_softbreak;
    int preserve_spaces;
} yamd_md_html_export_options;

/* Renders the tree as safe HTML for export: raw HTML is escaped, unsafe
 * link/image schemes (javascript:, vbscript:, and data: except safe raster
 * image data URLs on images) become "#", headings get ids and `options->outline`
 * adds the outline navigation. */
void yamd_md_render_html_export(const yamd_md_document *doc, yamd_md_buf *out,
                                const yamd_md_html_export_options *options);

/* A compact tree dump for failing tests: one node per line, with type, source
 * range and, for leaves, the literal. */
void yamd_md_dump(const yamd_md_document *doc, yamd_md_buf *out);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_CORE_MD_H */
