/* Glyph rasterization (docs/06 §6.5.4, TC-LAY-003).
 *
 * Coverage, not colour: the output is one byte per pixel saying how much of it
 * the outline covers. A renderer multiplies that by the text colour and
 * composites it; a test compares it against a pattern. Keeping colour out means
 * the rasterizer has no opinion about themes, and a theme change cannot move a
 * pixel.
 *
 * The fill rule is nonzero winding, which is what TrueType requires: a
 * counter-clockwise inner contour punches a hole in a clockwise outer one. A
 * hole is therefore the same thing as a second contour with the opposite
 * direction, and nothing here needs to know that counters exist.
 *
 * Sampling is fixed at 4x4 per pixel. Fixed, not adaptive: the output has to be
 * the same on every machine and in every build, and an adaptive subdivision
 * would make the result depend on a floating-point comparison. At 4x4 an
 * axis-aligned edge that lands on a pixel boundary gives exactly 0 or 255, and
 * a diagonal edge gives a quarter-step ramp - which is all a test needs to tell
 * "inside" from "outside" from "edge".
 */
#ifndef YAMD_CORE_RASTER_H
#define YAMD_CORE_RASTER_H

#include <stddef.h>

#include "core/font_file.h"

typedef struct yamd_bitmap {
    int width;
    int height;
    unsigned char *pixels; /* row-major, one byte of coverage per pixel, 0..255 */
} yamd_bitmap;

void yamd_bitmap_free(yamd_bitmap *bitmap);

/* Rasterizes one glyph. `px_per_em` is the em square in pixels (a 16-point face
 * at 96 dpi is 21.3); `pad` adds that many empty pixels on every side, which is
 * where a caller's antialiasing has room to spill. The bitmap is exactly the
 * glyph's bounding box plus the padding, so its size does not depend on the
 * advance - a caller places it by the pen position.
 *
 * Returns 0 when the bitmap holds a glyph, 1 when there is nothing to draw (a
 * space, a face without outlines), -1 on allocation failure. On 1 and -1 the
 * bitmap is left empty.
 *
 * `origin_x`/`origin_y` (both optional) receive the pen position inside the
 * bitmap: the glyph origin is the baseline at x = 0 in font units, which is not
 * the bounding box, and a caller that ignores this will draw every glyph shifted
 * by its left side bearing. */
int yamd_raster_glyph(const yamd_face *face, uint32_t gid, double px_per_em, int pad,
                      yamd_bitmap *bitmap, double *origin_x, double *origin_y);

/* Copies `src` into `dst` at (x, y), taking the maximum of the two coverages.
 * A glyph's antialiased edge and its neighbour's overlap by design; summing
 * would darken the seam, so the composite is a maximum. Returns 0, or -1 when
 * `src` does not fit - a caller that draws outside its canvas has a layout bug
 * and should hear about it rather than get a clipped image. */
int yamd_bitmap_blit_max(yamd_bitmap *dst, const yamd_bitmap *src, int x, int y);

/* The coverage at (x, y), 0 outside the bitmap. For assertions. */
unsigned yamd_bitmap_at(const yamd_bitmap *bitmap, int x, int y);

#endif /* YAMD_CORE_RASTER_H */
