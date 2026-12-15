/* PNG decoding through Wuffs (docs/02 FR-IMG-003, FR-IMG-009;
 * docs/06 §6.5.4 TC-LAY-008).
 *
 * `yamd_png_probe` is deliberately still a 33-byte header reader: the layout
 * needs a size before any pixels exist, and a file that ends after IHDR must
 * still report the size it promises. That is the TC-LAY-008 acceptance
 * criterion, so the probe does not depend on a complete image.
 *
 * `yamd_png_decode` hands the whole byte range to Wuffs. Wuffs performs the
 * chunk validation, zlib inflate, all five filters, every colour type at
 * depths 1/2/4/8/16, palette/tRNS handling and Adam7, and converts to straight
 * RGBA. We only translate its status strings back to this module's error enum
 * and keep the public `yamd_image` contract (8-bit, RGBA, never premultiplied).
 */
#include "core/png.h"

#include <stdlib.h>
#include <string.h>

/* The single-file Wuffs release doubles as its own declaration header. Its
 * implementation lives in the yamd_wuffs static library (compiled separately
 * with warnings off); this inclusion only needs the declarations and inline
 * helpers, so silence the compiler's third-party warnings around it. */
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wstrict-prototypes"
#pragma clang diagnostic ignored "-Wmissing-prototypes"
#pragma clang diagnostic ignored "-Wshadow"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wimplicit-fallthrough"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstrict-prototypes"
#pragma GCC diagnostic ignored "-Wmissing-prototypes"
#pragma GCC diagnostic ignored "-Wshadow"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#endif
#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#include "wuffs-v0.3.c"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static uint32_t png_be32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int png_valid_depth(int color_type, int depth) {
    switch (color_type) {
    case 0: return depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16;
    case 2: return depth == 8 || depth == 16;
    case 3: return depth == 1 || depth == 2 || depth == 4 || depth == 8;
    case 4: return depth == 8 || depth == 16;
    case 6: return depth == 8 || depth == 16;
    default: return 0;
    }
}

static int png_parse_ihdr(const unsigned char *body, yamd_png_info *info) {
    uint32_t w = png_be32(body);
    uint32_t h = png_be32(body + 4);

    if (w == 0 || h == 0) return -1;
    if (w > 0x7fffffffu || h > 0x7fffffffu) return -1;
    info->width = w;
    info->height = h;
    info->bit_depth = body[8];
    info->color_type = body[9];
    if (!png_valid_depth(info->color_type, info->bit_depth)) return -1;
    if (body[10] != 0) return -1; /* compression method */
    if (body[11] != 0) return -1; /* filter method */
    if (body[12] > 1) return -1;
    info->interlaced = body[12];
    return 0;
}

/* The probe's CRC covers chunk type and body, which is the only integrity
 * check a 33-byte read can make. The table is generated on first use; a static
 * table would be 1 KiB of read-only data for one caller. */
static uint32_t png_crc(const unsigned char *data, size_t len) {
    static uint32_t table[256];
    static int ready = 0;
    uint32_t c = 0xffffffffu;
    size_t i;

    if (!ready) {
        uint32_t n, k;
        for (n = 0; n < 256; n++) {
            uint32_t v = n;
            for (k = 0; k < 8; k++) v = (v & 1u) ? (0xedb88320u ^ (v >> 1)) : (v >> 1);
            table[n] = v;
        }
        ready = 1;
    }
    for (i = 0; i < len; i++) c = table[(c ^ data[i]) & 0xffu] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

yamd_png_error yamd_png_probe(const unsigned char *data, size_t len, yamd_png_info *out) {
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
    yamd_png_info info;

    if (!data || len < 8 || memcmp(data, sig, 8) != 0) return YAMD_PNG_ERR_SIGNATURE;
    /* IHDR is required to be the first chunk, so a probe that only wants a size
     * reads 33 bytes and stops - no chunk walk, no allocation. That is what makes
     * it safe to call on the thread that draws. */
    if (len < 33) return YAMD_PNG_ERR_TRUNCATED;
    if (png_be32(data + 8) != 13) return YAMD_PNG_ERR_CHUNK;
    if (memcmp(data + 12, "IHDR", 4) != 0) return YAMD_PNG_ERR_CHUNK;
    if (png_crc(data + 12, 17) != png_be32(data + 29)) return YAMD_PNG_ERR_CHUNK;
    memset(&info, 0, sizeof info);
    if (png_parse_ihdr(data + 16, &info)) return YAMD_PNG_ERR_HEADER;
    if (out) *out = info;
    return YAMD_PNG_OK;
}

/* A cheap structural walk for the cases Wuffs reports with the same message
 * ("png: bad chunk"): an IHDR after IHDR is a corrupt chunk, while an IEND with
 * no IDAT is a truncated image. Chunk CRCs are left to Wuffs. */
static yamd_png_error png_layout_check(const unsigned char *data, size_t len) {
    size_t pos = 8;
    int saw_idat = 0;
    int saw_ihdr = 0;

    while (pos + 12 <= len) {
        uint32_t clen = png_be32(data + pos);
        const unsigned char *type = data + pos + 4;
        if ((size_t)clen > len - pos - 12) return YAMD_PNG_ERR_TRUNCATED;
        if (memcmp(type, "IHDR", 4) == 0) {
            if (saw_ihdr) return YAMD_PNG_ERR_CHUNK;
            saw_ihdr = 1;
        } else if (memcmp(type, "IDAT", 4) == 0) {
            saw_idat = 1;
        } else if (memcmp(type, "IEND", 4) == 0) {
            if (!saw_ihdr) return YAMD_PNG_ERR_CHUNK;
            return saw_idat ? YAMD_PNG_OK : YAMD_PNG_ERR_TRUNCATED;
        }
        pos += 12 + (size_t)clen;
    }
    return YAMD_PNG_ERR_TRUNCATED;
}

static int png_status_is(const wuffs_base__status *status, const char *text) {
    const char *message;
    if (!status || !status->repr) return 0;
    message = wuffs_base__status__message(status);
    return message && strcmp(message, text) == 0;
}

static yamd_png_error png_config_error(const wuffs_base__status *status) {
    if (png_status_is(status, "png: bad checksum")) return YAMD_PNG_ERR_CHUNK;
    if (png_status_is(status, "png: bad header")) return YAMD_PNG_ERR_HEADER;
    if (png_status_is(status, "png: missing palette")) return YAMD_PNG_ERR_HEADER;
    if (png_status_is(status, "png: unsupported png file")) return YAMD_PNG_ERR_HEADER;
    if (png_status_is(status, "png: unsupported png compression method")) return YAMD_PNG_ERR_HEADER;
    if (png_status_is(status, "png: truncated input")) return YAMD_PNG_ERR_TRUNCATED;
    return YAMD_PNG_ERR_CHUNK;
}

static yamd_png_error png_frame_error(const wuffs_base__status *status) {
    if (png_status_is(status, "png: bad filter")) return YAMD_PNG_ERR_FILTER;
    if (png_status_is(status, "png: truncated input")) return YAMD_PNG_ERR_TRUNCATED;
    if (png_status_is(status, "deflate: truncated input")) return YAMD_PNG_ERR_TRUNCATED;
    if (wuffs_base__status__is_suspension(status)) return YAMD_PNG_ERR_TRUNCATED;
    /* A bad zlib checksum, a corrupt Huffman tree or a bad stored-block length
     * all arrive as a frame failure after the header was accepted. */
    return YAMD_PNG_ERR_COMPRESSED;
}

yamd_image *yamd_png_decode(const unsigned char *data, size_t len, yamd_png_error *error) {
    static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
    wuffs_png__decoder *decoder = NULL;
    wuffs_base__image_config config;
    wuffs_base__pixel_config pixel_config;
    wuffs_base__pixel_buffer pixel_buffer;
    wuffs_base__io_buffer io;
    wuffs_base__status status;
    wuffs_base__range_ii_u64 workbuf_len;
    yamd_png_error err = YAMD_PNG_OK;
    yamd_image *image = NULL;
    unsigned char *workbuf = NULL;
    uint32_t width, height;

    if (error) *error = YAMD_PNG_OK;
    if (!data || len < 8 || memcmp(data, sig, 8) != 0) {
        if (error) *error = YAMD_PNG_ERR_SIGNATURE;
        return NULL;
    }
    /* The probe validates IHDR (fields and CRC) before the layout walk, so a
     * header that no decoder can honour is reported as a header error rather
     * than as the missing IDAT it also happens to be. */
    err = yamd_png_probe(data, len, NULL);
    if (err != YAMD_PNG_OK) {
        if (error) *error = err;
        return NULL;
    }
    err = png_layout_check(data, len);
    if (err != YAMD_PNG_OK) {
        if (error) *error = err;
        return NULL;
    }

    decoder = wuffs_png__decoder__alloc();
    if (!decoder) {
        if (error) *error = YAMD_PNG_ERR_MEMORY;
        return NULL;
    }
    io = wuffs_base__make_io_buffer(
        wuffs_base__make_slice_u8((uint8_t *)(void *)data, len),
        wuffs_base__make_io_buffer_meta(len, 0, 0, true));
    status = wuffs_png__decoder__decode_image_config(decoder, &config, &io);
    if (!wuffs_base__status__is_ok(&status)) {
        err = png_config_error(&status);
        goto done;
    }
    width = wuffs_base__pixel_config__width(&config.pixcfg);
    height = wuffs_base__pixel_config__height(&config.pixcfg);
    if (width == 0 || height == 0 || (uint64_t)width * (uint64_t)height > (uint64_t)SIZE_MAX / 4u) {
        err = YAMD_PNG_ERR_MEMORY;
        goto done;
    }
    image = (yamd_image *)calloc(1, sizeof *image);
    if (!image) {
        err = YAMD_PNG_ERR_MEMORY;
        goto done;
    }
    image->pixels = (unsigned char *)malloc((size_t)width * (size_t)height * 4u);
    if (!image->pixels) {
        err = YAMD_PNG_ERR_MEMORY;
        goto done;
    }
    image->width = width;
    image->height = height;

    wuffs_base__pixel_config__set(&pixel_config, WUFFS_BASE__PIXEL_FORMAT__RGBA_NONPREMUL,
                                  WUFFS_BASE__PIXEL_SUBSAMPLING__NONE, width, height);
    status = wuffs_base__pixel_buffer__set_from_slice(
        &pixel_buffer, &pixel_config,
        wuffs_base__make_slice_u8(image->pixels, (size_t)width * (size_t)height * 4u));
    if (!wuffs_base__status__is_ok(&status)) {
        err = YAMD_PNG_ERR_MEMORY;
        goto done;
    }
    workbuf_len = wuffs_png__decoder__workbuf_len(decoder);
    if (workbuf_len.max_incl > (uint64_t)SIZE_MAX) {
        err = YAMD_PNG_ERR_MEMORY;
        goto done;
    }
    workbuf = (unsigned char *)malloc(workbuf_len.max_incl ? (size_t)workbuf_len.max_incl : 1u);
    if (!workbuf) {
        err = YAMD_PNG_ERR_MEMORY;
        goto done;
    }
    status = wuffs_png__decoder__decode_frame(
        decoder, &pixel_buffer, &io, WUFFS_BASE__PIXEL_BLEND__SRC,
        wuffs_base__make_slice_u8(workbuf, (size_t)workbuf_len.max_incl), NULL);
    if (!wuffs_base__status__is_ok(&status)) {
        err = png_frame_error(&status);
        goto done;
    }

done:
    free(workbuf);
    free(decoder);
    if (err != YAMD_PNG_OK) {
        if (error) *error = err;
        yamd_image_free(image);
        return NULL;
    }
    return image;
}

void yamd_image_free(yamd_image *image) {
    if (!image) return;
    free(image->pixels);
    free(image);
}

unsigned char yamd_image_at(const yamd_image *image, uint32_t x, uint32_t y, int channel) {
    if (!image || !image->pixels) return 0;
    if (x >= image->width || y >= image->height) return 0;
    if (channel < 0 || channel > 3) return 0;
    return image->pixels[((size_t)y * image->width + x) * 4 + (size_t)channel];
}
