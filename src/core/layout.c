#include "core/layout.h"

#include "core/font.h"
#include "core/grapheme.h"
#include "core/md.h"
#include "core/utf8.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void yamd_layout_options_init(yamd_layout_options *options) {
    if (!options) return;
    options->width = 640.0;
    options->font_size = YAMD_BOX_FONT_SIZE;
    options->line_height = 1.6;
}

/* ---------------------------------------------------------------------------
 * Flattening: inline nodes become a flat list of break-aware atoms.
 *
 * One atom is one grapheme cluster, not one code point: the cluster is the unit
 * the caret and the renderer already agree on, so a break between two atoms can
 * never split what a reader sees as one character.
 * ------------------------------------------------------------------------- */

typedef struct lay_atom {
    const char *src; /* bytes of the cluster, NULL for a synthesized space */
    size_t len;
    uint32_t cp; /* first code point; drives the break classification */
    unsigned style;
    double advance;
    int hard; /* a forced break: no glyphs, ends the line */
} lay_atom;

typedef struct lay_atoms {
    lay_atom *items;
    size_t count;
    size_t cap;
    int failed;
} lay_atoms;

static int lay_atoms_push(lay_atoms *list, const lay_atom *atom) {
    if (list->failed) return 0;
    if (list->count == list->cap) {
        size_t cap = list->cap ? list->cap * 2 : 64;
        lay_atom *grown = (lay_atom *)realloc(list->items, cap * sizeof *grown);
        if (!grown) {
            list->failed = 1;
            return 0;
        }
        list->items = grown;
        list->cap = cap;
    }
    list->items[list->count++] = *atom;
    return 1;
}

/* The style a child inherits, plus what its own node adds. A link and an image
 * add nothing: a link is a colour, which the renderer takes from the theme, and
 * an image is not text. */
static unsigned lay_inline_style(unsigned style, yamd_md_type type) {
    switch (type) {
    case YAMD_MD_STRONG: return style | YAMD_FONT_BOLD;
    case YAMD_MD_EMPH: return style | YAMD_FONT_ITALIC;
    case YAMD_MD_CODE: return style | YAMD_FONT_MONO;
    case YAMD_MD_DEL: return style | YAMD_FONT_STRIKE;
    case YAMD_MD_HIGHLIGHT: return style | YAMD_FONT_HIGHLIGHT;
    default: return style;
    }
}

static void lay_flatten(const yamd_md_node *node, unsigned style,
                        const yamd_layout_options *options, lay_atoms *out) {
    const yamd_md_node *child;
    if (!node) return;
    switch (node->type) {
    case YAMD_MD_TEXT:
    case YAMD_MD_CODE: {
        const char *s = node->literal;
        size_t len = node->literal_len;
        size_t i = 0;
        unsigned use = lay_inline_style(style, node->type);
        if (!s) return;
        while (i < len) {
            size_t next = yamd_grapheme_next(s, len, i);
            lay_atom atom;
            memset(&atom, 0, sizeof atom);
            if (next <= i) next = i + 1;
            atom.src = s + i;
            atom.len = next - i;
            if (yamd_utf8_decode(s, len, i, &atom.cp) <= 0) atom.cp = 0xFFFD;
            atom.style = use;
            atom.advance = yamd_font_char_advance(atom.cp, use, options->font_size);
            if (!lay_atoms_push(out, &atom)) return;
            i = next;
        }
        return;
    }
    case YAMD_MD_SOFTBREAK:
    case YAMD_MD_LINEBREAK: {
        lay_atom atom;
        memset(&atom, 0, sizeof atom);
        atom.cp = ' ';
        atom.style = style;
        atom.hard = node->type == YAMD_MD_LINEBREAK;
        /* A soft break is a space that the source happens to spell as a
         * newline; it is a break opportunity exactly like a typed space. */
        if (!atom.hard) atom.advance = yamd_font_char_advance(' ', style, options->font_size);
        if (!lay_atoms_push(out, &atom)) return;
        return;
    }
    case YAMD_MD_IMAGE:
    case YAMD_MD_MATH_INLINE:
    case YAMD_MD_HTML_INLINE:
    case YAMD_MD_FOOTNOTE_REF:
        /* Not laid out yet. Dropping them keeps the line measuring honest about
         * what it does contain instead of inventing a width. */
        return;
    default:
        break;
    }
    for (child = node->first_child; child; child = child->next) {
        lay_flatten(child, lay_inline_style(style, child->type), options, out);
    }
}

/* ---------------------------------------------------------------------------
 * Break classification.
 *
 * The policy is "a break is allowed unless something forbids it": that is what
 * makes Chinese wrap between any two characters without a per-pair table, and
 * it is also what UAX #14 amounts to for Latin text once words and the marks
 * that may not be stranded are excluded. So there is deliberately no "East
 * Asian wide" range here - under this policy a Han character needs no rule of
 * its own, and a rule with no effect is worse than no rule. What does need
 * stating is the small set of pairs that must not be split.
 * ------------------------------------------------------------------------- */

static int lay_is_space(uint32_t cp) { return cp == ' ' || cp == '\t'; }

static int lay_is_word(uint32_t cp) {
    return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') || (cp >= '0' && cp <= '9') ||
           cp == '_' || cp == '\'' || cp == 0x2019;
}

/* Punctuation that may not start a line. */
static int lay_is_closing(uint32_t cp) {
    switch (cp) {
    case ',': case '.': case ';': case ':': case '!': case '?':
    case ')': case ']': case '}': case '%': case '/':
    case 0x3001: case 0x3002:               /* 、。 */
    case 0xFF0C: case 0xFF0E: case 0xFF1B: case 0xFF1A: case 0xFF01: case 0xFF1F:
    case 0x300D: case 0x300F: case 0x3011: case 0x3015: case 0x3009: case 0x300B:
    case 0x201D: case 0x2019: case 0x3005: case 0x301C:
        return 1;
    default:
        return 0;
    }
}

/* Punctuation that may not end a line. */
static int lay_is_opening(uint32_t cp) {
    switch (cp) {
    case '(': case '[': case '{':
    case 0xFF08: case 0x3014: case 0x300A: case 0x3008: case 0x300C: case 0x300E:
    case 0x3010: case 0x201C: case 0x2018:
        return 1;
    default:
        return 0;
    }
}

/* May a line start at atom `i` (with `i` > 0)? */
static int lay_break_before(const lay_atom *items, size_t i) {
    uint32_t prev = items[i - 1].cp;
    uint32_t cur = items[i].cp;

    if (items[i - 1].hard) return 1;
    /* A space is a break opportunity in its own right, and the space itself
     * never reaches the next line because a trailing space is trimmed. That is
     * why this rule sits above the closing-mark rule: cutting after the space
     * and letting the mark open the next line is the break UAX #14 describes,
     * while forbidding it here moves the cut to *before* the space, so the
     * following line starts with a space instead.
     *
     * Coupling to watch: a line's *leading* spaces are not trimmed today
     * (lay_trim_end only trims the tail), which is the only reason this rule
     * changes anything visible - `ab ,c` at 20 points comes out "ab" / ",c"
     * with it and "ab" / " ,c" without. Once leading spaces are trimmed both
     * policies produce the same line, this rule becomes unobservable, and it
     * should be deleted along with that fix: a rule with no effect is worse
     * than no rule. */
    if (lay_is_space(prev)) return 1;
    /* A closing mark belongs to what precedes it, an opening mark to what
     * follows: neither may be stranded at the other end of a line. */
    if (lay_is_closing(cur)) return 0;
    if (lay_is_opening(prev)) return 0;
    if (lay_is_word(prev) && lay_is_word(cur)) return 0;
    return 1;
}

/* ---------------------------------------------------------------------------
 * Line boxes.
 * ------------------------------------------------------------------------- */

static double lay_measure(const lay_atom *items, size_t from, size_t to) {
    double width = 0.0;
    size_t i;
    for (i = from; i < to; i++) width += items[i].advance;
    return width;
}

/* Trailing spaces hang: they take up room in the source but never push a line
 * past the margin, so a break drops them. */
static size_t lay_trim_end(const lay_atom *items, size_t from, size_t to) {
    while (to > from && lay_is_space(items[to - 1].cp) && !items[to - 1].hard) to--;
    return to;
}

/* One run per style, with the bytes of its atoms concatenated. */
static yamd_box *lay_make_line(const lay_atom *items, size_t from, size_t to,
                               const yamd_layout_options *options, double *out_width) {
    yamd_box *line = yamd_box_new(YAMD_BOX_LINE);
    yamd_font_metrics vertical = yamd_font_vertical(options->font_size);
    double content = vertical.ascent + vertical.descent;
    double leading = options->line_height * options->font_size - content;
    size_t i = from;

    if (!line) return NULL;
    line->h = options->line_height * options->font_size;
    line->baseline = leading / 2.0 + vertical.ascent;
    while (i < to) {
        unsigned style = items[i].style;
        size_t j = i;
        size_t bytes = 0;
        size_t k;
        char *text;
        yamd_box *run;

        while (j < to && items[j].style == style) {
            bytes += items[j].len;
            j++;
        }
        text = (char *)malloc(bytes + 1);
        if (!text) {
            yamd_box_free(line);
            return NULL;
        }
        bytes = 0;
        for (k = i; k < j; k++) {
            if (items[k].len) memcpy(text + bytes, items[k].src, items[k].len);
            bytes += items[k].len;
        }
        text[bytes] = '\0';

        run = yamd_box_new(YAMD_BOX_RUN);
        if (!run) {
            free(text);
            yamd_box_free(line);
            return NULL;
        }
        run->text = text;
        run->style = style;
        run->w = lay_measure(items, i, j);
        run->h = content;
        run->baseline = vertical.ascent;
        run->x = (line->last_child ? line->last_child->x + line->last_child->w : 0.0);
        run->y = leading / 2.0;
        yamd_box_append(line, run);
        i = j;
    }
    line->w = lay_measure(items, from, to);
    if (out_width) *out_width = line->w;
    return line;
}

/* Appends a line under the last one. A block's lines stack on their own, so the
 * y of every line after the first is decided here rather than left at zero: only
 * a one-line block would survive the mistake, and every other block would draw
 * its lines on top of each other. */
static void lay_append_line(yamd_box *block, yamd_box *line) {
    line->x = 0.0;
    line->y = block->last_child ? block->last_child->y + block->last_child->h : 0.0;
    yamd_box_append(block, line);
}

/* Breaks the atoms of one block into lines and stacks them into a block box. */
static yamd_box *lay_block_from_atoms(lay_atoms *list, const yamd_layout_options *options) {
    yamd_box *block = yamd_box_new(YAMD_BOX_BLOCK);
    lay_atom *items = list->items;
    size_t count = list->count;
    size_t line_start = 0;
    size_t i = 0;
    size_t opportunity = 0;
    int have_opportunity = 0;
    double cursor = 0.0;
    double widest = 0.0;

    if (!block) return NULL;
    while (i < count) {
        if (items[i].hard) {
            yamd_box *line = lay_make_line(items, line_start, lay_trim_end(items, line_start, i),
                                           options, NULL);
            if (!line) goto fail;
            lay_append_line(block, line);
            i++;
            line_start = i;
            cursor = 0.0;
            have_opportunity = 0;
            continue;
        }
        if (i > line_start && cursor + items[i].advance > options->width) {
            size_t cut = (have_opportunity && opportunity > line_start) ? opportunity : i;
            yamd_box *line = lay_make_line(items, line_start,
                                           lay_trim_end(items, line_start, cut), options, NULL);
            if (!line) goto fail;
            lay_append_line(block, line);
            line_start = cut;
            cursor = lay_measure(items, line_start, i);
            have_opportunity = 0;
            continue;
        }
        cursor += items[i].advance;
        i++;
        if (i < count && lay_break_before(items, i)) {
            opportunity = i;
            have_opportunity = 1;
        }
    }
    if (line_start < count || block->last_child == NULL) {
        yamd_box *line = lay_make_line(items, line_start, lay_trim_end(items, line_start, count),
                                       options, NULL);
        if (!line) goto fail;
        lay_append_line(block, line);
    }
    {
        const yamd_box *line;
        double y = 0.0;
        for (line = block->first_child; line; line = line->next) {
            if (line->w > widest) widest = line->w;
            y += line->h;
        }
        block->w = widest;
        block->h = y;
        block->baseline = block->first_child ? block->first_child->baseline : block->h;
    }
    return block;

fail:
    yamd_box_free(block);
    return NULL;
}

static yamd_box *lay_inline_block(const yamd_md_node *node, const yamd_layout_options *options) {
    lay_atoms list;
    yamd_box *block;

    memset(&list, 0, sizeof list);
    lay_flatten(node, YAMD_FONT_REGULAR, options, &list);
    if (list.failed) {
        free(list.items);
        return NULL;
    }
    block = lay_block_from_atoms(&list, options);
    free(list.items);
    return block;
}

/* ---------------------------------------------------------------------------
 * Block metrics.
 *
 * These are this project's reference numbers, not a browser's defaults. They
 * are all exact at the 16 point base size, which is what lets a snapshot name
 * them without rounding: 0.6 x 32 = 19.2, 0.15 x 32 = 4.8, 0.75 x 16 = 12,
 * 1.5 x 16 = 24, 0.5 x 16 = 8.
 * ------------------------------------------------------------------------- */

#define LAY_RULE_THICKNESS 1.0
#define LAY_QUOTE_INDENT 24.0       /* where a quote's content starts */
#define LAY_MARKER_GAP 8.0          /* between a list marker and its text */
#define LAY_PARAGRAPH_SPACE 12.0    /* below a paragraph, a quote or a list */
#define LAY_RULE_SPACE 12.0         /* above and below a thematic break */
#define LAY_LOOSE_ITEM_SPACE 8.0    /* between the items of a loose list */
#define LAY_HEADING_SPACE_ABOVE 0.6 /* times the heading's own size */
#define LAY_HEADING_SPACE_BELOW 0.15
#define LAY_CODE_INSET 8.0          /* between the block edge and the line numbers */
#define LAY_CODE_GAP 12.0           /* between the last number and the first column */

/* h1 twice the body, h2 1.5, h3 1.25, h4 to h6 the body size. */
static const double lay_heading_scale[6] = { 2.0, 1.5, 1.25, 1.0, 1.0, 1.0 };

static double lay_heading_size(int level, double base) {
    if (level < 1 || level > 6) return base;
    return base * lay_heading_scale[level - 1];
}

/* Space above and below a block, in points. Kept on the box rather than inside
 * its height so a snapshot names the spacing separately from the content. */
static void lay_space(yamd_box *box, double above, double below) {
    box->margin_top = above;
    box->margin_bottom = below;
}

typedef struct lay_context {
    const yamd_layout_options *options;
    /* Inside a list item the item owns the spacing, so the blocks it contains
     * add none: a paragraph keeping its 12 points inside a tight list is
     * exactly what "tight" says not to do. */
    int in_list;
} lay_context;

/* Lays out the inline content of `node` at `width` and `font_size`, so a
 * heading is the same code path at a larger size. */
static yamd_box *lay_text_block(const yamd_md_node *node, double width, double font_size,
                                const lay_context *ctx) {
    yamd_layout_options scaled = *ctx->options;
    scaled.width = width;
    scaled.font_size = font_size;
    return lay_inline_block(node, &scaled);
}

/* A run with its own copy of `len` bytes, placed inside a line. The caller
 * passes the line's own vertical geometry, so every run in a line shares one
 * baseline. */
static yamd_box *lay_run(const char *s, size_t len, unsigned style, double x, double width,
                         double y, const yamd_layout_options *options) {
    yamd_font_metrics vertical = yamd_font_vertical(options->font_size);
    yamd_box *run = yamd_box_new(YAMD_BOX_RUN);
    char *copy;

    if (!run) return NULL;
    copy = (char *)malloc(len + 1);
    if (!copy) {
        yamd_box_free(run);
        return NULL;
    }
    if (len) memcpy(copy, s, len);
    copy[len] = '\0';
    run->text = copy;
    run->style = style;
    run->x = x;
    run->y = y;
    run->w = width;
    run->h = vertical.ascent + vertical.descent;
    run->baseline = vertical.ascent;
    return run;
}

/* Stacks the block children of `parent` into a box of `type`, each child laid
 * out at `width`. The container's height is its content: the last child's
 * bottom edge, with no trailing margin, so a document ends where its text ends.
 * Returns NULL only when an allocation failed. */
static yamd_box *lay_blocks(const yamd_md_node *parent, yamd_box_type type, double width,
                            const lay_context *ctx);

/* The marker a list item shows. A canonical bullet replaces whatever character
 * the source used: the marker is a property of the list, not of the text. */
static void lay_item_marker(const yamd_md_node *list, int index, char *out, size_t cap) {
    if (list->ordered) {
        snprintf(out, cap, "%d%c", list->list_start + index, list->list_delim ? list->list_delim : '.');
    } else {
        /* U+2022 BULLET. Written as an escape so the byte sequence does not
         * depend on the source encoding; four bytes, terminator included. */
        memcpy(out, "\xE2\x80\xA2", 4);
    }
}

/* Splits the next source line out of a code literal: [*cursor, *end) is the
 * line, and *cursor moves past the terminator. Returns 0 when no line is left,
 * so an empty literal is one empty line and a trailing newline closes the last
 * line instead of opening another - which is what an editor shows.
 *
 * Both the counting pass and the layout pass below use this, on purpose: two
 * copies of the splitting rule would disagree about a CR-LF pair or a trailing
 * newline, and the gutter would then be sized for a line count nobody lays out.
 */
static int lay_code_span(const char *s, size_t len, size_t *cursor, size_t *end) {
    size_t i = *cursor;
    if (i > len) return 0;
    *end = i;
    while (*end < len && s[*end] != '\n' && s[*end] != '\r') (*end)++;
    if (*end >= len) {
        *cursor = len + 1; /* the last line has no terminator */
        return 1;
    }
    *cursor = (s[*end] == '\r' && *end + 1 < len && s[*end + 1] == '\n') ? *end + 2 : *end + 1;
    if (*cursor >= len) *cursor = len + 1; /* a trailing terminator opens no line */
    return 1;
}

/* One source line: the number right-aligned in the gutter, the text in the
 * column after it, both monospace. The line is as wide as its text, whatever
 * the available width is - code does not wrap, the viewport scrolls. */
static yamd_box *lay_code_line(const char *text, size_t len, int number, double gutter,
                               double code_x, const yamd_layout_options *options) {
    double size = options->font_size;
    yamd_font_metrics vertical = yamd_font_vertical(size);
    double leading = options->line_height * size - (vertical.ascent + vertical.descent);
    char digits[16];
    double label_w, text_w;
    yamd_box *line = yamd_box_new(YAMD_BOX_LINE);
    yamd_box *label, *run;

    if (!line) return NULL;
    snprintf(digits, sizeof digits, "%d", number);
    label_w = yamd_font_advance(digits, strlen(digits), YAMD_FONT_MONO, size);
    text_w = yamd_font_advance(text, len, YAMD_FONT_MONO, size);
    label = lay_run(digits, strlen(digits), YAMD_FONT_MONO,
                    LAY_CODE_INSET + gutter - label_w, label_w, leading / 2.0, options);
    run = lay_run(text, len, YAMD_FONT_MONO, code_x, text_w, leading / 2.0, options);
    if (!label || !run) {
        yamd_box_free(label);
        yamd_box_free(run);
        yamd_box_free(line);
        return NULL;
    }
    line->h = options->line_height * size;
    line->baseline = leading / 2.0 + vertical.ascent;
    line->w = code_x + text_w;
    yamd_box_append(line, label);
    yamd_box_append(line, run);
    return line;
}

/* A fenced code block: numbers, monospace text, one line box per source line.
 *
 * It ignores the available width by design. Wrapping code changes what the code
 * says, so the block keeps its natural width and the viewport grows a
 * horizontal scrollbar when that width is more than the column offers; a test
 * cannot see a scrollbar, so it asserts the property that makes one appear.
 */
static yamd_box *lay_code_block(const yamd_md_node *node, const lay_context *ctx) {
    const char *s = node->literal ? node->literal : "";
    size_t len = node->literal ? node->literal_len : 0;
    double size = ctx->options->font_size;
    double digit_w = yamd_font_char_advance('0', YAMD_FONT_MONO, size);
    double line_h = ctx->options->line_height * size;
    double gutter, code_x, widest = 0.0, y = 0.0;
    size_t cursor = 0, end = 0, lines = 0, digits = 1, k = 0;
    yamd_box *block, *line;
    int number = 0;

    while (lay_code_span(s, len, &cursor, &end)) lines++;
    for (k = lines; k >= 10; k /= 10) digits++;
    gutter = digit_w * (double)digits;
    code_x = LAY_CODE_INSET + gutter + LAY_CODE_GAP;

    block = yamd_box_new(YAMD_BOX_BLOCK);
    if (!block) return NULL;
    cursor = 0;
    for (;;) {
        size_t start = cursor; /* lay_code_span moves the cursor past the line */
        if (!lay_code_span(s, len, &cursor, &end)) break;
        line = lay_code_line(s + start, end - start, ++number, gutter, code_x, ctx->options);
        if (!line) goto fail;
        line->x = 0.0;
        line->y = y;
        y += line_h;
        if (line->w > widest) widest = line->w;
        yamd_box_append(block, line);
    }
    block->w = widest;
    block->h = y;
    block->baseline = block->first_child ? block->first_child->baseline : y;
    lay_space(block, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
    return block;

fail:
    yamd_box_free(block);
    return NULL;
}

/* One item: the marker hanging on the left, the content column next to it.
 * The content is laid out at the reduced width, so every line of it - not just
 * the first - starts at the same x. That is the hanging indent. */
static yamd_box *lay_item(const yamd_md_node *item, int index, const yamd_md_node *list,
                          double width, const lay_context *ctx) {
    lay_context inner = *ctx;
    double size = ctx->options->font_size;
    double leading =
        ctx->options->line_height * size - (yamd_font_vertical(size).ascent +
                                            yamd_font_vertical(size).descent);
    char marker[16];
    size_t len;
    double marker_w, content_x;
    yamd_box *box = yamd_box_new(YAMD_BOX_BLOCK);
    yamd_box *label, *content;

    if (!box) return NULL;
    lay_item_marker(list, index, marker, sizeof marker);
    len = strlen(marker);
    marker_w = yamd_font_advance(marker, len, YAMD_FONT_REGULAR, size);
    /* The content column is the marker plus the gap, so a marker wider than the
     * indent pushes the text right instead of overlapping it: a bullet or a
     * one-digit number is 16 points wide and lands on 24, while "10." is 24 and
     * lands on 32. There is deliberately no "at least the indent" clamp - it
     * could never fire, because every marker is at least two characters wide,
     * and an unreachable branch is as bad as an unused rule. */
    content_x = marker_w + LAY_MARKER_GAP;

    inner.in_list = 1;
    content = lay_blocks(item, YAMD_BOX_BLOCK, width - content_x, &inner);
    if (!content) {
        yamd_box_free(box);
        return NULL;
    }
    /* Same vertical geometry as a run inside a line, so the marker's baseline
     * sits on the first line's baseline. */
    label = lay_run(marker, len, YAMD_FONT_REGULAR, 0.0, marker_w, leading / 2.0, ctx->options);
    if (!label) {
        yamd_box_free(content);
        yamd_box_free(box);
        return NULL;
    }
    content->x = content_x;
    content->y = 0.0;
    yamd_box_append(box, label);
    yamd_box_append(box, content);
    box->w = content_x + content->w;
    box->h = content->h;
    box->baseline = content->baseline;
    return box;
}

/* A list is a stack of items. A tight list puts them edge to edge; a loose one -
 * any blank line between two items - separates them. */
static yamd_box *lay_list(const yamd_md_node *node, double width, const lay_context *ctx) {
    yamd_box *box = yamd_box_new(YAMD_BOX_BLOCK);
    const yamd_md_node *item;
    double cursor = 0.0;
    double widest = 0.0;
    int index = 0;

    if (!box) return NULL;
    for (item = node->first_child; item; item = item->next) {
        yamd_box *laid;
        if (item->type != YAMD_MD_ITEM) continue;
        laid = lay_item(item, index, node, width, ctx);
        if (!laid) {
            yamd_box_free(box);
            return NULL;
        }
        laid->x = 0.0;
        laid->y = box->last_child ? cursor + (node->tight ? 0.0 : LAY_LOOSE_ITEM_SPACE) : 0.0;
        cursor = laid->y + laid->h;
        if (laid->w > widest) widest = laid->w;
        yamd_box_append(box, laid);
        index++;
    }
    box->w = widest;
    box->h = cursor;
    lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
    return box;
}

/* Lays out one child node. Returns 0 with a box, 1 when the type is not laid
 * out yet, and -1 when an allocation failed; NULL alone would not say which. */
static int lay_one_block(const yamd_md_node *node, double width, const lay_context *ctx,
                         yamd_box **out) {
    double base = ctx->options->font_size;
    yamd_box *box = NULL;

    *out = NULL;
    switch (node->type) {
    case YAMD_MD_PARAGRAPH:
        box = lay_text_block(node, width, base, ctx);
        if (box) lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
        break;
    case YAMD_MD_HEADING: {
        double size = lay_heading_size(node->level, base);
        box = lay_text_block(node, width, size, ctx);
        /* The space scales with the heading, not with the body: an h1 that
         * pushed the same 19.2 points as an h4 would look bolted on. */
        if (box) {
            lay_space(box, ctx->in_list ? 0.0 : size * LAY_HEADING_SPACE_ABOVE,
                      ctx->in_list ? 0.0 : size * LAY_HEADING_SPACE_BELOW);
        }
        break;
    }
    case YAMD_MD_THEMATIC_BREAK:
        box = yamd_box_rule(width, LAY_RULE_THICKNESS);
        if (box) lay_space(box, LAY_RULE_SPACE, LAY_RULE_SPACE);
        break;
    case YAMD_MD_BLOCK_QUOTE: {
        yamd_box *child;
        box = lay_blocks(node, YAMD_BOX_BLOCK, width - LAY_QUOTE_INDENT, ctx);
        if (box) {
            for (child = box->first_child; child; child = child->next) {
                child->x = LAY_QUOTE_INDENT;
            }
            /* The indent is part of the quote's width, so the box still hugs its
             * content the way a paragraph does. */
            box->w += LAY_QUOTE_INDENT;
            lay_space(box, 0.0, ctx->in_list ? 0.0 : LAY_PARAGRAPH_SPACE);
        }
        break;
    }
    case YAMD_MD_CODE_BLOCK:
        box = lay_code_block(node, ctx);
        break;
    case YAMD_MD_LIST:
        box = lay_list(node, width, ctx);
        break;
    default:
        return 1; /* not laid out yet; see the note in core/layout.h */
    }
    if (!box) return -1;
    *out = box;
    return 0;
}

static yamd_box *lay_blocks(const yamd_md_node *parent, yamd_box_type type, double width,
                            const lay_context *ctx) {
    yamd_box *box = yamd_box_new(type);
    const yamd_md_node *child;
    double cursor = 0.0;
    double widest = 0.0;

    if (!box) return NULL;
    for (child = parent->first_child; child; child = child->next) {
        yamd_box *block = NULL;
        int rc = lay_one_block(child, width, ctx, &block);
        if (rc < 0) {
            yamd_box_free(box);
            return NULL;
        }
        if (rc > 0) continue;
        block->x = 0.0;
        /* The first block ignores its margin_top: the container owns the space
         * above it, so a quote's first paragraph does not start 12 points down
         * and a document does not open with a blank band. */
        block->y = box->last_child
                       ? cursor + box->last_child->margin_bottom + block->margin_top
                       : 0.0;
        cursor = block->y + block->h;
        if (block->x + block->w > widest) widest = block->x + block->w;
        yamd_box_append(box, block);
    }
    box->w = widest;
    box->h = cursor;
    box->baseline = box->first_child ? box->first_child->baseline : cursor;
    return box;
}

yamd_box *yamd_layout_document(const yamd_md_document *doc, const yamd_layout_options *options) {
    yamd_layout_options defaults;
    lay_context ctx;
    const yamd_md_node *root;

    if (!doc) return NULL;
    if (!options) {
        yamd_layout_options_init(&defaults);
        options = &defaults;
    }
    root = yamd_md_root_const(doc);
    if (!root) return NULL;
    ctx.options = options;
    ctx.in_list = 0;
    return lay_blocks(root, YAMD_BOX_COLUMN, options->width, &ctx);
}

char *yamd_layout_line_text(const yamd_box *line) {
    const yamd_box *run;
    size_t total = 0;
    size_t used = 0;
    char *text;

    if (!line) return NULL;
    for (run = line->first_child; run; run = run->next) {
        if (run->text) total += strlen(run->text);
    }
    text = (char *)malloc(total + 1);
    if (!text) return NULL;
    for (run = line->first_child; run; run = run->next) {
        size_t len;
        if (!run->text) continue;
        len = strlen(run->text);
        memcpy(text + used, run->text, len);
        used += len;
    }
    text[used] = '\0';
    return text;
}
