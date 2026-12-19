/* Import/export services (docs/04 §4.2, docs/06 §6.5.10). The first format is
 * HTML export (FR-IO-002): a complete document with optional embedded theme
 * CSS, an optional outline sidebar, extra head/body content, and local images
 * either kept as relative paths or inlined as data URIs. Document content is
 * escaped so it can never become an executable page (NFR-SEC-004). */
#ifndef YAMD_SERVICE_IO_H
#define YAMD_SERVICE_IO_H

#include <stddef.h>

#include "service/image_export.h"

/* Export formats offered by the Export dialog (FR-IO-001..005, docs/03
 * §3.9.11). HTML, PDF, Image, RTF, LaTeX and MediaWiki export are
 * implemented; DOCX/ODT/ePub are listed by the dialog as not available yet
 * and report the same when asked to export. */
typedef enum yamd_export_format {
    YAMD_EXPORT_HTML = 0,
    YAMD_EXPORT_PDF,
    YAMD_EXPORT_IMAGE,
    YAMD_EXPORT_DOCX,
    YAMD_EXPORT_ODT,
    YAMD_EXPORT_RTF,
    YAMD_EXPORT_EPUB,
    YAMD_EXPORT_LATEX,
    YAMD_EXPORT_MEDIAWIKI,
    YAMD_EXPORT_FORMAT_COUNT
} yamd_export_format;

/* Longest extra head/body fragment the export dialog accepts (multi-line
 * text areas; the buffer holds one more byte for the terminator). */
#define YAMD_EXPORT_EXTRA_MAX 2047

/* The format and options of one export, as chosen in the Export dialog and
 * remembered as the settings of the last successful export ("Export with
 * last settings", FR-IO-002/008). HTML uses every option: the active theme's
 * CSS, an outline sidebar, embedded local images and strict GFM parsing, plus
 * raw fragments added inside <head> and <body>. */
typedef struct yamd_export_options {
    int format;        /* yamd_export_format */
    int include_theme; /* HTML: embed the active theme's CSS files */
    int outline;       /* HTML: outline sidebar before the body */
    int embed_images;  /* HTML: inline local images as data: URIs */
    int strict;        /* HTML: parse with strict GFM (FR-WYS-020) */
    /* Theme file name from the themes folder for this export (FR-IO-008);
     * empty follows the active light/dark theme. */
    char theme[64];
    char head_extra[YAMD_EXPORT_EXTRA_MAX + 1];
    char body_extra[YAMD_EXPORT_EXTRA_MAX + 1];
    /* PDF options (FR-IO-001): paper name or WxH, margins "t,r,b,l" in points,
     * a page break before each level-1 heading, bookmarks from headings,
     * header/footer templates ({title}, {page}, {pages}) and metadata. */
    int pdf_page_break_h1;
    int pdf_bookmarks;
    char pdf_paper[16];
    char pdf_margins[64];
    char pdf_header[128];
    char pdf_footer[128];
    char pdf_title[128];
    char pdf_author[128];
    char pdf_subject[128];
    char pdf_keywords[128];
    /* Image options (FR-IO-003): output format (PNG or JPEG), width in
     * pixels, body font size in points, and quality 1..100 (PNG compression
     * effort, always lossless; JPEG quality, lossy). */
    int image_width;
    int image_font_size;
    int image_quality;
    int image_format; /* yamd_image_format */
} yamd_export_options;

/* Defaults: HTML, theme CSS on (FR-IO-008), outline/embed/strict off, empty
 * extra fragments. */
void yamd_export_options_defaults(yamd_export_options *options);

/* The stored name ("html", "pdf", ...), the dialog label ("HTML", "PDF",
 * ...) and the default file extension ("html", "pdf", ...) of a format.
 * name/extension return NULL and label returns NULL for an out-of-range
 * format. */
const char *yamd_export_format_name(int format);
const char *yamd_export_format_label(int format);
const char *yamd_export_format_extension(int format);
/* The format for a stored name, or -1 when it is not recognized. */
int yamd_export_format_from_name(const char *name);
/* 1 when this build can export the format (HTML, PDF, Image, RTF, LaTeX,
 * MediaWiki). */
int yamd_export_format_available(int format);

struct yamd_theme;

typedef struct yamd_html_export_options {
    /* Text for <title>; NULL or empty uses "Document". Escaped as HTML. */
    const char *title;
    /* Theme palette for formula/diagram SVG colours; NULL uses built-in light. */
    const struct yamd_theme *theme;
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

/* Writes already-rendered HTML bytes to `path` through the file service's
 * temporary-file + atomic replace path, leaving no partial target on failure
 * (NFR-STAB-013). `cancelled` (optional) is polled before writing and before
 * replacing; a non-zero answer discards the temporary file and fails with a
 * "cancelled" message. Returns 1 on success, 0 on failure with a message in
 * `err`. */
int yamd_export_write_file(const char *html, size_t len, const char *path,
                           int (*cancelled)(void *user), void *cancel_user, char *err,
                           size_t err_cap);

/* Exports to `path` through the file service's temporary-file + atomic replace
 * path, leaving no partial target on failure (NFR-STAB-013). Returns 1 on
 * success, 0 on failure with a message in `err`. */
int yamd_export_html_file(const char *markdown, size_t len,
                          const yamd_html_export_options *options, const char *path,
                          char *err, size_t err_cap);

/* Length of a closed YAML front matter block at the very start of `s`, or 0
 * when there is none. Strict GFM does not know front matter, so strict
 * exports skip this block the way the Typora dialect does. */
size_t yamd_export_skip_front_matter(const char *s, size_t len);

/* Applies document-level export overrides from YAML front matter (FR-IO-011)
 * on top of `options`. Recognized keys: yamd-export-format (a format name),
 * yamd-export-theme (theme file name), yamd-export-include-theme,
 * yamd-export-outline, yamd-export-embed-images, yamd-export-strict (boolean
 * words), yamd-export-head-extra and yamd-export-body-extra (raw fragments),
 * and for PDF: yamd-export-paper, yamd-export-margins,
 * yamd-export-page-break-h1, yamd-export-bookmarks, yamd-export-header,
 * yamd-export-footer, yamd-export-title, yamd-export-author,
 * yamd-export-subject and yamd-export-keywords, and for images:
 * yamd-export-image-format (png/jpeg), yamd-export-image-width,
 * yamd-export-image-font-size and yamd-export-image-quality. Absent or
 * invalid values leave the option unchanged. Returns the number of keys
 * applied. */
int yamd_export_apply_front_matter(const char *markdown, size_t len,
                                   yamd_export_options *options);

#endif /* YAMD_SERVICE_IO_H */
