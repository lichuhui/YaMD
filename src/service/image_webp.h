#ifndef YAMD_SERVICE_IMAGE_WEBP_H
#define YAMD_SERVICE_IMAGE_WEBP_H

#include <stddef.h>

#include "core/png.h"

int yamd_webp_probe(const unsigned char *bytes, size_t len, double *width, double *height);
yamd_image *yamd_webp_decode(const unsigned char *bytes, size_t len);

#endif
