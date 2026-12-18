/* Inline SVG for formulas and diagrams in HTML export (FR-IO-002).
 *
 * The box trees come from the same math and diagram layout kernels the screen,
 * image and PDF paths use, so the SVG has the same geometry as the reading
 * view. Colours use `currentColor` and opacity so the exported page's CSS
 * controls light and dark appearance without baking theme values into the
 * markup. */
#ifndef YAMD_CORE_VISUAL_SVG_H
#define YAMD_CORE_VISUAL_SVG_H

#include "core/display.h"
#include "core/md.h"
#include "core/theme.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Appends an <svg class="math"> for a laid-out math root box. `theme` supplies
 * the exact token colours; NULL uses the built-in light theme. */
void yamd_svg_render_math(const yamd_box *root, yamd_md_buf *out, const yamd_theme *theme);

/* Appends an <svg class="diagram"> for a laid-out diagram canvas box. */
void yamd_svg_render_diagram(const yamd_box *canvas, yamd_md_buf *out,
                             const yamd_theme *theme);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_CORE_VISUAL_SVG_H */
