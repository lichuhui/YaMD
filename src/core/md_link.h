/* Pure Markdown link and heading-anchor model (FR-MD-026, Step 03).
 *
 * No globals, no CUI and no YAMD_T: every function is safe to call from a
 * worker thread on its own document. Memory ownership:
 *   - strings returned as `char *` are malloc'ed and freed by the caller;
 *   - lists are released with their matching `_free` function, which resets
 *     the list to empty.
 */
#ifndef YAMD_CORE_MD_LINK_H
#define YAMD_CORE_MD_LINK_H

#include <stddef.h>

#include "core/md.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct yamd_md_anchor_entry {
    int level;
    size_t start;          /* heading line start (source bytes) */
    size_t content_offset; /* jump target, same value the outline jump uses */
    char *title;           /* plain visible heading text */
    char *anchor_id;       /* shared GitHub-style slug with -N de-duplication */
} yamd_md_anchor_entry;

typedef struct yamd_md_anchor_list {
    yamd_md_anchor_entry *items;
    size_t count;
    size_t cap;
} yamd_md_anchor_list;

/* Collects headings in document order (including headings nested in block
 * quotes, lists and list items; footnotes excluded, matching the HTML
 * renderer). `src/src_len` may be NULL/0 when the document already carries its
 * source. Returns 1 on success, 0 on allocation failure. */
int yamd_md_heading_anchors_build(yamd_md_document *md, const char *src, size_t src_len,
                                  yamd_md_anchor_list *out);
void yamd_md_anchor_list_free(yamd_md_anchor_list *list);
/* Slug rule on an arbitrary plain string (malloc'ed). */
char *yamd_md_slug_from_text(const char *text);

/* Percent decoding: invalid `%` sequences are copied literally. Returns 1 and
 * sets *out to a malloc'ed NUL-terminated string, 0 on failure. */
int yamd_md_percent_decode(const char *in, size_t len, char **out);
char *yamd_md_link_escape_label(const char *label);
char *yamd_md_link_encode_dest_path(const char *path_utf8);
/* Builds `[label](dest#anchor)`. `encoded_dest_or_null` is already encoded by
 * yamd_md_link_encode_dest_path; raw_anchor_or_null is encoded here. Empty or
 * NULL dest with an anchor yields `[label](#anchor)`. */
char *yamd_md_link_format(const char *label, const char *encoded_dest_or_null,
                          const char *raw_anchor_or_null);
/* URI scheme check; Windows drive paths (C:/..., C:\...) are not external. */
int yamd_md_link_is_external(const char *url);

typedef struct yamd_md_link_ref {
    size_t start;
    size_t end;
    char *url;  /* copied from node->url (escaped/entity-decoded, not %-decoded) */
    char *text; /* plain label text, UTF-8 boundary safe, at most 256 bytes */
} yamd_md_link_ref;

typedef struct yamd_md_link_ref_list {
    yamd_md_link_ref *items;
    size_t count;
    size_t cap;
} yamd_md_link_ref_list;

/* Extracts inline links (including reference-style links and outer links that
 * wrap an image). Images, code blocks, code spans and text inside link labels
 * do not produce entries. Duplicates are kept. skip_external skips URLs with a
 * URI scheme (see yamd_md_link_is_external). Returns 1 on success. */
int yamd_md_link_refs_extract(yamd_md_document *md, const char *src, size_t src_len,
                              int skip_external, yamd_md_link_ref_list *out);
void yamd_md_link_ref_list_free(yamd_md_link_ref_list *list);

/* Pure `[[` picker ranking helpers (implemented in md_link.c; also declared
 * by service/wiki_index.h for picker callers). */
int yamd_wiki_score(const char *query, const char *primary, const char *secondary);
long yamd_wiki_find_ci(const char *query, const char *text);

#ifdef __cplusplus
}
#endif

#endif
