/* Starting processes for the shell: a second YaMD window (FR-FILE-016,
 * FR-FILE-012 "Open in new window") and revealing a file in the platform's
 * file manager (FR-FILE-012). */
#ifndef YAMD_SERVICE_PROCESS_H
#define YAMD_SERVICE_PROCESS_H

#include <stddef.h>

/* Starts another copy of this program as an independent window. With `path`
 * the child opens that file (`--new-window <path>`); without, it starts a
 * fresh untitled document. The child leaves the shared session file alone.
 * Returns 1 when the child process was started; 0 with `err` filled. */
int yamd_process_spawn_window(const char *path, char *err, size_t err_cap);

/* Opens the folder containing `path` in the platform file manager, selecting
 * the entry where the platform supports it (Windows Explorer /select, macOS
 * `open -R`, Linux xdg-open on the folder). */
int yamd_process_reveal(const char *path, char *err, size_t err_cap);

/* Runs a user-configured external command with one file path as its argument,
 * capturing the first bytes of stdout (used by the image upload command,
 * FR-IMG-008, NFR-SEC-003). `out` receives the NUL-terminated output (trailing
 * line breaks trimmed); `err` receives a readable error on failure. Returns 0
 * when the command exited successfully (exit code 0), non-zero otherwise. A
 * command that does not exit within `timeout_ms` is terminated and reported as
 * a failure. */
int yamd_process_capture(const char *command, const char *argument, char *out, size_t out_cap,
                         char *err, size_t err_cap, int timeout_ms);

#endif /* YAMD_SERVICE_PROCESS_H */
