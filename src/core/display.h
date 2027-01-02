/* Device-independent boxes produced by the math and diagram layout kernels
 * (docs/04 §4.4.5, docs/06 §6.5.8). Coordinates are relative to the parent;
 * the snapshot flattens them to absolute positions for tests.
 */
#ifndef YAMD_CORE_DISPLAY_H
#define YAMD_CORE_DISPLAY_H

#include <stddef.h>

#include "core/syntax.h"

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
    YAMD_BOX_DIAGRAM_ACTIVATION,
    /* Document layout (core/layout.h): a vertical stack of blocks, one block,
     * one line box, and one styled text run inside a line. */
    YAMD_BOX_COLUMN,
    YAMD_BOX_BLOCK,
    YAMD_BOX_LINE,
    YAMD_BOX_RUN,
    /* One picture inside a line, sized from its header before its pixels exist
     * (core/layout.h, core/png.h). */
    YAMD_BOX_IMAGE,
    /* A task item's checkbox: one square the reader can click, with its checked
     * state. Its src_start/src_end are the `[ ]`/`[x]` bytes it stands for. */
    YAMD_BOX_CHECKBOX,
    /* Formula extensions (FR-MATH-003): a rectangular border around its child
     * boxes (`size` = stroke width, `role` = NONE), and a straight segment
     * inside the non-negative box (`size` = stroke width, `checked` = 1 draws
     * bottom-left to top-right `/`, 0 draws top-left to bottom-right `\`). */
    YAMD_BOX_FRAME,
    YAMD_BOX_LINE_SEG,
    /* Subgraph container frame (Mermaid `subgraph ... end`): `text` is the
     * group title, `alt` the optional subgraph id for group-targeted edges. */
    YAMD_BOX_DIAGRAM_GROUP
} yamd_box_type;

/* `yamd_box.style` bits for YAMD_BOX_DIAGRAM_EDGE (0 = solid one-way arrow). */
#define YAMD_DIAG_EDGE_DASHED 1u
#define YAMD_DIAG_EDGE_BIDIR 2u
#define YAMD_DIAG_EDGE_ENHANCED 4u

/* What a document box is, structurally - not how it looks. The renderer needs
 * this to know which surface a block owns (a code block has a background, a
 * heading does not) and which ink its text takes; the theme resolves roles to
 * colours (core/theme.h), so a role must never carry a colour itself.
 *
 * A role is set by the layout from the Markdown node it came from, so it is the
 * same tree under every theme. That is the point: "switching the theme does not
 * change the layout" is checked by comparing snapshots, and a snapshot that
 * carried roles compares the structure as well as the geometry. */
typedef enum yamd_box_role {
    YAMD_BOX_ROLE_NONE = 0,
    YAMD_BOX_ROLE_PARAGRAPH,
    YAMD_BOX_ROLE_HEADING,
    YAMD_BOX_ROLE_QUOTE,
    YAMD_BOX_ROLE_LIST,
    YAMD_BOX_ROLE_ITEM,
    YAMD_BOX_ROLE_CODE,
    YAMD_BOX_ROLE_TABLE,
    YAMD_BOX_ROLE_TABLE_HEAD,
    YAMD_BOX_ROLE_TABLE_ROW,
    YAMD_BOX_ROLE_TABLE_CELL,
    YAMD_BOX_ROLE_RULE,
    YAMD_BOX_ROLE_ERROR
} yamd_box_role;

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
    char *text;      /* TEXT, DELIM, DIAGRAM_*, RUN; IMAGE: the source URL */
    char *alt;       /* IMAGE placeholder: alt text when pixels are unavailable */
    unsigned style;  /* RUN: YAMD_FONT_* bits from core/font.h */
    /* RUN inside a highlighted code block: the lexical class of the text, so
     * the theme picks its ink. YAMD_SYNTAX_TEXT means "no highlight". */
    yamd_syntax_kind syntax;
    /* The source bytes this box was made from, or 0/0 when it was not made from
     * any (a synthesized list bullet, a rule, a reference metric). A RUN's range
     * is the bytes of the atoms it concatenates - the display model guarantees
     * the atoms tile their block (invariant I3), so a caret offset inside a
     * block lands in exactly one run, and a run's range is what turns "which
     * byte" into "which box". */
    size_t src_start;
    size_t src_end;
    /* Structural kind of a document box; YAMD_BOX_ROLE_NONE for the math and
     * diagram boxes, which are drawn by their own kernels. */
    yamd_box_role role;
    /* The font size a run was laid out with, in points (0 for boxes that hold
     * no text). `h` is the content height of a run - ascent plus descent - which
     * is 1 em only for a face whose ascent and descent add up to the em; the
     * renderer needs the size itself to place glyphs, so it is kept. */
    double size;
    /* DIAGRAM_NODE shape (yamd_diag_shape: rect=0, round=1, diamond=2, cylinder=6);
     * 0 on other boxes. Purely visual: not part of yamd_box_snapshot(). */
    int shape;
    int rows;
    int cols;
    int checked;     /* CHECKBOX: 1 when the task item is done */
    /* GitHub Alert kind on a quote box: 0 ordinary block quote, 1 note, 2 tip,
     * 3 important, 4 warning, 5 caution (FR-MD-017). Visual-only: it picks the
     * alert accent/tint and header title, never the geometry of plain quotes. */
    int admonition;
    /* Enhanced flowchart precomputed edge route (canvas-local point pairs
     * x0,y0,x1,y1,... in route[0..2*route_count-1]) and label anchor centre.
     * Shared by screen, SVG and PDF renderers so all three draw identical lines. */
    double *route;
    int route_count;
    double label_x;
    double label_y;
    int has_label_pos;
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
const char *yamd_box_role_name(yamd_box_role role);

/* Flattens the tree into one line per box, with absolute coordinates. The
 * returned string is allocated with malloc and belongs to the caller. */
char *yamd_box_snapshot(const yamd_box *box);

#endif /* YAMD_CORE_DISPLAY_H */
