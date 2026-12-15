#include "service/image_webp.h"

#include <limits.h>
#include <stdlib.h>

#include <webp/decode.h>

/* A 64-million-pixel ceiling: libwebp accepts int dimensions, but a 2^31-wide
 * canvas would still exhaust memory before it finished decoding. */
#define WEBP_MAX_PIXELS 67108864u

static int webp_dims_ok(int width, int height) {
    if (width <= 0 || height <= 0) return 0;
    if ((uint64_t)(uint32_t)width * (uint64_t)(uint32_t)height > WEBP_MAX_PIXELS) return 0;
    return 1;
}

int yamd_webp_probe(const unsigned char *bytes, size_t len, double *width, double *height) {
    int w = 0, h = 0;
    if (!bytes || len == 0) return 0;
    if (!WebPGetInfo(bytes, len, &w, &h)) return 0;
    if (!webp_dims_ok(w, h)) return 0;
    if (width) *width = (double)w;
    if (height) *height = (double)h;
    return 1;
}

yamd_image *yamd_webp_decode(const unsigned char *bytes, size_t len) {
    yamd_image *image;
    int w = 0, h = 0;
    size_t size;

    if (!bytes || len == 0) return NULL;
    if (!WebPGetInfo(bytes, len, &w, &h) || !webp_dims_ok(w, h)) return NULL;
    size = (size_t)w * (size_t)h * 4u;
    image = (yamd_image *)calloc(1, sizeof *image);
    if (!image) return NULL;
    image->pixels = (unsigned char *)malloc(size);
    if (!image->pixels) {
        free(image);
        return NULL;
    }
    if (!WebPDecodeRGBAInto(bytes, len, image->pixels, size, w * 4)) {
        yamd_image_free(image);
        return NULL;
    }
    image->width = (uint32_t)w;
    image->height = (uint32_t)h;
    return image;
}
