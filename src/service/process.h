/* Starting a second YaMD window (FR-FILE-016): every window is its own
 * process, so New Window launches the same executable with --new-window. */
#ifndef YAMD_SERVICE_PROCESS_H
#define YAMD_SERVICE_PROCESS_H

#include <stddef.h>

/* Starts another copy of this program as an independent window. The child is
 * given --new-window, so it opens a fresh untitled document and leaves the
 * shared session file alone. Returns 1 when the child process was started;
 * returns 0 with `err` filled otherwise. */
int yamd_process_spawn_window(char *err, size_t err_cap);

#endif /* YAMD_SERVICE_PROCESS_H */
