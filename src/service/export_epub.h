/* ePub export (FR-IO-004, docs/06 §6.5.10).
 *
 * Converts a Markdown document through the parser into an EPUB 3 package
 * (stored ZIP with `mimetype` first): META-INF/container.xml, OEBPS/content.opf,
 * nav.xhtml, toc.ncx, style.css and chapter XHTML files split at level-1
 * headings. Covers headings, paragraphs, inline formatting, links, images,
 * footnotes, lists with start values, quotes/admonitions, code/math/diagram
 * blocks, tables, thematic breaks and strict mode. No external tool is used. */
#ifndef YAMD_SERVICE_EXPORT_EPUB_H
#define YAMD_SERVICE_EXPORT_EPUB_H

#include <stddef.h>

/* Renders `markdown` as an ePub archive into a malloc'd buffer (`*out`, length
 * in `*out_len`). `strict` parses with strict GFM and skips a leading front
 * matter block. Returns 1 on success, 0 on failure with a message in `err`. */
int yamd_export_epub(const char *markdown, size_t len, int strict, unsigned char **out,
                     size_t *out_len, char *err, size_t err_cap);

/* Renders and writes `path` through the file service's temporary-file +
 * atomic replace path (NFR-STAB-013). Returns 1 on success, 0 on failure. */
int yamd_export_epub_file(const char *markdown, size_t len, int strict, const char *path,
                          char *err, size_t err_cap);

/* Like `yamd_export_epub`, but resolves relative local image paths against
 * `base_dir` and packs them into `OEBPS/images/` (deduplicated, with OPF
 * manifest entries). Missing, unsupported or remote images keep the legacy
 * URL fallback. `base_dir == NULL` behaves identically to `yamd_export_epub`. */
int yamd_export_epub_in_dir(const char *markdown, size_t len, int strict,
                            const char *base_dir, unsigned char **out,
                            size_t *out_len, char *err, size_t err_cap);
int yamd_export_epub_in_dir_file(const char *markdown, size_t len, int strict,
                                 const char *base_dir, const char *path,
                                 char *err, size_t err_cap);

#endif /* YAMD_SERVICE_EXPORT_EPUB_H */
