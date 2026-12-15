#ifndef YAMD_SERVICE_IMAGE_AVIF_H
#define YAMD_SERVICE_IMAGE_AVIF_H

#include <stddef.h>

#include "core/png.h"

int yamd_avif_probe(const unsigned char *bytes, size_t len, double *width, double *height);
yamd_image *yamd_avif_decode(const unsigned char *bytes, size_t len);

#endif
