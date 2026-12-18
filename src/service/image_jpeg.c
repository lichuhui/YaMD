#include "service/image_jpeg.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include <turbojpeg.h>

#define JPEG_MAX_PIXELS 67108864u

static int jpeg_dims_ok(int width, int height) {
    if (width <= 0 || height <= 0) return 0;
    if ((uint64_t)(uint32_t)width * (uint64_t)(uint32_t)height > JPEG_MAX_PIXELS) return 0;
    return 1;
}

/* TJ's size argument is unsigned long, which is 32-bit on Windows even when
 * pointers are 64-bit. Callers already cap local files well below that, but
 * the conversion is checked here rather than assumed. */
static int jpeg_size_ok(size_t len) {
    return len > 0 && len <= (size_t)ULONG_MAX;
}

int yamd_jpeg_probe(const unsigned char *bytes, size_t len, double *width, double *height) {
    tjhandle handle;
    int w = 0, h = 0, subsamp = 0, colorspace = 0;
    int ok = 0;

    if (!bytes || !jpeg_size_ok(len)) return 0;
    handle = tjInitDecompress();
    if (!handle) return 0;
    if (tjDecompressHeader3(handle, bytes, (unsigned long)len, &w, &h, &subsamp,
                            &colorspace) == 0 &&
        jpeg_dims_ok(w, h)) {
        if (width) *width = (double)w;
        if (height) *height = (double)h;
        ok = 1;
    }
    tjDestroy(handle);
    return ok;
}

yamd_image *yamd_jpeg_decode(const unsigned char *bytes, size_t len) {
    tjhandle handle;
    yamd_image *image;
    int w = 0, h = 0, subsamp = 0, colorspace = 0;
    size_t stride;

    if (!bytes || !jpeg_size_ok(len)) return NULL;
    handle = tjInitDecompress();
    if (!handle) return NULL;
    if (tjDecompressHeader3(handle, bytes, (unsigned long)len, &w, &h, &subsamp,
                            &colorspace) != 0 ||
        !jpeg_dims_ok(w, h)) {
        tjDestroy(handle);
        return NULL;
    }
    stride = (size_t)w * 4u;
    image = (yamd_image *)calloc(1, sizeof *image);
    if (!image) {
        tjDestroy(handle);
        return NULL;
    }
    image->pixels = (unsigned char *)malloc(stride * (size_t)h);
    if (!image->pixels) {
        free(image);
        tjDestroy(handle);
        return NULL;
    }
    if (tjDecompress2(handle, bytes, (unsigned long)len, image->pixels, w, (int)stride, h,
                      TJPF_RGBA, TJFLAG_ACCURATEDCT) != 0) {
        yamd_image_free(image);
        tjDestroy(handle);
        return NULL;
    }
    image->width = (uint32_t)w;
    image->height = (uint32_t)h;
    tjDestroy(handle);
    return image;
}

int yamd_jpeg_encode(const unsigned char *pixels, uint32_t width, uint32_t height, int quality,
                     unsigned char **out, size_t *out_len) {
    tjhandle handle;
    unsigned char *jpeg = NULL;
    unsigned long jsize = 0;
    int rc;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!pixels || !out || !out_len || quality < 1 || quality > 100) return -1;
    if (width == 0 || height == 0 || width > (uint32_t)INT_MAX ||
        height > (uint32_t)INT_MAX)
        return -1;
    if (!jpeg_dims_ok((int)width, (int)height)) return -1;
    handle = tjInitCompress();
    if (!handle) return -1;
    rc = tjCompress2(handle, pixels, (int)width, (int)width * 4, (int)height, TJPF_RGBA,
                     &jpeg, &jsize, TJSAMP_420, quality, 0);
    tjDestroy(handle);
    if (rc != 0 || !jpeg || jsize == 0) {
        if (jpeg) tjFree(jpeg);
        return -1;
    }
    *out = (unsigned char *)malloc((size_t)jsize);
    if (!*out) {
        tjFree(jpeg);
        return -1;
    }
    memcpy(*out, jpeg, (size_t)jsize);
    *out_len = (size_t)jsize;
    tjFree(jpeg);
    return 0;
}
