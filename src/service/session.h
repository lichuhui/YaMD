/* The workspace session (docs/04 §4.4.8): the list of open documents, which
 * one is active, where each view was scrolled, the window's place and size
 * and the sidebar's state, written atomically to `<config dir>/session` and
 * read back on the next start (FR-FILE-019).
 *
 * The file is a small little-endian container so it reads the same on every
 * platform. Version 2:
 *   0   char magic[8] = "YAMDSES1"
 *   8   uint32 version = 2
 *   12  uint32 tab_count
 *   16  uint32 active
 *   20  uint32 window_valid          (1: place/size below are meaningful)
 *   24  int32  window_x
 *   28  int32  window_y
 *   32  uint32 window_width
 *   36  uint32 window_height
 *   40  uint32 window_maximized      (0 normal, 1 maximized)
 *   44  uint32 window_has_position   (0: let the system place it)
 *   48  uint32 sidebar_visible
 *   52  uint32 sidebar_panel         (0..3, YAMD_SIDEBAR_*)
 *   56  uint32 sidebar_ratio         (IEEE-754 float bits, 0..1)
 *   60  uint32 outline_flat       (0 tree, 1 flat outline list; 0 in older files)
 *   then, for each tab (document order):
 *   0   uint32 path_len
 *   4   uint32 reserved = 0
 *   8   uint64 view_scroll (IEEE-754 double bits)
 *   16  uint32 editor_scroll (IEEE-754 float bits)
 *   20  uint32 reserved = 0
 *   24  uint64 reserved = 0
 *   32  path bytes (UTF-8, no NUL)
 *
 * Version 1 is the same container with a 24-byte header and tabs starting
 * there; it had no window or sidebar fields and is still read (defaults are
 * used for the missing state). A missing, truncated, malformed or
 * version-mismatched file is treated as "no session": the caller starts fresh
 * instead of failing to open a window.
 */
#ifndef YAMD_SERVICE_SESSION_H
#define YAMD_SERVICE_SESSION_H

#include <stddef.h>

#define YAMD_SESSION_MAX_TABS 64

typedef struct yamd_session_tab {
    char *path;            /* malloc'd absolute path of the document */
    double view_scroll;    /* rendered view offset, in points */
    float editor_scroll;   /* source view offset, in points */
} yamd_session_tab;

/* The window's saved place and size (docs/04 §4.4.8). x/y are desktop
 * coordinates; has_position is false where the system places the window. */
typedef struct yamd_session_window {
    int valid;
    int x, y;
    int width, height;
    int maximized;
    int has_position;
} yamd_session_window;

/* Sidebar state (docs/03 §3.4.1): visible or hidden, its width as a fraction
 * of the window (0..1) and the selected panel. */
typedef struct yamd_session_sidebar {
    int visible;
    float ratio;
    int panel;
    int outline_flat; /* 0 collapsible tree, 1 flat outline list */
} yamd_session_sidebar;

typedef struct yamd_session {
    yamd_session_tab *tabs; /* malloc'd array of tab_count entries */
    int tab_count;
    int active;             /* index into tabs, always in range when count > 0 */
    yamd_session_window window;
    yamd_session_sidebar sidebar;
} yamd_session;

/* The session file beside a config path: the config file's directory with
 * "/session" appended. A path with no separator uses "./session"; an
 * empty/NULL path fails. */
int yamd_session_path_from_config(const char *config_path, char *out, size_t cap);

/* The same for the default config.jsonc location (honours YAMD_CONFIG). */
int yamd_session_path_default(char *out, size_t cap);

/* Frees the paths and the array and zeroes the struct. */
void yamd_session_free(yamd_session *session);

/* Writes `session` atomically: temporary file in the same directory, flushed
 * and synced, then replaced. Creates the parent directory if needed. Returns
 * 1 on success; on failure returns 0 and writes a message to `err`. */
int yamd_session_write(const char *path, const yamd_session *session, char *err,
                       size_t err_cap);

/* Reads a session file. Returns 1 when a valid file was parsed into `session`
 * (which must be freed with yamd_session_free); 0 when the file is missing,
 * unreadable, malformed or names too many tabs, leaving `session` zeroed. */
int yamd_session_read(const char *path, yamd_session *session);

/* ---- background writer (docs/04 §4.5.2) -----------------------------------
 *
 * Session changes are written after a delay off the UI thread. The writer owns
 * one worker thread; submitting a snapshot replaces any snapshot still
 * waiting, so the thread always writes the latest state. The caller's
 * yamd_session is encoded before this returns and may be freed at once.
 */
typedef struct yamd_session_writer yamd_session_writer;

/* Starts the worker thread. Returns NULL when the thread or its locks cannot
 * be created. */
yamd_session_writer *yamd_session_writer_new(void);

/* Stops the worker (finishing a write already in progress), drops a snapshot
 * still waiting and frees the writer. */
void yamd_session_writer_free(yamd_session_writer *writer);

/* Queues `session` to be written to `path` by the worker; a NULL `session`
 * queues removing `path` instead. Replaces a pending snapshot. Does not wait
 * for disk I/O. Returns 1 queued, 0 on invalid arguments or out of memory. */
int yamd_session_writer_submit(yamd_session_writer *writer, const char *path,
                               const yamd_session *session, char *err, size_t err_cap);

/* Waits until the queue and any write in progress are finished. Returns 1
 * when the last completed write succeeded (or nothing was written), 0 when it
 * failed. */
int yamd_session_writer_flush(yamd_session_writer *writer);

/* Takes the most recent background write error, if one has not been reported
 * yet. Returns 1 with the message in `out`, 0 when there is none. */
int yamd_session_writer_take_error(yamd_session_writer *writer, char *out, size_t cap);

#endif /* YAMD_SERVICE_SESSION_H */
