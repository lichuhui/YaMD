/* Drawing a laid-out document (docs/04 §4.4.5, docs/06 §6.5.4).
 *
 * Input: the box tree, a theme, the font chain the tree was measured with.
 * Output: pixels on a canvas. Three things meet here for the first time - the
 * rasterizer's coverage, the decoder's RGBA, the theme's tokens - and this
 * module's whole job is to multiply and composite them in the right order.
 *
 * **The order is the policy.** Page, then block surfaces, then lines, then
 * inline tints, then ink, then pictures. Anything painted later covers anything
 * earlier, so a code block's background cannot erase its own text, and a
 * picture cannot sit behind the paragraph that follows it.
 *
 * **Nothing here invents a geometry.** Every rectangle is a box's own
 * `x/y/w/h`; the text pen starts at the run's `x` and advances by the same
 * per-character metric the layout used. That is what makes the pixel snapshot
 * agree with the box snapshot: if the two disagreed anywhere, the text would
 * drift inside a line whose width the layout had already fixed.
 *
 * **The theme is the only source of colour.** Not one literal appears in this
 * file - every fill and every glyph goes through `yamd_theme_*`. TC-REN-001
 * checks the consequence: the same document under two themes puts its ink in
 * exactly the same pixels.
 */
#ifndef YAMD_CORE_RENDER_H
#define YAMD_CORE_RENDER_H

#include <stddef.h>

#include "core/canvas.h"
#include "core/display.h"
#include "core/theme.h"

#ifdef __cplusplus
extern "C" {
#endif

struct yamd_font_chain;
struct yamd_glyph_cache;

/* A misspelled source range (spell checking): every run whose source span
 * overlaps one gets a wavy underline under the overlapping glyphs. */
typedef struct yamd_spell_span {
    size_t start;
    size_t end;
} yamd_spell_span;

typedef struct yamd_render_options {
    /* Points to pixels. 1.0 keeps a 16-point em at 16 pixels, which is the
     * setting the glyph fixture draws exact coverage at. */
    double scale;
    /* The content width in points: the right edge a block's surface may reach.
     * It comes from the layout options, not from the column box - a column's
     * `w` is the widest block it holds, and a one-block document would then
     * paint its code background only as far as the code itself goes. `<= 0`
     * falls back to the column's own width. */
    double width;
    /* The visible band, in document points: blocks entirely above `origin_y` or
     * below `origin_y + viewport` are skipped. `viewport <= 0` draws everything.
     * Two numbers, not a window - the same reason core/lazy.h takes two. */
    double origin_y;
    double viewport;
    /* Text is skipped when false; a test that only looks at surfaces does not
     * need a face, and a reader with no font chain still gets its backgrounds. */
    int draw_text;
    /* Decoded pixels for an image, by the source string the box carries. Returns
     * 0 and fills both on success, non-zero when the picture is not available -
     * in which case nothing is drawn at all. No placeholder rectangle: a grey
     * box would be a fact about the image that is not true. */
    int (*image_pixels)(void *ctx, const char *src, size_t len, const unsigned char **rgba,
                        int *width, int *height);
    void *image_ctx;
    /* Rasterized glyphs, shared across frames (core/glyph_cache.h). Borrowed;
     * NULL reads the outline for every glyph of every frame, which is correct
     * and slow - a still picture does not care, a scrolling view does. */
    struct yamd_glyph_cache *glyph_cache;
    /* The selection in source bytes, [sel_start, sel_end); equal offsets mean
     * none. A run fills the covered glyph spans with the selection colour
     * before its ink - behind the text, because the token is opaque. */
    size_t sel_start;
    size_t sel_end;
    /* Misspelled word spans in source bytes, sorted by start. Borrowed; NULL
     * when spell checking is off. */
    const yamd_spell_span *spell_spans;
    size_t spell_count;
    /* In-document find matches in source bytes (docs/03 §3.9.8.2): painted
     * behind the glyphs before the selection so the current match (which is
     * selected) stands out from the other matches. */
    const struct yamd_text_span *match_spans;
    size_t match_count;
    /* Text ink strength 0..1 against page background (default 1.0); used by
     * focus mode to fade non-focused blocks without changing layout. */
    double text_opacity;
    /* The shell is drawing its own interactive language field and copy button
     * over the code block's header this frame, so the renderer leaves the
     * static label and copy glyph out and the two do not print on each other. */
    int hide_code_header;
} yamd_render_options;

/* scale 1, no clipping, text on, no images. */
void yamd_render_options_init(yamd_render_options *options);

/* Clears `canvas` to the theme's page colour. The page is a replacement, not a
 * layer: a view that scrolls must start each frame with this, or the previous
 * frame's text shows through. */
int yamd_render_fill_page(const yamd_theme *theme, yamd_canvas *canvas);

/* Paints one block with its top-left at (x, y) in document points, without
 * clearing the canvas. This is what a lazy index needs: it hands out blocks one
 * at a time with a document-space top, and there is no column box to wrap them
 * in. `options->origin_y` still applies - it is the scroll offset, and it is the
 * same number the visibility test uses. */
int yamd_render_block(const yamd_theme *theme, const yamd_box *box, double x, double y,
                      const struct yamd_font_chain *fonts, const yamd_render_options *options,
                      yamd_canvas *canvas);

/* Paints `column` (a YAMD_BOX_COLUMN from core/layout.h) onto `canvas`, clearing
 * it to the theme's page colour first. Returns 0 on success, -1 when the theme,
 * the column or the canvas is missing, or when the canvas has no pixels. */
int yamd_render_draw(const yamd_theme *theme, const yamd_box *column,
                     const struct yamd_font_chain *fonts, const yamd_render_options *options,
                     yamd_canvas *canvas);

#ifdef __cplusplus
}
#endif

#endif /* YAMD_CORE_RENDER_H */
