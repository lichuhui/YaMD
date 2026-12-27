#include "service/diagram_export.h"

#include "core/canvas.h"
#include "core/diag.h"
#include "core/display.h"
#include "core/md.h"
#include "core/png.h"
#include "core/render.h"
#include "core/theme.h"
#include "core/visual_svg.h"
#include "service/image_jpeg.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define DIAGRAM_EXPORT_DEFAULT_SCALE 2
#define DIAGRAM_EXPORT_DEFAULT_QUALITY 90
#define DIAGRAM_EXPORT_PNG_QUALITY 90

typedef int (*diagram_encode_fn)(const unsigned char *pixels, uint32_t width,
                                 uint32_t height, int quality, unsigned char **out,
                                 size_t *out_len);

/* Parses and lays out a non-empty diagram canvas. Mirrors the check used by
 * layout.c and md_html.c: a canvas with no children is treated as "nothing to
 * draw" rather than a blank 20x20 picture. */
static yamd_box *diagram_export_layout(const char *source, size_t len, int hint) {
    yamd_diag *diag;
    yamd_box *root;
    if (!source && len > 0) return NULL;
    if (!source) source = "";
    diag = yamd_diag_parse(source, len, hint);
    if (!diag) return NULL;
    root = yamd_diag_layout(diag);
    yamd_diag_free(diag);
    if (!root || root->type != YAMD_BOX_CANVAS || !root->first_child ||
        !(root->w > 0.0) || !(root->h > 0.0)) {
        yamd_box_free(root);
        return NULL;
    }
    return root;
}

int yamd_diagram_export_svg(const char *source, size_t len, int hint,
                            const struct yamd_theme *theme, char **out, size_t *out_len) {
    yamd_box *root;
    yamd_md_buf buf;
    char *copy;
    size_t n;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!out || !out_len) return 0;
    if (!source && len > 0) return 0;
    root = diagram_export_layout(source, len, hint);
    if (!root) return 0;

    yamd_md_buf_init(&buf);
    yamd_svg_render_diagram(root, &buf, theme);
    yamd_box_free(root);

    /* The renderer appends void; verify the document is complete before handing
     * a copy to the caller, so an OOM-truncated buffer never looks successful. */
    if (!buf.data || buf.len < 11) {
        yamd_md_buf_free(&buf);
        return 0;
    }
    n = buf.len;
    if (memcmp(buf.data, "<svg", 4) != 0 || memcmp(buf.data + n - 6, "</svg>", 6) != 0) {
        yamd_md_buf_free(&buf);
        return 0;
    }
    copy = (char *)malloc(n + 1);
    if (!copy) {
        yamd_md_buf_free(&buf);
        return 0;
    }
    memcpy(copy, buf.data, n);
    copy[n] = '\0';
    yamd_md_buf_free(&buf);

    *out = copy;
    *out_len = n;
    return 1;
}

static int diagram_export_raster(const char *source, size_t len, int hint, int scale,
                                 int quality, diagram_encode_fn encode,
                                 unsigned char **out, size_t *out_len) {
    yamd_box *root = NULL;
    yamd_canvas canvas;
    yamd_render_options ropts;
    yamd_theme theme;
    double s, pw, ph;
    int w = 0, h = 0;
    unsigned char *encoded = NULL;
    size_t encoded_len = 0;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!out || !out_len || encode == NULL) return 0;
    if (!source && len > 0) return 0;
    root = diagram_export_layout(source, len, hint);
    if (!root) return 0;

    s = scale > 0 ? (double)scale : (double)DIAGRAM_EXPORT_DEFAULT_SCALE;
    pw = ceil(root->w * s);
    ph = ceil(root->h * s);
    /* The >= 1.0 test also rejects NaN; the upper bounds reject inf and huge
     * products before any conversion to int, uint32_t or size_t. */
    if (!(pw >= 1.0) || !(ph >= 1.0) || pw > (double)YAMD_DIAGRAM_EXPORT_MAX_SIDE ||
        ph > (double)YAMD_DIAGRAM_EXPORT_MAX_SIDE) {
        yamd_box_free(root);
        return 0;
    }
    w = (int)pw;
    h = (int)ph;
    if ((size_t)w * (size_t)h > YAMD_DIAGRAM_EXPORT_MAX_PIXELS) {
        yamd_box_free(root);
        return 0;
    }

    memset(&canvas, 0, sizeof canvas);
    yamd_theme_init(&theme, YAMD_THEME_LIGHT);
    if (yamd_canvas_init(&canvas, w, h) != 0) {
        yamd_canvas_free(&canvas);
        yamd_box_free(root);
        return 0;
    }

    /* fonts = NULL is a supported renderer mode: diagram node boxes, borders,
     * arrows and edge labels still draw using reference metrics, with the theme
     * page colour underneath so alpha is opaque everywhere. */
    yamd_render_options_init(&ropts);
    ropts.scale = s;
    ropts.width = root->w;
    ropts.origin_y = 0.0;
    ropts.viewport = 0.0; /* draw everything, never viewport-cull */
    ropts.draw_text = 1;
    if (yamd_render_fill_page(&theme, &canvas) != 0 ||
        yamd_render_block(&theme, root, 0.0, 0.0, NULL, &ropts, &canvas) != 0) {
        yamd_canvas_free(&canvas);
        yamd_box_free(root);
        return 0;
    }

    /* yamd_png_encode and yamd_jpeg_encode both reset out and out_len on entry
     * and return a malloc'd buffer released with free(). */
    if (encode(canvas.pixels, (uint32_t)w, (uint32_t)h, quality, &encoded, &encoded_len) != 0 ||
        !encoded || encoded_len == 0) {
        free(encoded);
        yamd_canvas_free(&canvas);
        yamd_box_free(root);
        return 0;
    }
    yamd_canvas_free(&canvas);
    yamd_box_free(root);

    *out = encoded;
    *out_len = encoded_len;
    return 1;
}

int yamd_diagram_export_png(const char *source, size_t len, int hint, int scale,
                            unsigned char **out, size_t *out_len) {
    return diagram_export_raster(source, len, hint, scale, DIAGRAM_EXPORT_PNG_QUALITY,
                                 yamd_png_encode, out, out_len);
}

int yamd_diagram_export_jpg(const char *source, size_t len, int hint, int scale, int quality,
                            unsigned char **out, size_t *out_len) {
    if (quality <= 0)
        quality = DIAGRAM_EXPORT_DEFAULT_QUALITY;
    else if (quality > 100)
        quality = 100;
    return diagram_export_raster(source, len, hint, scale, quality, yamd_jpeg_encode,
                                 out, out_len);
}
