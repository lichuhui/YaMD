/* LaTeX export (FR-IO-004, docs/06 §6.5.10).
 *
 * Converts a Markdown document through the parser into a standalone LaTeX
 * document: article class, common packages, headings, paragraphs, inline
 * emphasis/strong/strike/highlight/sub/sup/code/links/images/math/footnotes,
 * blockquotes/admonitions, lists, code blocks, display math, diagrams as
 * verbatim source, tables, thematic breaks, TOC and raw HTML as comments.
 * No external tool is involved. */
#ifndef YAMD_SERVICE_EXPORT_LATEX_H
#define YAMD_SERVICE_EXPORT_LATEX_H

#include <stddef.h>

/* Renders `markdown` as a complete LaTeX document into a malloc'd
 * NUL-terminated string (`*out`, length in `*out_len`). `strict` parses with
 * strict GFM and skips a leading front matter block. Returns 1 on success, 0
 * on failure with a message in `err`. */
int yamd_export_latex(const char *markdown, size_t len, int strict, char **out,
                      size_t *out_len, char *err, size_t err_cap);

/* Renders and writes `path` through the file service's temporary-file +
 * atomic replace path (NFR-STAB-013). Returns 1 on success, 0 on failure. */
int yamd_export_latex_file(const char *markdown, size_t len, int strict, const char *path,
                           char *err, size_t err_cap);

#endif /* YAMD_SERVICE_EXPORT_LATEX_H */
