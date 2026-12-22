/* SVG rendering for the image cache (docs/02 FR-IMG-009, docs/06 §6.5.7).
 * Backed by resvg 0.51.0 through third_party/resvg-capi: static shapes, paths,
 * gradients, masks and filters. Text and embedded raster images are disabled
 * in this build, so the historic "shapes and paths" contract still holds. */
#ifndef YAMD_SERVICE_IMAGE_SVG_H
#define YAMD_SERVICE_IMAGE_SVG_H

#include <stddef.h>
#include <stdint.h>

#include "core/png.h"

/* Reads the SVG's width and height in pixels without rasterizing. Returns 1 on
 * success; `width`/`height` are positive. */
int yamd_svg_probe(const unsigned char *bytes, size_t len, double *width, double *height);

/* Rasterizes the SVG at its natural size into an RGBA image, or returns NULL
 * when it cannot be parsed or is larger than the safety limits. */
yamd_image *yamd_svg_decode(const unsigned char *bytes, size_t len);

/* Rasterizes the SVG and resamples it to width x height with an area filter
 * (premultiplied during the average, straight alpha in the result). A zero
 * width or height asks for the natural size; returns NULL on the same
 * conditions as yamd_svg_decode or when the target exceeds the image limits. */
yamd_image *yamd_svg_decode_scaled(const unsigned char *bytes, size_t len, uint32_t width,
                                   uint32_t height);

/* Rasterizes the SVG and scales it uniformly to fit inside width x height,
 * then centres it on a transparent canvas of exactly that size. The branding
 * logo is taller than it is wide, so icons and the About dialog use this to
 * keep its proportions; a zero width or height asks for the natural size. */
yamd_image *yamd_svg_decode_fitted(const unsigned char *bytes, size_t len, uint32_t width,
                                   uint32_t height);

#endif /* YAMD_SERVICE_IMAGE_SVG_H */
