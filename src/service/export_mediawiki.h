/* MediaWiki export (FR-IO-004, docs/06 §6.5.10).
 *
 * Converts a Markdown document through the parser into MediaWiki wikitext:
 * headings, paragraphs, inline formatting, links/images, math, footnotes,
 * lists, blockquotes/admonitions, code/diagram blocks, tables, thematic
 * breaks, TOC and raw HTML as preformatted text. No external tool is used. */
#ifndef YAMD_SERVICE_EXPORT_MEDIAWIKI_H
#define YAMD_SERVICE_EXPORT_MEDIAWIKI_H

#include <stddef.h>

/* Renders `markdown` as MediaWiki wikitext into a malloc'd NUL-terminated
 * string (`*out`, length in `*out_len`). `strict` parses with strict GFM and
 * skips a leading front matter block. Returns 1 on success, 0 on failure with
 * a message in `err`. */
int yamd_export_mediawiki(const char *markdown, size_t len, int strict, char **out,
                          size_t *out_len, char *err, size_t err_cap);

/* Renders and writes `path` through the file service's temporary-file +
 * atomic replace path (NFR-STAB-013). Returns 1 on success, 0 on failure. */
int yamd_export_mediawiki_file(const char *markdown, size_t len, int strict, const char *path,
                               char *err, size_t err_cap);

#endif /* YAMD_SERVICE_EXPORT_MEDIAWIKI_H */
