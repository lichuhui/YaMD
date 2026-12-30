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

/* Formats the complete command line for an external tool: if `command`
 * contains `%s`, every placeholder is replaced by the quoted `argument`;
 * otherwise a non-empty argument is appended after a space. Quoting is the
 * platform shell's (`"..."` on Windows, `'...'` on POSIX with embedded quotes
 * escaped). The preview shown before the first run uses this same formatter.
 * Returns 1 on success, 0 when the line does not fit. */
int yamd_process_format_command(const char *command, const char *argument, char *out, size_t cap);

/* Formats a configured external command template (FR-IO-007): every
 * `{input}`, `{output}` and `{dir}` placeholder is replaced by the matching
 * path quoted for the platform shell; other text is copied unchanged. The
 * preview shown before the first run and the executed line use this same
 * formatter. Returns 1 on success, 0 when a path is missing, the template is
 * empty or the line does not fit. */
int yamd_process_format_external(const char *command, const char *input, const char *output,
                                 const char *dir, char *out, size_t cap);

/* Called while a capture waits: return non-zero to terminate the child. */
typedef int (*yamd_process_cancel_fn)(void *user);

/* Like yamd_process_capture, with an optional cancellation check polled while
 * the command runs. Cancellation terminates the child process (and its process
 * group on POSIX) like a timeout, reporting "the upload command was cancelled"
 * in `err`; the caller discards any partial output. */
int yamd_process_capture_ex(const char *command, const char *argument, char *out, size_t out_cap,
                            char *err, size_t err_cap, int timeout_ms,
                            yamd_process_cancel_fn cancelled, void *cancel_user);

/* Runs an already formatted command line (no `%s` or argument substitution)
 * with the same capture, timeout and cancellation rules as the upload command;
 * error messages name it the external command (FR-IO-007). `out` receives the
 * first stdout/stderr bytes (may be NULL to discard). Returns 0 when the
 * command exited with code 0, non-zero otherwise with `err` set. */
int yamd_process_run_line(const char *cmdline, char *out, size_t out_cap, char *err,
                          size_t err_cap, int timeout_ms, yamd_process_cancel_fn cancelled,
                          void *cancel_user);

/* Runs a user-configured external command with one file path as its argument,
 * capturing the first bytes of stdout (used by the image upload command,
 * FR-IMG-008, NFR-SEC-003). `out` receives the NUL-terminated output (trailing
 * line breaks trimmed); `err` receives a readable error on failure. Returns 0
 * when the command exited successfully (exit code 0), non-zero otherwise. A
 * command that does not exit within `timeout_ms` is terminated and reported as
 * a failure. */
int yamd_process_capture(const char *command, const char *argument, char *out, size_t out_cap,
                         char *err, size_t err_cap, int timeout_ms);

/* Windows only test seam: enable/disable the per-capture Job Object so tests
 * can exercise the process-tree snapshot fallback used when a Job cannot be
 * created or assigned. Returns the previous setting (no-op returning 1 on
 * POSIX). Cancellation still terminates the whole process tree either way. */
int yamd_process_set_job_object(int enabled);

/* Windows only test seam: make the next termination attempt for `pid` see
 * ERROR_ACCESS_DENIED once, then behave normally after the elevated-privilege
 * retry path runs (clearing the seam). Passing 0 disables it. Returns the
 * previous target PID (no-op returning 0 on POSIX). */
int yamd_process_set_deny_open_once(unsigned long pid);

/* Single-instance file-open handoff: a bare `yamd <file>` launch forwards its
 * file to an already-running primary window (opened in a tab there) instead of
 * creating a second process. `--new-window` and other flags never forward. */
#define YAMD_OPEN_MAX_PATH 2048
#define YAMD_OPEN_MAX_FILES 16

int yamd_process_is_forwardable_launch(int argc, char *const argv[]);
size_t yamd_process_pack_open_paths(const char *const *paths, int count, char *out, size_t cap);
int yamd_process_parse_open_paths(const void *data, size_t bytes,
                                  char (*out)[YAMD_OPEN_MAX_PATH], int max_paths);

#if defined(_WIN32)
int yamd_process_forward_open_to_running(const char *path);
#endif
/* Non-Windows builds provide no-op implementations (process.c). */
void yamd_process_single_instance_register(void *hwnd);
void yamd_process_single_instance_unregister(void *hwnd);
int yamd_process_single_instance_take(char (*out)[YAMD_OPEN_MAX_PATH], int max_paths);
void yamd_process_bring_window_front(void *hwnd);

#endif /* YAMD_SERVICE_PROCESS_H */
