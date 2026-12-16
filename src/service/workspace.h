/* The open folder (docs/04 §4.4.8, §4.2 `workspace`): a directory tree for
 * the sidebar's file tree and file list, plus the sort/filter settings that
 * shape what those panels show (FR-FILE-011/012/013, FR-FILE-021).
 *
 * The tree is a pre-order flat array with depth and subtree_end, so a renderer
 * walks it recursively without owning a second tree; expansion state is kept
 * by relative path across rescans. Scans are bounded in depth and entry count
 * so a huge folder cannot make the panel unbounded. Directory listing is the
 * local file system; tests use real temporary directories.
 */
#ifndef YAMD_SERVICE_WORKSPACE_H
#define YAMD_SERVICE_WORKSPACE_H

#include <stddef.h>
#include <stdint.h>

#define YAMD_WORKSPACE_PATH_MAX 1024
#define YAMD_WORKSPACE_MAX_DEPTH 16
#define YAMD_WORKSPACE_MAX_ENTRIES 4000

typedef enum yamd_ws_sort {
    YAMD_WS_SORT_NATURAL = 0, /* names with embedded numbers compared numerically */
    YAMD_WS_SORT_NAME,        /* case-insensitive name */
    YAMD_WS_SORT_MODIFIED,    /* newest modification time first */
    YAMD_WS_SORT_CREATED      /* newest creation time first */
} yamd_ws_sort;

typedef struct yamd_ws_entry {
    char *name;      /* base name, UTF-8 */
    char *rel;       /* path relative to the workspace root, '/' separated */
    char *path;      /* full path on disk */
    int is_dir;
    int depth;       /* 0 for a root child */
    int expanded;    /* directory open in the tree (mirrors the expanded list) */
    int subtree_end; /* index one past this entry's subtree */
    uint64_t size;
    double modified;
    double created;
} yamd_ws_entry;

typedef struct yamd_workspace {
    char root[YAMD_WORKSPACE_PATH_MAX]; /* current folder, "" when none */
    yamd_ws_entry *entries;
    int count;
    int cap;
    yamd_ws_sort sort;
    int show_hidden;
    int show_non_markdown;
    char filter[128];   /* wildcard over file names; empty shows all */
    char **expanded;    /* relative paths of open folders */
    int expanded_count;
    int expanded_cap;
    int scanned;        /* entries reflect `root` right now */
} yamd_workspace;

void yamd_workspace_init(yamd_workspace *ws);
void yamd_workspace_free(yamd_workspace *ws);

/* Derives the folder containing a document path. Returns 1 and fills `out`
 * when `path` has a folder ("." for a bare file name), 0 for NULL/empty. */
int yamd_workspace_root_from_document(const char *path, char *out, size_t cap);

/* Sets the folder; clears the current entries so no stale tree is shown and
 * marks the workspace unscanned. Call yamd_workspace_refresh to fill it. */
void yamd_workspace_set_root(yamd_workspace *ws, const char *root);

/* Sort/filter settings. The caller refreshes after changing them. */
void yamd_workspace_set_sort(yamd_workspace *ws, yamd_ws_sort sort);
void yamd_workspace_set_show_hidden(yamd_workspace *ws, int show);
void yamd_workspace_set_show_non_markdown(yamd_workspace *ws, int show);
void yamd_workspace_set_filter(yamd_workspace *ws, const char *filter);

/* Rescans the root into `entries` (pre-order; folders first; pruning folders
 * that contain no visible file). Expansion state in `expanded` is kept.
 * Returns 1 on completion (including an empty/unset root). */
int yamd_workspace_refresh(yamd_workspace *ws);

/* Same scan, stopping early when `*cancel` becomes non-zero (checked between
 * folders and entries; the caller discards the partial entries). Returns 1
 * when the scan completed, 0 when cancelled. */
int yamd_workspace_refresh_interruptible(yamd_workspace *ws, const volatile int *cancel);

/* Copies the scan settings (root, sort, hidden/non-Markdown flags, filter and
 * expanded paths) into `dst` without entries, for a background scan copy. */
void yamd_workspace_clone_settings(const yamd_workspace *src, yamd_workspace *dst);

/* Moves the scanned entries from `scanned` into `ws` (which keeps its current
 * settings and expanded list) and re-applies the expanded flags. `scanned`
 * keeps its settings and loses its entries. */
void yamd_workspace_adopt(yamd_workspace *ws, yamd_workspace *scanned);

/* Folder expansion by relative path. */
int yamd_workspace_is_expanded(const yamd_workspace *ws, const char *rel);
void yamd_workspace_set_expanded(yamd_workspace *ws, const char *rel, int open);

/* Non-zero for the Markdown extensions YaMD opens (FR-FILE-021). */
int yamd_workspace_is_markdown_name(const char *name);

/* Fuzzy match score of `query` against `text` for quick open: case-insensitive
 * subsequence matching where consecutive and earlier matches score higher.
 * Returns -1 when `query` does not match; an empty query matches with score 0. */
int yamd_workspace_fuzzy_score(const char *query, const char *text);

/* Calls `visit` for every Markdown file under `root` (hidden files/folders
 * skipped, names sorted for deterministic order). Returning 0 from `visit`
 * stops the walk. Returns the number of files visited. */
typedef int (*yamd_ws_file_visit_fn)(void *user, const char *path, const char *rel);
int yamd_workspace_walk_markdown(const char *root, yamd_ws_file_visit_fn visit, void *user);

#endif /* YAMD_SERVICE_WORKSPACE_H */
