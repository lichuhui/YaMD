#include "service/image_svg.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* nanosvg is a single-header C library (zlib licence, third_party/nanosvg).
 * Its parser mutates the input string, so callers hand it a private copy. */
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wshadow"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wconversion"
#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wc11-extensions"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4100 4201 4244 4702 4305 4456 4457 4459 4996)
#endif
#define NANOSVG_IMPLEMENTATION
#include "../../third_party/nanosvg/nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "../../third_party/nanosvg/nanosvgrast.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define SVG_MAX_DIMENSION 4096
#define SVG_MAX_PIXELS (16u * 1024u * 1024u)

static NSVGimage *svg_parse_copy(const unsigned char *bytes, size_t len) {
    char *copy;
    NSVGimage *image;

    if (!bytes || len == 0 || len > 4u * 1024u * 1024u) return NULL;
    copy = (char *)malloc(len + 1);
    if (!copy) return NULL;
    memcpy(copy, bytes, len);
    copy[len] = '\0';
    image = nsvgParse(copy, "px", 96.0f);
    free(copy);
    return image;
}

int yamd_svg_probe(const unsigned char *bytes, size_t len, double *width, double *height) {
    NSVGimage *image = svg_parse_copy(bytes, len);
    float w, h;

    if (!image) return 0;
    w = image->width;
    h = image->height;
    nsvgDelete(image);
    if (!(w > 0.0f) || !(h > 0.0f)) return 0;
    if (w > SVG_MAX_DIMENSION || h > SVG_MAX_DIMENSION) return 0;
    if ((double)w * (double)h > (double)SVG_MAX_PIXELS) return 0;
    if (width) *width = (double)w;
    if (height) *height = (double)h;
    return 1;
}

yamd_image *yamd_svg_decode(const unsigned char *bytes, size_t len) {
    NSVGimage *image;
    NSVGrasterizer *rasterizer;
    yamd_image *out;
    int w, h;

    image = svg_parse_copy(bytes, len);
    if (!image) return NULL;
    w = (int)(image->width + 0.5f);
    h = (int)(image->height + 0.5f);
    if (w <= 0 || h <= 0 || w > SVG_MAX_DIMENSION || h > SVG_MAX_DIMENSION ||
        (unsigned)w * (unsigned)h > SVG_MAX_PIXELS) {
        nsvgDelete(image);
        return NULL;
    }
    rasterizer = nsvgCreateRasterizer();
    if (!rasterizer) {
        nsvgDelete(image);
        return NULL;
    }
    out = (yamd_image *)calloc(1, sizeof *out);
    if (!out) {
        nsvgDeleteRasterizer(rasterizer);
        nsvgDelete(image);
        return NULL;
    }
    out->pixels = (unsigned char *)calloc((size_t)w * (size_t)h * 4u, 1u);
    if (!out->pixels) {
        free(out);
        nsvgDeleteRasterizer(rasterizer);
        nsvgDelete(image);
        return NULL;
    }
    out->width = (uint32_t)w;
    out->height = (uint32_t)h;
    nsvgRasterize(rasterizer, image, 0.0f, 0.0f, 1.0f, out->pixels, w, h, w * 4);
    nsvgDeleteRasterizer(rasterizer);
    nsvgDelete(image);
    return out;
}
