/* Diagram layout for M7: a Mermaid/flow/sequence subset plus FR-DIA-004 types
 * (pie, classDiagram, stateDiagram/stateDiagram-v2, gantt, erDiagram). The
 * original parser covers `graph`/`flowchart` flowcharts with labelled nodes and
 * edges, and `sequenceDiagram` participants and messages. FR-DIA-004 diagrams
 * lay out on a deterministic non-overlapping grid of DIAGRAM_NODE boxes with
 * DIAGRAM_EDGE boxes (`alt` = "src_id->dst_id") drawn by existing renderers.
 */
#ifndef YAMD_CORE_DIAG_H
#define YAMD_CORE_DIAG_H

#include <stddef.h>

#include "core/display.h"
#include "core/theme.h"

typedef enum yamd_diag_kind {
    YAMD_DIAG_FLOW = 1,
    YAMD_DIAG_SEQUENCE = 2,
    /* FR-DIA-004: appended values; FLOW and SEQUENCE keep their numbers. */
    YAMD_DIAG_PIE = 3,
    YAMD_DIAG_CLASS = 4,
    YAMD_DIAG_STATE = 5,
    YAMD_DIAG_GANTT = 6,
    YAMD_DIAG_ER = 7
} yamd_diag_kind;

/* Sub-type discriminator for yamd_diag (`sub_kind` field). Old flow and
 * sequence diagrams report YAMD_DIAG_SUB_NONE. */
typedef enum yamd_diag_subtype {
    YAMD_DIAG_SUB_NONE = 0,
    YAMD_DIAG_SUB_PIE = 1,
    YAMD_DIAG_SUB_CLASS = 2,
    YAMD_DIAG_SUB_STATE = 3,
    YAMD_DIAG_SUB_GANTT = 4,
    YAMD_DIAG_SUB_ER = 5
} yamd_diag_subtype;

/* Flowchart node shapes (FR-DIA-001). Mermaid flow supports RECT, ROUND `(...)`
 * (`[(...)]` maps to CYLINDER) and DIAMOND `{...}`; flowchart.js `id=>type:`
 * definitions record the shape matching their `type` keyword. */
typedef enum yamd_diag_shape {
    YAMD_DIAG_SHAPE_RECT = 0,         /* operation */
    YAMD_DIAG_SHAPE_ROUND = 1,        /* start / end (terminator capsule) */
    YAMD_DIAG_SHAPE_DIAMOND = 2,      /* condition */
    YAMD_DIAG_SHAPE_PARALLELOGRAM = 3, /* inputoutput */
    YAMD_DIAG_SHAPE_SUBROUTINE = 4,   /* subroutine */
    YAMD_DIAG_SHAPE_PARALLEL = 5,     /* parallel */
    YAMD_DIAG_SHAPE_CYLINDER = 6      /* Mermaid database `[(Label)]` */
} yamd_diag_shape;

typedef struct yamd_diag yamd_diag;

/* hint: 0 detects from the source, 1 forces flow, 2 forces sequence.
 * Flowchart.js sources (any `id=>type:` definition line with a flowchart.js type)
 * parse as YAMD_DIAG_FLOW under both hint 0 and hint 1; Mermaid `graph`/`flowchart`
 * headers and sequence diagrams keep their original syntax. The five FR-DIA-004
 * headers (first non-blank, non-comment, non-directive line's first word, ASCII
 * case-insensitive; `%%`/`#`/`//` comments and `accTitle`/`accDescr` skipped) are
 * recognised under hint 0 and under hint 2; under hint 2 a source whose first
 * word is not one of them still parses as sequence (e.g. ```sequence blocks).
 * ` ```mermaid ` blocks pass hint 0 via layout.c's lay_diagram_hint. */
yamd_diag *yamd_diag_parse(const char *source, size_t len, int hint);
void yamd_diag_free(yamd_diag *diag);
yamd_diag_kind yamd_diag_get_kind(const yamd_diag *diag);
/* Alias of yamd_diag_get_kind (returns diag->kind); NULL gives YAMD_DIAG_FLOW. */
yamd_diag_kind yamd_diag_hint(const yamd_diag *diag);
yamd_diag_subtype yamd_diag_sub_kind(const yamd_diag *diag);
/* Optional diagram title (pie/gantt), or NULL when none was declared. */
const char *yamd_diag_title(const yamd_diag *diag);
/* Pie slice numeric value at node index, 0.0 for non-pie/out-of-range/NULL. */
double yamd_diag_node_value_at(const yamd_diag *diag, int idx);
char *yamd_diag_dump(const yamd_diag *diag);
yamd_box *yamd_diag_layout(const yamd_diag *diag);

/* Mermaid-inspired palette for enhanced flowcharts (subgraphs, shapes and
 * obstacle-routed edges). Shared by screen, SVG and PDF renderers. */
typedef struct yamd_diag_flow_palette {
    yamd_rgba node_fill;
    yamd_rgba node_stroke;
    yamd_rgba group_fill;
    yamd_rgba group_stroke;
    yamd_rgba edge;
    yamd_rgba label_fill;
} yamd_diag_flow_palette;

void yamd_diag_flow_palette_for(const yamd_theme *theme, yamd_diag_flow_palette *out);

/* Read-only structural queries for tests and exporters. Count queries return 0
 * for a NULL diagram; `*_at` accessors return 0 (or NULL) on out-of-range index
 * without touching the out pointers. Returned strings are borrowed from `diag`
 * and remain valid until the next mutation or yamd_diag_free. */
int yamd_diag_is_flowchart_js(const yamd_diag *diag);
int yamd_diag_node_count(const yamd_diag *diag);
int yamd_diag_edge_count(const yamd_diag *diag);
int yamd_diag_node_at(const yamd_diag *diag, int idx, const char **id, const char **label);
int yamd_diag_node_shape_at(const yamd_diag *diag, int idx);
int yamd_diag_edge_at(const yamd_diag *diag, int idx, int *src, int *dst);
const char *yamd_diag_edge_label_at(const yamd_diag *diag, int idx);

/* FR-DIA-004 syntax subset and data conventions:
 * - pie: `pie [title T]`, standalone `title T`, `"Label" : N` or `Label : N` with
 *   finite N >= 0 parsed by strtod (full token consumed). Each item gets a fresh
 *   unique id `item0`, `item1`, ... and label = clean `Label` (duplicates labels
 *   allowed); numeric value is in yamd_diag_node_value_at, layout node `text` is
 *   `"Label (value)"` and dump lines carry `value=<n>`.
 * - classDiagram: `class Name` / `class Name { ... }` (member lines inside `{ }`
 *   ignored) plus `A <|-- B`, `A *-- B`, `A o-- B`, `A --> B`, `A ..> B`, `A ..|> B`
 *   with optional `: label`. Edges always record src = left entity, dst = right
 *   entity as written (no UML arrow-direction reversal). Node id = label = Name.
 * - stateDiagram / stateDiagram-v2: `state "Label" as id` (id, label=Label),
 *   `state id` (id and default label=id), `a --> b [: label]`. Pseudo `[*]` maps to
 *   node `[*]_start` (label `[*]`) on the left of `-->` and `[*]_end` (label `[*]`)
 *   on the right. `state A { ... }` adds outer node `A` and parses inner state
 *   lines/transitions flattened (no namespace semantics); closing `}` ignored.
 *   State ids are whitespace-free tokens without `:`/`{`/`}`/`;`/`-`.
 * - gantt: `title` stored, `dateFormat`/`section` accepted without nodes. Task
 *   `Name : ...` uses text before the first `:` as pure label. Comma segments
 *   after `:`: `after <id>` records dependencies on already-declared task ids;
 *   `crit`/`active`/`done`/`milestone` and segments starting with a digit (dates
 *   or durations) are skipped; the first remaining segment is the task id (used
 *   as node id), otherwise a unique `task<N>` id is generated. Each `after prev`
 *   adds edge src = prev node, dst = current task node; unknown `after` ids are
 *   ignored. Task nodes appear in declaration order.
 * - erDiagram: `ENTITY { ... }` (field lines ignored, entities deduplicated by
 *   name with id = label = name), bare `ENTITY` declaration lines, and relations
 *   `A ||--o{ B : places` (connector contains `--` or `..` with `|`,`o`,`{}`,`<`,`>`,
 *   `-`,`.` cardinality characters tolerated). Edge src = left entity node, dst =
 *   right entity node, label = text after `:` with outer quotes stripped.
 * For all five, yamd_diag_dump starts with `diagram=pie|class|state|gantt|er`
 * (plus `title "..."` when set) and lists `node`/`edge` lines; legacy flow and
 * sequence dump formats are unchanged. */

#endif /* YAMD_CORE_DIAG_H */
