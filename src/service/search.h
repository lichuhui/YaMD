/* Cross-file literal search for the sidebar search panel (FR-FIND-003's
 * sidebar presence in FR-FILE-011). Results are grouped by file and carry the
 * byte offset of each match so a result click can place the caret there.
 *
 * Search reads the files on disk synchronously for now; moving it to the
 * background task queue comes with the M8 search work (NFR-PERF-032). */
#ifndef YAMD_SERVICE_SEARCH_H
#define YAMD_SERVICE_SEARCH_H

#include <stddef.h>

#define YAMD_SEARCH_MAX_MATCHES 500

typedef struct yamd_search_match {
    int line;          /* 1-based line number */
    size_t offset;     /* byte offset of the match in the file */
    char *line_text;   /* trimmed line snippet containing the match */
} yamd_search_match;

typedef struct yamd_search_file {
    char *path;
    char *rel;
    yamd_search_match *matches;
    int count;
    int cap;
} yamd_search_file;

typedef struct yamd_search_results {
    yamd_search_file *files;
    int file_count;
    int file_cap;
    int total;
    int truncated;     /* stopped at YAMD_SEARCH_MAX_MATCHES */
} yamd_search_results;

void yamd_search_results_init(yamd_search_results *results);
void yamd_search_results_free(yamd_search_results *results);

/* Searches Markdown files under `root` for the literal `query`. An empty
 * query, missing root or unreadable files produce no results. `case_sensitive`
 * folds ASCII only; `whole_word` requires non-word bytes around the match
 * (ASCII alphanumeric or underscore counts as a word byte). */
int yamd_search_run(const char *root, const char *query, int case_sensitive,
                    int whole_word, yamd_search_results *out);

#endif /* YAMD_SERVICE_SEARCH_H */
