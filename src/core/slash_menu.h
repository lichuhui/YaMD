/* Slash-menu pure logic (FR-CMD-006): the 14-item block catalog, query
 * filtering, trigger recognition and block fragment/replacement builders.
 * No CUI and no YAMD_T: the UI layer (Step 08) owns rendering and routing. */
#ifndef YAMD_CORE_SLASH_MENU_H
#define YAMD_CORE_SLASH_MENU_H

#include <stddef.h>

#include "core/doc.h"

#define YAMD_SLASH_QUERY_MAX 64

typedef enum yamd_slash_kind {
    YAMD_SLASH_TABLE = 0,
    YAMD_SLASH_MATH_BLOCK,
    YAMD_SLASH_CODE_BLOCK,
    YAMD_SLASH_QUOTE,
    YAMD_SLASH_CALLOUT_NOTE,
    YAMD_SLASH_CALLOUT_TIP,
    YAMD_SLASH_CALLOUT_IMPORTANT,
    YAMD_SLASH_CALLOUT_WARNING,
    YAMD_SLASH_CALLOUT_CAUTION,
    YAMD_SLASH_DIAGRAM_FLOW,
    YAMD_SLASH_DIAGRAM_SEQUENCE,
    YAMD_SLASH_DIAGRAM_PIE,
    YAMD_SLASH_DIVIDER,
    YAMD_SLASH_TASK_LIST,
    YAMD_SLASH_KIND_COUNT
} yamd_slash_kind;

typedef struct yamd_slash_item {
    const char *key;
    const char *en_title;
    const char *keywords;
    yamd_slash_kind kind;
} yamd_slash_item;

typedef struct yamd_slash_trigger {
    size_t line_start;
    size_t line_end_no_eol;
    size_t line_end_full;
    size_t slash_start;
    size_t query_start;
    size_t query_end;
} yamd_slash_trigger;

/* Static catalog (14 items). */
const yamd_slash_item *yamd_slash_catalog(size_t *count_out);

/* Returns the total number of matches (before max_out truncation) and writes
 * the best min(total, max_out) catalog indices into out_indices. An empty or
 * NULL query returns every item in catalog order. */
size_t yamd_slash_filter(const char *query, int *out_indices, size_t max_out);

/* Recognises a trigger line `/query` (leading spaces/tabs allowed) with the
 * caret at the end of the line's content. Only -1 or YAMD_MD_PARAGRAPH are
 * allowed as the enclosing block type. Returns 1 and fills out on a match. */
int yamd_slash_trigger_check(const char *text, size_t len, size_t caret,
                             int enclosing_block_type, yamd_slash_trigger *out);

/* Allocates the fragment for one catalog kind using eol between lines. The
 * fragment never ends with an EOL. out_caret_rel (optional) is the byte offset
 * inside the fragment where the caret belongs after insertion. */
char *yamd_slash_build_fragment(yamd_slash_kind kind, yamd_eol eol,
                                size_t *out_len, size_t *out_caret_rel);

/* Builds the text replacing [line_start, line_end_full) in doc_text, adding
 * blank-line separators according to the neighbouring non-empty lines. The
 * returned caret offset is relative to line_start; for DIVIDER it lands on the
 * empty line after `---`. Returns NULL on invalid arguments/ranges. */
char *yamd_slash_build_replacement(const char *doc_text, size_t doc_len,
                                   yamd_eol eol, size_t line_start,
                                   size_t line_end_full, yamd_slash_kind kind,
                                   size_t *out_len, size_t *out_caret_rel);

#endif
