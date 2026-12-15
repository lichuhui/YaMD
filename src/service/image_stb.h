#ifndef YAMD_SERVICE_IMAGE_STB_H
#define YAMD_SERVICE_IMAGE_STB_H

#include <stddef.h>

#include "core/png.h"

/* GIF (first frame), BMP and TGA. JPEG is deliberately absent: it is decoded by
 * libjpeg-turbo, and the stb build excludes its JPEG branch. */
int yamd_stb_probe(const unsigned char *bytes, size_t len, double *width, double *height);
yamd_image *yamd_stb_decode(const unsigned char *bytes, size_t len);

#endif
