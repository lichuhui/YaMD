#include "fixture_process.h"

#include <stdio.h>
#include <string.h>

#define MAX_RECORDED 8

typedef struct recorded {
    char command[512];
    char stdout_text[512];
    int exit_code;
} recorded;

static recorded g_runs[MAX_RECORDED];
static int g_run_count;

void yamd_fixture_process_install(void) {
    g_run_count = 0;
    memset(g_runs, 0, sizeof g_runs);
}

void yamd_fixture_process_uninstall(void) {
    g_run_count = 0;
}

void yamd_fixture_process_answer(const char *command, const char *stdout_text, int exit_code) {
    if (g_run_count >= MAX_RECORDED) return;
    snprintf(g_runs[g_run_count].command, sizeof g_runs[g_run_count].command, "%s -> %s", command, "");
    snprintf(g_runs[g_run_count].stdout_text, sizeof g_runs[g_run_count].stdout_text, "%s", stdout_text);
    g_runs[g_run_count].exit_code = exit_code;
    g_run_count++;
}

const char *yamd_fixture_process_last_command(void) {
    return g_run_count ? g_runs[g_run_count - 1].command : "";
}

int yamd_fixture_process_run_count(void) { return g_run_count; }

int yamd_fixture_process_run(const char *command, const char *input_path,
                             char *out, size_t out_cap) {
    int i;
    if (g_run_count >= MAX_RECORDED) return -1;
    snprintf(g_runs[g_run_count].command, sizeof g_runs[g_run_count].command, "%s %s",
             command, input_path ? input_path : "");
    /* The answer for this run comes from the most recent matching answer. */
    for (i = g_run_count - 1; i >= 0; i--) {
        if (strncmp(g_runs[i].command, command, strlen(command)) == 0) break;
    }
    if (out && out_cap) {
        if (i >= 0) snprintf(out, out_cap, "%s", g_runs[i].stdout_text);
        else out[0] = '\0';
    }
    g_run_count++;
    return i >= 0 ? g_runs[i].exit_code : -1;
}
