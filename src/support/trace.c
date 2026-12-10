#include "support/trace.h"
#include "support/clock.h"

#include <stdio.h>
#include <string.h>

static int g_enabled;
static double g_frame_start;
static double g_marks[YAMD_TRACE_POINT_COUNT];
static int g_has[YAMD_TRACE_POINT_COUNT];
static unsigned long g_frame_no;

static const char *const k_names[YAMD_TRACE_POINT_COUNT] = {
    "input", "transaction", "parse", "layout", "frame"
};

void yamd_trace_enable(int on) {
    g_enabled = on != 0;
    if (!on) {
        memset(g_marks, 0, sizeof g_marks);
        memset(g_has, 0, sizeof g_has);
        g_frame_no = 0;
    }
}

int yamd_trace_enabled(void) { return g_enabled; }

void yamd_trace_mark(yamd_trace_point point) {
    if (!g_enabled || point < 0 || point >= YAMD_TRACE_POINT_COUNT) return;
    g_marks[point] = yamd_clock_now();
    g_has[point] = 1;
}

void yamd_trace_begin_frame(void) {
    if (!g_enabled) return;
    g_frame_no++;
    g_frame_start = yamd_clock_now();
    memset(g_marks, 0, sizeof g_marks);
    memset(g_has, 0, sizeof g_has);
}

void yamd_trace_end_frame(void) {
    int i;
    if (!g_enabled) return;
    g_marks[YAMD_TRACE_FRAME] = yamd_clock_now();
    g_has[YAMD_TRACE_FRAME] = 1;
    printf("{\"frame\":%lu,\"total_us\":%.1f", g_frame_no, (g_marks[YAMD_TRACE_FRAME] - g_frame_start) * 1e6);
    for (i = 0; i < YAMD_TRACE_POINT_COUNT; i++) {
        if (g_has[i])
            printf(",\"%s_us\":%.1f", k_names[i], (g_marks[i] - g_frame_start) * 1e6);
    }
    printf("}\n");
    fflush(stdout);
}
