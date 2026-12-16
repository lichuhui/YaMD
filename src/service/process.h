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

#endif /* YAMD_SERVICE_PROCESS_H */
