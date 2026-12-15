/* A pixel buffer the renderer paints into (docs/04 §4.4.5, docs/06 §6.5.4).
 *
 * One format: RGBA8, straight alpha, top row first. Everything upstream already
 * speaks it - `raster` gives coverage bytes, `png` gives RGBA8, `theme` gives
 * RGBA - so this is the one place where those three meet, and the only place
 * that knows how to composite them.
 *
 * Straight, not premultiplied: a theme token carries an alpha the author wrote
 * (a translucent selection, say), and premultiplying at every fill would make
 * the canvas's own contents disagree with the tokens that produced them.
 *
 * Rectangle edges are rounded to whole pixels, outward at the far edge (a
 * 25.6-point block paints 26 rows) and to nearest at the near edge. That is a
 * deliberate simplification for the first slice: sub-pixel coverage on block
 * surfaces would make every edge a grey band whose exact value depends on the
 * scale, and nothing above this module has a use for it yet. A one-point rule
 * therefore always paints one row, which is what a test can assert.
 */
#ifndef YAMD_CORE_CANVAS_H
#define YAMD_CORE_CANVAS_H

#include "core/raster.h"
#include "core/theme.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct yamd_canvas {
    int width;
    int height;
    unsigned char *pixels; /* width * height * 4, RGBA, straight alpha */
} yamd_canvas;

/* Allocates and clears to transparent black. Returns 0 on success, -1 when the
 * size is not positive or the allocation fails; on failure the canvas is empty
 * and `yamd_canvas_free` is still safe to call. */
int yamd_canvas_init(yamd_canvas *canvas, int width, int height);
void yamd_canvas_free(yamd_canvas *canvas);

/* Fills the whole canvas, ignoring alpha: a background is a replacement, not a
 * layer. Anything that wants to composite goes through `fill`. */
void yamd_canvas_clear(yamd_canvas *canvas, yamd_rgba color);

/* Source-over fill of a rectangle in pixels. A non-positive size paints
 * nothing. A NULL canvas paints nothing. */
void yamd_canvas_fill(yamd_canvas *canvas, double x, double y, double w, double h, yamd_rgba color);

/* Composites one coverage bitmap at (x, y): each pixel is `color` weighted by
 * its coverage, source-over. The bitmap's top-left lands at the rounded (x, y);
 * the caller computes that from the glyph origin and the pen position. */
void yamd_canvas_glyph(yamd_canvas *canvas, const yamd_bitmap *coverage, double x, double y,
                       yamd_rgba color);

/* The same composite, with the bitmap sheared: each row is shifted right by
 * `shear * (baseline_row - row)` pixels, a row at the baseline staying put.
 * This is the synthetic oblique of a face that has no italic: the outline and
 * the advance stay the face's own, only the pixels lean. `baseline_row` is the
 * baseline's distance from the bitmap's top, which is the rasterizer's
 * `origin_y`. */
void yamd_canvas_glyph_sheared(yamd_canvas *canvas, const yamd_bitmap *coverage, double x, double y,
                               yamd_rgba color, double shear, double baseline_row);

/* Draws an RGBA8 image into a rectangle, nearest-neighbour. Returns -1 when the
 * arguments do not describe an image, 0 otherwise. A source pixel with alpha 0
 * leaves the canvas alone. */
int yamd_canvas_image(yamd_canvas *canvas, const unsigned char *rgba, int iw, int ih, double x,
                      double y, double w, double h);

/* The pixel at (x, y), or transparent black outside. For assertions. */
yamd_rgba yamd_canvas_at(const yamd_canvas *canvas, int x, int y);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_CORE_CANVAS_H */
