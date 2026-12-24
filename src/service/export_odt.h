/* ODT export (FR-IO-004, docs/06 §6.5.10).
 *
 * Converts a Markdown document through the parser into an OpenDocument Text
 * package (stored ZIP with `mimetype` first): content.xml, styles.xml,
 * meta.xml and META-INF/manifest.xml. Covers headings, paragraphs, inline
 * formatting, links, image frames, footnotes, lists with start values,
 * quotes/admonitions, code/math/diagram blocks, tables, thematic breaks, TOC
 * and strict mode. No external tool is used. */
#ifndef YAMD_SERVICE_EXPORT_ODT_H
#define YAMD_SERVICE_EXPORT_ODT_H

#include <stddef.h>

/* Renders `markdown` as an ODT archive into a malloc'd buffer (`*out`, length
 * in `*out_len`). `strict` parses with strict GFM and skips a leading front
 * matter block. Returns 1 on success, 0 on failure with a message in `err`. */
int yamd_export_odt(const char *markdown, size_t len, int strict, unsigned char **out,
                    size_t *out_len, char *err, size_t err_cap);

/* Renders and writes `path` through the file service's temporary-file +
 * atomic replace path (NFR-STAB-013). Returns 1 on success, 0 on failure. */
int yamd_export_odt_file(const char *markdown, size_t len, int strict, const char *path,
                         char *err, size_t err_cap);

/* Like `yamd_export_odt`, but packs local images resolved against `base_dir`
 * into `Pictures/` with META-INF/manifest.xml entries so office suites can
 * load them from inside the package. Remote, missing or unsupported images
 * keep the legacy href output. `base_dir == NULL` matches `yamd_export_odt`. */
int yamd_export_odt_in_dir(const char *markdown, size_t len, int strict,
                           const char *base_dir, unsigned char **out,
                           size_t *out_len, char *err, size_t err_cap);
int yamd_export_odt_in_dir_file(const char *markdown, size_t len, int strict,
                                const char *base_dir, const char *path,
                                char *err, size_t err_cap);

#endif /* YAMD_SERVICE_EXPORT_ODT_H */
