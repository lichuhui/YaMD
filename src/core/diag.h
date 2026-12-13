/* Diagram layout for M7: a Mermaid/flow/sequence subset. The parser covers
 * `graph`/`flowchart` flowcharts with labelled nodes and edges, and
 * `sequenceDiagram` participants and messages. Layout is a simple layered
 * arrangement; edges are recorded as zero-size boxes for later drawing.
 */
#ifndef YAMD_CORE_DIAG_H
#define YAMD_CORE_DIAG_H

#include <stddef.h>

#include "core/display.h"

typedef enum yamd_diag_kind {
    YAMD_DIAG_FLOW = 1,
    YAMD_DIAG_SEQUENCE = 2
} yamd_diag_kind;

typedef struct yamd_diag yamd_diag;

/* hint: 0 detects from the source, 1 forces flow, 2 forces sequence. */
yamd_diag *yamd_diag_parse(const char *source, size_t len, int hint);
void yamd_diag_free(yamd_diag *diag);
yamd_diag_kind yamd_diag_get_kind(const yamd_diag *diag);
char *yamd_diag_dump(const yamd_diag *diag);
yamd_box *yamd_diag_layout(const yamd_diag *diag);

#endif /* YAMD_CORE_DIAG_H */
