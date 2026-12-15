#include "service/image_jpeg.h"

#include <limits.h>
#include <stdlib.h>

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
