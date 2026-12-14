/* Synthetic PNGs for the decoder tests (docs/06 §6.5.4 TC-LAY-008).
 *
 * No image file goes into the tree, for the same reason no font does: a
 * fixture's expected pixels must not depend on an encoder someone else wrote,
 * and every byte here is small enough to reason about.
 *
 * The generator exists to make the decoder's awkward paths reachable, not just
 * its happy one. Three zlib framings, because a decoder that only ever meets
 * stored blocks is a decoder whose Huffman tables were never exercised:
 *
 *   STORED   - no compression, any data.
 *   FIXED    - the fixed code, literals only, for data drawn from a tiny alphabet.
 *   DYNAMIC  - a real dynamic block whose code-length table uses 17 and 18, so
 *              the run-length part of the format is decoded and not skipped.
 */
#ifndef YAMD_TESTS_PNG_FIXTURE_H
#define YAMD_TESTS_PNG_FIXTURE_H

#include <stddef.h>
#include <stdint.h>

typedef enum png_fixture_zip {
    PNG_FIXTURE_ZIP_STORED = 0,
    PNG_FIXTURE_ZIP_FIXED,
    PNG_FIXTURE_ZIP_DYNAMIC
} png_fixture_zip;

/* Applies one filter per row to raw scanlines (no filter bytes), producing the
 * buffer a PNG's IDAT decompresses to. Filtering is where a decoder bug hides
 * most easily - `Sub` and `Paeth` are one index apart - so the fixture can write
 * all five, and the test compares against the bytes it started from. */
unsigned char *png_fixture_filter(const unsigned char *rows, size_t rowbytes, uint32_t height,
                                  size_t bpp, const int *filters, size_t *out_len);

/* Builds a whole file. `filtered` comes from png_fixture_filter. Palette and
 * alpha may be NULL. FIXED and DYNAMIC require every byte of `filtered` to be
 * one of 'B', 'G', 'R' (a 4xN grayscale image of three tones), since their
 * tables only carry those symbols; anything else is a fixture bug, not a
 * decoder case, and the generator returns NULL rather than emit a stream the
 * decoder would rightly reject. */
unsigned char *png_fixture_build(uint32_t width, uint32_t height, int bit_depth, int color_type,
                                 int interlaced, const unsigned char *filtered, size_t filtered_len,
                                 int palette_entries, const unsigned char *palette, int alpha_entries,
                                 const unsigned char *alpha, png_fixture_zip zip, size_t *out_len);

/* A file with an IHDR and an IEND and nothing between. It says how big the image
 * is and contains no image, which is exactly the state a layout has to handle:
 * the size is known, the pixels are not. */
unsigned char *png_fixture_header_only(uint32_t width, uint32_t height, int bit_depth, int color_type,
                                       size_t *out_len);

#endif /* YAMD_TESTS_PNG_FIXTURE_H */
