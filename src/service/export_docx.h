/* DOCX export (FR-IO-004, docs/06 §6.5.10).
 *
 * Converts a Markdown document through the parser into a WordprocessingML
 * package (stored ZIP): Content_Types, package/document relationships,
 * document.xml, styles.xml, numbering.xml, footnotes.xml and docProps. Covers
 * headings, paragraphs, inline formatting, links, image fields, footnotes,
 * lists with start values, quotes/admonitions, code/math/diagram blocks,
 * tables, thematic breaks, TOC and strict mode. No external tool is used. */
#ifndef YAMD_SERVICE_EXPORT_DOCX_H
#define YAMD_SERVICE_EXPORT_DOCX_H

#include <stddef.h>

/* Renders `markdown` as a DOCX archive into a malloc'd buffer (`*out`, length
 * in `*out_len`). `strict` parses with strict GFM and skips a leading front
 * matter block. Returns 1 on success, 0 on failure with a message in `err`. */
int yamd_export_docx(const char *markdown, size_t len, int strict, unsigned char **out,
                     size_t *out_len, char *err, size_t err_cap);

/* Renders and writes `path` through the file service's temporary-file +
 * atomic replace path (NFR-STAB-013). Returns 1 on success, 0 on failure. */
int yamd_export_docx_file(const char *markdown, size_t len, int strict, const char *path,
                          char *err, size_t err_cap);

/* Like `yamd_export_docx`, but embeds local images resolved against
 * `base_dir` as DrawingML pictures under `word/media/` instead of
 * INCLUDEPICTURE fields. Missing, unsupported or remote images fall back to
 * the legacy INCLUDEPICTURE field. `base_dir == NULL` matches `yamd_export_docx`. */
int yamd_export_docx_in_dir(const char *markdown, size_t len, int strict,
                            const char *base_dir, unsigned char **out,
                            size_t *out_len, char *err, size_t err_cap);
int yamd_export_docx_in_dir_file(const char *markdown, size_t len, int strict,
                                 const char *base_dir, const char *path,
                                 char *err, size_t err_cap);

#endif /* YAMD_SERVICE_EXPORT_DOCX_H */
