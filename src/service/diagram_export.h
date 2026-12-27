/* Single-diagram export to standalone SVG, PNG and JPEG (FR-DIA-007).
 *
 * Pure in-memory helpers for the UI "save diagram as" command: the caller hands
 * over a diagram block's source text and its info-string hint (0 auto-detect,
 * 1 flow / flowchart.js, 2 sequence, matching yamd_diag_parse) and receives a
 * malloc'd buffer that the caller releases with free(). Nothing is written to
 * disk and no UI handle is touched here.
 */
#ifndef YAMD_SERVICE_DIAGRAM_EXPORT_H
#define YAMD_SERVICE_DIAGRAM_EXPORT_H

#include <stddef.h>

struct yamd_theme;

#ifdef __cplusplus
extern "C" {
#endif

/* Maximum pixel dimension on either side and total pixel budget for raster
 * export, so oversized inputs or extreme scales fail cleanly instead of
 * overflowing size or multiplying into huge allocations. */
#define YAMD_DIAGRAM_EXPORT_MAX_SIDE 8192
#define YAMD_DIAGRAM_EXPORT_MAX_PIXELS ((size_t)32 * 1024 * 1024)

/* Parses `source` and lays out one diagram canvas, then renders a complete
 * `<svg ...>...</svg>` document via yamd_svg_render_diagram. `theme` NULL uses
 * the built-in light theme. On success returns 1, `*out` is a malloc'd,
 * NUL-terminated string of `*out_len` bytes (length excludes the NUL). On
 * failure (NULL out pointers, NULL source with nonzero len, empty diagram with
 * no laid-out nodes, allocation failure) returns 0 and, whenever the output
 * pointers are themselves non-NULL, sets `*out = NULL` and `*out_len = 0`. */
int yamd_diagram_export_svg(const char *source, size_t len, int hint,
                            const struct yamd_theme *theme, char **out, size_t *out_len);

/* Rasterises the laid-out diagram through core/render.c onto an opaque canvas
 * filled with the light theme background (never transparent, also for JPEG).
 * `scale` is device pixels per diagram point; `scale <= 0` defaults to 2 so
 * exported text stays crisp. Encoded pixels are lossless RGBA PNG. Returns 1 on
 * success, 0 on failure with outputs cleared as described above. */
int yamd_diagram_export_png(const char *source, size_t len, int hint, int scale,
                            unsigned char **out, size_t *out_len);

/* Same raster path as yamd_diagram_export_png, encoded as baseline JPEG.
 * `quality` is clamped to [1, 100], with `quality <= 0` meaning the default 90. */
int yamd_diagram_export_jpg(const char *source, size_t len, int hint, int scale, int quality,
                            unsigned char **out, size_t *out_len);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_SERVICE_DIAGRAM_EXPORT_H */
