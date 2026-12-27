/* Recent files (FR-FILE-018): a fixed-capacity MRU list with pinning,
 * non-persistent-history mode and JSON serialization.
 *
 * Pure data core: the list owns no heap memory and does no file or settings
 * I/O, so it can be embedded directly in yamd_settings or yamd_app. The caller
 * persists the JSON produced by yamd_recent_files_serialize.
 *
 * Path length: YAMD_RECENT_PATH_MAX is the byte size of the path buffer
 * INCLUDING the terminating NUL. Accepted paths therefore have 1..1023 bytes
 * (strlen in [1, YAMD_RECENT_PATH_MAX - 1]); longer paths are rejected by add
 * without truncation and skipped by deserialize.
 *
 * Path identity: paths are compared with ASCII case folding on every platform
 * ('A'..'Z' == 'a'..'z'); all other bytes (including UTF-8 bytes >= 0x80) are
 * compared byte for byte. Separators and spelling are NOT normalized ('/' and
 * '\\' stay distinct, and the first stored spelling is kept on dedup).
 *
 * Order invariants for items[0..count):
 *   - pinned entries always precede unpinned entries;
 *   - unpinned group order is most-recently-opened first (add of a new or
 *     existing unpinned entry places it at the head of the unpinned group);
 *   - pinned group order: pin(path, 1) and re-adding/pinning an already pinned
 *     entry place it at the head of the pinned group (index 0).
 * Pinning places the entry at index 0; unpinning (pin(path, 0)) moves it to the
 * head of the unpinned group. pin returns 1 even if the state was unchanged.
 *
 * Capacity (YAMD_RECENT_MAX = 64): when full, adding a NEW unpinned entry
 * evicts the oldest unpinned entry (the last non-pinned entry, at the tail of
 * the array) and inserts the new entry at the head of the unpinned group.
 * If all 64 entries are pinned there is no eviction candidate: add of a new
 * path returns 0 and leaves the list unchanged (re-adding an existing pinned
 * entry still reorders it and returns 1).
 *
 * save_history ("do not save history", default 1): while save_history == 0,
 * add is a no-op returning 0 (neither new entries nor reordering, and the
 * existing list is NOT cleared), and serialize outputs "[]" so nothing is
 * persisted. pin/remove/clear still work on existing entries, and re-enabling
 * resumes recording. deserialize never overwrites rf->save_history.
 */
#ifndef YAMD_SERVICE_RECENT_FILES_H
#define YAMD_SERVICE_RECENT_FILES_H

#include <stddef.h>

#define YAMD_RECENT_MAX 64
#define YAMD_RECENT_PATH_MAX 1024

typedef struct yamd_recent_entry {
    char path[YAMD_RECENT_PATH_MAX];
    int pinned;
} yamd_recent_entry;

typedef struct yamd_recent_files {
    yamd_recent_entry items[YAMD_RECENT_MAX];
    int count;
    int save_history;
} yamd_recent_files;

/* Initializes an empty list with save_history = 1. NULL is a no-op. */
void yamd_recent_files_init(yamd_recent_files *rf);

/* Records path (or moves an existing entry to its group head, keeping its
 * pinned flag). Returns 1 when recorded/moved, 0 when rf/path is NULL, path is
 * empty or strlen(path) >= YAMD_RECENT_PATH_MAX, save_history is 0, or the list
 * is full of pinned entries only. */
int yamd_recent_files_add(yamd_recent_files *rf, const char *path);

/* Removes the matching entry (ASCII case-insensitive path comparison) and
 * compacts the array. Returns 1 when removed, 0 when not found or NULL args. */
int yamd_recent_files_remove(yamd_recent_files *rf, const char *path);

/* Sets pinned (normalized to 0 or 1) and moves the entry to the head of that
 * group. Returns 1 on success, 0 if not found or NULL args. */
int yamd_recent_files_pin(yamd_recent_files *rf, const char *path, int pinned);

/* include_pinned == 0 removes only unpinned entries (pinned entries keep their
 * relative order); include_pinned != 0 removes everything. Returns the number
 * of removed entries (>= 0; 0 for NULL rf). */
int yamd_recent_files_clear(yamd_recent_files *rf, int include_pinned);

/* Sets save_history to enabled normalized to 0 or 1 without clearing entries.
 * Returns 1 on success, 0 when rf is NULL. */
int yamd_recent_files_set_save_history(yamd_recent_files *rf, int enabled);

/* Accessors return NULL / 0 for NULL rf or index < 0 or index >= count. */
const char *yamd_recent_files_path_at(const yamd_recent_files *rf, int index);
int yamd_recent_files_pinned_at(const yamd_recent_files *rf, int index);

/* Serializes items in current order as a compact JSON array of
 * {"path":"...","pinned":true} / {"path":"...","pinned":false} objects.
 * Escapes '"', '\\' and all control bytes < 0x20 (as \u00XX); bytes >= 0x80
 * (UTF-8) are written verbatim. When save_history == 0, writes "[]" instead.
 * buf == NULL or cap == 0 returns 0 without writing. On any failure (including
 * insufficient capacity) returns 0 and leaves buf[0] == '\0' when cap > 0,
 * never writing outside [0, cap). Success returns 1. */
int yamd_recent_files_serialize(const yamd_recent_files *rf, char *buf, size_t cap);

/* Parses a JSON array produced by serialize. Also accepts string elements
 * ["path1","path2"] (loaded with pinned = 0). Object fields "path" (string,
 * required) and "pinned" (boolean, default 0 if omitted) may appear in either
 * order; unknown or duplicate fields, trailing commas/data and malformed JSON
 * fail the whole call. Supports standard escapes (\" \\ \/ \b \f \n \r \t and
 * \uXXXX, including valid UTF-16 surrogate pairs); rejects raw control bytes
 * < 0x20 and lone surrogates.
 *
 * On any syntax/schema error or OOM, returns 0 and leaves *rf byte-for-byte
 * unchanged. On success returns 1: valid entries whose path is non-empty, has
 * no embedded NUL and is shorter than YAMD_RECENT_PATH_MAX are loaded in input
 * order (stable-pinned-first order is maintained), up to the first
 * YAMD_RECENT_MAX such entries; invalid-length/empty/NUL-containing entries
 * and entries beyond the limit are skipped without failing the rest. The
 * current rf->save_history setting is preserved (never reset by loading). */
int yamd_recent_files_deserialize(yamd_recent_files *rf, const char *json);

#endif /* YAMD_SERVICE_RECENT_FILES_H */
