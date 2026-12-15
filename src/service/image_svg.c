#include "service/image_svg.h"

#include <stdint.h>
#include <stdlib.h>

/* resvg 0.51.0, wrapped by third_party/resvg-capi (Apache-2.0 OR MIT).
 * The wrapper parses the SVG with usvg and rasterizes with tiny-skia, returning
 * straight RGBA (tiny-skia's premultiplied output is undone there). */
extern int32_t yamd_resvg_size(const uint8_t *data, size_t len, float *width, float *height);
extern int32_t yamd_resvg_render(const uint8_t *data, size_t len, uint32_t width, uint32_t height,
                                 uint8_t *rgba);

#define SVG_MAX_DIMENSION 4096
#define SVG_MAX_PIXELS (16u * 1024u * 1024u)

int yamd_svg_probe(const unsigned char *bytes, size_t len, double *width, double *height) {
    float w = 0.0f, h = 0.0f;

    if (!bytes || len == 0 || len > 4u * 1024u * 1024u) return 0;
    if (yamd_resvg_size(bytes, len, &w, &h) != 0) return 0;
    if (!(w > 0.0f) || !(h > 0.0f)) return 0;
    if (w > (float)SVG_MAX_DIMENSION || h > (float)SVG_MAX_DIMENSION) return 0;
    if ((double)w * (double)h > (double)SVG_MAX_PIXELS) return 0;
    if (width) *width = (double)w;
    if (height) *height = (double)h;
    return 1;
}

yamd_image *yamd_svg_decode(const unsigned char *bytes, size_t len) {
    yamd_image *out;
    float fw = 0.0f, fh = 0.0f;
    uint32_t w, h;

    if (!bytes || len == 0 || len > 4u * 1024u * 1024u) return NULL;
    if (yamd_resvg_size(bytes, len, &fw, &fh) != 0) return NULL;
    if (!(fw > 0.0f) || !(fh > 0.0f)) return NULL;
    w = (uint32_t)(fw + 0.5f);
    h = (uint32_t)(fh + 0.5f);
    if (w == 0 || h == 0 || w > SVG_MAX_DIMENSION || h > SVG_MAX_DIMENSION ||
        (uint64_t)w * (uint64_t)h > SVG_MAX_PIXELS) {
        return NULL;
    }
    out = (yamd_image *)calloc(1, sizeof *out);
    if (!out) return NULL;
    out->pixels = (unsigned char *)calloc((size_t)w * (size_t)h, 4u);
    if (!out->pixels) {
        free(out);
        return NULL;
    }
    out->width = w;
    out->height = h;
    if (yamd_resvg_render(bytes, len, w, h, out->pixels) != 0) {
        yamd_image_free(out);
        return NULL;
    }
    return out;
}
