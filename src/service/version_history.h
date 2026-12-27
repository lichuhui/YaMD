/* Cross-save local version snapshots (FR-FILE-009): timestamped Markdown
 * copies kept in a per-document directory so saved versions survive session
 * snapshots being cleared on clean close. Bounded oldest-first pruning. */
#ifndef YAMD_SERVICE_VERSION_HISTORY_H
#define YAMD_SERVICE_VERSION_HISTORY_H

#include <stddef.h>

#define YAMD_VERSION_HISTORY_PATH_MAX 1024
#define YAMD_VERSION_HISTORY_DEFAULT_KEEP 20

/* Store one snapshot of `text[0..len)` for `doc_path` under
 * `<store_root>/<key>/`. Keeps at most `max_keep` snapshots (default 20 when
 * max_keep <= 0), deleting oldest first. Returns 1 on success, 0 on bad args
 * or filesystem failure. */
int yamd_version_history_record(const char *store_root, const char *doc_path,
                                const char *text, size_t len, int max_keep);

/* Lists snapshots for `doc_path` sorted newest first. Returns the total
 * number of snapshots found, filling up to `max_out` full paths into `paths`
 * (when `paths` is NULL or max_out is 0 only the count is returned). */
int yamd_version_history_list(const char *store_root, const char *doc_path,
                              char (*paths)[YAMD_VERSION_HISTORY_PATH_MAX],
                              int max_out);

#endif /* YAMD_SERVICE_VERSION_HISTORY_H */
