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

static const yamd_test_case k_cases[] = {
    { "TC-IMG-001", "PNG 头部：探测只读 33 字节，三种压缩块给出同一幅像素", 4, case_image_probe },
    { "TC-IMG-002", "采样：五种行过滤器、位深 1/2/4/8/16、五种颜色类型与调色板透明度", 4,
      case_image_samples },
    { "TC-IMG-003", "隔行：Adam7 七个通道的像素与非隔行逐字节相同", 4, case_image_interlace },
    { "TC-IMG-004", "拒绝：坏过滤器、坏位深、缺调色板、坏校验和、截断", 4, case_image_errors },
};

const yamd_test_suite yamd_suite_image = { "image", k_cases,
                                           (int)(sizeof k_cases / sizeof k_cases[0]) };
