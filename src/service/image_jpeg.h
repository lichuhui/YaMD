#ifndef YAMD_SERVICE_IMAGE_JPEG_H
#define YAMD_SERVICE_IMAGE_JPEG_H

#include <stddef.h>

#include "core/png.h"

int yamd_jpeg_probe(const unsigned char *bytes, size_t len, double *width, double *height);
yamd_image *yamd_jpeg_decode(const unsigned char *bytes, size_t len);
/* Encodes straight RGBA8 pixels as a baseline JPEG (4:2:0, quality 1..100).
 * Returns 0 on success with a malloc'd buffer in `*out` and its length in
 * `*out_len`, -1 on invalid arguments or encoder failure. Used by image
 * export (FR-IO-003). */
int yamd_jpeg_encode(const unsigned char *pixels, uint32_t width, uint32_t height, int quality,
                     unsigned char **out, size_t *out_len);

#endif
