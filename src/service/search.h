/* Cross-file literal search for the sidebar search panel (FR-FIND-003's
 * sidebar presence in FR-FILE-011). Results are grouped by file and carry the
 * byte offset of each match so a result click can place the caret there.
 *
 * The app runs this on its background task queue; `_interruptible` lets a
 * superseded search stop early. */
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

/* Same search, stopping early when `*cancel` becomes non-zero; returns 1 when
 * the search completed, 0 when cancelled (partial results should be freed). */
int yamd_search_run_interruptible(const char *root, const char *query, int case_sensitive,
                                  int whole_word, yamd_search_results *out,
                                  const volatile int *cancel);

/* One literal match range in a source buffer, byte offsets. */
typedef struct yamd_text_span {
    size_t start;
    size_t end;
} yamd_text_span;

/* Finds non-overlapping literal occurrences of `query` in `text` (first
 * `len` bytes). `case_sensitive` folds ASCII only; `whole_word` requires
 * non-word bytes around a match (ASCII letters, digits and '_' are word
 * bytes). Returns the match count (0 for an empty query, and *out is NULL),
 * or -1 on allocation failure (then *out is NULL too). The caller frees
 * *out with free(). */
int yamd_search_text_find(const char *text, size_t len, const char *query,
                          int case_sensitive, int whole_word,
                          yamd_text_span **out);

#endif /* YAMD_SERVICE_SEARCH_H */
