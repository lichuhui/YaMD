/* Interactive diagram board model (plan A): a flowchart laid out by the
 * diagram kernel (`yamd_diag_parse` + `yamd_diag_layout`) converted into a
 * flat list of movable cards and links that a UI adapter can render with a
 * node-board widget. Pure C and UI-free so the mapping is unit-testable
 * without a window. */
#ifndef YAMD_CORE_DIAGRAM_BOARD_H
#define YAMD_CORE_DIAGRAM_BOARD_H

#include <stddef.h>

#include "core/display.h"

typedef struct yamd_diag_board_item {
    int id;                 /* board item id (1..n, unique) */
    float x, y, w, h;       /* current canvas position and size */
    float init_x, init_y;   /* original laid-out position (for reset) */
    char *text;             /* owned UTF-8 label, '\n' for line breaks */
    char *id_text;          /* owned node/subgraph id */
    int shape;              /* yamd_diag_shape (0 for group pins) */
    float font_size;        /* label point size */
    int is_group_pin;       /* 1: compact endpoint card for a subgraph id */
} yamd_diag_board_item;

typedef struct yamd_diag_board_link {
    int id;                 /* board link id (unique, well above item ids) */
    int from, to;           /* indices into items[] */
    char *label;            /* owned single-line label, or NULL */
    int dashed;             /* 1: dashed stroke */
    int start_arrow;        /* 1: arrow head at source (bidirectional edge) */
    int end_arrow;          /* 1: arrow head at target */
} yamd_diag_board_link;

typedef struct yamd_diag_board_model {
    yamd_diag_board_item *items;
    int item_count;
    yamd_diag_board_link *links;
    int link_count;
    float min_x, min_y, max_x, max_y; /* bounding box of all item rects */
    size_t src_start, src_end;        /* source range of the diagram block */
    char *info;                       /* owned info string (e.g. mermaid) */
} yamd_diag_board_model;

/* Converts a flowchart canvas (`yamd_diag_layout` result with
 * DIAGRAM_NODE / DIAGRAM_GROUP / DIAGRAM_EDGE children) to board items and
 * links. Subgraph background frames are not cards (they would overlap their
 * members and steal z-order); subgraph ids referenced by edges get a small
 * group-pin card placed in the band header space above its member cards.
 * Returns 1 on success, 0 when there are no flow nodes or on OOM. */
int yamd_diag_board_build_from_canvas(const yamd_box *canvas_root,
                                      size_t src_start, size_t src_end,
                                      const char *info,
                                      yamd_diag_board_model *out);

/* Finds a flow diagram in `text`: when `prefer_offset_only` is non-zero only
 * a diagram containing `preferred_offset` is chosen (context menu); otherwise
 * a diagram containing `preferred_offset` (caret) wins, falling back to the
 * first flow diagram in the document (View menu). Sequence diagrams and other
 * non-flow diagram kinds are skipped. Returns 1 and fills `out`, or 0. */
int yamd_diag_board_build_from_md(const char *text, size_t len,
                                  size_t preferred_offset,
                                  int prefer_offset_only,
                                  yamd_diag_board_model *out);

/* Non-zero when an `yamd_md_parse` node is a flowchart-capable diagram block
 * (mermaid / flow fence or a mermaid fence not marked sequence). */
int yamd_diag_board_node_is_flow_candidate(int node_type, int fenced,
                                           const char *info, size_t info_len,
                                           const char *literal, size_t literal_len);

/* Recomputes min_x/min_y/max_x/max_y from the current item positions. */
void yamd_diag_board_recompute_bounds(yamd_diag_board_model *m);

/* Restores every item to its original position and recomputes bounds. */
void yamd_diag_board_reset_positions(yamd_diag_board_model *m);

/* Frees all owned memory and zeroes the model. Safe on NULL/zero model. */
void yamd_diag_board_free(yamd_diag_board_model *m);

#endif /* YAMD_CORE_DIAGRAM_BOARD_H */
