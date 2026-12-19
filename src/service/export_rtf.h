/* RTF export (FR-IO-004, docs/06 §6.5.10).
 *
 * Converts a Markdown document through the parser into an RTF 1.x document:
 * Unicode text with \\u escapes, headings, paragraphs, inline formatting,
 * links/images as fields, footnotes, lists, blockquotes/admonitions, code,
 * math and diagram blocks, tables, thematic breaks and TOC. No external tool
 * is involved. */
#ifndef YAMD_SERVICE_EXPORT_RTF_H
#define YAMD_SERVICE_EXPORT_RTF_H

#include <stddef.h>

/* Renders `markdown` as RTF into a malloc'd NUL-terminated string (`*out`,
 * length in `*out_len`). `strict` parses with strict GFM and skips a leading
 * front matter block. Returns 1 on success, 0 on failure with a message in
 * `err`. */
int yamd_export_rtf(const char *markdown, size_t len, int strict, char **out,
                    size_t *out_len, char *err, size_t err_cap);

/* Renders and writes `path` through the file service's temporary-file +
 * atomic replace path (NFR-STAB-013). Returns 1 on success, 0 on failure. */
int yamd_export_rtf_file(const char *markdown, size_t len, int strict, const char *path,
                         char *err, size_t err_cap);

#endif /* YAMD_SERVICE_EXPORT_RTF_H */
