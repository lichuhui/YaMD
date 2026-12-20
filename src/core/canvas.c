#include "core/canvas.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Glyph coverage gamma, the same 0.82 curve CUI's own text atlas applies: in a
 * dark-on-light or light-on-dark page a linear drop in coverage reads as a
 * lighter, fuzzier edge than native UI text; the table keeps view text at the
 * source view's contrast while full and empty pixels stay exact. */
static const unsigned char k_glyph_gamma[256] = {
      0,   3,   5,   7,   8,  10,  12,  13,  15,  16,  18,  19,  21,  22,  24,  25,
     26,  28,  29,  30,  32,  33,  34,  35,  37,  38,  39,  40,  42,  43,  44,  45,
     46,  48,  49,  50,  51,  52,  54,  55,  56,  57,  58,  59,  60,  61,  63,  64,
     65,  66,  67,  68,  69,  70,  71,  72,  74,  75,  76,  77,  78,  79,  80,  81,
     82,  83,  84,  85,  86,  87,  88,  89,  90,  91,  92,  93,  95,  96,  97,  98,
     99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 112, 113,
    114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129,
    130, 131, 132, 133, 134, 135, 136, 136, 137, 138, 139, 140, 141, 142, 143, 144,
    145, 146, 147, 148, 149, 150, 150, 151, 152, 153, 154, 155, 156, 157, 158, 159,
    160, 161, 161, 162, 163, 164, 165, 166, 167, 168, 169, 170, 170, 171, 172, 173,
    174, 175, 176, 177, 178, 178, 179, 180, 181, 182, 183, 184, 185, 186, 186, 187,
    188, 189, 190, 191, 192, 193, 193, 194, 195, 196, 197, 198, 199, 199, 200, 201,
    202, 203, 204, 205, 206, 206, 207, 208, 209, 210, 211, 212, 212, 213, 214, 215,
    216, 217, 217, 218, 219, 220, 221, 222, 223, 223, 224, 225, 226, 227, 228, 228,
    229, 230, 231, 232, 233, 233, 234, 235, 236, 237, 238, 238, 239, 240, 241, 242,
    243, 243, 244, 245, 246, 247, 248, 248, 249, 250, 251, 252, 253, 253, 254, 255,
};

static int canvas_pixel_index(const yamd_canvas *canvas, int x, int y) {
    return (y * canvas->width + x) * 4;
}

/* Nearest whole pixel: block surfaces are point coordinates, and a 25.6-point
 * block that painted 25 rows would leave a hairline of the page showing between
 * consecutive blocks. */
static int canvas_round(double v) {
    return (int)floor(v + 0.5);
}

/* Source-over with straight alpha, in integers. `cov` is the coverage of a
 * glyph sample (0..255) and is folded into the source alpha, so a fill and a
 * glyph edge take the same path - a second compositing rule for antialiasing is
 * where the two would drift apart. */
static void canvas_blend(yamd_canvas *canvas, int x, int y, yamd_rgba src, unsigned cov) {
    unsigned char *p;
    unsigned sa, da, dst_weight, out_a;

    if (!canvas || !canvas->pixels) return;
    if (x < 0 || y < 0 || x >= canvas->width || y >= canvas->height) return;
    if (cov == 0 || src.a == 0) return;
    p = canvas->pixels + canvas_pixel_index(canvas, x, y);
    if (cov >= 255 && src.a == 255) {
        p[0] = src.r;
        p[1] = src.g;
        p[2] = src.b;
        p[3] = 255;
        return;
    }
    sa = (unsigned)src.a * cov / 255u;
    if (sa == 0) return;
    da = p[3];
    if (da == 255u) {
        /* The common case on a filled page: the destination is opaque, so the
         * result is a plain weighted mix and the alpha stays 255. Dividing by
         * the output alpha per channel was the inner loop of every glyph. */
        unsigned keep = 255u - sa;
        p[0] = (unsigned char)(((unsigned)src.r * sa + (unsigned)p[0] * keep + 127u) / 255u);
        p[1] = (unsigned char)(((unsigned)src.g * sa + (unsigned)p[1] * keep + 127u) / 255u);
        p[2] = (unsigned char)(((unsigned)src.b * sa + (unsigned)p[2] * keep + 127u) / 255u);
        return;
    }
    dst_weight = da * (255u - sa) / 255u;
    out_a = sa + dst_weight;
    if (out_a == 0) {
        p[0] = 0;
        p[1] = 0;
        p[2] = 0;
        p[3] = 0;
        return;
    }
    p[0] = (unsigned char)(((unsigned)src.r * sa + (unsigned)p[0] * dst_weight + out_a / 2u) / out_a);
    p[1] = (unsigned char)(((unsigned)src.g * sa + (unsigned)p[1] * dst_weight + out_a / 2u) / out_a);
    p[2] = (unsigned char)(((unsigned)src.b * sa + (unsigned)p[2] * dst_weight + out_a / 2u) / out_a);
    p[3] = (unsigned char)out_a;
}

int yamd_canvas_init(yamd_canvas *canvas, int width, int height) {
    size_t bytes;

    if (!canvas) return -1;
    canvas->width = 0;
    canvas->height = 0;
    canvas->pixels = NULL;
    if (width <= 0 || height <= 0) return -1;
    bytes = (size_t)width * (size_t)height * 4u;
    canvas->pixels = (unsigned char *)calloc(bytes, 1u);
    if (!canvas->pixels) return -1;
    canvas->width = width;
    canvas->height = height;
    return 0;
}

void yamd_canvas_free(yamd_canvas *canvas) {
    if (!canvas) return;
    free(canvas->pixels);
    canvas->pixels = NULL;
    canvas->width = 0;
    canvas->height = 0;
}

void yamd_canvas_clear(yamd_canvas *canvas, yamd_rgba color) {
    size_t i, count;
    uint32_t pair;
    unsigned char *pixels;

    if (!canvas || !canvas->pixels) return;
    count = (size_t)canvas->width * (size_t)canvas->height;
    pixels = canvas->pixels;
    /* One 32-bit store per pixel in an aligned buffer; a byte loop over 3 MB
     * was most of a millisecond on every painted frame. */
    pair = (uint32_t)color.r | ((uint32_t)color.g << 8) | ((uint32_t)color.b << 16) |
           ((uint32_t)color.a << 24);
    if (((uintptr_t)pixels & 3u) == 0) {
        uint32_t *dst = (uint32_t *)(void *)pixels;
        for (i = 0; i < count; i++) dst[i] = pair;
    } else {
        for (i = 0; i < count; i++) {
            unsigned char *p = pixels + i * 4u;
            p[0] = color.r;
            p[1] = color.g;
            p[2] = color.b;
            p[3] = color.a;
        }
    }
}

void yamd_canvas_fill(yamd_canvas *canvas, double x, double y, double w, double h, yamd_rgba color) {
    int x0, y0, x1, y1, px, py;

    if (!canvas || !canvas->pixels || color.a == 0) return;
    if (!(w > 0.0) || !(h > 0.0)) return;
    x0 = canvas_round(x);
    y0 = canvas_round(y);
    x1 = canvas_round(x + w);
    y1 = canvas_round(y + h);
    if (x1 <= x0) x1 = x0 + 1; /* a sub-pixel rule still paints one column */
    if (y1 <= y0) y1 = y0 + 1;
    /* Clip the rectangle once: a block surface is routinely taller than the
     * viewport (a code block fills its whole height), and walking the part
     * above or below the page for every pixel was milliseconds on D-L. */
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > canvas->width) x1 = canvas->width;
    if (y1 > canvas->height) y1 = canvas->height;
    if (x0 >= x1 || y0 >= y1) return;
    if (color.a == 255u) {
        uint32_t word = (uint32_t)color.r | ((uint32_t)color.g << 8) |
                        ((uint32_t)color.b << 16) | ((uint32_t)color.a << 24);
        for (py = y0; py < y1; py++) {
            unsigned char *row = canvas->pixels + ((size_t)py * (size_t)canvas->width + (size_t)x0) * 4u;
            int count = x1 - x0;
            if (((uintptr_t)row & 3u) == 0) {
                uint32_t *dst = (uint32_t *)(void *)row;
                for (px = 0; px < count; px++) dst[px] = word;
            } else {
                for (px = 0; px < count; px++) {
                    row[px * 4 + 0] = color.r;
                    row[px * 4 + 1] = color.g;
                    row[px * 4 + 2] = color.b;
                    row[px * 4 + 3] = 255;
                }
            }
        }
        return;
    }
    for (py = y0; py < y1; py++) {
        for (px = x0; px < x1; px++) canvas_blend(canvas, px, py, color, 255u);
    }
}

void yamd_canvas_glyph_sheared(yamd_canvas *canvas, const yamd_bitmap *coverage, double x, double y,
                               yamd_rgba color, double shear, double baseline_row) {
    int ox, oy, px, py;

    if (!canvas || !coverage || !coverage->pixels) return;
    if (shear == 0.0) {
        yamd_canvas_glyph(canvas, coverage, x, y, color);
        return;
    }
    ox = canvas_round(x);
    oy = canvas_round(y);
    for (py = 0; py < coverage->height; py++) {
        double d = shear * (baseline_row - (double)py);
        int shift = (int)(d >= 0.0 ? d + 0.5 : d - 0.5);
        for (px = 0; px < coverage->width; px++) {
            unsigned cov = yamd_bitmap_at(coverage, px, py);
            if (cov) canvas_blend(canvas, ox + px + shift, oy + py, color, k_glyph_gamma[cov]);
        }
    }
}

void yamd_canvas_glyph(yamd_canvas *canvas, const yamd_bitmap *coverage, double x, double y,
                       yamd_rgba color) {
    int ox, oy, px, py;

    if (!canvas || !coverage || !coverage->pixels) return;
    ox = canvas_round(x);
    oy = canvas_round(y);
    for (py = 0; py < coverage->height; py++) {
        for (px = 0; px < coverage->width; px++) {
            unsigned cov = yamd_bitmap_at(coverage, px, py);
            if (cov) canvas_blend(canvas, ox + px, oy + py, color, k_glyph_gamma[cov]);
        }
    }
}

int yamd_canvas_image(yamd_canvas *canvas, const unsigned char *rgba, int iw, int ih, double x,
                      double y, double w, double h) {
    int x0, y0, x1, y1, dw, dh, px, py;

    if (!canvas || !canvas->pixels || !rgba) return -1;
    if (iw <= 0 || ih <= 0 || !(w > 0.0) || !(h > 0.0)) return -1;
    x0 = canvas_round(x);
    y0 = canvas_round(y);
    x1 = canvas_round(x + w);
    y1 = canvas_round(y + h);
    dw = x1 - x0;
    dh = y1 - y0;
    if (dw <= 0 || dh <= 0) return -1;
    /* Nearest neighbour, integer arithmetic: sx = dx * iw / dw. A smooth filter
     * would make the snapshot depend on the sampling phase, and the first job of
     * an image in a reading view is to look like itself at 1:1. */
    for (py = 0; py < dh; py++) {
        int sy = py * ih / dh;
        for (px = 0; px < dw; px++) {
            int sx = px * iw / dw;
            const unsigned char *src = rgba + ((size_t)sy * (size_t)iw + (size_t)sx) * 4u;
            yamd_rgba color;
            color.r = src[0];
            color.g = src[1];
            color.b = src[2];
            color.a = src[3];
            canvas_blend(canvas, x0 + px, y0 + py, color, 255u);
        }
    }
    return 0;
}

yamd_rgba yamd_canvas_at(const yamd_canvas *canvas, int x, int y) {
    yamd_rgba none = {0, 0, 0, 0};
    const unsigned char *p;

    if (!canvas || !canvas->pixels) return none;
    if (x < 0 || y < 0 || x >= canvas->width || y >= canvas->height) return none;
    p = canvas->pixels + canvas_pixel_index(canvas, x, y);
    none.r = p[0];
    none.g = p[1];
    none.b = p[2];
    none.a = p[3];
    return none;
}
