/* The math kernel: a small TeX-subset parser and box layout for M7.
 *
 * The parser covers the commands the M7 examples use: atoms, groups, scripts,
 * \frac, \sqrt, \left...\right, \sum/\int/\prod, \text{...} and matrix-like
 * environments (matrix, pmatrix, bmatrix, Bmatrix, vmatrix, Vmatrix, aligned,
 * cases).
 * Layout is device independent: metrics come from display.c's reference
 * metric, or from the font chain a caller passes to yamd_math_layout_fonts so
 * symbol boxes are as wide as the glyphs the renderer will draw.
 */
#ifndef YAMD_CORE_MATH_H
#define YAMD_CORE_MATH_H

#include <stddef.h>

#include "core/display.h"

struct yamd_font_chain;

typedef enum yamd_math_type {
    YAMD_MATH_ROW = 0,
    YAMD_MATH_SYMBOL,
    YAMD_MATH_FRAC,
    YAMD_MATH_SQRT,
    YAMD_MATH_SCRIPT,
    YAMD_MATH_BIGOP,
    YAMD_MATH_DELIM,
    YAMD_MATH_MATRIX,
    YAMD_MATH_LABEL,
    YAMD_MATH_SPACE,
    YAMD_MATH_TEXT, /* \text{...}: literal text run, not a sequence of math symbols */
    /* FR-MATH-003 extensions, appended so existing type values stay stable. */
    YAMD_MATH_CANCEL,
    YAMD_MATH_BCANCEL,
    YAMD_MATH_BBOX, /* text: optional bracket option string, or NULL */
    YAMD_MATH_BINOM,
    YAMD_MATH_OVERLINE,
    YAMD_MATH_UNDERLINE
} yamd_math_type;

/* Math style: display ($$...$$) stacks large-operator limits and uses the
 * display operator variant; text ($...$) puts limits to the right with the
 * smaller text-style operator variant. */
typedef enum yamd_math_style {
    YAMD_MATH_STYLE_DISPLAY = 0,
    YAMD_MATH_STYLE_TEXT = 1
} yamd_math_style;

typedef struct yamd_math_node yamd_math_node;

struct yamd_math_node {
    yamd_math_type type;
    char *text;
    yamd_math_node *first_child;
    yamd_math_node *next;
    yamd_math_node *base;
    yamd_math_node *sup;
    yamd_math_node *sub;
    yamd_math_node **cells;
    int rows;
    int cols;
    double space_em; /* YAMD_MATH_SPACE width in em of the surrounding size */
};

typedef struct yamd_math_error {
    int set;
    size_t position;
    const char *message;
} yamd_math_error;

/* Parses a formula. Returns NULL and fills `error` on a syntax error. */
yamd_math_node *yamd_math_parse(const char *tex, size_t len, yamd_math_error *error);
void yamd_math_free(yamd_math_node *node);
/* Test-only allocation failure hook: fail the allocation after `n` successes
 * (-1 disables). Used to exercise OOM cleanup paths in formula parsing. */
void yamd_math_test_fail_alloc_after(int n);

/* The `\label{name}` of a formula, or NULL. `\label` produces a node so that
 * the tree records it, but that node has no width: it disappears in layout and
 * the formula keeps its shape. */
const char *yamd_math_label(const yamd_math_node *node);

const char *yamd_math_type_name(yamd_math_type type);

/* A textual tree dump for structural tests. malloc'ed, caller frees. */
char *yamd_math_dump(const yamd_math_node *node);

/* Lays the formula out at the reference font size. The returned tree is
 * malloc'ed and is released with yamd_box_free. */
yamd_box *yamd_math_layout(const yamd_math_node *node);

/* The same, with every text box measured against `fonts` (may be NULL, or a
 * chain with no faces, for the reference metric). The editor paints glyphs
 * with the chain's real advances, so a formula laid out with the reference
 * metric alone puts a wide symbol like "m" at half its drawn width; the
 * document layout therefore passes the view's fonts here. */
yamd_box *yamd_math_layout_fonts(const yamd_math_node *node,
                                 const struct yamd_font_chain *fonts);

/* Style-aware variants of the two entry points above. yamd_math_layout and
 * yamd_math_layout_fonts remain display style for compatibility. */
yamd_box *yamd_math_layout_style(const yamd_math_node *node, yamd_math_style style);
yamd_box *yamd_math_layout_fonts_style(const yamd_math_node *node,
                                       const struct yamd_font_chain *fonts,
                                       yamd_math_style style);

#endif /* YAMD_CORE_MATH_H */
