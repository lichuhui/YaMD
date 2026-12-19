/* Image export (FR-IO-003, docs/06 §6.5.10 TC-IO-007).
 *
 * The document is laid out and painted through the same layout, theme and
 * renderer the reading view uses, into one tall RGBA canvas, then encoded as
 * PNG or baseline JPEG. Width is the output image width in pixels (default
 * 640), font size the body text size in points (default 16), quality 1..100
 * selects PNG compression effort (lossless pixels) or JPEG quality (lossy),
 * and the theme follows the active light/dark mode plus an optional theme
 * file from the themes folder. No external tool is involved.
 */
#ifndef YAMD_SERVICE_IMAGE_EXPORT_H
#define YAMD_SERVICE_IMAGE_EXPORT_H

#include <stddef.h>

struct yamd_font_chain;
struct yamd_image_cache;

#define YAMD_IMAGE_EXPORT_WIDTH_DEFAULT 640
#define YAMD_IMAGE_EXPORT_WIDTH_MIN 96
#define YAMD_IMAGE_EXPORT_WIDTH_MAX 8192
#define YAMD_IMAGE_EXPORT_FONT_DEFAULT 16
#define YAMD_IMAGE_EXPORT_FONT_MIN 6
#define YAMD_IMAGE_EXPORT_FONT_MAX 96
#define YAMD_IMAGE_EXPORT_QUALITY_DEFAULT 90
#define YAMD_IMAGE_EXPORT_QUALITY_MIN 1
#define YAMD_IMAGE_EXPORT_QUALITY_MAX 100
#define YAMD_IMAGE_EXPORT_MAX_HEIGHT 16384
/* Left/right margin in pixels, the same 24-point margin the reading view
 * uses, so an export at the view's width and height paints the same pixels. */
#define YAMD_IMAGE_EXPORT_PADDING 24

typedef enum yamd_image_format {
    YAMD_IMAGE_FORMAT_PNG = 0,
    YAMD_IMAGE_FORMAT_JPEG = 1
} yamd_image_format;

typedef struct yamd_image_export_options {
    int width;       /* output width in pixels */
    int font_size;   /* body font size in points */
    int quality;     /* 1..100 PNG compression effort or JPEG quality */
    int format;      /* yamd_image_format: PNG (default) or JPEG */
    int dark;        /* use the dark theme's colours */
    int strict;      /* parse with strict GFM (FR-WYS-020) */
    const char *base_dir;   /* directory for relative image paths */
    const char *themes_dir; /* optional themes folder */
    const char *theme_name; /* optional theme name in themes_dir */
    /* Optional source byte range to render instead of the whole document
     * (NFR-PERF-039: exporting a selection or the visible range of a long
     * document). 0/0 renders everything. A non-empty range is expanded to
     * whole lines (start back to the line start, end forward past its line's
     * newline) so a block cut in half is still valid Markdown; offsets past
     * the end or an empty/reversed range fail with "invalid image range". */
    size_t range_start;
    size_t range_end;
} yamd_image_export_options;

/* Width 640, font size 16, quality 90, PNG, light theme, no strict mode, no
 * theme folder. */
void yamd_image_export_options_init(yamd_image_export_options *options);

/* Image format names for config/front matter ("png", "jpeg") and the default
 * extension ("png", "jpg"). from_name also accepts "jpg" and returns -1 for
 * an unknown name. */
const char *yamd_image_format_name(int format);
const char *yamd_image_format_extension(int format);
int yamd_image_format_from_name(const char *name);

/* Renders `markdown` as PNG or JPEG into a malloc'd buffer (`*out`, length in
 * `*out_len`). `fonts` may be NULL (surfaces and rules only, no glyphs);
 * `images` may be NULL (no pictures). `cancelled` is polled between stages; a
 * non-zero answer fails with "cancelled". Returns 1 on success, 0 on failure
 * with a message in `err`. */
int yamd_export_image(const char *markdown, size_t len,
                      const yamd_image_export_options *options,
                      const struct yamd_font_chain *fonts, struct yamd_image_cache *images,
                      int (*cancelled)(void *user), void *cancel_user, unsigned char **out,
                      size_t *out_len, char *err, size_t err_cap);

/* Renders and writes `path` through the file service's temporary-file + atomic
 * replace path (NFR-STAB-013), polling `cancelled` before writing and before
 * replacing. Returns 1 on success, 0 on failure with a message in `err`. */
int yamd_export_image_file(const char *markdown, size_t len,
                           const yamd_image_export_options *options,
                           const struct yamd_font_chain *fonts,
                           struct yamd_image_cache *images, const char *path,
                           int (*cancelled)(void *user), void *cancel_user, char *err,
                           size_t err_cap);

#endif /* YAMD_SERVICE_IMAGE_EXPORT_H */
