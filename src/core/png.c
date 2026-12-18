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

/* --------------------------------------------------------------------------
 * PNG encoding (FR-IO-003, TC-IO-007)
 *
 * The decoder above is the contract for what a valid file is, so the encoder
 * writes the simplest thing that contract accepts: 8-bit RGBA, filter 0, one
 * zlib stream. Quality selects the deflate framing only - stored blocks at
 * 50 or below, one fixed-Huffman block with greedy LZ77 above - so every
 * output decodes to exactly the input pixels.
 * -------------------------------------------------------------------------- */

typedef struct png_out {
    unsigned char *data;
    size_t len;
    size_t cap;
    int fail;
} png_out;

static void png_out_init(png_out *b) {
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    b->fail = 0;
}

static void png_out_free(png_out *b) {
    free(b->data);
    b->data = NULL;
    b->len = 0;
    b->cap = 0;
    b->fail = 0;
}

static int png_out_reserve(png_out *b, size_t extra) {
    if (b->fail) return 0;
    if (extra > SIZE_MAX - b->len) {
        b->fail = 1;
        return 0;
    }
    if (b->len + extra > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        unsigned char *grown;
        while (cap < b->len + extra) {
            if (cap > SIZE_MAX / 2) {
                cap = b->len + extra;
                break;
            }
            cap *= 2;
        }
        grown = (unsigned char *)realloc(b->data, cap);
        if (!grown) {
            b->fail = 1;
            return 0;
        }
        b->data = grown;
        b->cap = cap;
    }
    return 1;
}

static void png_out_u8(png_out *b, unsigned v) {
    if (png_out_reserve(b, 1)) b->data[b->len++] = (unsigned char)(v & 0xFFu);
}

static void png_out_be32(png_out *b, uint32_t v) {
    if (!png_out_reserve(b, 4)) return;
    b->data[b->len++] = (unsigned char)((v >> 24) & 0xFFu);
    b->data[b->len++] = (unsigned char)((v >> 16) & 0xFFu);
    b->data[b->len++] = (unsigned char)((v >> 8) & 0xFFu);
    b->data[b->len++] = (unsigned char)(v & 0xFFu);
}

static void png_out_bytes(png_out *b, const void *p, size_t n) {
    if (!n || !p) return;
    if (!png_out_reserve(b, n)) return;
    memcpy(b->data + b->len, p, n);
    b->len += n;
}

static uint32_t png_crc_update(uint32_t c, const unsigned char *p, size_t n) {
    size_t i;
    int k;
    for (i = 0; i < n; i++) {
        c ^= p[i];
        for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (uint32_t)(-(int)(c & 1u)));
    }
    return c;
}

static uint32_t png_adler32(const unsigned char *p, size_t n) {
    uint32_t a = 1, b = 0;
    size_t i;
    for (i = 0; i < n; i++) {
        a = (a + p[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

static void png_chunk(png_out *out, const char *type, const unsigned char *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    png_out_be32(out, (uint32_t)len);
    png_out_bytes(out, type, 4);
    if (len) png_out_bytes(out, data, len);
    crc = png_crc_update(crc, (const unsigned char *)type, 4);
    if (len) crc = png_crc_update(crc, data, len);
    png_out_be32(out, crc ^ 0xFFFFFFFFu);
}

/* zlib stream of stored (uncompressed) deflate blocks. */
static void png_zlib_stored(const unsigned char *raw, size_t len, png_out *out) {
    size_t pos = 0;
    uint32_t adler = png_adler32(raw, len);
    png_out_u8(out, 0x78);
    png_out_u8(out, 0x01);
    do {
        size_t chunk = len - pos;
        unsigned nlen;
        if (chunk > 65535) chunk = 65535;
        nlen = (unsigned)(~chunk) & 0xFFFFu;
        png_out_u8(out, pos + chunk == len ? 1u : 0u);
        png_out_u8(out, (unsigned)(chunk & 0xFFu));
        png_out_u8(out, (unsigned)((chunk >> 8) & 0xFFu));
        png_out_u8(out, nlen & 0xFFu);
        png_out_u8(out, (nlen >> 8) & 0xFFu);
        png_out_bytes(out, raw + pos, chunk);
        pos += chunk;
    } while (pos < len);
    png_out_be32(out, adler);
}

typedef struct png_bits {
    png_out *out;
    uint32_t buf;
    int count;
} png_bits;

static void png_bits_put(png_bits *w, unsigned value, int nbits) {
    if (nbits <= 0) return;
    w->buf |= (uint32_t)(value & ((1u << nbits) - 1u)) << w->count;
    w->count += nbits;
    while (w->count >= 8) {
        png_out_u8(w->out, w->buf & 0xFFu);
        w->buf >>= 8;
        w->count -= 8;
    }
}

static void png_bits_flush(png_bits *w) {
    if (w->count > 0) {
        png_out_u8(w->out, w->buf & 0xFFu);
        w->buf = 0;
        w->count = 0;
    }
}

/* Deflate transmits a Huffman code most-significant bit first, while the bit
 * writer above packs the least-significant bit of its value first; reversing
 * the canonical code turns one convention into the other. */
static unsigned png_rev_bits(unsigned code, int len) {
    unsigned r = 0;
    while (len-- > 0) {
        r = (r << 1) | (code & 1u);
        code >>= 1;
    }
    return r;
}

static void png_put_fixed(png_bits *w, int sym) {
    unsigned code;
    int len;
    if (sym <= 143) {
        code = 0x30u + (unsigned)sym;
        len = 8;
    } else if (sym <= 255) {
        code = 0x190u + (unsigned)(sym - 144);
        len = 9;
    } else if (sym <= 279) {
        code = (unsigned)(sym - 256);
        len = 7;
    } else {
        code = 0xC0u + (unsigned)(sym - 280);
        len = 8;
    }
    png_bits_put(w, png_rev_bits(code, len), len);
}

static const int k_png_len_base[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11, 13,
                                       15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                       67, 83, 99, 115, 131, 163, 195, 227, 258};
static const int k_png_len_extra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1,
                                        1, 1, 2, 2, 2, 2, 3, 3, 3, 3,
                                        4, 4, 4, 4, 5, 5, 5, 5, 0};
static const int k_png_dist_base[30] = {1,     2,     3,     4,     5,     7,     9,
                                        13,    17,    25,    33,    49,    65,    97,
                                        129,   193,   257,   385,   513,   769,   1025,
                                        1537,  2049,  3073,  4097,  6145,  8193,  12289,
                                        16385, 24577};
static const int k_png_dist_extra[30] = {0, 0, 0, 0, 1, 1, 2,  2,  3,  3,  4,  4,  5,  5,  6,
                                         6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

#define PNG_ENC_WINDOW 32768
#define PNG_ENC_HASH 32768

static unsigned png_hash3(const unsigned char *p) {
    return (((unsigned)p[0] << 10) ^ ((unsigned)p[1] << 5) ^ (unsigned)p[2]) &
           (PNG_ENC_HASH - 1u);
}

/* zlib stream of one fixed-Huffman block with greedy LZ77 matches. */
static int png_zlib_fixed(const unsigned char *raw, size_t len, int quality, png_out *out) {
    int *head = (int *)malloc(PNG_ENC_HASH * sizeof *head);
    int *prev = (int *)malloc(PNG_ENC_WINDOW * sizeof *prev);
    png_bits w;
    size_t pos = 0;
    int chain_limit = 16 + quality;
    uint32_t adler = png_adler32(raw, len);

    if (!head || !prev) {
        free(head);
        free(prev);
        return 0;
    }
    memset(head, 0xFF, PNG_ENC_HASH * sizeof *head);
    memset(prev, 0xFF, PNG_ENC_WINDOW * sizeof *prev);
    png_out_u8(out, 0x78);
    png_out_u8(out, 0x9C);
    w.out = out;
    w.buf = 0;
    w.count = 0;
    /* BFINAL=1, BTYPE=01 (fixed Huffman): bits 1, 1, 0 in stream order. */
    png_bits_put(&w, 3u, 3);
    while (pos < len) {
        int best_len = 0;
        int best_dist = 0;
        if (pos + 2 < len) {
            unsigned h = png_hash3(raw + pos);
            int cand = head[h];
            int chain = chain_limit;
            size_t max_len = len - pos;
            if (max_len > 258) max_len = 258;
            while (cand >= 0 && pos - (size_t)cand <= PNG_ENC_WINDOW && chain-- > 0) {
                size_t dist = pos - (size_t)cand;
                if (raw[(size_t)cand + (size_t)best_len] == raw[pos + (size_t)best_len]) {
                    size_t m = 0;
                    while (m < max_len && raw[(size_t)cand + m] == raw[pos + m]) m++;
                    if ((int)m > best_len) {
                        best_len = (int)m;
                        best_dist = (int)dist;
                        if (m == max_len) break;
                    }
                }
                cand = prev[(size_t)cand & (PNG_ENC_WINDOW - 1u)];
            }
        }
        if (best_len >= 3) {
            int i = 28;
            int j = 29;
            int k;
            while (i > 0 && best_len < k_png_len_base[i]) i--;
            png_put_fixed(&w, 257 + i);
            png_bits_put(&w, (unsigned)(best_len - k_png_len_base[i]), k_png_len_extra[i]);
            while (j > 0 && best_dist < k_png_dist_base[j]) j--;
            png_bits_put(&w, png_rev_bits((unsigned)j, 5), 5);
            png_bits_put(&w, (unsigned)(best_dist - k_png_dist_base[j]), k_png_dist_extra[j]);
            for (k = 0; k < best_len; k++) {
                size_t at = pos + (size_t)k;
                if (at + 2 < len) {
                    unsigned h = png_hash3(raw + at);
                    prev[at & (PNG_ENC_WINDOW - 1u)] = head[h];
                    head[h] = (int)at;
                }
            }
            pos += (size_t)best_len;
        } else {
            png_put_fixed(&w, raw[pos]);
            if (pos + 2 < len) {
                unsigned h = png_hash3(raw + pos);
                prev[pos & (PNG_ENC_WINDOW - 1u)] = head[h];
                head[h] = (int)pos;
            }
            pos++;
        }
    }
    png_put_fixed(&w, 256);
    png_bits_flush(&w);
    png_out_be32(out, adler);
    free(head);
    free(prev);
    return !out->fail;
}

int yamd_png_encode(const unsigned char *pixels, uint32_t width, uint32_t height, int quality,
                    unsigned char **out, size_t *out_len) {
    static const unsigned char k_sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    size_t rowbytes, raw_len, y;
    unsigned char *raw;
    png_out z, file;
    unsigned char ihdr[13];
    int ok;

    if (out) *out = NULL;
    if (out_len) *out_len = 0;
    if (!pixels || !out || !out_len || width == 0 || height == 0) return -1;
    if ((uint64_t)width > (uint64_t)(SIZE_MAX / 4u - 1u)) return -1;
    rowbytes = (size_t)width * 4u;
    if ((uint64_t)height > (uint64_t)(SIZE_MAX / (rowbytes + 1u))) return -1;
    raw_len = (size_t)height * (rowbytes + 1u);
    raw = (unsigned char *)malloc(raw_len);
    if (!raw) return -1;
    for (y = 0; y < (size_t)height; y++) {
        unsigned char *dst = raw + y * (rowbytes + 1u);
        dst[0] = 0; /* filter: none */
        memcpy(dst + 1, pixels + y * rowbytes, rowbytes);
    }
    if (quality < 0) quality = 0;
    if (quality > 100) quality = 100;
    png_out_init(&z);
    if (quality > 50)
        ok = png_zlib_fixed(raw, raw_len, quality, &z);
    else {
        png_zlib_stored(raw, raw_len, &z);
        ok = !z.fail;
    }
    free(raw);
    if (!ok || z.fail) {
        png_out_free(&z);
        return -1;
    }
    png_out_init(&file);
    png_out_bytes(&file, k_sig, sizeof k_sig);
    ihdr[0] = (unsigned char)((width >> 24) & 0xFFu);
    ihdr[1] = (unsigned char)((width >> 16) & 0xFFu);
    ihdr[2] = (unsigned char)((width >> 8) & 0xFFu);
    ihdr[3] = (unsigned char)(width & 0xFFu);
    ihdr[4] = (unsigned char)((height >> 24) & 0xFFu);
    ihdr[5] = (unsigned char)((height >> 16) & 0xFFu);
    ihdr[6] = (unsigned char)((height >> 8) & 0xFFu);
    ihdr[7] = (unsigned char)(height & 0xFFu);
    ihdr[8] = 8;  /* bit depth */
    ihdr[9] = 6;  /* colour type: RGBA */
    ihdr[10] = 0; /* compression */
    ihdr[11] = 0; /* filter method */
    ihdr[12] = 0; /* interlace */
    png_chunk(&file, "IHDR", ihdr, sizeof ihdr);
    png_chunk(&file, "IDAT", z.data, z.len);
    png_chunk(&file, "IEND", NULL, 0);
    png_out_free(&z);
    if (file.fail) {
        png_out_free(&file);
        return -1;
    }
    *out = file.data;
    *out_len = file.len;
    return 0;
}
