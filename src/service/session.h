/* The workspace session (docs/04 §4.4.8): the list of open documents, which
 * one is active and where each view was scrolled, written atomically to
 * `<config dir>/session` and read back on the next start (FR-FILE-019).
 *
 * The file is a small little-endian container so it reads the same on every
 * platform:
 *   0   char magic[8] = "YAMDSES1"
 *   8   uint32 version = 1
 *   12  uint32 tab_count
 *   16  uint32 active
 *   20  uint32 reserved = 0
 *   then, for each tab (document order):
 *   0   uint32 path_len
 *   4   uint32 reserved = 0
 *   8   uint64 view_scroll (IEEE-754 double bits)
 *   16  uint32 editor_scroll (IEEE-754 float bits)
 *   20  uint32 reserved = 0
 *   24  uint64 reserved = 0
 *   32  path bytes (UTF-8, no NUL)
 *
 * A missing, truncated, malformed or version-mismatched file is treated as
 * "no session": the caller starts fresh instead of failing to open a window.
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

typedef struct yamd_session {
    yamd_session_tab *tabs; /* malloc'd array of tab_count entries */
    int tab_count;
    int active;             /* index into tabs, always in range when count > 0 */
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

#endif /* YAMD_SERVICE_SESSION_H */
