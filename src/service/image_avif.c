#include "service/image_avif.h"

#include <stdlib.h>

#include <avif/avif.h>

#define AVIF_MAX_PIXELS 67108864u

static int avif_dims_ok(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) return 0;
    if ((uint64_t)width * (uint64_t)height > AVIF_MAX_PIXELS) return 0;
    return 1;
}

int yamd_avif_probe(const unsigned char *bytes, size_t len, double *width, double *height) {
    avifDecoder *decoder;
    avifResult result;
    uint32_t w, h;

    if (!bytes || len == 0) return 0;
    decoder = avifDecoderCreate();
    if (!decoder) return 0;
    decoder->codecChoice = AVIF_CODEC_CHOICE_DAV1D;
    result = avifDecoderSetIOMemory(decoder, bytes, len);
    if (result == AVIF_RESULT_OK) result = avifDecoderParse(decoder);
    if (result != AVIF_RESULT_OK || !decoder->image) {
        avifDecoderDestroy(decoder);
        return 0;
    }
    w = decoder->image->width;
    h = decoder->image->height;
    avifDecoderDestroy(decoder);
    if (!avif_dims_ok(w, h)) return 0;
    if (width) *width = (double)w;
    if (height) *height = (double)h;
    return 1;
}

yamd_image *yamd_avif_decode(const unsigned char *bytes, size_t len) {
    avifDecoder *decoder = NULL;
    avifRGBImage rgb;
    yamd_image *image = NULL;
    avifResult result;
    uint32_t w, h;

    if (!bytes || len == 0) return NULL;
    decoder = avifDecoderCreate();
    if (!decoder) return NULL;
    decoder->codecChoice = AVIF_CODEC_CHOICE_DAV1D;
    result = avifDecoderSetIOMemory(decoder, bytes, len);
    if (result == AVIF_RESULT_OK) result = avifDecoderParse(decoder);
    if (result == AVIF_RESULT_OK) result = avifDecoderNextImage(decoder);
    if (result != AVIF_RESULT_OK || !decoder->image) goto done;
    w = decoder->image->width;
    h = decoder->image->height;
    if (!avif_dims_ok(w, h)) goto done;

    image = (yamd_image *)calloc(1, sizeof *image);
    if (!image) goto done;
    image->pixels = (unsigned char *)malloc((size_t)w * (size_t)h * 4u);
    if (!image->pixels) {
        free(image);
        image = NULL;
        goto done;
    }
    image->width = w;
    image->height = h;

    avifRGBImageSetDefaults(&rgb, decoder->image);
    rgb.format = AVIF_RGB_FORMAT_RGBA;
    rgb.depth = 8;
    rgb.pixels = image->pixels;
    rgb.rowBytes = w * 4u;
    result = avifImageYUVToRGB(decoder->image, &rgb);
    if (result != AVIF_RESULT_OK) {
        yamd_image_free(image);
        image = NULL;
    }

done:
    avifDecoderDestroy(decoder);
    return image;
}
