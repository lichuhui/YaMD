/* Import/export services (docs/04 §4.2, docs/06 §6.5.10). The first format is
 * HTML export (FR-IO-002): a complete document with optional embedded theme
 * CSS, an optional outline sidebar, extra head/body content, and local images
 * either kept as relative paths or inlined as data URIs. Document content is
 * escaped so it can never become an executable page (NFR-SEC-004). */
#ifndef YAMD_SERVICE_IO_H
#define YAMD_SERVICE_IO_H

#include <stddef.h>

typedef struct yamd_html_export_options {
    /* Text for <title>; NULL or empty uses "Document". Escaped as HTML. */
    const char *title;
    /* CSS text embedded in a <style> block; NULL or empty omits the block. */
    const char *css;
    /* Include a <nav class="outline"> before the body with nested heading links. */
    int outline;
    /* Raw text appended inside <head> (before </head>); NULL/empty adds nothing. */
    const char *head_extra;
    /* Raw text appended inside <body> (before </body>); NULL/empty adds nothing. */
    const char *body_extra;
    /* Inline local images as data: URIs (PNG/JPEG/GIF/WebP/BMP/AVIF); missing,
     * remote, SVG and unsupported files keep their original URL. */
    int embed_images;
    /* Directory used to resolve relative image paths when embed_images is on. */
    const char *base_dir;
    /* Parse with Typora's strict GFM mode (FR-WYS-020). */
    int strict;
} yamd_html_export_options;

/* Zeroes every option (no style, no outline, relative images, Typora dialect). */
void yamd_html_export_options_init(yamd_html_export_options *options);

/* Renders `markdown` as a complete HTML document into a malloc'd NUL-terminated
 * string (`*out`, length in `*out_len`). Returns 1 on success, 0 on failure
 * with a message in `err` when provided. */
int yamd_export_html(const char *markdown, size_t len, const yamd_html_export_options *options,
                     char **out, size_t *out_len, char *err, size_t err_cap);

/* Exports to `path` through the file service's temporary-file + atomic replace
 * path, leaving no partial target on failure (NFR-STAB-013). Returns 1 on
 * success, 0 on failure with a message in `err`. */
int yamd_export_html_file(const char *markdown, size_t len,
                          const yamd_html_export_options *options, const char *path,
                          char *err, size_t err_cap);

#endif /* YAMD_SERVICE_IO_H */
