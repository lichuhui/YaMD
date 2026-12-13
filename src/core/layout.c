#include "core/layout.h"

#include "core/font.h"
#include "core/grapheme.h"
#include "core/md.h"
#include "core/utf8.h"

#include <stdlib.h>
#include <string.h>

void yamd_layout_options_init(yamd_layout_options *options) {
    if (!options) return;
    options->width = 640.0;
    options->font_size = YAMD_BOX_FONT_SIZE;
    options->line_height = 1.6;
    options->block_gap = 0.0;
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
            yamd_box_append(block, line);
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
            yamd_box_append(block, line);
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
        yamd_box_append(block, line);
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

yamd_box *yamd_layout_document(const yamd_md_document *doc, const yamd_layout_options *options) {
    yamd_layout_options defaults;
    const yamd_md_node *root, *child;
    yamd_box *column;

    if (!doc) return NULL;
    if (!options) {
        yamd_layout_options_init(&defaults);
        options = &defaults;
    }
    root = yamd_md_root_const(doc);
    if (!root) return NULL;
    column = yamd_box_new(YAMD_BOX_COLUMN);
    if (!column) return NULL;
    for (child = root->first_child; child; child = child->next) {
        yamd_box *block = NULL;
        if (child->type == YAMD_MD_PARAGRAPH) {
            block = lay_inline_block(child, options);
        } else {
            continue; /* not laid out yet; see the note in core/layout.h */
        }
        if (!block) {
            yamd_box_free(column);
            return NULL;
        }
        block->y = column->last_child
                       ? column->last_child->y + column->last_child->h + options->block_gap
                       : 0.0;
        block->x = 0.0;
        yamd_box_append(column, block);
    }
    {
        const yamd_box *block;
        double widest = 0.0;
        double height = 0.0;
        for (block = column->first_child; block; block = block->next) {
            if (block->w > widest) widest = block->w;
            height = block->y + block->h;
        }
        column->w = widest;
        column->h = height;
    }
    return column;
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
