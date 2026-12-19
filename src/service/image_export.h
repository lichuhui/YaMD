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
/* Smallest explicit slice height accepted in options.max_height (below that
 * a glyph line cannot be meaningfully split; 0 keeps the default cap). */
#define YAMD_IMAGE_EXPORT_MAX_HEIGHT_MIN 64
/* Pixels of breathing room added around the selected glyphs when
 * crop_selection crops an image; the rectangle is clamped to the image. */
#define YAMD_IMAGE_EXPORT_SELECTION_PADDING 4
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
    /* Maximum height in pixels of one output image, or 0 for the default
     * YAMD_IMAGE_EXPORT_MAX_HEIGHT. A taller document is split into vertical
     * slices of at most this many pixels (each slice painted from the same
     * layout, pixel rows top to bottom) instead of failing "image is too
     * tall". Valid values are 0 or MIN..MAX; anything else fails
     * "invalid image max height". */
    int max_height;
    /* With a non-empty range_start/range_end, nonzero crops the rendered
     * image to the pixel bounding box of the selected source range (glyph
     * runs for the exact selected clusters, plus image/checkbox boxes fully or
     * partly inside the range) expanded by YAMD_IMAGE_EXPORT_SELECTION_PADDING
     * and clamped to the line-expanded slice. The output width is then the
     * crop width, not options.width; the range still parses as whole lines so
     * Markdown stays valid. Zero keeps the full-width line-expanded slice.
     * A range that covers no drawn content falls back to that uncropped
     * slice; without a range this flag is ignored. */
    int crop_selection;
} yamd_image_export_options;

/* One encoded image of a possibly multi-slice export. `data` is malloc'd. */
typedef struct yamd_image_page {
    unsigned char *data;
    size_t len;
} yamd_image_page;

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

/* Renders `markdown` into one or more images, splitting the height into
 * slices of at most options.max_height pixels (or the default cap). On
 * success writes a malloc'd array of pages to `*pages` and its length to
 * `*page_count` (>= 1); free with yamd_image_pages_free. Because every slice
 * is painted from the same layout, stacking the decoded slices top to bottom
 * reproduces a single full-height render row for row. Returns 1 on success,
 * 0 on failure with a message in `err`. */
int yamd_export_image_pages(const char *markdown, size_t len,
                            const yamd_image_export_options *options,
                            const struct yamd_font_chain *fonts,
                            struct yamd_image_cache *images,
                            int (*cancelled)(void *user), void *cancel_user,
                            yamd_image_page **pages, int *page_count, char *err,
                            size_t err_cap);
void yamd_image_pages_free(yamd_image_page *pages, int page_count);

/* Builds the output path for slice `index` (0-based) of `count` images whose
 * picker target is `path`: a single slice writes exactly `path`; multiple
 * slices insert "-<index+1>" before the last extension of the file name
 * (out.png -> out-1.png, out -> out-1). Returns 1 when it fits in `out`. */
int yamd_image_page_path(const char *path, int index, int count, char *out, size_t cap);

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
