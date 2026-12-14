/* Device-independent boxes produced by the math and diagram layout kernels
 * (docs/04 §4.4.5, docs/06 §6.5.8). Coordinates are relative to the parent;
 * the snapshot flattens them to absolute positions for tests.
 */
#ifndef YAMD_CORE_DISPLAY_H
#define YAMD_CORE_DISPLAY_H

#include <stddef.h>

typedef enum yamd_box_type {
    YAMD_BOX_ROW = 0,
    YAMD_BOX_TEXT,
    YAMD_BOX_RULE,
    YAMD_BOX_FRAC,
    YAMD_BOX_SQRT,
    YAMD_BOX_SCRIPT,
    YAMD_BOX_BIGOP,
    YAMD_BOX_DELIM,
    YAMD_BOX_MATRIX,
    YAMD_BOX_CANVAS,
    YAMD_BOX_DIAGRAM_NODE,
    YAMD_BOX_DIAGRAM_EDGE,
    YAMD_BOX_DIAGRAM_ACTOR,
    YAMD_BOX_DIAGRAM_MESSAGE,
    /* Document layout (core/layout.h): a vertical stack of blocks, one block,
     * one line box, and one styled text run inside a line. */
    YAMD_BOX_COLUMN,
    YAMD_BOX_BLOCK,
    YAMD_BOX_LINE,
    YAMD_BOX_RUN,
    /* One picture inside a line, sized from its header before its pixels exist
     * (core/layout.h, core/png.h). */
    YAMD_BOX_IMAGE
} yamd_box_type;

typedef struct yamd_box yamd_box;

struct yamd_box {
    yamd_box_type type;
    double x;
    double y;
    double w;
    double h;
    double baseline; /* distance from the top to the baseline */
    /* Space above and below a block box, in points (core/layout.h). The vertical
     * stacker adds the previous block's margin_bottom to the next block's
     * margin_top; margins do not collapse, because the only margin interaction a
     * reading view needs is "how far apart are two blocks". */
    double margin_top;
    double margin_bottom;
    char *text;      /* TEXT, DELIM, DIAGRAM_*, RUN */
    unsigned style;  /* RUN: YAMD_FONT_* bits from core/font.h */
    int rows;
    int cols;
    yamd_box *first_child;
    /* Maintained by yamd_box_append. A paragraph with a thousand runs would
     * otherwise cost a list walk per append, which is the whole cost of
     * laying a long line out. */
    yamd_box *last_child;
    yamd_box *next;
};

#define YAMD_BOX_FONT_SIZE 16.0

yamd_box *yamd_box_new(yamd_box_type type);
yamd_box *yamd_box_text(const char *text);
yamd_box *yamd_box_rule(double width, double thickness);
void yamd_box_append(yamd_box *parent, yamd_box *child);
void yamd_box_free(yamd_box *box);

/* Width of a text run with the deterministic reference metric: 8 units per
 * ASCII character, 16 per non-ASCII code point, 4 per space. */
double yamd_box_text_width(const char *text);

const char *yamd_box_type_name(yamd_box_type type);

/* Flattens the tree into one line per box, with absolute coordinates. The
 * returned string is allocated with malloc and belongs to the caller. */
char *yamd_box_snapshot(const yamd_box *box);

#endif /* YAMD_CORE_DISPLAY_H */
