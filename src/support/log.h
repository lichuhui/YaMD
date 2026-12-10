/* The run log and crash notes (docs/05 NFR-STAB-007, NFR-SEC-005): what
 * happened and how long it took, never the document's text. */
#ifndef YAMD_SUPPORT_LOG_H
#define YAMD_SUPPORT_LOG_H

#include <stddef.h>

typedef enum yamd_log_level {
    YAMD_LOG_DEBUG = 0,
    YAMD_LOG_INFO,
    YAMD_LOG_WARN,
    YAMD_LOG_ERROR
} yamd_log_level;

/* Opens the log file in the configuration directory; without one, writes to
 * stderr. Returns false when the file cannot be opened, having already fallen
 * back to stderr. */
int yamd_log_open(const char *path);
void yamd_log_close(void);
void yamd_log_write(yamd_log_level level, const char *fmt, ...);

/* A crash note: the version, the platform and the last command, no content. */
void yamd_log_crash_note(const char *command_name, const char *detail);

#endif /* YAMD_SUPPORT_LOG_H */
