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
 * §3.9.11). All nine formats are implemented: HTML, PDF, Image, DOCX, ODT,
 * RTF, ePub, LaTeX and MediaWiki. */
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
    /* FR-MD-004 / FR-MATH-002: HTML export soft-break/space preservation and
     * inline math overrides (defaults keep Typora HTML export behaviour). */
    int preserve_softbreak;
    int preserve_spaces;
    int inline_math_off;
    int math_paren;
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
/* 1 when this build can export the format (all nine formats). */
int yamd_export_format_available(int format);

/* Custom export menu (FR-IO-010, config.jsonc `export_menu_order` and
 * `export_menu_label_<format>`): the export items keep a user order, custom
 * labels and a visibility flag; removed items leave the menu and their
 * shortcuts do nothing. Shortcuts themselves live in keybindings.jsonc with
 * the stable command names "export-html", "export-pdf", ... and
 * "export-last" for Export with last settings. */
#define YAMD_EXPORT_MENU_LABEL_MAX 63
typedef struct yamd_export_menu {
    int order[YAMD_EXPORT_FORMAT_COUNT]; /* all formats, display order */
    unsigned char shown[YAMD_EXPORT_FORMAT_COUNT]; /* indexed by format */
    char label[YAMD_EXPORT_FORMAT_COUNT][YAMD_EXPORT_MENU_LABEL_MAX + 1];
} yamd_export_menu;

/* Defaults: every format shown in enum order with its built-in label. */
void yamd_export_menu_init(yamd_export_menu *menu);
/* Guarantees `order` is a permutation of the formats and every `shown` flag
 * is 0 or 1; repairs invalid working copies in place. */
void yamd_export_menu_normalize(yamd_export_menu *menu);
/* 1 when `format` is valid and currently shown in the export menu. */
int yamd_export_menu_is_shown(const yamd_export_menu *menu, int format);
/* Display label: the custom label when set, the built-in format label
 * otherwise; NULL for an out-of-range format. */
const char *yamd_export_menu_label(const yamd_export_menu *menu, int format);
/* Trims spaces/tabs, rejects other control characters, and stores the label
 * (empty clears back to the built-in label). Returns 1 on success, 0 for an
 * invalid or too long label (cap includes the terminator). */
int yamd_export_menu_clean_label(const char *raw, char *out, size_t cap);
/* Cleans and sets one format's custom label; an invalid label leaves the
 * menu unchanged. */
int yamd_export_menu_set_label(yamd_export_menu *menu, int format, const char *raw);
/* Moves a format `delta` places in the display order (swapping with its
 * neighbour); returns 1 when the order changed. */
int yamd_export_menu_move(yamd_export_menu *menu, int format, int delta);
/* Replaces order and visibility from the comma-separated format names of
 * `export_menu_order`: listed formats are shown in that order, unlisted ones
 * stay available for re-enabling after the listed ones but are hidden.
 * Unknown names and duplicates are ignored. */
void yamd_export_menu_set_order(yamd_export_menu *menu, const char *order_text);
/* Writes the shown formats in display order as a comma-separated list (""
 * when everything was removed). Returns 1 on success, 0 when cap is too
 * small. */
int yamd_export_menu_order_string(const yamd_export_menu *menu, char *out, size_t cap);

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
    int preserve_softbreak;
    int preserve_spaces;
    int inline_math_off;
    int math_paren;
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
