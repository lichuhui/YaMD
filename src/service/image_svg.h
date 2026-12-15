/* SVG rendering for the image cache (docs/02 FR-IMG-009, docs/06 §6.5.7).
 * Backed by resvg 0.51.0 through third_party/resvg-capi: static shapes, paths,
 * gradients, masks and filters. Text and embedded raster images are disabled
 * in this build, so the historic "shapes and paths" contract still holds. */
#ifndef YAMD_SERVICE_IMAGE_SVG_H
#define YAMD_SERVICE_IMAGE_SVG_H

#include <stddef.h>

#include "core/png.h"

/* Reads the SVG's width and height in pixels without rasterizing. Returns 1 on
 * success; `width`/`height` are positive. */
int yamd_svg_probe(const unsigned char *bytes, size_t len, double *width, double *height);

/* Rasterizes the SVG at its natural size into an RGBA image, or returns NULL
 * when it cannot be parsed or is larger than the safety limits. */
yamd_image *yamd_svg_decode(const unsigned char *bytes, size_t len);

#endif /* YAMD_SERVICE_IMAGE_SVG_H */
