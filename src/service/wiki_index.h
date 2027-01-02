/* Document/section candidate index for the `[[` picker (FR-MD-026, Step 04).
 * Pure service: no CUI, no YAMD_T. The worker builds an immutable snapshot
 * which the UI thread swaps in with yamd_wiki_index_poll. */
#ifndef YAMD_SERVICE_WIKI_INDEX_H
#define YAMD_SERVICE_WIKI_INDEX_H

#include <stddef.h>

typedef struct yamd_wiki_heading_entry {
    char *title;
    char *anchor_id;
} yamd_wiki_heading_entry;

typedef struct yamd_wiki_doc_entry {
    char *abs_path;
    char *rel_path;
    char *name_no_ext;
    yamd_wiki_heading_entry *heads;
    size_t head_count;
} yamd_wiki_doc_entry;

typedef struct yamd_wiki_snapshot {
    yamd_wiki_doc_entry *docs;
    size_t doc_count;
    size_t head_total;
    int truncated;
} yamd_wiki_snapshot;

struct yamd_task_queue;

typedef struct yamd_wiki_index {
    struct yamd_task_queue *tasks;
    yamd_wiki_snapshot *cur;
    void *active_job;
    unsigned generation;
    unsigned latest_requested_generation;
    int loading;
    int dirty_again;
    char *root;          /* current requested workspace root */
} yamd_wiki_index;

#define YAMD_WIKI_MAX_DOCS 10000u
#define YAMD_WIKI_MAX_HEADS 50000u

void yamd_wiki_index_init(yamd_wiki_index *index);
void yamd_wiki_index_free(yamd_wiki_index *index);
void yamd_wiki_index_request(yamd_wiki_index *index, const char *root_abs_dir);
void yamd_wiki_index_poll(yamd_wiki_index *index);
/* Synchronous drain for tests: waits for the worker and consumes all jobs. */
void yamd_wiki_index_flush(yamd_wiki_index *index);

/* Pure ranking helper (implemented in md_link.c):
 * empty query keeps original order (0); exact 1000, prefix 800, substring
 * 700-pos, secondary substring 500-pos, fuzzy mapped to 0..199, else -1. */
int yamd_wiki_score(const char *query, const char *primary, const char *secondary);
/* UTF-8 byte-safe ASCII case-insensitive substring; returns byte offset or -1. */
long yamd_wiki_find_ci(const char *query, const char *text);

#endif
