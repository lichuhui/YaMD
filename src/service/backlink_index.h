/* Workspace backlink index (FR-FILE-024, Step 05). Pure service: no CUI,
 * no YAMD_T, no files written. Snapshots are immutable and swapped on the UI
 * thread via poll; unmodified files are reused by (mtime,size). */
#ifndef YAMD_SERVICE_BACKLINK_INDEX_H
#define YAMD_SERVICE_BACKLINK_INDEX_H

#include <stddef.h>

typedef struct yamd_backlink_source_link {
    char *target_abs;
    char *fragment_decoded;
    size_t offset;
    size_t line_number;
    char *link_text;
} yamd_backlink_source_link;

typedef struct yamd_backlink_file_entry {
    char *abs_path;
    long long mtime;
    long long size;
    int mtime_valid;
    yamd_backlink_source_link *links;
    size_t link_count;
    int is_override;
} yamd_backlink_file_entry;

typedef struct yamd_backlink_item {
    char *source_abs_path;
    size_t source_offset;
    size_t line_number;
    char *link_text;
    char *target_fragment;
} yamd_backlink_item;

#define YAMD_BACKLINK_MAX_RESULTS 5000u

typedef struct yamd_backlink_result {
    yamd_backlink_item *items;
    size_t count;
    size_t total_count;
} yamd_backlink_result;

struct yamd_task_queue;

typedef struct yamd_backlink_snapshot {
    yamd_backlink_file_entry *files;
    size_t file_count;
    size_t total_scanned;
} yamd_backlink_snapshot;

typedef struct yamd_backlink_override {
    char *abs_path;
    unsigned long long revision;
    yamd_backlink_file_entry entry;
} yamd_backlink_override;

typedef struct yamd_backlink_index {
    struct yamd_task_queue *tasks;
    yamd_backlink_snapshot *cur;
    void *active_job;
    unsigned generation;
    unsigned latest_generation;
    int loading;
    int refresh_pending;
    unsigned long long change_serial;
    char *root;
    yamd_backlink_override *overrides;
    size_t override_count, override_cap;
    unsigned long long parsed_files_total;
    unsigned long long skipped_files_total;
    unsigned long long scanned_files_total;
} yamd_backlink_index;

yamd_backlink_index *yamd_backlink_index_create(void);
void yamd_backlink_index_destroy(yamd_backlink_index *index);
void yamd_backlink_index_request(yamd_backlink_index *index, const char *root_abs, int force);
int yamd_backlink_index_poll(yamd_backlink_index *index);
void yamd_backlink_index_flush(yamd_backlink_index *index);
void yamd_backlink_index_set_doc_override(yamd_backlink_index *index, const char *abs_path,
                                          const char *text, size_t len,
                                          unsigned long long revision);
void yamd_backlink_index_clear_doc_override(yamd_backlink_index *index, const char *abs_path);
/* Returns 1 when query completed (even if empty). Caller frees with free. */
int yamd_backlink_index_query(const yamd_backlink_index *index, const char *target_doc_abs_path,
                              yamd_backlink_result *out);
void yamd_backlink_result_free(yamd_backlink_result *out);

/* Pure single-file parse helper (exposed for tests / override parsing). */
int yamd_backlink_parse_text(const char *source_abs_path, const char *text, size_t len,
                             yamd_backlink_file_entry *out);
void yamd_backlink_file_entry_free(yamd_backlink_file_entry *entry);

#endif
