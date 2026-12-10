/* Trace points (docs/05 §5.2.4): the five instants every frame records —
 * input received, transaction done, parse done, layout done, frame submitted.
 * Off by default; `--trace` on the command line or YAMD_TRACE=1 turns it on.
 * The output is one structured line per frame so a script can read it.
 */
#ifndef YAMD_SUPPORT_TRACE_H
#define YAMD_SUPPORT_TRACE_H

#include <stddef.h>

typedef enum yamd_trace_point {
    YAMD_TRACE_INPUT = 0,
    YAMD_TRACE_TRANSACTION,
    YAMD_TRACE_PARSE,
    YAMD_TRACE_LAYOUT,
    YAMD_TRACE_FRAME,
    YAMD_TRACE_POINT_COUNT
} yamd_trace_point;

void yamd_trace_enable(int on);
int yamd_trace_enabled(void);
/* Records one point for the frame in progress. */
void yamd_trace_mark(yamd_trace_point point);
/* Starts a new frame; the previous one is written if tracing is on. */
void yamd_trace_begin_frame(void);
/* Writes the frame in progress and marks it submitted. */
void yamd_trace_end_frame(void);

#endif /* YAMD_SUPPORT_TRACE_H */
