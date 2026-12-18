/* PNG decoding (docs/02 FR-IMG-003, FR-IMG-009; docs/06 §6.5.4 TC-LAY-008).
 *
 * Two entrances, on purpose. `yamd_png_probe` reads the header and stops: the
 * layout needs a size the instant a document is parsed, and it must be the same
 * size before and after the pixels arrive - that equality is what keeps the
 * scroll position from jumping when a picture finishes decoding, and it is the
 * TC-LAY-008 acceptance criterion. `yamd_png_decode` reads the pixels.
 *
 * Both are pure functions of a byte range: no global state, no I/O, no threads.
 * That is what makes "decode off the UI thread" a property of the caller rather
 * than a promise in a comment - the same bytes give the same bitmap in any
 * thread, and the header can be probed on the thread that draws.
 *
 * The decoder is self-contained because the core is pure C with no third-party
 * code (docs/04 §4.1): inflate, the five row filters, the five colour types at
 * bit depths 1/2/4/8/16, and Adam7. Everything it cannot read it reports, never
 * silently draws.
 */
#ifndef YAMD_CORE_PNG_H
#define YAMD_CORE_PNG_H

#include <stddef.h>
#include <stdint.h>

typedef enum yamd_png_error {
    YAMD_PNG_OK = 0,
    YAMD_PNG_ERR_TRUNCATED,  /* the bytes end inside something */
    YAMD_PNG_ERR_SIGNATURE,  /* not a PNG */
    YAMD_PNG_ERR_CHUNK,      /* bad chunk length or CRC */
    YAMD_PNG_ERR_HEADER,     /* a header value no decoder can honour */
    YAMD_PNG_ERR_COMPRESSED, /* the zlib stream is corrupt */
    YAMD_PNG_ERR_FILTER,     /* a row filter byte outside 0..4 */
    YAMD_PNG_ERR_MEMORY      /* allocation failed */
} yamd_png_error;

/* What the layout needs from an image, and the only thing it may read before the
 * pixels exist. `channels` is the PNG colour channel count (1, 2, 3 or 4) before
 * any palette expansion. */
typedef struct yamd_png_info {
    uint32_t width;
    uint32_t height;
    int bit_depth;  /* 1, 2, 4, 8 or 16 */
    int color_type; /* 0 gray, 2 rgb, 3 palette, 4 gray+alpha, 6 rgba */
    int interlaced;
} yamd_png_info;

/* A decoded image: always 8 bits per channel, always RGBA, never premultiplied.
 * One output format for every input keeps the renderer from carrying a case per
 * PNG flavour, and 8 bits is what a display can show. 16-bit sources are scaled
 * by their high byte, which is the round the eye makes anyway. */
typedef struct yamd_image {
    uint32_t width;
    uint32_t height;
    unsigned char *pixels; /* width * height * 4 bytes, row major, top row first */
} yamd_image;

/* Reads the header only. Returns NULL when `data` is not a readable PNG; `*error`
 * then says why (both may be NULL when the caller does not care). Cheap enough to
 * call on every layout of a block that holds an image. */
yamd_png_error yamd_png_probe(const unsigned char *data, size_t len, yamd_png_info *out);

yamd_image *yamd_png_decode(const unsigned char *data, size_t len, yamd_png_error *error);
void yamd_image_free(yamd_image *image);

/* A 4-byte RGBA pixel, for tests that would otherwise repeat the index
 * arithmetic and get it wrong in the same direction as the decoder. */
unsigned char yamd_image_at(const yamd_image *image, uint32_t x, uint32_t y, int channel);

/* Encodes straight RGBA8 pixels (width * height * 4 bytes, row major, top row
 * first) as a PNG file: 8-bit RGBA, filter 0, a zlib stream with either stored
 * blocks (`quality` <= 50, fast) or one fixed-Huffman block with greedy LZ77
 * matches (`quality` > 50, smaller). The pixels are always lossless, so
 * quality only trades encoding effort for file size. Returns 0 on success with
 * a malloc'd buffer in `*out` and its length in `*out_len`, -1 on invalid
 * arguments or allocation failure. Used by image export (FR-IO-003). */
int yamd_png_encode(const unsigned char *pixels, uint32_t width, uint32_t height, int quality,
                    unsigned char **out, size_t *out_len);

#endif /* YAMD_CORE_PNG_H */
