/* PNG decoding (docs/06 §6.5.4 TC-LAY-008, docs/02 FR-IMG-003/009).
 *
 * Every expected value here comes from bytes this file wrote itself, so a red
 * run names a decoder bug and never "the encoder does it differently". The
 * fixtures are generated per case (tests/png_fixture.h) rather than committed as
 * .png files, for the same reason the fonts are synthesized.
 */
#include "test.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/png.h"
#include "png_fixture.h"
#include "service/image.h"
#include "service/image_svg.h"

/* Adam7, duplicated from the decoder on purpose: a test that borrowed the
 * decoder's own table would agree with it about a wrong table. */
static const uint32_t k_x0[7] = { 0, 4, 0, 2, 0, 1, 0 };
static const uint32_t k_y0[7] = { 0, 0, 4, 0, 2, 0, 1 };
static const uint32_t k_dx[7] = { 8, 8, 4, 4, 2, 2, 1 };
static const uint32_t k_dy[7] = { 8, 8, 8, 4, 4, 2, 2 };

static uint32_t pass_size(uint32_t total, uint32_t origin, uint32_t step) {
    if (total <= origin) return 0;
    return (total - origin + step - 1) / step;
}

/* Splits an image into the seven interlaced passes, each row behind a zero
 * filter byte, which is the buffer an interlaced PNG decompresses to. */
static unsigned char *adam7_rows(const unsigned char *pixels, uint32_t w, uint32_t h, int channels,
                                 size_t *out_len) {
    size_t cap = ((size_t)w * (size_t)channels + 1) * h + 16;
    unsigned char *out = (unsigned char *)malloc(cap);
    size_t len = 0;
    int p;
    uint32_t r;
    uint32_t i;

    if (!out) return NULL;
    for (p = 0; p < 7; p++) {
        uint32_t pw = pass_size(w, k_x0[p], k_dx[p]);
        uint32_t ph = pass_size(h, k_y0[p], k_dy[p]);
        if (!pw || !ph) continue;
        for (r = 0; r < ph; r++) {
            out[len++] = 0;
            for (i = 0; i < pw; i++) {
                size_t sx = k_x0[p] + i * k_dx[p];
                size_t sy = k_y0[p] + (size_t)r * k_dy[p];
                memcpy(out + len, pixels + (sy * w + sx) * (size_t)channels, (size_t)channels);
                len += (size_t)channels;
            }
        }
    }
    *out_len = len;
    return out;
}

/* Decodes and says whether it failed with a reason, rather than returning NULL
 * for both "corrupt" and "out of memory" - a test that only checked for NULL
 * would pass on a decoder that leaked instead of decoding. */
static int decode_fails(const unsigned char *data, size_t len, yamd_png_error expect) {
    yamd_png_error err = YAMD_PNG_OK;
    yamd_image *image = yamd_png_decode(data, len, &err);
    int ok = image == NULL && err == expect;

    yamd_image_free(image);
    if (!ok) {
        yamd_test_fail(__FILE__, __LINE__, "yamd_png_decode", "expected %d, got %d%s", (int)expect,
                       (int)err, image ? " (with an image)" : "");
    }
    return ok;
}

/* ---- TC-IMG-001: the header, and three framings giving one picture ---- */

static void case_image_probe(void) {
    static const unsigned char k_tone_row[8] = { 'B', 'G', 'R', 'B', 'G', 'R', 'B', 'G' };
    unsigned char rows[32];
    unsigned char *filtered = NULL;
    size_t filtered_len = 0;
    int i;

    for (i = 0; i < 4; i++) memcpy(rows + i * 8, k_tone_row, 8);
    filtered = png_fixture_filter(rows, 8, 4, 1, NULL, &filtered_len);
    YAMD_CHECK(filtered != NULL);

    if (filtered) {
        int f;
        for (f = 0; f < 3; f++) {
            size_t len = 0;
            unsigned char *file = png_fixture_build(8, 4, 8, 0, 0, filtered, filtered_len, 0, NULL, 0,
                                                    NULL, (png_fixture_zip)f, &len);
            yamd_png_info info;
            yamd_png_error err = YAMD_PNG_ERR_MEMORY;
            yamd_image *image;

            YAMD_CHECK(file != NULL);
            YAMD_CHECK(len > 40);
            if (!file) continue;

            /* The probe reads 33 bytes and stops, so its answer cannot depend on
             * the pixels being decodable - which is the point: the layout asks
             * before any decode has run. */
            memset(&info, 0, sizeof info);
            YAMD_CHECK_INT(yamd_png_probe(file, len, &info), YAMD_PNG_OK);
            YAMD_CHECK_INT(info.width, 8);
            YAMD_CHECK_INT(info.height, 4);
            YAMD_CHECK_INT(info.bit_depth, 8);
            YAMD_CHECK_INT(info.color_type, 0);
            YAMD_CHECK_INT(info.interlaced, 0);

            /* The same picture out of a stored, a fixed and a dynamic block: one
             * path may be wrong, but all three cannot be wrong the same way, and
             * this is what says so. */
            image = yamd_png_decode(file, len, &err);
            YAMD_CHECK_INT(err, YAMD_PNG_OK);
            YAMD_CHECK(image != NULL);
            if (image) {
                YAMD_CHECK_INT(image->width, 8);
                YAMD_CHECK_INT(image->height, 4);
                YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 0), 'B');
                YAMD_CHECK_INT(yamd_image_at(image, 1, 0, 0), 'G');
                YAMD_CHECK_INT(yamd_image_at(image, 2, 0, 0), 'R');
                YAMD_CHECK_INT(yamd_image_at(image, 5, 0, 0), 'R');
                YAMD_CHECK_INT(yamd_image_at(image, 7, 3, 0), 'G');
                /* Opaque because the source has no alpha channel, not because
                 * some path defaulted to 255 after forgetting to set it. */
                YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 3), 255);
                YAMD_CHECK_INT(yamd_image_at(image, 3, 2, 3), 255);
                yamd_image_free(image);
            }
            free(file);
        }
    }

    /* Not a PNG: the signature is eight bytes and every one of them matters. */
    {
        unsigned char junk[64];
        memset(junk, 0x42, sizeof junk);
        YAMD_CHECK_INT(yamd_png_probe(junk, sizeof junk, NULL), YAMD_PNG_ERR_SIGNATURE);
        YAMD_CHECK(decode_fails(junk, sizeof junk, YAMD_PNG_ERR_SIGNATURE));
    }
    /* Eight bytes is a signature and nothing else. */
    {
        static const unsigned char sig[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
        YAMD_CHECK_INT(yamd_png_probe(sig, 8, NULL), YAMD_PNG_ERR_TRUNCATED);
        YAMD_CHECK_INT(yamd_png_probe(sig, 0, NULL), YAMD_PNG_ERR_SIGNATURE);
        YAMD_CHECK_INT(yamd_png_probe(NULL, 100, NULL), YAMD_PNG_ERR_SIGNATURE);
    }

    /* A header with no image data: the probe answers and the decode refuses.
     *
     * This is the acceptance criterion in miniature. A layout that waited for
     * the pixels to learn a size would have to lay the block out again when they
     * arrived, and the scroll position with it. */
    {
        size_t len = 0;
        unsigned char *file = png_fixture_header_only(120, 40, 8, 6, &len);
        yamd_png_info info;

        YAMD_CHECK(file != NULL);
        if (file) {
            memset(&info, 0, sizeof info);
            YAMD_CHECK_INT(yamd_png_probe(file, len, &info), YAMD_PNG_OK);
            YAMD_CHECK_INT(info.width, 120);
            YAMD_CHECK_INT(info.height, 40);
            YAMD_CHECK_INT(info.color_type, 6);
            YAMD_CHECK(decode_fails(file, len, YAMD_PNG_ERR_TRUNCATED));
            free(file);
        }
    }

    /* A corrupt IHDR CRC is a corrupt chunk, and the probe says so instead of
     * trusting thirteen bytes it has not checked. */
    {
        size_t len = 0;
        unsigned char *file = png_fixture_build(8, 4, 8, 0, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                                                PNG_FIXTURE_ZIP_STORED, &len);
        YAMD_CHECK(file != NULL);
        if (file) {
            file[29] ^= 0xff; /* first byte of the IHDR CRC, at 8 + 4 + 4 + 13 */
            YAMD_CHECK_INT(yamd_png_probe(file, len, NULL), YAMD_PNG_ERR_CHUNK);
            /* And a length that does not match the IHDR body. */
            file[29] ^= 0xff;
            file[11] = 12;
            YAMD_CHECK_INT(yamd_png_probe(file, len, NULL), YAMD_PNG_ERR_CHUNK);
            free(file);
        }
    }
    free(filtered);
}

/* ---- TC-IMG-002: filters, bit depths, colour types ---- */

static void case_image_samples(void) {
    /* FR-IMG-009 */
    /* Every filter, one per row, on RGB data that changes in every byte.
     *
     * Three channels on purpose: `Sub` and `Paeth` predict from the byte one
     * pixel to the left, so a filter pass that used one byte instead of one
     * pixel is invisible on a grayscale image and wrong on every other kind.
     * The first version of this test was grayscale and let that through.
     */
    {
        unsigned char rows[16 * 5 * 3];
        static const int filters[5] = { 0, 1, 2, 3, 4 };
        unsigned char *filtered;
        size_t filtered_len = 0;
        size_t len = 0;
        unsigned char *file;
        yamd_image *image;
        size_t i;
        int r;
        int c;

        for (i = 0; i < sizeof rows; i++) rows[i] = (unsigned char)(i * 37u + 11u);
        filtered = png_fixture_filter(rows, 48, 5, 3, filters, &filtered_len);
        YAMD_CHECK(filtered != NULL);
        if (!filtered) return;
        file = png_fixture_build(16, 5, 8, 2, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                                 PNG_FIXTURE_ZIP_STORED, &len);
        free(filtered);
        YAMD_CHECK(file != NULL);
        if (!file) return;
        image = yamd_png_decode(file, len, NULL);
        YAMD_CHECK(image != NULL);
        if (image) {
            for (r = 0; r < 5; r++) {
                for (i = 0; i < 16; i++) {
                    for (c = 0; c < 3; c++) {
                        int expected = rows[(r * 16 + (int)i) * 3 + c];
                        int got = yamd_image_at(image, (uint32_t)i, (uint32_t)r, c);
                        if (got != expected) {
                            yamd_test_fail(__FILE__, __LINE__, "pixel",
                                           "row %d col %d ch %d: expected %d, got %d", r, (int)i, c,
                                           expected, got);
                        }
                    }
                    YAMD_CHECK_INT(yamd_image_at(image, (uint32_t)i, (uint32_t)r, 3), 255);
                }
            }
            yamd_image_free(image);
        }
        free(file);
    }

    /* Bit depths below 8 are packed several samples per byte, and the sample's
     * maximum is 2^depth - 1, not 255: getting either wrong leaves an image that
     * is recognisable and wrong, which is the failure mode worth a test. */
    {
        static const struct {
            uint32_t w;
            int depth;
            unsigned char row[4];
            int expect[8];
        } k_packed[] = {
            { 8, 1, { 0xb1, 0, 0, 0 }, { 255, 0, 255, 255, 0, 0, 0, 255 } },
            { 4, 2, { 0x1b, 0, 0, 0 }, { 0, 85, 170, 255, 0, 0, 0, 0 } },
            { 4, 4, { 0x07, 0x8f, 0, 0 }, { 0, 119, 136, 255, 0, 0, 0, 0 } },
        };
        int t;

        for (t = 0; t < 3; t++) {
            size_t rowbytes = (size_t)((k_packed[t].w * k_packed[t].depth + 7) / 8);
            size_t filtered_len = 0;
            unsigned char *filtered = png_fixture_filter(k_packed[t].row, rowbytes, 1, 1, NULL,
                                                         &filtered_len);
            size_t len = 0;
            unsigned char *file;
            yamd_image *image;
            uint32_t x;

            YAMD_CHECK(filtered != NULL);
            if (!filtered) continue;
            file = png_fixture_build(k_packed[t].w, 1, k_packed[t].depth, 0, 0, filtered, filtered_len,
                                     0, NULL, 0, NULL, PNG_FIXTURE_ZIP_STORED, &len);
            free(filtered);
            YAMD_CHECK(file != NULL);
            if (!file) continue;
            image = yamd_png_decode(file, len, NULL);
            YAMD_CHECK(image != NULL);
            if (image) {
                for (x = 0; x < k_packed[t].w; x++) {
                    YAMD_CHECK_INT(yamd_image_at(image, x, 0, 0), k_packed[t].expect[x]);
                }
                yamd_image_free(image);
            }
            free(file);
        }
    }

    /* 16 bits per sample keeps its high byte. The low byte is below what a
     * display can show; folding it in would shift a gradient by one level, which
     * no one would notice and which would still be wrong. */
    {
        static const unsigned char k_gray16[4] = { 0x12, 0x34, 0xab, 0xcd };
        size_t filtered_len = 0;
        unsigned char *filtered = png_fixture_filter(k_gray16, 4, 1, 2, NULL, &filtered_len);
        size_t len = 0;
        unsigned char *file;
        yamd_image *image;

        YAMD_CHECK(filtered != NULL);
        if (filtered) {
            file = png_fixture_build(2, 1, 16, 0, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                                     PNG_FIXTURE_ZIP_STORED, &len);
            free(filtered);
            YAMD_CHECK(file != NULL);
            if (file) {
                image = yamd_png_decode(file, len, NULL);
                YAMD_CHECK(image != NULL);
                if (image) {
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 0), 0x12);
                    YAMD_CHECK_INT(yamd_image_at(image, 1, 0, 0), 0xab);
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 3), 255);
                    yamd_image_free(image);
                }
                free(file);
            }
        }
    }

    /* Colour types 2, 4 and 6: the channel order is the whole contract. */
    {
        static const unsigned char k_rgb[12] = { 255, 0, 0, 0, 255, 0, 0, 0, 255, 1, 2, 3 };
        static const unsigned char k_rgba[16] = { 255, 0, 0, 0, 0, 255, 0, 128, 0, 0, 255, 255, 9, 8, 7, 6 };
        static const unsigned char k_ga[8] = { 40, 0, 80, 128, 120, 255, 200, 17 };
        int t;

        for (t = 0; t < 3; t++) {
            const unsigned char *rows = t == 0 ? k_rgb : (t == 1 ? k_rgba : k_ga);
            int channels = t == 0 ? 3 : (t == 1 ? 4 : 2);
            int color = t == 0 ? 2 : (t == 1 ? 6 : 4);
            size_t filtered_len = 0;
            unsigned char *filtered = png_fixture_filter(rows, (size_t)(2 * channels), 2,
                                                         (size_t)channels, NULL, &filtered_len);
            size_t len = 0;
            unsigned char *file;
            yamd_image *image;

            YAMD_CHECK(filtered != NULL);
            if (!filtered) continue;
            file = png_fixture_build(2, 2, 8, color, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                                     PNG_FIXTURE_ZIP_STORED, &len);
            free(filtered);
            YAMD_CHECK(file != NULL);
            if (!file) continue;
            image = yamd_png_decode(file, len, NULL);
            YAMD_CHECK(image != NULL);
            if (image) {
                if (t == 0) {
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 0), 255);
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 3), 255);
                    YAMD_CHECK_INT(yamd_image_at(image, 1, 1, 2), 3);
                    YAMD_CHECK_INT(yamd_image_at(image, 1, 1, 0), 1);
                } else if (t == 1) {
                    /* Alpha of zero stays zero: a decoder that premultiplied, or
                     * that defaulted alpha to opaque, would hide it. */
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 3), 0);
                    YAMD_CHECK_INT(yamd_image_at(image, 1, 0, 3), 128);
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 1, 2), 255);
                    YAMD_CHECK_INT(yamd_image_at(image, 1, 1, 3), 6);
                } else {
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 0), 40);
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 3), 0);
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 2), 40);
                    YAMD_CHECK_INT(yamd_image_at(image, 1, 1, 0), 200);
                    YAMD_CHECK_INT(yamd_image_at(image, 1, 1, 3), 17);
                }
                yamd_image_free(image);
            }
            free(file);
        }
    }

    /* A palette with a partial tRNS: entries past the chunk's end are opaque, and
     * an entry that is listed transparent is transparent. Both halves matter -
     * copying the array without clearing the rest turns entry 3 into entry 0's
     * alpha. */
    {
        static const unsigned char k_palette[12] = { 255, 0, 0, 0, 255, 0, 0, 0, 255, 255, 255, 0 };
        static const unsigned char k_trns[2] = { 0, 128 };
        static const unsigned char k_idx[4] = { 0, 1, 2, 3 };
        size_t filtered_len = 0;
        unsigned char *filtered = png_fixture_filter(k_idx, 2, 2, 1, NULL, &filtered_len);
        size_t len = 0;
        unsigned char *file;
        yamd_image *image;

        YAMD_CHECK(filtered != NULL);
        if (filtered) {
            file = png_fixture_build(2, 2, 8, 3, 0, filtered, filtered_len, 4, k_palette, 2, k_trns,
                                     PNG_FIXTURE_ZIP_STORED, &len);
            free(filtered);
            YAMD_CHECK(file != NULL);
            if (file) {
                image = yamd_png_decode(file, len, NULL);
                YAMD_CHECK(image != NULL);
                if (image) {
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 0), 255);
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 1), 0);
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 2), 0);
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 0, 3), 0);
                    YAMD_CHECK_INT(yamd_image_at(image, 1, 0, 3), 128);
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 1, 2), 255);
                    YAMD_CHECK_INT(yamd_image_at(image, 0, 1, 3), 255);
                    YAMD_CHECK_INT(yamd_image_at(image, 1, 1, 0), 255);
                    YAMD_CHECK_INT(yamd_image_at(image, 1, 1, 3), 255);
                    yamd_image_free(image);
                }
                free(file);
            }
        }
    }
}

/* ---- TC-IMG-003: interlacing ---- */

static void case_image_interlace(void) {
    /* 8x8 RGB, one value per (x, y) so that a pass written to the wrong row is a
     * wrong colour rather than an invisible shift of a flat area. */
    {
        unsigned char pixels[8 * 8 * 3];
        uint32_t x, y;
        int c;
        size_t plain_len, inter_len;
        unsigned char *plain, *inter;
        yamd_image *a, *b;

        for (y = 0; y < 8; y++) {
            for (x = 0; x < 8; x++) {
                for (c = 0; c < 3; c++) {
                    pixels[(y * 8 + x) * 3 + (uint32_t)c] = (unsigned char)(x * 32 + y * 4 + (uint32_t)c);
                }
            }
        }
        {
            size_t filtered_len = 0;
            unsigned char *filtered = png_fixture_filter(pixels, 24, 8, 3, NULL, &filtered_len);
            plain = png_fixture_build(8, 8, 8, 2, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                                      PNG_FIXTURE_ZIP_STORED, &plain_len);
            free(filtered);
        }
        {
            size_t rows_len = 0;
            unsigned char *rows = adam7_rows(pixels, 8, 8, 3, &rows_len);
            inter = png_fixture_build(8, 8, 8, 2, 1, rows, rows_len, 0, NULL, 0, NULL,
                                      PNG_FIXTURE_ZIP_STORED, &inter_len);
            free(rows);
        }
        YAMD_CHECK(plain != NULL);
        YAMD_CHECK(inter != NULL);
        if (plain && inter) {
            yamd_png_info info;

            /* The probe reports the flag; the decode must honour it. A decoder
             * that ignored interlacing would read the first pass as row zero and
             * fill a quarter of the picture with the wrong pixels. */
            memset(&info, 0, sizeof info);
            YAMD_CHECK_INT(yamd_png_probe(inter, inter_len, &info), YAMD_PNG_OK);
            YAMD_CHECK_INT(info.interlaced, 1);

            a = yamd_png_decode(plain, plain_len, NULL);
            b = yamd_png_decode(inter, inter_len, NULL);
            YAMD_CHECK(a != NULL);
            YAMD_CHECK(b != NULL);
            if (a && b) {
                YAMD_CHECK_INT(b->width, 8);
                YAMD_CHECK_INT(b->height, 8);
                /* Whole buffer, not a handful of samples: a pass offset that is
                 * wrong by one row shows up somewhere, and this is where. */
                YAMD_CHECK_MEM(b->pixels, a->pixels, (size_t)8 * 8 * 4);
                YAMD_CHECK_INT(yamd_image_at(b, 0, 0, 0), 0);
                YAMD_CHECK_INT(yamd_image_at(b, 7, 0, 0), 224);
                YAMD_CHECK_INT(yamd_image_at(b, 0, 7, 0), 28);
                YAMD_CHECK_INT(yamd_image_at(b, 4, 3, 1), 141);
                yamd_image_free(a);
                yamd_image_free(b);
            }
            free(plain);
            free(inter);
        }
    }

    /* Sizes that land on the edges of the pass grid: 1x1 has six empty passes,
     * and 7x7 has one last pixel in pass 7. Both are where an off-by-one in the
     * pass sizing turns into a read past the buffer. */
    {
        static const struct { uint32_t w, h; } k_sizes[] = { { 1, 1 }, { 7, 7 }, { 9, 2 } };
        int t;

        for (t = 0; t < 3; t++) {
            uint32_t w = k_sizes[t].w, h = k_sizes[t].h;
            unsigned char *pixels = (unsigned char *)malloc((size_t)w * h * 3);
            size_t rows_len = 0, plain_len = 0, inter_len = 0;
            unsigned char *rows, *plain, *inter;
            size_t i;

            YAMD_CHECK(pixels != NULL);
            if (!pixels) continue;
            for (i = 0; i < (size_t)w * h * 3; i++) pixels[i] = (unsigned char)(i * 7u + 3u);
            rows = adam7_rows(pixels, w, h, 3, &rows_len);
            {
                size_t filtered_len = 0;
                unsigned char *filtered = png_fixture_filter(pixels, (size_t)w * 3, h, 3, NULL,
                                                             &filtered_len);
                plain = png_fixture_build(w, h, 8, 2, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                                          PNG_FIXTURE_ZIP_STORED, &plain_len);
                free(filtered);
            }
            inter = png_fixture_build(w, h, 8, 2, 1, rows, rows_len, 0, NULL, 0, NULL,
                                      PNG_FIXTURE_ZIP_STORED, &inter_len);
            free(rows);
            YAMD_CHECK(plain != NULL);
            YAMD_CHECK(inter != NULL);
            if (plain && inter) {
                yamd_image *a = yamd_png_decode(plain, plain_len, NULL);
                yamd_image *b = yamd_png_decode(inter, inter_len, NULL);

                YAMD_CHECK(a != NULL);
                YAMD_CHECK(b != NULL);
                if (a && b) YAMD_CHECK_MEM(b->pixels, a->pixels, (size_t)w * h * 4);
                yamd_image_free(a);
                yamd_image_free(b);
            }
            free(plain);
            free(inter);
            free(pixels);
        }
    }
}

/* ---- TC-IMG-004: what the decoder refuses ---- */

static void case_image_errors(void) {
    static const unsigned char k_idx[4] = { 0, 1, 2, 3 };
    size_t filtered_len = 0;
    unsigned char *filtered = png_fixture_filter(k_idx, 2, 2, 1, NULL, &filtered_len);
    size_t len = 0;
    unsigned char *file;

    YAMD_CHECK(filtered != NULL);
    if (!filtered) return;
    file = png_fixture_build(2, 2, 8, 0, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                             PNG_FIXTURE_ZIP_STORED, &len);
    free(filtered);
    YAMD_CHECK(file != NULL);
    if (!file) return;

    /* A row filter outside 0..4 is not a filter, and decoding one as "no filter"
     * is how a corrupt file becomes a picture. */
    {
        static const int k_bad[2] = { 0, 5 };
        size_t bad_len = 0;
        unsigned char *bad = png_fixture_filter(k_idx, 2, 2, 1, k_bad, &bad_len);
        size_t bad_file_len = 0;
        unsigned char *bad_file = png_fixture_build(2, 2, 8, 0, 0, bad, bad_len, 0, NULL, 0, NULL,
                                                    PNG_FIXTURE_ZIP_STORED, &bad_file_len);

        YAMD_CHECK(bad_file != NULL);
        if (bad_file) {
            YAMD_CHECK(decode_fails(bad_file, bad_file_len, YAMD_PNG_ERR_FILTER));
            YAMD_CHECK_INT(yamd_png_probe(bad_file, bad_file_len, NULL), YAMD_PNG_OK);
            free(bad_file);
        }
        free(bad);
    }

    /* A bit depth the format does not define, and a colour type it does not
     * define: both are rejected in the header, before any pixel is touched. */
    {
        size_t bad_len = 0;
        unsigned char *bad;

        bad = png_fixture_header_only(4, 4, 3, 0, &bad_len);
        if (bad) {
            YAMD_CHECK_INT(yamd_png_probe(bad, bad_len, NULL), YAMD_PNG_ERR_HEADER);
            YAMD_CHECK(decode_fails(bad, bad_len, YAMD_PNG_ERR_HEADER));
            free(bad);
        }
        bad = png_fixture_header_only(4, 4, 8, 1, &bad_len);
        if (bad) {
            YAMD_CHECK_INT(yamd_png_probe(bad, bad_len, NULL), YAMD_PNG_ERR_HEADER);
            YAMD_CHECK(decode_fails(bad, bad_len, YAMD_PNG_ERR_HEADER));
            free(bad);
        }
    }

    /* A palette image with no palette: the indices point at nothing. */
    {
        size_t no_pal_len = 0;
        unsigned char *no_pal = png_fixture_filter(k_idx, 2, 2, 1, NULL, &filtered_len);
        unsigned char *bad = png_fixture_build(2, 2, 8, 3, 0, no_pal, filtered_len, 0, NULL, 0, NULL,
                                               PNG_FIXTURE_ZIP_STORED, &no_pal_len);

        free(no_pal);
        YAMD_CHECK(bad != NULL);
        if (bad) {
            YAMD_CHECK_INT(yamd_png_probe(bad, no_pal_len, NULL), YAMD_PNG_OK);
            YAMD_CHECK(decode_fails(bad, no_pal_len, YAMD_PNG_ERR_HEADER));
            free(bad);
        }
    }

    /* A wrong Adler-32: the pixels decompressed, and they are still not the
     * pixels the file promised. */
    {
        unsigned char *copy;

        YAMD_CHECK(len > 20);
        copy = (unsigned char *)malloc(len);
        YAMD_CHECK(copy != NULL);
        if (copy) {
            memcpy(copy, file, len);
            copy[len - 17] ^= 0x5a;
            YAMD_CHECK(decode_fails(copy, len, YAMD_PNG_ERR_COMPRESSED));
            free(copy);
        }
    }

    /* Truncation, at three depths: inside the header chunk, inside the image
     * data, and before the IEND that says the file is complete. */
    YAMD_CHECK(decode_fails(file, 20, YAMD_PNG_ERR_TRUNCATED));
    YAMD_CHECK(decode_fails(file, len / 2, YAMD_PNG_ERR_TRUNCATED));
    YAMD_CHECK(decode_fails(file, len - 12, YAMD_PNG_ERR_TRUNCATED));

    /* A second IHDR is a file that says its own size twice. */
    {
        unsigned char *copy = (unsigned char *)malloc(len);
        YAMD_CHECK(copy != NULL);
        if (copy) {
            memcpy(copy, file, len);
            /* Overwrite the IDAT's type with IHDR: same length field, so the
             * decoder meets a header it has already seen. */
            memcpy(copy + 33 + 4, "IHDR", 4);
            YAMD_CHECK(decode_fails(copy, len, YAMD_PNG_ERR_CHUNK));
            free(copy);
        }
    }

    free(file);
}

/* A small RGBA PNG whose pixel colour is a function of (x, y), so a test can
 * tell the first pixel from the last one without a reference file. */
static unsigned char *image_cache_fixture_png(uint32_t w, uint32_t h, size_t *out_len) {
    unsigned char *rows = (unsigned char *)malloc((size_t)w * h * 4);
    unsigned char *filtered, *file;
    size_t filtered_len = 0, len = 0;
    uint32_t x, y;

    if (!rows) return NULL;
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            size_t at = ((size_t)y * w + x) * 4;
            rows[at + 0] = (unsigned char)(x * 8u);
            rows[at + 1] = (unsigned char)(y * 10u);
            rows[at + 2] = 50;
            rows[at + 3] = 255;
        }
    filtered = png_fixture_filter(rows, (size_t)w * 4, h, 4, NULL, &filtered_len);
    free(rows);
    if (!filtered) return NULL;
    file = png_fixture_build(w, h, 8, 6, 0, filtered, filtered_len, 0, NULL, 0, NULL,
                             PNG_FIXTURE_ZIP_STORED, &len);
    free(filtered);
    if (file) *out_len = len;
    return file;
}

static int image_cache_write(const char *path, const unsigned char *data, size_t len) {
    FILE *f = fopen(path, "wb");
    size_t wrote;
    if (!f) return 0;
    wrote = fwrite(data, 1, len, f);
    if (fclose(f) != 0) return 0;
    return wrote == len;
}

typedef struct image_cache_fake_net {
    const unsigned char *bytes;
    size_t len;
    int calls;
    int fail;
    char url[512];
} image_cache_fake_net;

static int image_cache_fake_fetch(void *user, const char *url, unsigned char **data, size_t *len) {
    image_cache_fake_net *net = (image_cache_fake_net *)user;
    unsigned char *copy;
    net->calls++;
    do { char *dst_p = net->url; size_t mn = strlen(url); if (mn >= sizeof net->url) mn = sizeof net->url - 1; memcpy(dst_p, url, mn); dst_p[mn] = '\0'; } while (0);
    if (net->fail || !net->bytes || net->len == 0) return -1;
    copy = (unsigned char *)malloc(net->len);
    if (!copy) return -1;
    memcpy(copy, net->bytes, net->len);
    *data = copy;
    *len = net->len;
    return 0;
}

/* TC-IMG-005: the image cache behind the reading view. A relative local path
 * resolves against the document directory, a PNG's header gives the layout
 * size before pixels are decoded, and the pixels come out as RGBA. Remote
 * addresses are refused while remote access is off, then downloaded once
 * through the injectable fetcher with the PNG-serving URL (shields gets
 * `.png`, a GitHub Actions badge maps to shields), written into the local
 * cache directory, and a fresh cache with no fetcher reads the same bytes back
 * from disk. Missing, corrupt and non-PNG responses are reported unavailable
 * without writing a cache file. */
static void case_image_cache(void) {
    /* FR-IMG-003 */
    char dir[1024], cache_dir[1100], pic_path[1100], bad_path[1100];
    unsigned char *png, *bad_png;
    size_t png_len = 0, bad_len = 0;
    yamd_image_cache *cache, *cache2;
    image_cache_fake_net net, net2;
    const unsigned char *rgba = NULL;
    double w = 0.0, h = 0.0;
    int pw = 0, ph = 0;
    char out[512];
    static const char k_badge_url[] = "https://img.shields.io/badge/x-y-blue";
    static const char k_bad_url[] = "https://example.com/not-a-png";
    size_t badge_len = sizeof k_badge_url - 1, bad_url_len = sizeof k_bad_url - 1;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cache_dir, sizeof cache_dir, "%s/images", dir);
    png = image_cache_fixture_png(30, 20, &png_len);
    bad_png = image_cache_fixture_png(12, 7, &bad_len);
    YAMD_CHECK(png != NULL);
    YAMD_CHECK(bad_png != NULL);
    if (!png || !bad_png) {
        free(png);
        free(bad_png);
        yamd_test_temp_cleanup(dir);
        return;
    }
    snprintf(pic_path, sizeof pic_path, "%s/pic.png", dir);
    snprintf(bad_path, sizeof bad_path, "%s/bad.png", dir);
    YAMD_CHECK_INT(image_cache_write(pic_path, png, png_len), 1);
    YAMD_CHECK_INT(image_cache_write(bad_path, (const unsigned char *)"not png", 7), 1);

    cache = yamd_image_cache_new();
    YAMD_CHECK(cache != NULL);
    if (!cache) {
        free(png);
        free(bad_png);
        yamd_test_temp_cleanup(dir);
        return;
    }
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(cache), 0);
    yamd_image_cache_set_cache_dir(cache, cache_dir);
    YAMD_CHECK_INT(yamd_image_cache_set_base_dir(cache, dir), 1);
    YAMD_CHECK_INT(yamd_image_cache_set_base_dir(cache, dir), 0);

    /* Local PNG: header size first, then pixels through the local reader. */
    YAMD_CHECK_INT(yamd_image_cache_size(cache, "pic.png", 7, &w, &h), 1);
    YAMD_CHECK_NEAR(w, 30.0, 0.001);
    YAMD_CHECK_NEAR(h, 20.0, 0.001);
    YAMD_CHECK_INT(yamd_image_cache_pixels(cache, "pic.png", 7, &rgba, &pw, &ph), 0);
    YAMD_CHECK(rgba != NULL);
    YAMD_CHECK_INT(pw, 30);
    YAMD_CHECK_INT(ph, 20);
    if (rgba) {
        YAMD_CHECK_INT(rgba[0], 0);
        YAMD_CHECK_INT(rgba[1], 0);
        YAMD_CHECK_INT(rgba[2], 50);
        YAMD_CHECK_INT(rgba[3], 255);
        YAMD_CHECK_INT(rgba[((size_t)19 * 30 + 29) * 4 + 0], 232);
        YAMD_CHECK_INT(rgba[((size_t)19 * 30 + 29) * 4 + 1], 190);
    }
    /* A missing file and a non-PNG file are unavailable, not guessed. */
    YAMD_CHECK_INT(yamd_image_cache_size(cache, "missing.png", 11, &w, &h), 0);
    YAMD_CHECK_INT(yamd_image_cache_size(cache, "bad.png", 7, &w, &h), 0);
    YAMD_CHECK_INT(yamd_image_cache_pixels(cache, "bad.png", 7, &rgba, &pw, &ph), -1);
    YAMD_CHECK_INT(yamd_image_cache_failures(cache), 2);

    /* Remote access is off by default: the URL is never handed to the fetcher. */
    memset(&net, 0, sizeof net);
    net.bytes = png;
    net.len = png_len;
    yamd_image_cache_set_fetch(cache, image_cache_fake_fetch, &net);
    YAMD_CHECK_INT(yamd_image_cache_size(cache, k_badge_url, badge_len, &w, &h),
                   0);
    YAMD_CHECK_INT(net.calls, 0);
    yamd_image_cache_set_remote(cache, 1);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(cache), 1);
    YAMD_CHECK_INT(yamd_image_cache_size(cache, k_badge_url, badge_len, &w, &h),
                   1);
    YAMD_CHECK_NEAR(w, 30.0, 0.001);
    YAMD_CHECK_NEAR(h, 20.0, 0.001);
    YAMD_CHECK_INT(net.calls, 1);
    YAMD_CHECK_STR(net.url, "https://img.shields.io/badge/x-y-blue.png");
    YAMD_CHECK_STR(yamd_image_cache_last_url(cache), "https://img.shields.io/badge/x-y-blue.png");
    YAMD_CHECK_INT(yamd_image_cache_pixels(cache, k_badge_url, badge_len, &rgba, &pw, &ph),
                   0);
    YAMD_CHECK(rgba != NULL);
    YAMD_CHECK_INT(yamd_image_cache_fetches(cache), 1);

    /* A second cache on the same directory reads the downloaded file with no
     * fetcher at all: the remote image became a local image. */
    cache2 = yamd_image_cache_new();
    YAMD_CHECK(cache2 != NULL);
    if (cache2) {
        memset(&net2, 0, sizeof net2);
        yamd_image_cache_set_cache_dir(cache2, cache_dir);
        yamd_image_cache_set_remote(cache2, 1);
        yamd_image_cache_set_fetch(cache2, image_cache_fake_fetch, &net2);
        YAMD_CHECK_INT(
            yamd_image_cache_size(cache2, k_badge_url, badge_len, &w, &h), 1);
        YAMD_CHECK_NEAR(w, 30.0, 0.001);
        YAMD_CHECK_INT(net2.calls, 0);
        YAMD_CHECK_INT(yamd_image_cache_cache_hits(cache2), 1);
        YAMD_CHECK_INT(yamd_image_cache_fetches(cache2), 0);
        rgba = NULL;
        YAMD_CHECK_INT(yamd_image_cache_pixels(cache2, k_badge_url, badge_len, &rgba, &pw, &ph),
                       0);
        YAMD_CHECK_INT(pw, 30);
        YAMD_CHECK_INT(ph, 20);
        yamd_image_cache_free(cache2);
    }

    /* A response that is not a PNG fails and does not poison the URL's cache. */
    {
        image_cache_fake_net broken;
        memset(&broken, 0, sizeof broken);
        broken.bytes = (const unsigned char *)"<svg/>";
        broken.len = 6;
        yamd_image_cache_set_fetch(cache, image_cache_fake_fetch, &broken);
        YAMD_CHECK_INT(yamd_image_cache_size(cache, k_bad_url, bad_url_len, &w, &h), 0);
        YAMD_CHECK_INT(broken.calls, 1);
        YAMD_CHECK_STR(broken.url, "https://example.com/not-a-png");
    }

    /* URL rewriting: shields gets the .png variant (keeping a query), an
     * existing .png stays, a GitHub Actions badge maps to shields' status
     * badge, and any other address is copied as is. */
    YAMD_CHECK_INT(yamd_image_cache_png_url("https://img.shields.io/badge/version-0.1.0-blue", out,
                                           sizeof out),
                   1);
    YAMD_CHECK_STR(out, "https://img.shields.io/badge/version-0.1.0-blue.png");
    YAMD_CHECK_INT(yamd_image_cache_png_url("https://img.shields.io/badge/x-y-blue.svg", out,
                                           sizeof out),
                   1);
    YAMD_CHECK_STR(out, "https://img.shields.io/badge/x-y-blue.png");
    YAMD_CHECK_INT(yamd_image_cache_png_url("https://img.shields.io/badge/x-y-blue.png", out,
                                           sizeof out),
                   1);
    YAMD_CHECK_STR(out, "https://img.shields.io/badge/x-y-blue.png");
    YAMD_CHECK_INT(yamd_image_cache_png_url("https://img.shields.io/badge/x-y-blue?style=flat", out,
                                           sizeof out),
                   1);
    YAMD_CHECK_STR(out, "https://img.shields.io/badge/x-y-blue.png?style=flat");
    YAMD_CHECK_INT(yamd_image_cache_png_url(
                       "https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg", out,
                       sizeof out),
                   1);
    YAMD_CHECK_STR(out, "https://img.shields.io/github/actions/workflow/status/lichuhui/YaMD/ci.yml.png");
    YAMD_CHECK_INT(yamd_image_cache_png_url(
                       "https://github.com/lichuhui/YaMD/actions/workflows/ci.yml/badge.svg?branch=main",
                       out, sizeof out),
                   1);
    YAMD_CHECK_STR(
        out, "https://img.shields.io/github/actions/workflow/status/lichuhui/YaMD/ci.yml.png?branch=main");
    YAMD_CHECK_INT(yamd_image_cache_png_url("https://example.com/pic.png", out, sizeof out), 1);
    YAMD_CHECK_STR(out, "https://example.com/pic.png");
    YAMD_CHECK_INT(yamd_image_cache_png_url("https://img.shields.io/badge/version-0.1.0-blue", out,
                                           8),
                   0);

    (void)bad_png;
    (void)bad_len;
    yamd_image_cache_free(cache);
    free(png);
    free(bad_png);
    yamd_test_temp_cleanup(dir);
}

/* TC-IMG-006: the image cache decodes more than PNG. A 4x3 solid
 * (200,30,40) JPEG, BMP and TGA and a 1x1 GIF are written into a temporary
 * directory; every one gets its header size and the right RGBA pixel (JPEG
 * within its lossy rounding). JPEG goes through libjpeg-turbo's TurboJPEG
 * API; GIF/BMP/TGA still use stb_image. A JPEG returned for a remote URL goes
 * through the fetch/cache path and then decodes; text that is not an image
 * still fails. */
static void case_image_formats(void) {
    /* FR-IMG-009 */
    static const unsigned char k_jpg[] = {
        0xff, 0xd8, 0xff, 0xe0, 0x00, 0x10, 0x4a, 0x46, 0x49, 0x46, 0x00, 0x01,
        0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0xff, 0xdb, 0x00, 0x84,
        0x00, 0x03, 0x02, 0x02, 0x03, 0x02, 0x02, 0x03, 0x03, 0x03, 0x03, 0x04,
        0x03, 0x03, 0x04, 0x05, 0x08, 0x05, 0x05, 0x04, 0x04, 0x05, 0x0a, 0x07,
        0x07, 0x06, 0x08, 0x0c, 0x0a, 0x0c, 0x0c, 0x0b, 0x0a, 0x0b, 0x0b, 0x0d,
        0x0e, 0x12, 0x10, 0x0d, 0x0e, 0x11, 0x0e, 0x0b, 0x0b, 0x10, 0x16, 0x10,
        0x11, 0x13, 0x14, 0x15, 0x15, 0x15, 0x0c, 0x0f, 0x17, 0x18, 0x16, 0x14,
        0x18, 0x12, 0x14, 0x15, 0x14, 0x01, 0x03, 0x04, 0x04, 0x05, 0x04, 0x05,
        0x09, 0x05, 0x05, 0x09, 0x14, 0x0d, 0x0b, 0x0d, 0x14, 0x14, 0x14, 0x14,
        0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
        0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
        0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14,
        0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0x14, 0xff, 0xc0,
        0x00, 0x11, 0x08, 0x00, 0x03, 0x00, 0x04, 0x03, 0x01, 0x22, 0x00, 0x02,
        0x11, 0x01, 0x03, 0x11, 0x01, 0xff, 0xc4, 0x01, 0xa2, 0x00, 0x00, 0x01,
        0x05, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
        0x0a, 0x0b, 0x10, 0x00, 0x02, 0x01, 0x03, 0x03, 0x02, 0x04, 0x03, 0x05,
        0x05, 0x04, 0x04, 0x00, 0x00, 0x01, 0x7d, 0x01, 0x02, 0x03, 0x00, 0x04,
        0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22,
        0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15,
        0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17,
        0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36,
        0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a,
        0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66,
        0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a,
        0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95,
        0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8,
        0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2,
        0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5,
        0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7,
        0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9,
        0xfa, 0x01, 0x00, 0x03, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01,
        0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05,
        0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x11, 0x00, 0x02, 0x01, 0x02, 0x04,
        0x04, 0x03, 0x04, 0x07, 0x05, 0x04, 0x04, 0x00, 0x01, 0x02, 0x77, 0x00,
        0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51,
        0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1,
        0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a,
        0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27,
        0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45,
        0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
        0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75,
        0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88,
        0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2,
        0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5,
        0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8,
        0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2,
        0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5,
        0xf6, 0xf7, 0xf8, 0xf9, 0xfa, 0xff, 0xda, 0x00, 0x0c, 0x03, 0x01, 0x00,
        0x02, 0x11, 0x03, 0x11, 0x00, 0x3f, 0x00, 0xf0, 0x4a, 0x28, 0xa2, 0xbe,
        0x00, 0xfe, 0xe0, 0x3f, 0xff, 0xd9,
    };
    static const unsigned char k_bmp[] = {
        0x42, 0x4d, 0xaa, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x7a, 0x00,
        0x00, 0x00, 0x6c, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0x03, 0x00,
        0x00, 0x00, 0x01, 0x00, 0x20, 0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00, 0xff,
        0x00, 0x00, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x28, 0x1e, 0xc8, 0xff, 0x28, 0x1e, 0xc8, 0xff, 0x28, 0x1e,
        0xc8, 0xff, 0x28, 0x1e, 0xc8, 0xff, 0x28, 0x1e, 0xc8, 0xff, 0x28, 0x1e,
        0xc8, 0xff, 0x28, 0x1e, 0xc8, 0xff, 0x28, 0x1e, 0xc8, 0xff, 0x28, 0x1e,
        0xc8, 0xff, 0x28, 0x1e, 0xc8, 0xff, 0x28, 0x1e, 0xc8, 0xff, 0x28, 0x1e,
        0xc8, 0xff,
    };
    static const unsigned char k_tga[] = {
        0x00, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x04, 0x00, 0x03, 0x00, 0x20, 0x08, 0x83, 0x28, 0x1e, 0xc8, 0xff, 0x83,
        0x28, 0x1e, 0xc8, 0xff, 0x83, 0x28, 0x1e, 0xc8, 0xff,
    };
    static const unsigned char k_gif[] = {
        0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x01, 0x00, 0x01, 0x00, 0x80, 0x00,
        0x00, 0xc8, 0x1e, 0x28, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x01, 0x00, 0x00, 0x02, 0x02, 0x44, 0x01, 0x00, 0x3b,
    };
    struct fmt_fixture {
        const char *name;
        const unsigned char *bytes;
        size_t len;
        int w, h;
        int tolerance;
    };
    const struct fmt_fixture fixtures[] = {
        { "pic.jpg", k_jpg, sizeof k_jpg, 4, 3, 24 },
        { "pic.bmp", k_bmp, sizeof k_bmp, 4, 3, 0 },
        { "pic.tga", k_tga, sizeof k_tga, 4, 3, 0 },
        { "pic.gif", k_gif, sizeof k_gif, 1, 1, 0 },
    };
    char dir[1024], cache_dir[1100], path[1100];
    yamd_image_cache *cache, *cache2;
    image_cache_fake_net net, net2;
    const unsigned char *rgba = NULL;
    double sw = 0.0, sh = 0.0;
    int pw = 0, ph = 0;
    size_t i;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cache_dir, sizeof cache_dir, "%s/images", dir);
    cache = yamd_image_cache_new();
    YAMD_CHECK(cache != NULL);
    if (!cache) {
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_image_cache_set_cache_dir(cache, cache_dir);
    yamd_image_cache_set_base_dir(cache, dir);
    for (i = 0; i < sizeof fixtures / sizeof fixtures[0]; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, fixtures[i].name);
        YAMD_CHECK_INT(image_cache_write(path, fixtures[i].bytes, fixtures[i].len), 1);
        sw = sh = 0.0;
        YAMD_CHECK_INT(yamd_image_cache_size(cache, fixtures[i].name, strlen(fixtures[i].name),
                                             &sw, &sh),
                       1);
        YAMD_CHECK_NEAR(sw, (double)fixtures[i].w, 0.001);
        YAMD_CHECK_NEAR(sh, (double)fixtures[i].h, 0.001);
        rgba = NULL;
        pw = ph = 0;
        YAMD_CHECK_INT(yamd_image_cache_pixels(cache, fixtures[i].name, strlen(fixtures[i].name),
                                               &rgba, &pw, &ph),
                       0);
        YAMD_CHECK(rgba != NULL);
        YAMD_CHECK_INT(pw, fixtures[i].w);
        YAMD_CHECK_INT(ph, fixtures[i].h);
        if (rgba) {
            int tol = fixtures[i].tolerance;
            size_t last = ((size_t)fixtures[i].w * (size_t)fixtures[i].h - 1) * 4;
            YAMD_CHECK(abs((int)rgba[0] - 200) <= tol);
            YAMD_CHECK(abs((int)rgba[1] - 30) <= tol);
            YAMD_CHECK(abs((int)rgba[2] - 40) <= tol);
            YAMD_CHECK_INT(rgba[3], 255);
            YAMD_CHECK(abs((int)rgba[last] - 200) <= tol);
            YAMD_CHECK(abs((int)rgba[last + 1] - 30) <= tol);
            YAMD_CHECK(abs((int)rgba[last + 2] - 40) <= tol);
            YAMD_CHECK_INT(rgba[last + 3], 255);
        }
    }

    /* A remote JPEG is fetched, written under the cache directory as the
     * generic image cache file, and read back by a fresh cache. */
    {
        static const char k_url[] = "https://example.com/pic.jpg";
        size_t urllen = sizeof k_url - 1;
        memset(&net, 0, sizeof net);
        net.bytes = k_jpg;
        net.len = sizeof k_jpg;
        yamd_image_cache_set_remote(cache, 1);
        yamd_image_cache_set_fetch(cache, image_cache_fake_fetch, &net);
        YAMD_CHECK_INT(yamd_image_cache_size(cache, k_url, urllen, &sw, &sh), 1);
        YAMD_CHECK_NEAR(sw, 4.0, 0.001);
        YAMD_CHECK_NEAR(sh, 3.0, 0.001);
        YAMD_CHECK_INT(net.calls, 1);
        rgba = NULL;
        YAMD_CHECK_INT(yamd_image_cache_pixels(cache, k_url, urllen, &rgba, &pw, &ph), 0);
        YAMD_CHECK_INT(pw, 4);
        YAMD_CHECK_INT(ph, 3);
        if (rgba) {
            YAMD_CHECK(abs((int)rgba[0] - 200) <= 24);
            YAMD_CHECK(abs((int)rgba[1] - 30) <= 24);
            YAMD_CHECK(abs((int)rgba[2] - 40) <= 24);
        }
        cache2 = yamd_image_cache_new();
        YAMD_CHECK(cache2 != NULL);
        if (cache2) {
            memset(&net2, 0, sizeof net2);
            yamd_image_cache_set_cache_dir(cache2, cache_dir);
            yamd_image_cache_set_remote(cache2, 1);
            yamd_image_cache_set_fetch(cache2, image_cache_fake_fetch, &net2);
            YAMD_CHECK_INT(yamd_image_cache_size(cache2, k_url, urllen, &sw, &sh), 1);
            YAMD_CHECK_INT(net2.calls, 0);
            YAMD_CHECK_INT(yamd_image_cache_cache_hits(cache2), 1);
            rgba = NULL;
            YAMD_CHECK_INT(yamd_image_cache_pixels(cache2, k_url, urllen, &rgba, &pw, &ph), 0);
            YAMD_CHECK_INT(pw, 4);
            yamd_image_cache_free(cache2);
        }
    }

    /* Text is not an image, no matter what its extension says. */
    snprintf(path, sizeof path, "%s/fake.png", dir);
    YAMD_CHECK_INT(image_cache_write(path, (const unsigned char *)"<svg/>", 6), 1);
    YAMD_CHECK_INT(yamd_image_cache_size(cache, "fake.png", 8, &sw, &sh), 0);
    YAMD_CHECK_INT(yamd_image_cache_pixels(cache, "fake.png", 8, &rgba, &pw, &ph), -1);

    yamd_image_cache_free(cache);
    yamd_test_temp_cleanup(dir);
}

/* Reads a committed fixture under tests/data/images (WebP/AVIF samples; the
 * project has no encoder for those two formats). */
static unsigned char *image_test_read(const char *rel, size_t *len_out) {
    char path[1024];
    FILE *f;
    long size;
    unsigned char *data;
    size_t got;
    *len_out = 0;
    snprintf(path, sizeof path, "%s/%s", YAMD_TEST_DATA_DIR, rel);
    f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    size = ftell(f);
    if (size <= 0) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)size);
    if (!data) {
        fclose(f);
        return NULL;
    }
    got = fread(data, 1, (size_t)size, f);
    fclose(f);
    if (got != (size_t)size) {
        free(data);
        return NULL;
    }
    *len_out = (size_t)size;
    return data;
}

static int rgb_near(const unsigned char *rgba, int r, int g, int b, int tol) {
    return abs((int)rgba[0] - r) <= tol && abs((int)rgba[1] - g) <= tol &&
           abs((int)rgba[2] - b) <= tol;
}

/* TC-IMG-007: WebP comes from libwebp, AVIF from libavif with dav1d, and SVG
 * from resvg (static shapes and paths; no text or raster-image subset in this
 * build). Local files are probed and decoded, a remote SVG/WebP returned by the
 * fake fetcher goes through the same cache and lands on disk, and an SVG
 * without a declared size is unavailable rather than guessed. */
static void case_image_webp_avif_svg(void) {
    /* FR-IMG-009 */
    static const char k_svg[] =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\">"
        "<rect width=\"40\" height=\"20\" fill=\"#c81e28\"/>"
        "<path d=\"M0 0 H10 V10 H0 Z\" fill=\"#00ff00\"/>"
        "</svg>\n";
    static const char k_svg_remote[] =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"30\" height=\"10\">"
        "<rect width=\"30\" height=\"10\" fill=\"#c81e28\"/></svg>\n";
    static const char k_empty_svg[] = "<svg xmlns=\"http://www.w3.org/2000/svg\"></svg>\n";
    static const char k_remote_svg_url[] = "https://example.com/badge.svg";
    static const char k_remote_webp_url[] = "https://example.com/pic.webp";
    char dir[1024], cache_dir[1100], path[1100];
    unsigned char *webp, *avif;
    size_t webp_len = 0, avif_len = 0;
    const unsigned char *rgba = NULL;
    yamd_image_cache *cache, *cache2;
    image_cache_fake_net net;
    double w = 0.0, h = 0.0;
    int pw = 0, ph = 0;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cache_dir, sizeof cache_dir, "%s/images", dir);
    webp = image_test_read("images/test.webp", &webp_len);
    avif = image_test_read("images/draw_points_idat.avif", &avif_len);
    YAMD_CHECK(webp != NULL);
    YAMD_CHECK(avif != NULL);
    cache = yamd_image_cache_new();
    YAMD_CHECK(cache != NULL);
    if (!cache || !webp || !avif) {
        yamd_image_cache_free(cache);
        free(webp);
        free(avif);
        yamd_test_temp_cleanup(dir);
        return;
    }
    yamd_image_cache_set_cache_dir(cache, cache_dir);
    yamd_image_cache_set_base_dir(cache, dir);

    /* WebP local file: 128x128 libwebp sample, first pixel near (202,225,251). */
    snprintf(path, sizeof path, "%s/test.webp", dir);
    YAMD_CHECK_INT(image_cache_write(path, webp, webp_len), 1);
    YAMD_CHECK_INT(yamd_image_cache_size(cache, "test.webp", 9, &w, &h), 1);
    YAMD_CHECK_NEAR(w, 128.0, 0.001);
    YAMD_CHECK_NEAR(h, 128.0, 0.001);
    rgba = NULL;
    YAMD_CHECK_INT(yamd_image_cache_pixels(cache, "test.webp", 9, &rgba, &pw, &ph), 0);
    YAMD_CHECK(rgba != NULL);
    YAMD_CHECK_INT(pw, 128);
    YAMD_CHECK_INT(ph, 128);
    if (rgba) {
        YAMD_CHECK(rgb_near(rgba, 202, 225, 251, 20));
        YAMD_CHECK_INT(rgba[3], 255);
    }

    /* AVIF local file: 33x11 libavif sample. libavif 1.4.2 converts the
     * full-range BT.601 samples to (254,0,0); the old WIC path rounded the
     * chroma differently, so this expectation follows the new decoder. */
    snprintf(path, sizeof path, "%s/pic.avif", dir);
    YAMD_CHECK_INT(image_cache_write(path, avif, avif_len), 1);
    YAMD_CHECK_INT(yamd_image_cache_size(cache, "pic.avif", 8, &w, &h), 1);
    YAMD_CHECK_NEAR(w, 33.0, 0.001);
    YAMD_CHECK_NEAR(h, 11.0, 0.001);
    rgba = NULL;
    YAMD_CHECK_INT(yamd_image_cache_pixels(cache, "pic.avif", 8, &rgba, &pw, &ph), 0);
    YAMD_CHECK(rgba != NULL);
    YAMD_CHECK_INT(pw, 33);
    YAMD_CHECK_INT(ph, 11);
    if (rgba) {
        YAMD_CHECK(rgb_near(rgba, 254, 0, 0, 8));
        YAMD_CHECK_INT(rgba[3], 255);
    }

    /* SVG basic shapes and a path: 40x20, red background, green 10x10 path. */
    snprintf(path, sizeof path, "%s/badge.svg", dir);
    YAMD_CHECK_INT(image_cache_write(path, (const unsigned char *)k_svg,
                                     sizeof k_svg - 1),
                   1);
    YAMD_CHECK_INT(yamd_image_cache_size(cache, "badge.svg", 9, &w, &h), 1);
    YAMD_CHECK_NEAR(w, 40.0, 0.001);
    YAMD_CHECK_NEAR(h, 20.0, 0.001);
    rgba = NULL;
    YAMD_CHECK_INT(yamd_image_cache_pixels(cache, "badge.svg", 9, &rgba, &pw, &ph), 0);
    YAMD_CHECK(rgba != NULL);
    YAMD_CHECK_INT(pw, 40);
    YAMD_CHECK_INT(ph, 20);
    if (rgba) {
        YAMD_CHECK(rgb_near(rgba + ((size_t)15 * 40 + 35) * 4, 200, 30, 40, 4));
        YAMD_CHECK(rgb_near(rgba + ((size_t)5 * 40 + 5) * 4, 0, 255, 0, 4));
    }

    /* resvg renders into premultiplied RGBA; the wrapper must undo that before
     * returning pixels. A half-transparent red distinguishes straight alpha
     * (255,0,0,128) from premultiplied (128,0,0,128), which an opaque fixture
     * cannot. */
    {
        static const char k_alpha_svg[] =
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"4\" height=\"4\">"
            "<rect width=\"4\" height=\"4\" fill=\"#ff0000\" fill-opacity=\"0.5\"/>"
            "</svg>\n";
        snprintf(path, sizeof path, "%s/alpha.svg", dir);
        YAMD_CHECK_INT(image_cache_write(path, (const unsigned char *)k_alpha_svg,
                                          sizeof k_alpha_svg - 1),
                       1);
        YAMD_CHECK_INT(yamd_image_cache_size(cache, "alpha.svg", 9, &w, &h), 1);
        rgba = NULL;
        YAMD_CHECK_INT(yamd_image_cache_pixels(cache, "alpha.svg", 9, &rgba, &pw, &ph), 0);
        YAMD_CHECK(rgba != NULL);
        if (rgba) {
            YAMD_CHECK(abs((int)rgba[0] - 255) <= 2);
            YAMD_CHECK(abs((int)rgba[1] - 0) <= 2);
            YAMD_CHECK(abs((int)rgba[2] - 0) <= 2);
            YAMD_CHECK(abs((int)rgba[3] - 128) <= 2);
        }
    }

    /* Remote SVG: fetched once, parsed by resvg, cached on disk as a local
     * image; the URL is not rewritten (only shields/GitHub badges are). */
    memset(&net, 0, sizeof net);
    net.bytes = (const unsigned char *)k_svg_remote;
    net.len = sizeof k_svg_remote - 1;
    yamd_image_cache_set_remote(cache, 1);
    yamd_image_cache_set_fetch(cache, image_cache_fake_fetch, &net);
    YAMD_CHECK_INT(yamd_image_cache_size(cache, k_remote_svg_url, strlen(k_remote_svg_url), &w,
                                         &h),
                   1);
    YAMD_CHECK_NEAR(w, 30.0, 0.001);
    YAMD_CHECK_NEAR(h, 10.0, 0.001);
    YAMD_CHECK_INT(net.calls, 1);
    YAMD_CHECK_STR(net.url, k_remote_svg_url);
    rgba = NULL;
    YAMD_CHECK_INT(yamd_image_cache_pixels(cache, k_remote_svg_url, strlen(k_remote_svg_url),
                                           &rgba, &pw, &ph),
                   0);
    YAMD_CHECK_INT(pw, 30);
    YAMD_CHECK_INT(ph, 10);
    if (rgba) YAMD_CHECK(rgb_near(rgba + ((size_t)5 * 30 + 15) * 4, 200, 30, 40, 4));
    cache2 = yamd_image_cache_new();
    YAMD_CHECK(cache2 != NULL);
    if (cache2) {
        image_cache_fake_net none;
        memset(&none, 0, sizeof none);
        yamd_image_cache_set_cache_dir(cache2, cache_dir);
        yamd_image_cache_set_remote(cache2, 1);
        yamd_image_cache_set_fetch(cache2, image_cache_fake_fetch, &none);
        YAMD_CHECK_INT(yamd_image_cache_size(cache2, k_remote_svg_url,
                                             strlen(k_remote_svg_url), &w, &h),
                       1);
        YAMD_CHECK_INT(none.calls, 0);
        YAMD_CHECK_INT(yamd_image_cache_cache_hits(cache2), 1);
        yamd_image_cache_free(cache2);
    }

    /* Remote WebP: unknown URL is fetched as is and decoded through libwebp. */
    memset(&net, 0, sizeof net);
    net.bytes = webp;
    net.len = webp_len;
    yamd_image_cache_set_fetch(cache, image_cache_fake_fetch, &net);
    YAMD_CHECK_INT(yamd_image_cache_size(cache, k_remote_webp_url, strlen(k_remote_webp_url),
                                         &w, &h),
                   1);
    YAMD_CHECK_INT(net.calls, 1);
    YAMD_CHECK_STR(net.url, k_remote_webp_url);
    YAMD_CHECK_NEAR(w, 128.0, 0.001);
    rgba = NULL;
    YAMD_CHECK_INT(yamd_image_cache_pixels(cache, k_remote_webp_url, strlen(k_remote_webp_url),
                                           &rgba, &pw, &ph),
                   0);
    YAMD_CHECK_INT(pw, 128);
    YAMD_CHECK_INT(ph, 128);

    /* An SVG with no size is unavailable, not guessed. */
    snprintf(path, sizeof path, "%s/empty.svg", dir);
    YAMD_CHECK_INT(image_cache_write(path, (const unsigned char *)k_empty_svg,
                                     sizeof k_empty_svg - 1),
                   1);
    YAMD_CHECK_INT(yamd_image_cache_size(cache, "empty.svg", 9, &w, &h), 0);
    YAMD_CHECK_INT(yamd_image_cache_pixels(cache, "empty.svg", 9, &rgba, &pw, &ph), -1);

    yamd_image_cache_free(cache);
    free(webp);
    free(avif);
    yamd_test_temp_cleanup(dir);
}


/* TC-IMG-008: SVG can be rasterized straight to a requested size (the app
 * mark in the About dialog and the icon generator use it). The area filter
 * averages with premultiplied colour, so a half-covered edge pixel keeps the
 * shape's colour with partial alpha instead of darkening toward transparent
 * black, and the safety limits still reject oversized targets. */
static void case_svg_scaled(void) {
    static const char k_svg[] =
        "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"40\" height=\"20\">"
        "<rect x=\"0\" y=\"0\" width=\"9\" height=\"20\" fill=\"#c81e28\"/>"
        "<rect x=\"24\" y=\"8\" width=\"8\" height=\"4\" fill=\"#00ff00\"/>"
        "</svg>\n";
    static const char k_bad[] = "<svg xmlns=\"http://www.w3.org/2000/svg\"><not-closed>";
    yamd_image *img;

    /* Natural size through a zero request. */
    img = yamd_svg_decode_scaled((const unsigned char *)k_svg, sizeof k_svg - 1, 0, 20);
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT((int)img->width, 40);
        YAMD_CHECK_INT((int)img->height, 20);
        YAMD_CHECK_INT((int)img->pixels[3], 255);              /* x=0: red */
        YAMD_CHECK_INT((int)img->pixels[35 * 4 + 3], 0);       /* x=35: transparent */
        yamd_image_free(img);
    }

    /* Exact size gives the same picture. */
    img = yamd_svg_decode_scaled((const unsigned char *)k_svg, sizeof k_svg - 1, 40, 20);
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT((int)img->width, 40);
        YAMD_CHECK_INT((int)img->height, 20);
        yamd_image_free(img);
    }

    /* Quarter size: the red block 9x20 becomes 2.25x5; the green block 8x4
     * lands inside the right half as opaque pixels, the transparent corners
     * stay fully transparent. */
    img = yamd_svg_decode_scaled((const unsigned char *)k_svg, sizeof k_svg - 1, 10, 5);
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT((int)img->width, 10);
        YAMD_CHECK_INT((int)img->height, 5);
        /* (1,2) is inside the red block (src x 4..8 of 0..9). */
        YAMD_CHECK_INT((int)img->pixels[((size_t)2 * 10 + 0) * 4 + 3], 255);
        YAMD_CHECK_INT((int)img->pixels[((size_t)2 * 10 + 1) * 4 + 3], 255);
        YAMD_CHECK_NEAR((double)img->pixels[((size_t)2 * 10 + 1) * 4], 200.0, 3.0);
        /* (7,2) is inside the green block (src x 24..32 -> x 6..8, y 2..3). */
        YAMD_CHECK_INT((int)img->pixels[((size_t)2 * 10 + 7) * 4 + 3], 255);
        YAMD_CHECK_NEAR((double)img->pixels[((size_t)2 * 10 + 7) * 4 + 1], 255.0, 3.0);
        /* (9,0) is outside both. */
        YAMD_CHECK_INT((int)img->pixels[((size_t)0 * 10 + 9) * 4 + 3], 0);
        yamd_image_free(img);
    }

    /* Fractional coverage: 40x20 -> 4x2 makes the first output pixel cover
     * 9/10 opaque red and 1/10 transparent. Premultiplied averaging keeps the
     * colour red (200,30,40) at alpha ~230 rather than darkening it. */
    img = yamd_svg_decode_scaled((const unsigned char *)k_svg, sizeof k_svg - 1, 4, 2);
    YAMD_CHECK(img != NULL);
    if (img) {
        const unsigned char *px = img->pixels;
        YAMD_CHECK(px[3] >= 220 && px[3] <= 240);
        YAMD_CHECK_NEAR((double)px[0], 200.0, 3.0);
        YAMD_CHECK_NEAR((double)px[1], 30.0, 3.0);
        YAMD_CHECK_NEAR((double)px[2], 40.0, 3.0);
        /* Last column covers x 30..40: almost all transparent, with only the
         * 2px tip of the green block (x 30..32) inside it. */
        YAMD_CHECK(img->pixels[3 * 4 + 3] > 0 && img->pixels[3 * 4 + 3] < 20);
        yamd_image_free(img);
    }

    /* Upscaling uses the same path and keeps the picture. */
    img = yamd_svg_decode_scaled((const unsigned char *)k_svg, sizeof k_svg - 1, 80, 40);
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT((int)img->width, 80);
        YAMD_CHECK_INT((int)img->height, 40);
        YAMD_CHECK_INT((int)img->pixels[((size_t)20 * 80 + 4) * 4 + 3], 255);
        YAMD_CHECK_INT((int)img->pixels[((size_t)20 * 80 + 70) * 4 + 3], 0);
        yamd_image_free(img);
    }

    /* Fitted scaling keeps the aspect ratio and centres the picture on a
     * transparent square canvas: 40x20 into 20x20 becomes 20x10 at y 5..14. */
    img = yamd_svg_decode_fitted((const unsigned char *)k_svg, sizeof k_svg - 1, 20, 20);
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT((int)img->width, 20);
        YAMD_CHECK_INT((int)img->height, 20);
        YAMD_CHECK_INT((int)img->pixels[((size_t)0 * 20 + 0) * 4 + 3], 0);
        YAMD_CHECK_INT((int)img->pixels[((size_t)4 * 20 + 1) * 4 + 3], 0);
        YAMD_CHECK_INT((int)img->pixels[((size_t)7 * 20 + 1) * 4 + 3], 255);
        YAMD_CHECK_NEAR((double)img->pixels[((size_t)7 * 20 + 1) * 4], 200.0, 3.0);
        YAMD_CHECK_INT((int)img->pixels[((size_t)10 * 20 + 13) * 4 + 3], 255);
        YAMD_CHECK_NEAR((double)img->pixels[((size_t)10 * 20 + 13) * 4 + 1], 255.0, 3.0);
        YAMD_CHECK_INT((int)img->pixels[((size_t)10 * 20 + 13) * 4 + 3], 255);
        YAMD_CHECK_INT((int)img->pixels[((size_t)15 * 20 + 10) * 4 + 3], 0);
        yamd_image_free(img);
    }
    /* Same picture into a 10x20 box: 10x5 centred at y 7..11. */
    img = yamd_svg_decode_fitted((const unsigned char *)k_svg, sizeof k_svg - 1, 10, 20);
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT((int)img->width, 10);
        YAMD_CHECK_INT((int)img->height, 20);
        YAMD_CHECK_INT((int)img->pixels[((size_t)3 * 10 + 1) * 4 + 3], 0);
        YAMD_CHECK_INT((int)img->pixels[((size_t)9 * 10 + 1) * 4 + 3], 255);
        YAMD_CHECK_INT((int)img->pixels[((size_t)12 * 10 + 1) * 4 + 3], 0);
        yamd_image_free(img);
    }
    /* A box with the picture's own ratio is just the scaled picture; zero
     * asks for the natural size; oversized boxes are refused. */
    img = yamd_svg_decode_fitted((const unsigned char *)k_svg, sizeof k_svg - 1, 80, 40);
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT((int)img->width, 80);
        YAMD_CHECK_INT((int)img->height, 40);
        YAMD_CHECK_INT((int)img->pixels[((size_t)20 * 80 + 4) * 4 + 3], 255);
        YAMD_CHECK_INT((int)img->pixels[((size_t)20 * 80 + 70) * 4 + 3], 0);
        yamd_image_free(img);
    }
    img = yamd_svg_decode_fitted((const unsigned char *)k_svg, sizeof k_svg - 1, 0, 0);
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT((int)img->width, 40);
        YAMD_CHECK_INT((int)img->height, 20);
        yamd_image_free(img);
    }
    YAMD_CHECK(yamd_svg_decode_fitted((const unsigned char *)k_bad, sizeof k_bad - 1, 10, 10) == NULL);
    YAMD_CHECK(yamd_svg_decode_fitted((const unsigned char *)k_svg, sizeof k_svg - 1, 4097, 10) == NULL);

    /* Refusals: broken markup, and a target past the dimension limit. */
    YAMD_CHECK(yamd_svg_decode_scaled((const unsigned char *)k_bad, sizeof k_bad - 1, 10, 10) == NULL);
    YAMD_CHECK(yamd_svg_decode_scaled((const unsigned char *)k_svg, sizeof k_svg - 1, 4097, 10) == NULL);
    img = yamd_svg_decode_scaled((const unsigned char *)k_svg, sizeof k_svg - 1, 0, 0);
    YAMD_CHECK(img != NULL);
    if (img) {
        YAMD_CHECK_INT((int)img->width, 40);
        YAMD_CHECK_INT((int)img->height, 20);
        yamd_image_free(img);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-IMG-001", "PNG 头部：探测只读 33 字节，三种压缩块给出同一幅像素", 4, case_image_probe },
    { "TC-IMG-002", "采样：五种行过滤器、位深 1/2/4/8/16、五种颜色类型与调色板透明度", 4,
      case_image_samples },
    { "TC-IMG-003", "隔行：Adam7 七个通道的像素与非隔行逐字节相同", 4, case_image_interlace },
    { "TC-IMG-004", "拒绝：坏过滤器、坏位深、缺调色板、坏校验和、截断", 4, case_image_errors },
    { "TC-IMG-005", "图片缓存：相对路径解析、本地 PNG 探测解码、远程只下一次并落地为本地缓存", 4,
      case_image_cache },
    { "TC-IMG-006", "更多图片格式：JPEG/GIF/BMP/TGA 头部尺寸与 RGBA 解码，远程 JPEG 同样落地缓存", 4,
      case_image_formats },
    { "TC-IMG-007", "WebP/AVIF/SVG：libwebp 解码 WebP、libavif+dav1d 解码 AVIF、resvg 渲染基本图形与路径、远程 SVG 缓存", 4,
      case_image_webp_avif_svg },
    { "TC-IMG-008", "SVG 直接栅格到目标尺寸：自然/缩小/放大、预乘面积平均不产生黑边、等比适配居中、超限与坏标记拒绝", 4,
      case_svg_scaled },
};

const yamd_test_suite yamd_suite_image = { "image", k_cases,
                                           (int)(sizeof k_cases / sizeof k_cases[0]) };
