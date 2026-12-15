#include "service/image_stb.h"

#include <limits.h>
#include <stdlib.h>

#include "stb_image.h"

int yamd_stb_probe(const unsigned char *bytes, size_t len, double *width, double *height) {
    int w = 0, h = 0, comp = 0;
    if (!bytes || len == 0 || len > (size_t)INT_MAX) return 0;
    if (!stbi_info_from_memory(bytes, (int)len, &w, &h, &comp)) return 0;
    if (w <= 0 || h <= 0) return 0;
    if (width) *width = (double)w;
    if (height) *height = (double)h;
    return 1;
}

yamd_image *yamd_stb_decode(const unsigned char *bytes, size_t len) {
    unsigned char *pixels;
    yamd_image *image;
    int w = 0, h = 0, comp = 0;

    if (!bytes || len == 0 || len > (size_t)INT_MAX) return NULL;
    pixels = stbi_load_from_memory(bytes, (int)len, &w, &h, &comp, 4);
    if (!pixels) return NULL;
    image = (yamd_image *)calloc(1, sizeof *image);
    if (!image) {
        free(pixels);
        return NULL;
    }
    image->width = (uint32_t)w;
    image->height = (uint32_t)h;
    image->pixels = pixels;
    return image;
}
