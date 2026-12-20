#include "support/log.h"
#include "support/path.h"
#include "core/version.h"

#include <stdarg.h>
#include <stdio.h>

static FILE *g_out;
static int g_own_file;

int yamd_log_open(const char *path) {
    FILE *f;
    if (g_out && g_own_file) fclose(g_out);
    g_out = NULL;
    g_own_file = 0;
    if (!path) {
        g_out = stderr;
        return 1;
    }
    f = yamd_path_fopen(path, "a");
    if (!f) {
        g_out = stderr;
        return 0;
    }
    g_out = f;
    g_own_file = 1;
    return 1;
}

void yamd_log_close(void) {
    if (g_out && g_own_file) fclose(g_out);
    g_out = NULL;
    g_own_file = 0;
}

static const char *level_name(yamd_log_level level) {
    switch (level) {
    case YAMD_LOG_DEBUG: return "debug";
    case YAMD_LOG_INFO: return "info";
    case YAMD_LOG_WARN: return "warn";
    default: return "error";
    }
}

void yamd_log_write(yamd_log_level level, const char *fmt, ...) {
    va_list ap;
    if (!g_out) g_out = stderr;
    fprintf(g_out, "%s: ", level_name(level));
    va_start(ap, fmt);
    vfprintf(g_out, fmt, ap);
    va_end(ap);
    fputc('\n', g_out);
    fflush(g_out);
}

void yamd_log_crash_note(const char *command_name, const char *detail) {
    if (!g_out) g_out = stderr;
    fprintf(g_out, "crash: version=%s command=%s detail=%s\n",
            yamd_version_line(), command_name ? command_name : "(none)",
            detail ? detail : "(none)");
    fflush(g_out);
}
