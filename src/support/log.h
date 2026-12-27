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

/* Exports a debug log bundle (FR-SYS-006) to `out_path`:
 *   - a header with version, platform and local time;
 *   - every complete line currently held in the in-memory ring buffer (the
 *     newest 64 KiB tail; an incomplete oldest line is skipped on wrap);
 *   - a `--- Crash notes ---` section with the last 8 notes recorded through
 *     yamd_log_crash_note when any exist.
 * Values of token=, password=, secret= and Authorization: keys (ASCII case
 * insensitive) are replaced by *** both when written and when exported. The
 * file is written atomically via `<out_path>.tmp.<pid>` and an atomic replace;
 * the active run log stream is neither closed nor redirected.
 * Thread safety: all yamd_log_* entry points serialize access to shared state
 * with a process-wide lock. Do not call yamd_log_crash_note from an async
 * signal handler (stdio and the lock are not async-signal-safe).
 * Returns 1 on success, 0 when out_path is NULL/empty or any file step fails.
 * Whenever `err` is non-NULL and `err_cap > 0`, `err` is always NUL-terminated
 * within `err_cap` (empty string on success, a short reason on failure). */
int yamd_log_export(const char *out_path, char *err, size_t err_cap);

#endif /* YAMD_SUPPORT_LOG_H */
