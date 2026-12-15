/* WebP and AVIF through the Windows Imaging Component (WIC).
 *
 * These two codecs are not in stb_image and writing VP8/VP8L/AV1 decoders from
 * scratch is outside the scope of the picture service. Windows 10/11 ships
 * WIC decoders for both (Microsoft Webp Decoder and Microsoft HEIF Decoder,
 * the latter handling AVIF). On other platforms the functions report that the
 * format is unavailable, which lets the layout fall back to the alt label. */
#ifndef YAMD_SERVICE_IMAGE_WIC_H
#define YAMD_SERVICE_IMAGE_WIC_H

#include <stddef.h>

#include "core/png.h"

/* Header-only size query. Returns 1 when WIC recognized and opened the image. */
int yamd_wic_probe(const unsigned char *bytes, size_t len, double *width, double *height);

/* Decodes to RGBA, or returns NULL when WIC has no codec or decoding fails. */
yamd_image *yamd_wic_decode(const unsigned char *bytes, size_t len);

#endif /* YAMD_SERVICE_IMAGE_WIC_H */
