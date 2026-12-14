/* A synthetic TrueType face, built byte by byte, for the font chain tests
 * (docs/06 §6.5.4, TC-LAY-003).
 *
 * The repository ships no font file. A real one would drag a licence into the
 * tree and make the expected pixels depend on someone else's outlines; a
 * generated face is a few kilobytes of arithmetic, its outlines are polygons
 * whose coverage is exact, and every expected number in the test can be
 * computed from the numbers below.
 *
 * The face is deliberately boring:
 *
 *   units per em   1024, ascent 800, descent 200, no line gap
 *   glyph 0        .notdef, no outline
 *   shapes         a filled square [128, 896] squared, the same square with a
 *                  hole [384, 640], and a triangle, all on integer coordinates
 *                  that land on pixel edges when one em is 16 pixels
 *
 * "Lands on pixel edges" is the point: at 16 pixels per em one font unit is
 * 1/64 pixel, so 128 and 896 are pixel boundaries (2 and 14) and the coverage
 * of every pixel is exactly 0 or 255. A snapshot can therefore assert values,
 * not tolerances, and an off-by-one in the rasterizer shows up as a wrong
 * number instead of a grey pixel nobody looks at.
 */
#ifndef YAMD_TESTS_FONT_FIXTURE_H
#define YAMD_TESTS_FONT_FIXTURE_H

#include <stddef.h>
#include <stdint.h>

typedef enum font_fixture_shape {
    FONT_FIXTURE_EMPTY = 0, /* no outline, like a space */
    FONT_FIXTURE_BOX = 1,   /* one square contour, clockwise */
    FONT_FIXTURE_HOLE = 2,  /* the square plus a counter-clockwise inner one */
    FONT_FIXTURE_TRIANGLE = 3,
    /* The same square as BOX, wound the other way. TrueType fills by nonzero
     * winding, so the direction of a single contour must not matter - and a
     * fill rule that asks "is the winding positive" would leave this one blank
     * while filling BOX. */
    FONT_FIXTURE_BOX_CCW = 4
} font_fixture_shape;

typedef struct font_fixture_glyph {
    uint32_t cp;    /* code point mapped to this glyph; 0 maps none (.notdef) */
    int advance;    /* advance width, font units */
    int shape;      /* font_fixture_shape */
} font_fixture_glyph;

/* Builds a face into `*out` (the caller frees it). `glyphs[0]` is .notdef and
 * the glyph index is the array index, so `glyphs[i].cp` maps code point to i.
 *
 * `bmp_only` leaves out the format 12 cmap subtable: the face then cannot
 * address the supplementary planes, which is how a real old font behaves and
 * what the "no emoji in this face" half of the test needs. Returns 0 on
 * success, -1 when the allocation fails. */
int font_fixture_build(const char *family, const font_fixture_glyph *glyphs, int count,
                       int bmp_only, unsigned char **out, size_t *out_len);

/* The face the tests use for Latin text: 'A' a square, 'B' a square with a
 * hole, 'C' a triangle, 'D' a narrow advance (256 against 512) so a run's width
 * cannot be guessed from its glyph count. Defined in font_fixture.c: a `static`
 * array in a header earns an unused-variable warning in every translation unit
 * that includes it and does not measure anything. */
extern const font_fixture_glyph font_fixture_latin_glyphs[];
extern const int font_fixture_latin_count;

#endif /* YAMD_TESTS_FONT_FIXTURE_H */
