#include "service/image_svg.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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

/* Resamples `src` to width x height with an area (box) filter: each output
 * pixel is the coverage-weighted average of the source pixels it covers. The
 * weights apply to premultiplied colour so fully transparent neighbours do
 * not bleed dark edges into antialiased outlines; the result is written as
 * straight alpha, like every other yamd_image. Downscaling is the case the
 * branding mark and the icon generator use; upscaling takes the same path. */
static yamd_image *svg_scale(const yamd_image *src, uint32_t width, uint32_t height) {
    yamd_image *dst;
    double sx, sy;
    uint32_t x, y;

    if (!src || width == 0 || height == 0) return NULL;
    dst = (yamd_image *)calloc(1, sizeof *dst);
    if (!dst) return NULL;
    dst->pixels = (unsigned char *)calloc((size_t)width * (size_t)height, 4u);
    if (!dst->pixels) {
        free(dst);
        return NULL;
    }
    dst->width = width;
    dst->height = height;
    sx = (double)src->width / (double)width;
    sy = (double)src->height / (double)height;
    for (y = 0; y < height; y++) {
        double y0 = (double)y * sy, y1 = (double)(y + 1) * sy;
        uint32_t iy0 = (uint32_t)y0, iy1 = (uint32_t)y1;
        uint32_t iy;
        if ((double)iy1 < y1) iy1++;
        if (iy1 > src->height) iy1 = src->height;
        for (x = 0; x < width; x++) {
            double x0 = (double)x * sx, x1 = (double)(x + 1) * sx;
            uint32_t ix0 = (uint32_t)x0, ix1 = (uint32_t)x1;
            double sum_r = 0.0, sum_g = 0.0, sum_b = 0.0, sum_a = 0.0, wsum = 0.0;
            uint32_t ix;
            unsigned char *out;
            if ((double)ix1 < x1) ix1++;
            if (ix1 > src->width) ix1 = src->width;
            for (iy = iy0; iy < iy1; iy++) {
                double top = (double)iy > y0 ? (double)iy : y0;
                double bot = (double)(iy + 1) < y1 ? (double)(iy + 1) : y1;
                double wy = bot - top;
                const unsigned char *row;
                if (wy <= 0.0) continue;
                row = src->pixels + (size_t)iy * src->width * 4u;
                for (ix = ix0; ix < ix1; ix++) {
                    double left = (double)ix > x0 ? (double)ix : x0;
                    double right = (double)(ix + 1) < x1 ? (double)(ix + 1) : x1;
                    double w = (right - left) * wy;
                    double pa;
                    if (w <= 0.0) continue;
                    pa = (double)row[ix * 4u + 3u] / 255.0;
                    sum_r += (double)row[ix * 4u] * pa * w;
                    sum_g += (double)row[ix * 4u + 1u] * pa * w;
                    sum_b += (double)row[ix * 4u + 2u] * pa * w;
                    sum_a += pa * w;
                    wsum += w;
                }
            }
            out = dst->pixels + ((size_t)y * width + x) * 4u;
            if (sum_a > 0.0 && wsum > 0.0) {
                double inv = 1.0 / sum_a;
                unsigned int r = (unsigned int)(sum_r * inv + 0.5);
                unsigned int g = (unsigned int)(sum_g * inv + 0.5);
                unsigned int b = (unsigned int)(sum_b * inv + 0.5);
                unsigned int a = (unsigned int)(255.0 * sum_a / wsum + 0.5);
                out[0] = (unsigned char)(r > 255u ? 255u : r);
                out[1] = (unsigned char)(g > 255u ? 255u : g);
                out[2] = (unsigned char)(b > 255u ? 255u : b);
                out[3] = (unsigned char)(a > 255u ? 255u : a);
            }
        }
    }
    return dst;
}

yamd_image *yamd_svg_decode_scaled(const unsigned char *bytes, size_t len, uint32_t width,
                                   uint32_t height) {
    yamd_image *full, *scaled;

    if (width == 0 || height == 0) return yamd_svg_decode(bytes, len);
    if (width > SVG_MAX_DIMENSION || height > SVG_MAX_DIMENSION ||
        (uint64_t)width * (uint64_t)height > SVG_MAX_PIXELS) {
        return NULL;
    }
    full = yamd_svg_decode(bytes, len);
    if (!full) return NULL;
    if (full->width == width && full->height == height) return full;
    scaled = svg_scale(full, width, height);
    yamd_image_free(full);
    return scaled;
}

yamd_image *yamd_svg_decode_fitted(const unsigned char *bytes, size_t len, uint32_t width,
                                   uint32_t height) {
    yamd_image *full, *scaled, *out;
    double sx, sy, scale;
    uint32_t w, h, ox, oy, y;
    unsigned char *dst;

    if (width == 0 || height == 0) return yamd_svg_decode(bytes, len);
    if (width > SVG_MAX_DIMENSION || height > SVG_MAX_DIMENSION ||
        (uint64_t)width * (uint64_t)height > SVG_MAX_PIXELS) {
        return NULL;
    }
    full = yamd_svg_decode(bytes, len);
    if (!full) return NULL;
    sx = (double)width / (double)full->width;
    sy = (double)height / (double)full->height;
    scale = sx < sy ? sx : sy;
    w = (uint32_t)((double)full->width * scale + 0.5);
    h = (uint32_t)((double)full->height * scale + 0.5);
    if (w > width) w = width;
    if (h > height) h = height;
    if (w == 0) w = 1;
    if (h == 0) h = 1;
    scaled = (full->width == w && full->height == h) ? full : svg_scale(full, w, h);
    if (scaled != full) yamd_image_free(full);
    if (!scaled) return NULL;
    if (w == width && h == height) return scaled;
    out = (yamd_image *)calloc(1, sizeof *out);
    if (!out) {
        yamd_image_free(scaled);
        return NULL;
    }
    out->pixels = (unsigned char *)calloc((size_t)width * (size_t)height, 4u);
    if (!out->pixels) {
        free(out);
        yamd_image_free(scaled);
        return NULL;
    }
    out->width = width;
    out->height = height;
    ox = (width - w) / 2u;
    oy = (height - h) / 2u;
    for (y = 0; y < h; y++) {
        dst = out->pixels + ((size_t)(oy + y) * (size_t)width + (size_t)ox) * 4u;
        memcpy(dst, scaled->pixels + (size_t)y * (size_t)w * 4u, (size_t)w * 4u);
    }
    yamd_image_free(scaled);
    return out;
}
