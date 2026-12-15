#include "core/render.h"

#include "core/font.h"
#include "core/font_chain.h"
#include "core/glyph_cache.h"
#include "core/grapheme.h"
#include "core/raster.h"
#include "core/utf8.h"

#include <string.h>

/* The quote's left bar. Four points: wide enough to read as a rule at 100% and
 * still narrower than the 24-point indent the layout reserves for it, so the
 * bar never touches the text it marks. */
#define REN_QUOTE_BAR 4.0
/* Table and cell edges are one point, same as a thematic break. */
#define REN_LINE 1.0
/* Synthetic bold and italic. A face has no bold or oblique variant in this
 * chain (lookup is by coverage, not by style), so the look is made at the
 * composite: bold is the same glyph drawn once more a sixteenth of an em to
 * the right, italic is the same pixels sheared by 0.21 (about 12 degrees).
 * Neither changes the advance, so the boxes the layout measured stay exact. */
#define REN_BOLD_STROKE 0.0625
#define REN_ITALIC_SHEAR 0.21
/* Decoration rules: a strikethrough crosses the run a third of an em above the
 * baseline (through the body of the letters, below their tops); a link gets
 * its underline just below the baseline. Both are one point, in the run's own
 * ink, so a link's rule takes the link colour and a struck word keeps its ink. */
#define REN_STRIKE_OFFSET 0.30
#define REN_UNDERLINE_OFFSET 1.0

typedef struct render_ctx {
    const yamd_theme *theme;
    const yamd_font_chain *fonts;
    const yamd_render_options *options;
    yamd_canvas *canvas;
    double scale;
    /* Canvas row 0 is document y = origin_y: the same number the clip uses, so
     * "visible" and "where it lands" cannot disagree. */
    double origin_y;
} render_ctx;

static int ren_visible(const render_ctx *ctx, double top, double height) {
    double origin = ctx->options->origin_y;
    if (ctx->options->viewport <= 0.0) return 1;
    return top + height > origin && top < origin + ctx->options->viewport;
}

static void ren_fill(const render_ctx *ctx, double x, double y, double w, double h,
                     yamd_rgba color) {
    if (color.a == 0) return;
    yamd_canvas_fill(ctx->canvas, x * ctx->scale, (y - ctx->origin_y) * ctx->scale,
                     w * ctx->scale, h * ctx->scale, color);
}

/* One run of text: the pen walks the same per-character advance the layout
 * summed, and each glyph is rasterized at `size * scale` and placed so its
 * origin lands on the pen and the baseline. A cluster is drawn once, from its
 * base character, because that is the advance the layout charged for it - drawing
 * the combining marks separately would shift the rest of the line to the right
 * of the boxes that were already measured. */
/* The part of [sel_start, sel_end) that falls inside this run, as byte offsets
 * into the run's own text. A run whose source range is as long as its text (no
 * folded escape or entity) maps byte for byte; a run that folded something maps
 * proportionally, which is the same bound the caret's own placement documents. */
static void ren_run_selection(const render_ctx *ctx, const yamd_box *run, size_t len, size_t *ts,
                              size_t *te) {
    size_t src_len;
    *ts = 0;
    *te = 0;
    if (ctx->options->sel_end <= ctx->options->sel_start) return;
    if (run->src_end <= run->src_start) return;
    if (ctx->options->sel_start >= run->src_end || ctx->options->sel_end <= run->src_start) return;
    src_len = run->src_end - run->src_start;
    if (src_len == len) {
        size_t a = ctx->options->sel_start > run->src_start ? ctx->options->sel_start - run->src_start : 0;
        size_t b = ctx->options->sel_end < run->src_end ? ctx->options->sel_end - run->src_start : len;
        *ts = a;
        *te = b;
        return;
    }
    {
        size_t a = ctx->options->sel_start > run->src_start ? ctx->options->sel_start - run->src_start : 0;
        size_t b = ctx->options->sel_end < run->src_end ? ctx->options->sel_end - run->src_start : src_len;
        *ts = a * len / src_len;
        *te = b * len / src_len;
        if (*te > len) *te = len;
    }
}

/* The selection background, painted before any ink of the run reaches the
 * canvas. It walks the same grapheme advances as the glyph loop below so a bar
 * starts and ends exactly at the selected glyphs; adjacent selected glyphs
 * become one bar, not one per character. It has to be a separate pass: filling
 * a span when the walk leaves it would paint over the glyphs drawn while the
 * walk was inside it. */
static void ren_fill_selection(render_ctx *ctx, const yamd_box *run, double ax, double ay,
                               size_t len, size_t ts, size_t te, yamd_rgba sel) {
    const char *text = run->text;
    double size = run->size > 0.0 ? run->size : run->h;
    double pen = ax, span_x = 0.0;
    size_t at = 0;
    int in_span = 0;

    while (at < len) {
        uint32_t cp = 0;
        int bytes = yamd_utf8_decode(text, len, at, &cp);
        size_t next;
        int picked;
        if (bytes <= 0) bytes = 1;
        next = yamd_grapheme_next(text, len, at);
        if (next <= at) next = at + (size_t)bytes;
        picked = at < te && next > ts;
        if (picked && !in_span) {
            in_span = 1;
            span_x = pen;
        } else if (!picked && in_span) {
            ren_fill(ctx, span_x, ay, pen - span_x, run->h, sel);
            in_span = 0;
        }
        pen += yamd_font_char_advance(ctx->fonts, cp, run->style, size);
        at = next;
    }
    if (in_span) ren_fill(ctx, span_x, ay, pen - span_x, run->h, sel);
}

/* Draws the run's glyphs and returns where the pen ended. */
static double ren_draw_glyphs(render_ctx *ctx, const yamd_box *run, double ax,
                              double baseline, double size, yamd_rgba ink) {
    const char *text = run->text;
    size_t len = strlen(text), at = 0;
    double pen = ax;

    while (at < len) {
        uint32_t cp = 0;
        int bytes = yamd_utf8_decode(text, len, at, &cp);
        size_t next;
        const yamd_face *face = NULL;
        uint32_t gid = 0;

        if (bytes <= 0) bytes = 1;
        next = yamd_grapheme_next(text, len, at);
        if (next <= at) next = at + (size_t)bytes;
        {
            const yamd_bitmap *bmp = NULL;
            yamd_bitmap coverage;
            double ox = 0.0, oy = 0.0;
            int owned = 0;
            if (ctx->options->glyph_cache) {
                /* Cached: the outline is read once per (face, glyph, size), and
                 * the code point to face/glyph walk is memoized in the cache
                 * too. A miss hands out the cache's own bitmap, which the
                 * canvas reads from and nobody frees; NULL means the glyph has
                 * no ink (or no face covers it). */
                yamd_glyph_slot slot;
                if (yamd_glyph_cache_get_char(ctx->options->glyph_cache, ctx->fonts, cp,
                                              size * ctx->scale, 1, &slot) == 0 &&
                    slot.bitmap) {
                    bmp = slot.bitmap;
                    ox = slot.origin_x;
                    oy = slot.origin_y;
                }
            } else if (ctx->fonts && yamd_font_chain_lookup(ctx->fonts, cp, &face, &gid) == 0 &&
                       face &&
                       yamd_raster_glyph(face, gid, size * ctx->scale, 1, &coverage, &ox, &oy) == 0) {
                bmp = &coverage;
                owned = 1;
            }
            if (bmp) {
                double gx = pen * ctx->scale - ox;
                double gy = (baseline - ctx->origin_y) * ctx->scale - oy;
                double shear = (run->style & YAMD_FONT_ITALIC) ? REN_ITALIC_SHEAR : 0.0;
                double bold = (run->style & YAMD_FONT_BOLD) ? REN_BOLD_STROKE * size * ctx->scale : 0.0;
                yamd_canvas_glyph_sheared(ctx->canvas, bmp, gx, gy, ink, shear, oy);
                if (bold > 0.0)
                    yamd_canvas_glyph_sheared(ctx->canvas, bmp, gx + bold, gy, ink, shear, oy);
                if (owned) yamd_bitmap_free(&coverage);
            }
        }
        pen += yamd_font_char_advance(ctx->fonts, cp, run->style, size);
        at = next;
    }
    return pen;
}

static void ren_run_text(render_ctx *ctx, const yamd_box *run, double ax, double ay,
                         yamd_theme_place place) {
    const char *text = run->text;
    size_t len, ts = 0, te = 0;
    double pen;
    double size = run->size > 0.0 ? run->size : run->h;
    double baseline = ay + run->baseline;
    yamd_rgba ink = yamd_theme_foreground(ctx->theme, run, place);
    yamd_rgba sel = yamd_theme_color(ctx->theme, YAMD_THEME_SELECTION_BACKGROUND);

    if (!text || size <= 0.0) return;
    len = strlen(text);
    ren_run_selection(ctx, run, len, &ts, &te);
    /* The highlight goes down first, then the glyphs on top of it. */
    if (te > ts) ren_fill_selection(ctx, run, ax, ay, len, ts, te, sel);
    pen = ren_draw_glyphs(ctx, run, ax, baseline, size, ink);
    if (pen > ax) {
        double w = pen - ax;
        if (run->style & YAMD_FONT_STRIKE)
            ren_fill(ctx, ax, baseline - size * REN_STRIKE_OFFSET, w, REN_LINE, ink);
        if (run->style & YAMD_FONT_LINK)
            ren_fill(ctx, ax, baseline + REN_UNDERLINE_OFFSET, w, REN_LINE, ink);
    }
}

static void ren_image(render_ctx *ctx, const yamd_box *box, double ax, double ay,
                      yamd_theme_place place) {
    const unsigned char *rgba = NULL;
    int width = 0;
    int height = 0;
    int have = 0;

    if (ctx->options->image_pixels && box->text &&
        ctx->options->image_pixels(ctx->options->image_ctx, box->text, strlen(box->text), &rgba,
                                   &width, &height) == 0 &&
        rgba)
        have = 1;
    if (!have) {
        /* No pixels (a remote badge, a missing file, an offline run): show the
         * alt-text label the layout kept for it, as a small tinted pill. */
        if (box->alt && box->alt[0]) {
            yamd_box run;
            double size = box->size > 0.0 ? box->size : 16.0;
            yamd_rgba bg = yamd_theme_color(ctx->theme, YAMD_THEME_INLINE_CODE_BACKGROUND);
            ren_fill(ctx, ax, ay, box->w, box->h, bg);
            memset(&run, 0, sizeof run);
            run.type = YAMD_BOX_RUN;
            run.text = box->alt;
            run.h = size;
            run.size = size;
            run.baseline = size * 0.8;
            ren_run_text(ctx, &run, ax + 6.0, ay + (box->h - size) / 2.0, place);
        }
        return;
    }
    yamd_canvas_image(ctx->canvas, rgba, width, height, ax * ctx->scale,
                      (ay - ctx->origin_y) * ctx->scale, box->w * ctx->scale,
                      box->h * ctx->scale);
}

/* A task item's checkbox: a bordered square with an inner mark when done.
 * The box is one em square; the square is inset so the click target and the
 * ink are not the same edge. */
static void ren_checkbox(render_ctx *ctx, const yamd_box *box, double ax, double ay) {
    double size = box->w < box->h ? box->w : box->h;
    double pad, x, y, s, t = 1.0, inner;
    yamd_rgba border, mark;

    if (!(size > 4.0)) return;
    pad = size * 0.12;
    x = ax + pad;
    y = ay + pad;
    s = size - 2.0 * pad;
    border = yamd_theme_color(ctx->theme, YAMD_THEME_TEXT_MUTED);
    ren_fill(ctx, x, y, s, t, border);
    ren_fill(ctx, x, y + s - t, s, t, border);
    ren_fill(ctx, x, y, t, s, border);
    ren_fill(ctx, x + s - t, y, t, s, border);
    if (box->checked) {
        mark = yamd_theme_color(ctx->theme, YAMD_THEME_TEXT);
        inner = s * 0.5;
        ren_fill(ctx, x + (s - inner) / 2.0, y + (s - inner) / 2.0, inner, inner, mark);
    }
}

/* A surface the block owns. Only the three that mean something as a rectangle
 * are painted here; everything else shows the page.
 *
 * `avail` is the right edge of the container, in the same coordinates as `ax`:
 * a code block's own width is its longest line (it never wraps), so painting
 * only that would leave a short block with a short background patch. The
 * surface spans the block's column instead - the box still decides where the
 * patch starts and how tall it is. */
static void ren_block_surface(render_ctx *ctx, const yamd_box *box, double ax, double ay,
                              double avail, yamd_theme_place place) {
    switch (box->role) {
    case YAMD_BOX_ROLE_CODE:
    case YAMD_BOX_ROLE_TABLE_HEAD:
        ren_fill(ctx, ax, ay, avail - ax, box->h,
                 yamd_theme_background(ctx->theme, box, place));
        break;
    case YAMD_BOX_ROLE_QUOTE:
        ren_fill(ctx, ax, ay, REN_QUOTE_BAR, box->h,
                 yamd_theme_color(ctx->theme, YAMD_THEME_QUOTE_BAR));
        break;
    case YAMD_BOX_ROLE_RULE:
        ren_fill(ctx, ax, ay, box->w, box->h, yamd_theme_color(ctx->theme, YAMD_THEME_RULE));
        break;
    case YAMD_BOX_ROLE_TABLE_CELL: {
        /* The right and bottom edges, drawn inside the cell: a grid line belongs
         * to the cell that ends at it, so every interior line is painted once. */
        yamd_rgba border = yamd_theme_color(ctx->theme, YAMD_THEME_TABLE_BORDER);
        ren_fill(ctx, ax + box->w - REN_LINE, ay, REN_LINE, box->h, border);
        ren_fill(ctx, ax, ay + box->h - REN_LINE, box->w, REN_LINE, border);
        break;
    }
    default:
        break;
    }
}

static void ren_walk(render_ctx *ctx, const yamd_box *box, double ox, double oy,
                     yamd_theme_place place, double avail) {
    const yamd_box *child;
    double ax, ay;
    yamd_theme_place inner;

    if (!box) return;
    ax = ox + box->x;
    ay = oy + box->y;
    if (!ren_visible(ctx, ay, box->h)) return;
    inner = yamd_theme_place_child(place, box);

    ren_block_surface(ctx, box, ax, ay, avail, place);

    if (box->type == YAMD_BOX_RUN) {
        yamd_rgba surface = yamd_theme_background(ctx->theme, box, inner);
        if (surface.a != 0) ren_fill(ctx, ax, ay, box->w, box->h, surface);
        if (ctx->options->draw_text) ren_run_text(ctx, box, ax, ay, inner);
    } else if (box->type == YAMD_BOX_IMAGE) {
        ren_image(ctx, box, ax, ay, inner);
    } else if (box->type == YAMD_BOX_CHECKBOX) {
        ren_checkbox(ctx, box, ax, ay);
    }

    /* The container's right edge, in `box`'s own coordinates: a child's surface
     * may reach it but not past it. */
    for (child = box->first_child; child; child = child->next) {
        ren_walk(ctx, child, ax, ay, inner, avail - box->x);
    }
}

void yamd_render_options_init(yamd_render_options *options) {
    if (!options) return;
    memset(options, 0, sizeof *options);
    options->scale = 1.0;
    options->draw_text = 1;
}

int yamd_render_fill_page(const yamd_theme *theme, yamd_canvas *canvas) {
    if (!theme || !canvas || !canvas->pixels) return -1;
    /* The page is a replacement, not a layer: whatever was on the canvas is not
     * this document. */
    yamd_canvas_clear(canvas, yamd_theme_color(theme, YAMD_THEME_BACKGROUND));
    return 0;
}

int yamd_render_block(const yamd_theme *theme, const yamd_box *box, double x, double y,
                      const struct yamd_font_chain *fonts, const yamd_render_options *options,
                      yamd_canvas *canvas) {
    render_ctx ctx;
    yamd_render_options defaults;

    if (!theme || !box || !canvas || !canvas->pixels) return -1;
    if (!options) {
        yamd_render_options_init(&defaults);
        options = &defaults;
    }
    if (options->scale <= 0.0) return -1;
    ctx.theme = theme;
    ctx.fonts = fonts;
    ctx.options = options;
    ctx.canvas = canvas;
    ctx.scale = options->scale;
    ctx.origin_y = options->origin_y;
    /* `x` and `y` are the block's top-left in document points, and they replace
     * the box's own: a lazy index hands out blocks one at a time with their
     * document top already written into `box->y` (TC-LAY-010 pins that), so
     * adding the two would move the block twice. Subtracting first makes the
     * parameters absolute, which is what a caller can reason about. */
    /* `options->width` is the content width, so the right edge the surfaces may
     * reach is `x` plus it, not the width itself: a block drawn at the page
     * margin would otherwise paint its background back to the margin. */
    ren_walk(&ctx, box, x - box->x, y - box->y, YAMD_PLACE_BODY,
             x + (options->width > 0.0 ? options->width : box->w));
    return 0;
}

int yamd_render_draw(const yamd_theme *theme, const yamd_box *column,
                     const struct yamd_font_chain *fonts, const yamd_render_options *options,
                     yamd_canvas *canvas) {
    yamd_render_options defaults;

    if (!theme || !column || !canvas || !canvas->pixels) return -1;
    if (!options) {
        yamd_render_options_init(&defaults);
        options = &defaults;
    }
    if (options->scale <= 0.0) return -1;
    if (yamd_render_fill_page(theme, canvas) != 0) return -1;
    return yamd_render_block(theme, column, 0.0, 0.0, fonts, options, canvas);
}
