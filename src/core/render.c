#include "core/render.h"

#include "core/diag.h"
#include "core/font.h"
#include "core/layout.h"
#include "core/font_chain.h"
#include "core/glyph_cache.h"
#include "core/grapheme.h"
#include "core/raster.h"
#include "core/utf8.h"
#include "service/search.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/* The quote's accent bar is a small rounded pill inside the callout panel's
 * left gutter, so it never collides with the panel's rounded corners or the
 * text (whose left edge stays at LAY_QUOTE_INDENT = 24pt). */
#define REN_QUOTE_BAR 4.0
#define REN_QUOTE_BAR_INSET_X 10.0
#define REN_QUOTE_BAR_INSET_Y 10.0
#define REN_QUOTE_RADIUS 8.0
/* Tables draw as one rounded card with horizontal row hairlines only. */
#define REN_TABLE_RADIUS 8.0
/* Table edges are one point, same as a thematic break. */
#define REN_LINE 1.0
/* Synthetic bold and italic. A face has no bold or oblique variant in this
 * chain (lookup is by coverage, not by style), so the look is made at the
 * composite: bold is the same glyph drawn once more a sixteenth of an em to
 * the right, italic is the same pixels sheared by 0.21 (about 12 degrees).
 * Neither changes the advance, so the boxes the layout measured stay exact. */
#define REN_BOLD_STROKE 0.0625
#define REN_ITALIC_SHEAR 0.21
/* Decoration rules: a strikethrough crosses the run 0.3 em above the baseline;
 * an underline sits 2pt below it, and a link's underline drops to 0.15 em (at
 * least 2pt) so descenders like g/p/y never slice through the rule. */
#define REN_STRIKE_OFFSET 0.30
#define REN_UNDERLINE_OFFSET 2.0
#define REN_LINK_UNDERLINE_RATIO 0.15

typedef struct render_ctx {
    const yamd_theme *theme;
    const yamd_font_chain *fonts;
    const yamd_render_options *options;
    yamd_canvas *canvas;
    double scale;
    /* Canvas row 0 is document y = origin_y: the same number the clip uses, so
     * "visible" and "where it lands" cannot disagree. */
    double origin_y;
    /* Active right clip edge in canvas points for text and highlight fills
     * inside a code card (0 = no horizontal clip). */
    double clip_x1;
} render_ctx;

static int ren_visible(const render_ctx *ctx, double top, double height) {
    double origin = ctx->options->origin_y;
    if (ctx->options->viewport <= 0.0) return 1;
    return top + height > origin && top < origin + ctx->options->viewport;
}

static void ren_text_at(render_ctx *ctx, const char *text, double x, double baseline, double size,
                        yamd_rgba ink);

static void ren_fill(const render_ctx *ctx, double x, double y, double w, double h,
                     yamd_rgba color) {
    if (color.a == 0) return;
    if (ctx->clip_x1 > 0.0) {
        if (x >= ctx->clip_x1) return;
        if (x + w > ctx->clip_x1) w = ctx->clip_x1 - x;
        if (w <= 0.0) return;
    }
    yamd_canvas_fill(ctx->canvas, x * ctx->scale, (y - ctx->origin_y) * ctx->scale,
                     w * ctx->scale, h * ctx->scale, color);
}

/* Rounded rectangle with a separate radius per corner, filled row by row in
 * device pixels. The canvas only knows rectangles, so the curve is sampled as
 * the horizontal inset of each pixel row from the corner's circle. A radius of
 * 0 on a corner leaves it square (the code card's header only rounds its top). */
static void ren_fill_round_rect(const render_ctx *ctx, double x, double y, double w, double h,
                                double r_tl, double r_tr, double r_br, double r_bl,
                                yamd_rgba color) {
    int px0, py0, px1, py1, iy;
    double rtl, rtr, rbr, rbl;
    if (color.a == 0 || w <= 0.0 || h <= 0.0) return;
    px0 = (int)floor(x * ctx->scale + 0.5);
    py0 = (int)floor((y - ctx->origin_y) * ctx->scale + 0.5);
    px1 = (int)floor((x + w) * ctx->scale + 0.5);
    py1 = (int)floor((y + h - ctx->origin_y) * ctx->scale + 0.5);
    if (px1 <= px0 || py1 <= py0) return;
    rtl = r_tl * ctx->scale;
    rtr = r_tr * ctx->scale;
    rbr = r_br * ctx->scale;
    rbl = r_bl * ctx->scale;
    {
        double hw = (double)(px1 - px0) * 0.5, hh = (double)(py1 - py0) * 0.5;
        if (rtl > hh) rtl = hh;
        if (rtr > hh) rtr = hh;
        if (rbr > hh) rbr = hh;
        if (rbl > hh) rbl = hh;
        if (rtl > hw) { rtl = hw; rbl = rbl > hw ? hw : rbl; }
        if (rtr > hw) { rtr = hw; rbr = rbr > hw ? hw : rbr; }
        if (rbl > hw) rbl = hw;
        if (rbr > hw) rbr = hw;
    }
    for (iy = py0; iy < py1; iy++) {
        double ty = (double)iy - (double)py0 + 0.5;
        double by = (double)(py1 - 1 - iy) + 0.5;
        double left = 0.0, right = 0.0;
        int ix0, ix1;
        if (ty < rtl && rtl > 0.0) {
            double d = rtl - ty;
            double v = rtl - sqrt(rtl * rtl - d * d);
            if (v > left) left = v;
        }
        if (by < rbl && rbl > 0.0) {
            double d = rbl - by;
            double v = rbl - sqrt(rbl * rbl - d * d);
            if (v > left) left = v;
        }
        if (ty < rtr && rtr > 0.0) {
            double d = rtr - ty;
            double v = rtr - sqrt(rtr * rtr - d * d);
            if (v > right) right = v;
        }
        if (by < rbr && rbr > 0.0) {
            double d = rbr - by;
            double v = rbr - sqrt(rbr * rbr - d * d);
            if (v > right) right = v;
        }
        ix0 = px0 + (int)ceil(left);
        ix1 = px1 - (int)ceil(right);
        if (ix1 > ix0)
            yamd_canvas_fill(ctx->canvas, (double)ix0, (double)iy, (double)(ix1 - ix0), 1.0,
                             color);
    }
}

/* A straight stroke in document points, for header icons. Strokes are built
 * from small square stamps along the segment so a diagonal stays one weight at
 * fractional scales, instead of turning into a stack of rectangles. */
static void ren_stroke_line(const render_ctx *ctx, double x0, double y0, double x1, double y1,
                            double thick, yamd_rgba color) {
    double ax = x0 * ctx->scale, ay = (y0 - ctx->origin_y) * ctx->scale;
    double bx = x1 * ctx->scale, by = (y1 - ctx->origin_y) * ctx->scale;
    double dx = bx - ax, dy = by - ay;
    double len = fabs(dx) > fabs(dy) ? fabs(dx) : fabs(dy);
    double tpx = thick * ctx->scale;
    int steps, i;
    if (color.a == 0) return;
    if (tpx < 1.0) tpx = 1.0;
    steps = (int)ceil(len);
    if (steps < 1) steps = 1;
    for (i = 0; i <= steps; i++) {
        double t = (double)i / (double)steps;
        yamd_canvas_fill(ctx->canvas, ax + dx * t - tpx * 0.5, ay + dy * t - tpx * 0.5, tpx, tpx,
                         color);
    }
}

/* The `<>` code glyph of the CUI code block header: two chevrons, no slash. */
static void ren_code_icon(const render_ctx *ctx, double cx, double cy, double size,
                          yamd_rgba ink) {
    double w = size * 0.30, h = size * 0.22;
    ren_stroke_line(ctx, cx - w * 0.35, cy - h, cx - w * 1.25, cy, 1.25, ink);
    ren_stroke_line(ctx, cx - w * 1.25, cy, cx - w * 0.35, cy + h, 1.25, ink);
    ren_stroke_line(ctx, cx + w * 0.35, cy - h, cx + w * 1.25, cy, 1.25, ink);
    ren_stroke_line(ctx, cx + w * 1.25, cy, cx + w * 0.35, cy + h, 1.25, ink);
}

/* Two offset sheets: the copy glyph on the card header's right edge. The front
 * sheet's fill is the header colour so the back sheet's corner does not show
 * through it. */
static void ren_copy_icon(const render_ctx *ctx, double x, double y, double size,
                          yamd_rgba ink, yamd_rgba bg) {
    double sw = size * 0.58, sh = size * 0.70, t = 1.2;
    ren_fill_round_rect(ctx, x + size * 0.34, y, sw, sh, 1.5, 1.5, 1.5, 1.5, ink);
    ren_fill_round_rect(ctx, x + size * 0.34 + t, y + t, sw - 2 * t, sh - 2 * t, 0.8, 0.8, 0.8,
                        0.8, bg);
    ren_fill_round_rect(ctx, x, y + size * 0.26, sw, sh, 1.5, 1.5, 1.5, 1.5, ink);
    ren_fill_round_rect(ctx, x + t, y + size * 0.26 + t, sw - 2 * t, sh - 2 * t, 0.8, 0.8, 0.8,
                        0.8, bg);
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
static void ren_span_run_bytes(const yamd_box *run, size_t len, size_t s, size_t e,
                               size_t *ts, size_t *te) {
    size_t src_len;
    *ts = 0;
    *te = 0;
    if (e <= s || run->src_end <= run->src_start) return;
    if (s >= run->src_end || e <= run->src_start) return;
    src_len = run->src_end - run->src_start;
    if (src_len == len) {
        size_t a = s > run->src_start ? s - run->src_start : 0;
        size_t b = e < run->src_end ? e - run->src_start : len;
        *ts = a;
        *te = b;
        return;
    }
    {
        size_t a = s > run->src_start ? s - run->src_start : 0;
        size_t b = e < run->src_end ? e - run->src_start : src_len;
        *ts = a * len / src_len;
        *te = b * len / src_len;
        if (*te > len) *te = len;
    }
}

static void ren_run_selection(const render_ctx *ctx, const yamd_box *run, size_t len, size_t *ts,
                              size_t *te) {
    ren_span_run_bytes(run, len, ctx->options->sel_start, ctx->options->sel_end, ts, te);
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
        double adv;

        if (bytes <= 0) bytes = 1;
        next = yamd_grapheme_next(text, len, at);
        if (next <= at) next = at + (size_t)bytes;
        adv = yamd_font_char_advance(ctx->fonts, cp, run->style, size);
        /* Never paint a glyph that would cross the code card's inner right
         * edge: drop whole grapheme clusters so nothing touches the rim or
         * spills onto the page margin. */
        if (ctx->clip_x1 > 0.0 && pen + adv > ctx->clip_x1) break;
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
        pen += adv;
        at = next;
    }
    return pen;
}

static void ren_spell_wavy(render_ctx *ctx, double x, double w, double y, double scale,
                           yamd_rgba color) {
    double step = 2.0 * scale;
    double k;
    int up = 0;
    if (!(w > 0.0) || color.a == 0) return;
    for (k = 0.0; k < w; k += step) {
        double seg = w - k < step ? w - k : step;
        double ty = y + (up ? 0.0 : 1.2) * scale;
        ren_fill(ctx, x + k, ty, seg, 1.0 * scale, color);
        up = !up;
    }
}

/* Wavy underline under the parts of `run` whose source bytes are misspelled. */
static void ren_spell_underlines(render_ctx *ctx, const yamd_box *run, const char *text,
                                 size_t len, double ax, double baseline, double size,
                                 double scale) {
    size_t s;
    if (!ctx->options->spell_count || !ctx->options->spell_spans) return;
    if (run->src_end <= run->src_start) return;
    for (s = 0; s < ctx->options->spell_count; s++) {
        const yamd_spell_span *sp = &ctx->options->spell_spans[s];
        size_t rs, re, lo, hi;
        double x0, x1;
        if (sp->end <= run->src_start) continue;
        if (sp->start >= run->src_end) break;
        rs = sp->start > run->src_start ? sp->start - run->src_start : 0;
        re = sp->end < run->src_end ? sp->end - run->src_start : run->src_end - run->src_start;
        /* Source offsets and decoded run bytes agree on plain text; clamp
         * decoded entities or escapes to the run's own byte length. */
        lo = rs > len ? len : rs;
        hi = re > len ? len : re;
        if (hi <= lo) continue;
        if (!ctx->fonts) continue;
        x0 = ax + yamd_font_chain_advance_utf8(ctx->fonts, text, lo, size);
        x1 = ax + yamd_font_chain_advance_utf8(ctx->fonts, text, hi, size);
        ren_spell_wavy(ctx, x0, x1 - x0, baseline + size * 0.16, scale,
                       yamd_theme_color(ctx->theme, YAMD_THEME_SPELL_ERROR));
    }
}

static void ren_match_highlights(render_ctx *ctx, const yamd_box *run, double ax, double ay,
                                 size_t len) {
    size_t m;
    yamd_rgba bg;
    if (!ctx->options->match_count || !ctx->options->match_spans) return;
    if (run->src_end <= run->src_start) return;
    bg = yamd_theme_color(ctx->theme, YAMD_THEME_HIGHLIGHT_BACKGROUND);
    for (m = 0; m < ctx->options->match_count; m++) {
        const struct yamd_text_span *sp = &ctx->options->match_spans[m];
        size_t ts, te;
        if (sp->end <= run->src_start) continue;
        if (sp->start >= run->src_end) break;
        ren_span_run_bytes(run, len, sp->start, sp->end, &ts, &te);
        if (te > ts) ren_fill_selection(ctx, run, ax, ay, len, ts, te, bg);
    }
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
    /* The line-number gutter is laid out as a run with no source range; it is
     * chrome, not code, so it takes the muted ink instead of the code ink. */
    if (place == YAMD_PLACE_CODE && run->src_start == run->src_end && text && text[0] &&
        run->role != YAMD_BOX_ROLE_ERROR)
        ink = yamd_theme_color(ctx->theme, YAMD_THEME_TEXT_MUTED);

    if (!text || size <= 0.0) return;
    if (ctx->options->text_opacity < 0.999) {
        /* Focus mode: mix non-focused ink toward page background rather than
         * lowering alpha, so nothing shows through and layout never moves. */
        yamd_rgba page = yamd_theme_color(ctx->theme, YAMD_THEME_BACKGROUND);
        double op = ctx->options->text_opacity;
        ink.r = (unsigned char)((double)page.r + ((double)ink.r - (double)page.r) * op);
        ink.g = (unsigned char)((double)page.g + ((double)ink.g - (double)page.g) * op);
        ink.b = (unsigned char)((double)page.b + ((double)ink.b - (double)page.b) * op);
    }
    len = strlen(text);
    ren_run_selection(ctx, run, len, &ts, &te);
    /* The highlight goes down first, then the glyphs on top of it. Find
     * matches go down before the selection so the selected current match
     * reads in the selection colour over the match colour. */
    ren_match_highlights(ctx, run, ax, ay, len);
    if (te > ts) ren_fill_selection(ctx, run, ax, ay, len, ts, te, sel);
    pen = ren_draw_glyphs(ctx, run, ax, baseline, size, ink);
    if (pen > ax) {
        double w = pen - ax;
        if (run->style & YAMD_FONT_STRIKE)
            ren_fill(ctx, ax, baseline - size * REN_STRIKE_OFFSET, w, REN_LINE, ink);
        if (run->style & YAMD_FONT_LINK) {
            double off = size * REN_LINK_UNDERLINE_RATIO;
            if (off < REN_UNDERLINE_OFFSET) off = REN_UNDERLINE_OFFSET;
            ren_fill(ctx, ax, baseline + off, w, REN_LINE, ink);
        } else if (run->style & YAMD_FONT_UNDERLINE) {
            ren_fill(ctx, ax, baseline + REN_UNDERLINE_OFFSET, w, REN_LINE, ink);
        }
    }
    if (place != YAMD_PLACE_CODE)
        ren_spell_underlines(ctx, run, text, len, ax, baseline, size, ctx->scale);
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
            ren_fill_round_rect(ctx, ax, ay, box->w, box->h, 4.0, 4.0, 4.0, 4.0, bg);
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

/* Inline code and highlight backgrounds are drawn per run as rounded tints
 * over the run's own box, so adjacent text gets a soft pill shape without
 * changing line height or selection/crop geometry. */
static void ren_run_surface(render_ctx *ctx, const yamd_box *box, double ax, double ay,
                            yamd_theme_place place) {
    yamd_rgba surface = yamd_theme_background(ctx->theme, box, place);
    double ph = box->h;
    double r = 4.0;
    if (surface.a == 0) return;
    if ((box->style & YAMD_FONT_HIGHLIGHT) || ((box->style & YAMD_FONT_MONO) && place != YAMD_PLACE_CODE)) {
        if (box->style & YAMD_FONT_HIGHLIGHT) r = 3.0;
        if (r > ph * 0.35) r = ph * 0.35;
        ren_fill_round_rect(ctx, ax, ay, box->w, ph, r, r, r, r, surface);
    } else {
        ren_fill(ctx, ax, ay, box->w, box->h, surface);
    }
}

/* A task item's checkbox: a rounded square; checked state fills with the
 * theme's link accent and draws a crisp tick on top (white on dark accents,
 * near-black on bright accents). The box is one em square and its outer rim is
 * inset so the click target and the ink are not the same edge. */
static void ren_checkbox(render_ctx *ctx, const yamd_box *box, double ax, double ay) {
    double size = box->w < box->h ? box->w : box->h;
    double pad, x, y, s, t = 1.2, r;
    yamd_rgba rim;

    if (!(size > 4.0)) return;
    pad = size * 0.10;
    x = ax + pad;
    y = ay + pad;
    s = size - 2.0 * pad;
    r = s * 0.26;
    rim = box->checked ? yamd_theme_color(ctx->theme, YAMD_THEME_LINK)
                       : yamd_theme_color(ctx->theme, YAMD_THEME_TEXT_MUTED);
    ren_fill_round_rect(ctx, x, y, s, s, r, r, r, r, rim);
    if (!box->checked) {
        yamd_rgba bg = yamd_theme_color(ctx->theme, YAMD_THEME_BACKGROUND);
        double ri = r > t ? r - t : 1.0;
        ren_fill_round_rect(ctx, x + t, y + t, s - 2.0 * t, s - 2.0 * t, ri, ri, ri, ri, bg);
    } else {
        yamd_rgba tick;
        double th = s * 0.14;
        if (th < 1.5) th = 1.5;
        if (yamd_theme_luminance(rim) > 0.35) {
            tick.r = 13; tick.g = 17; tick.b = 23; tick.a = 255;
        } else {
            tick.r = 255; tick.g = 255; tick.b = 255; tick.a = 255;
        }
        ren_stroke_line(ctx, x + s * 0.23, y + s * 0.53, x + s * 0.43, y + s * 0.73, th, tick);
        ren_stroke_line(ctx, x + s * 0.43, y + s * 0.73, x + s * 0.78, y + s * 0.30, th, tick);
    }
}

/* A fenced code block, drawn after CUI's code-block component: a rounded,
 * bordered card on the code surface with a 40pt header row (code glyph, language
 * label, copy glyph) separated by a hairline from the padded code body. The
 * header's static label and copy glyph are omitted when the shell draws its
 * interactive controls over the same strip (options->hide_code_header). */
static void ren_code_block(render_ctx *ctx, const yamd_box *box, double ax, double ay,
                           double w, yamd_theme_place place) {
    yamd_rgba bg = yamd_theme_background(ctx->theme, box, place);
    yamd_rgba border = yamd_theme_color(ctx->theme, YAMD_THEME_CODE_BORDER);
    yamd_rgba header = yamd_theme_color(ctx->theme, YAMD_THEME_CODE_HEADER_BACKGROUND);
    yamd_rgba muted = yamd_theme_color(ctx->theme, YAMD_THEME_TEXT_MUTED);
    double h = box->h, r = YAMD_CODE_RADIUS;
    double header_h = YAMD_CODE_HEADER_HEIGHT;
    double inner_r, hh, top, cy;

    if (h < 4.0 || w < 4.0) return;
    /* The card's border is one point; the interior is the same shape inset by
     * one point, so the rounded rim reads at every scale. */
    ren_fill_round_rect(ctx, ax, ay, w, h, r, r, r, r, border);
    inner_r = r > 1.0 ? r - 1.0 : 0.0;
    if (h > 2.0)
        ren_fill_round_rect(ctx, ax + 1.0, ay + 1.0, w - 2.0, h - 2.0, inner_r, inner_r, inner_r,
                            inner_r, bg);
    if (h <= 2.0) return;

    /* Header strip: inner top corners follow the card, its bottom edge is the
     * divider at exactly the layout's header height. */
    top = ay + 1.0;
    hh = header_h - 1.0;
    if (hh > h - 2.0) hh = h - 2.0;
    if (hh > 0.0) {
        ren_fill_round_rect(ctx, ax + 1.0, top, w - 2.0, hh, inner_r, inner_r, 0.0, 0.0, header);
        cy = top + hh * 0.5;
    } else {
        cy = top;
    }
    if (header_h <= h - 1.0) ren_fill(ctx, ax + 1.0, ay + header_h, w - 2.0, 1.0, border);

    /* Leading code glyph + language label (CUI's header composition). When the
     * shell overlays its own interactive controls on this strip, it brings its
     * own icon and buttons, so the whole static set steps aside. */
    if (!ctx->options->hide_code_header) {
        const char *label = box->alt && box->alt[0] ? box->alt : "text";
        double fsize = YAMD_CODE_HEADER_FONT;
        double asc = ctx->fonts ? yamd_font_chain_ascent(ctx->fonts, fsize) : fsize * 0.8;
        double desc = ctx->fonts ? yamd_font_chain_descent(ctx->fonts, fsize) : fsize * 0.2;
        double baseline = cy - (asc + desc) * 0.5 + asc;
        ren_code_icon(ctx, ax + 14.0 + 7.0, cy, 14.0, muted);
        ren_text_at(ctx, label, ax + 36.0, baseline, fsize, muted);
        ren_copy_icon(ctx, ax + w - 14.0 - 16.0, cy - 8.0, 16.0, muted, header);
    }
}

/* Card width for a fenced code block: it always spans the column right edge
 * (`avail`) and never grows with an overlong line; its text and selection are
 * clipped to the inner right edge by ren_walk instead. */
static double ren_code_card_width(const yamd_box *box, double ax, double avail) {
    double w = avail - ax;
    if (!(w >= 4.0)) w = box->w;
    return w;
}

/* GitHub Alert header: a coloured icon badge and the canonical title, drawn in
 * the 26pt strip that layout reserves above the alert body. The icon is made
 * of canvas strokes and pills so it never depends on a glyph being present in
 * the UI font, and every kind has both a distinct accent and a distinct mark. */
static void ren_alert_header(render_ctx *ctx, const yamd_box *box, double ax, double ay) {
    int kind = box->admonition;
    yamd_rgba accent = yamd_theme_admonition_accent(ctx->theme, kind);
    yamd_rgba ink;
    const char *title = yamd_theme_admonition_title(kind);
    double s = YAMD_ALERT_ICON_SIZE;
    double ix = ax + YAMD_QUOTE_INDENT;
    double cy = ay + YAMD_QUOTE_PAD_Y + YAMD_ALERT_HEADER_HEIGHT * 0.5;
    double iy = cy - s * 0.5;
    double cx = ix + s * 0.5;
    double fsize = YAMD_ALERT_TITLE_FONT;
    double asc, desc, baseline, tx;

    if (yamd_theme_luminance(accent) > 0.35) {
        ink.r = 13; ink.g = 17; ink.b = 23; ink.a = 255;
    } else {
        ink.r = 255; ink.g = 255; ink.b = 255; ink.a = 255;
    }
    ren_fill_round_rect(ctx, ix, iy, s, s, 4.0, 4.0, 4.0, 4.0, accent);
    switch (kind) {
    case 2: /* Tip: check mark. */
        ren_stroke_line(ctx, cx - 3.0, cy + 0.2, cx - 0.8, cy + 2.4, 1.6, ink);
        ren_stroke_line(ctx, cx - 0.8, cy + 2.4, cx + 3.2, cy - 2.4, 1.6, ink);
        break;
    case 3: /* Important: exclamation mark in two solid pills. */
        ren_fill_round_rect(ctx, cx - 0.9, cy - 3.5, 1.8, 4.4, 0.9, 0.9, 0.9, 0.9, ink);
        ren_fill_round_rect(ctx, cx - 0.95, cy + 1.8, 1.9, 1.9, 0.95, 0.95, 0.95, 0.95, ink);
        break;
    case 4: /* Warning: triangle outline. */
        ren_stroke_line(ctx, cx, cy - 3.4, cx - 3.6, cy + 3.1, 1.4, ink);
        ren_stroke_line(ctx, cx - 3.6, cy + 3.1, cx + 3.6, cy + 3.1, 1.4, ink);
        ren_stroke_line(ctx, cx + 3.6, cy + 3.1, cx, cy - 3.4, 1.4, ink);
        break;
    case 5: /* Caution: cross. */
        ren_stroke_line(ctx, cx - 2.6, cy - 2.6, cx + 2.6, cy + 2.6, 1.6, ink);
        ren_stroke_line(ctx, cx - 2.6, cy + 2.6, cx + 2.6, cy - 2.6, 1.6, ink);
        break;
    default: /* Note: information "i". */
        ren_fill_round_rect(ctx, cx - 0.95, cy - 3.6, 1.9, 1.9, 0.95, 0.95, 0.95, 0.95, ink);
        ren_fill_round_rect(ctx, cx - 0.9, cy - 0.9, 1.8, 4.4, 0.9, 0.9, 0.9, 0.9, ink);
        break;
    }
    if (!ctx->options->draw_text || !title || !title[0]) return;
    tx = ix + s + 8.0;
    asc = ctx->fonts ? yamd_font_chain_ascent(ctx->fonts, fsize) : fsize * 0.8;
    desc = ctx->fonts ? yamd_font_chain_descent(ctx->fonts, fsize) : fsize * 0.2;
    baseline = cy - (asc + desc) * 0.5 + asc;
    {
        yamd_box run;
        memset(&run, 0, sizeof run);
        run.type = YAMD_BOX_RUN;
        run.text = (char *)title;
        run.size = fsize;
        run.h = fsize;
        run.style = YAMD_FONT_BOLD;
        (void)ren_draw_glyphs(ctx, &run, tx, baseline, fsize, accent);
    }
}

/* A surface the block owns. Only the three that mean something as a rectangle
 * are painted here; everything else shows the page.
 *
 * `avail` is the right edge of the container, in the same coordinates as `ax`:
 * a code block's own box width is its longest line (it never wraps), so painting
 * only that would leave a short block with a short background patch, and painting
 * `box->w` for an overlong line would push the card outside the configured body
 * width. The card therefore always spans the column width. */
static void ren_block_surface(render_ctx *ctx, const yamd_box *box, double ax, double ay,
                              double avail, yamd_theme_place place) {
    switch (box->role) {
    case YAMD_BOX_ROLE_CODE: {
        double w = ren_code_card_width(box, ax, avail);
        ren_code_block(ctx, box, ax, ay, w, place);
        break;
    }
    case YAMD_BOX_ROLE_TABLE: {
        /* Outer rounded card: 1pt border ring around a page-coloured interior.
         * Header, zebra rows and row hairlines are painted by the row and cell
         * boxes inside this interior, so nothing touches the rim. */
        double w = box->w > 0.0 ? box->w : (avail - ax);
        double r = REN_TABLE_RADIUS;
        if (w <= 2.0 || box->h <= 2.0) break;
        ren_fill_round_rect(ctx, ax, ay, w, box->h, r, r, r, r,
                            yamd_theme_color(ctx->theme, YAMD_THEME_TABLE_BORDER));
        ren_fill_round_rect(ctx, ax + 1.0, ay + 1.0, w - 2.0, box->h - 2.0,
                            r - 1.0, r - 1.0, r - 1.0, r - 1.0,
                            yamd_theme_color(ctx->theme, YAMD_THEME_BACKGROUND));
        break;
    }
    case YAMD_BOX_ROLE_TABLE_HEAD: {
        double w = box->w > 0.0 ? box->w : (avail - ax);
        double r = REN_TABLE_RADIUS - 1.0;
        ren_fill_round_rect(ctx, ax + 1.0, ay + 1.0, w - 2.0, box->h - 1.0, r, r, 0.0, 0.0,
                            yamd_theme_background(ctx->theme, box, place));
        break;
    }
    case YAMD_BOX_ROLE_TABLE_ROW:
        if (box->shape) {
            ren_fill(ctx, ax + 1.0, ay, box->w - 2.0, box->h,
                     yamd_theme_color(ctx->theme, YAMD_THEME_TABLE_ALT_BACKGROUND));
        }
        break;
    case YAMD_BOX_ROLE_QUOTE: {
        /* A quote is a callout: a soft rounded panel spanning the column with a
         * floating rounded accent bar in its left gutter. A GitHub Alert keeps
         * the same silhouette but takes its own accent/tint and draws the
         * icon-and-title header reserved above its body. */
        double w = avail - ax;
        double r = REN_QUOTE_RADIUS;
        double bh = box->h - 2.0 * REN_QUOTE_BAR_INSET_Y;
        yamd_rgba qbg, qbar;
        if (box->admonition >= 1 && box->admonition <= 5) {
            qbg = yamd_theme_admonition_background(ctx->theme, box->admonition);
            qbar = yamd_theme_admonition_accent(ctx->theme, box->admonition);
        } else {
            qbg = yamd_theme_color(ctx->theme, YAMD_THEME_QUOTE_BACKGROUND);
            qbar = yamd_theme_color(ctx->theme, YAMD_THEME_QUOTE_BAR);
        }
        if (box->w > w) w = box->w;
        if (box->h > 0.0 && r > box->h * 0.5) r = box->h * 0.5;
        ren_fill_round_rect(ctx, ax, ay, w, box->h, r, r, r, r, qbg);
        if (bh < 4.0) bh = box->h * 0.5;
        if (bh > 0.0)
            ren_fill_round_rect(ctx, ax + REN_QUOTE_BAR_INSET_X, ay + REN_QUOTE_BAR_INSET_Y,
                                REN_QUOTE_BAR, bh, 2.0, 2.0, 2.0, 2.0, qbar);
        if (box->admonition >= 1 && box->admonition <= 5)
            ren_alert_header(ctx, box, ax, ay);
        break;
    }
    case YAMD_BOX_ROLE_RULE:
        ren_fill(ctx, ax, ay, box->w, box->h, yamd_theme_color(ctx->theme, YAMD_THEME_RULE));
        break;
    case YAMD_BOX_ROLE_TABLE_CELL:
        /* Horizontal-only hairline at the row's bottom edge (modern borderless-
         * column tables read cleaner than a full grid); the last row's hairline
         * coincides with the card's bottom border. */
        ren_fill(ctx, ax, ay + box->h - REN_LINE, box->w, REN_LINE,
                 yamd_theme_color(ctx->theme, YAMD_THEME_TABLE_BORDER));
        break;
    default:
        break;
    }
}

/* ---- math and diagram visuals (M7 kernels, image export and screen) ------ */

/* One pixel-thick line in document coordinates, stepping in device pixels so
 * the result does not depend on the scale beyond the pixel grid. */
static void ren_line_px(render_ctx *ctx, double x0, double y0, double x1, double y1,
                        yamd_rgba color, int thick) {
    double ax = x0 * ctx->scale;
    double ay = (y0 - ctx->origin_y) * ctx->scale;
    double bx = x1 * ctx->scale;
    double by = (y1 - ctx->origin_y) * ctx->scale;
    double dx = bx - ax, dy = by - ay;
    double adx = fabs(dx), ady = fabs(dy);
    int steps = (int)ceil(adx > ady ? adx : ady);
    int i;
    if (steps < 1) steps = 1;
    for (i = 0; i <= steps; i++) {
        double t = (double)i / (double)steps;
        int px = (int)floor(ax + dx * t + 0.5);
        int py = (int)floor(ay + dy * t + 0.5);
        yamd_canvas_fill(ctx->canvas, (double)px, (double)py, (double)thick, (double)thick,
                         color);
    }
}

static void ren_arrow(render_ctx *ctx, double x0, double y0, double x1, double y1,
                      yamd_rgba color) {
    double dx = x1 - x0, dy = y1 - y0;
    double len = sqrt(dx * dx + dy * dy);
    double ux, uy;
    double head = 6.0;
    if (len < 1e-6) return;
    ux = dx / len;
    uy = dy / len;
    ren_line_px(ctx, x0, y0, x1, y1, color, 1);
    ren_line_px(ctx, x1, y1, x1 - ux * head + uy * head * 0.6,
                y1 - uy * head - ux * head * 0.6, color, 1);
    ren_line_px(ctx, x1, y1, x1 - ux * head - uy * head * 0.6,
                y1 - uy * head + ux * head * 0.6, color, 1);
}

static void ren_text_at(render_ctx *ctx, const char *text, double x, double baseline, double size,
                        yamd_rgba ink) {
    yamd_box run;
    if (!text || !text[0] || !ctx->options->draw_text) return;
    memset(&run, 0, sizeof run);
    run.type = YAMD_BOX_RUN;
    run.text = (char *)text;
    run.size = size;
    run.h = size;
    (void)ren_draw_glyphs(ctx, &run, x, baseline, size, ink);
}

static double ren_text_width(render_ctx *ctx, const char *text, double size) {
    if (!text || !text[0]) return 0.0;
    if (ctx->fonts) return yamd_font_chain_advance_utf8(ctx->fonts, text, strlen(text), size);
    return yamd_box_text_width(text) * size / YAMD_BOX_FONT_SIZE;
}

/* Centers single- or multi-line text (separated by '\n') inside (x, y, w, h). */
static void ren_text_centered(render_ctx *ctx, const char *text, double x, double y, double w,
                              double h, double size, yamd_rgba ink) {
    double ascent = ctx->fonts ? yamd_font_chain_ascent(ctx->fonts, size) : size * 0.8;
    double descent = ctx->fonts ? yamd_font_chain_descent(ctx->fonts, size) : size * 0.2;
    if (!text || !text[0]) return;
    if (strchr(text, '\n')) {
        size_t len = strlen(text), i, start = 0;
        char *copy = (char *)malloc(len + 1u);
        int nlines = 1, li = 0;
        double lh = size * 1.4, block_h, ty0;
        if (!copy) return;
        for (i = 0; i < len; i++) if (text[i] == '\n') nlines++;
        memcpy(copy, text, len + 1);
        block_h = (double)nlines * lh;
        ty0 = y + (h - block_h) / 2.0 + (lh - (ascent + descent)) / 2.0 + ascent;
        for (i = 0; i <= len; i++) {
            if (i == len || copy[i] == '\n') {
                double tw, tx;
                copy[i] = '\0';
                tw = ren_text_width(ctx, copy + start, size);
                tx = x + (w - tw) / 2.0;
                if (tx < x + 2.0) tx = x + 2.0;
                ren_text_at(ctx, copy + start, tx, ty0 + (double)li * lh, size, ink);
                li++;
                start = i + 1;
            }
        }
        free(copy);
        return;
    } else {
        double tw = ren_text_width(ctx, text, size);
        double tx = x + (w - tw) / 2.0;
        double ty = y + (h - (ascent + descent)) / 2.0 + ascent;
        if (tx < x + 2.0) tx = x + 2.0;
        ren_text_at(ctx, text, tx, ty, size, ink);
    }
}

static const yamd_box *ren_diagram_find(const yamd_box *canvas, yamd_box_type type,
                                        const char *id, size_t idlen) {
    const yamd_box *c;
    for (c = canvas->first_child; c; c = c->next) {
        if (c->type != type || !c->alt) continue;
        if (strlen(c->alt) == idlen && memcmp(c->alt, id, idlen) == 0) return c;
    }
    return NULL;
}

static void ren_split_ids(const char *text, const char **a, size_t *alen, const char **b,
                          size_t *blen) {
    const char *sep = text ? strstr(text, "->") : NULL;
    if (!sep) {
        *a = text ? text : "";
        *alen = text ? strlen(text) : 0;
        *b = *a;
        *blen = 0;
        return;
    }
    *a = text;
    *alen = (size_t)(sep - text);
    *b = sep + 2;
    *blen = strlen(sep + 2);
}

static const yamd_box *ren_diagram_endpoint(const yamd_box *canvas, const char *id,
                                            size_t idlen) {
    const yamd_box *b = ren_diagram_find(canvas, YAMD_BOX_DIAGRAM_NODE, id, idlen);
    return b ? b : ren_diagram_find(canvas, YAMD_BOX_DIAGRAM_GROUP, id, idlen);
}

/* Point on (or slightly outside) the rectangle border along unit direction
 * (ux, uy) from its center; avoids long shafts starting in the box interior. */
static void ren_rect_edge_point(double cx, double cy, double w, double h, double ux,
                                double uy, double *ox, double *oy) {
    double hw = w * 0.5 + 2.0, hh = h * 0.5 + 2.0, t;
    if (fabs(ux) < 1e-6 && fabs(uy) < 1e-6) {
        *ox = cx;
        *oy = cy;
        return;
    }
    if (fabs(ux) > 1e-9 && fabs(uy) > 1e-9)
        t = (hw / fabs(ux)) < (hh / fabs(uy)) ? (hw / fabs(ux)) : (hh / fabs(uy));
    else if (fabs(ux) > 1e-9)
        t = hw / fabs(ux);
    else
        t = hh / fabs(uy);
    *ox = cx + ux * t;
    *oy = cy + uy * t;
}

static void ren_arrow_bars(render_ctx *ctx, double tx, double ty, double ux, double uy,
                           yamd_rgba color) {
    double head = 7.0;
    ren_line_px(ctx, tx, ty, tx - ux * head + uy * head * 0.6,
                ty - uy * head - ux * head * 0.6, color, 1);
    ren_line_px(ctx, tx, ty, tx - ux * head - uy * head * 0.6,
                ty - uy * head + ux * head * 0.6, color, 1);
}

static void ren_dashed_shaft(render_ctx *ctx, double x0, double y0, double x1, double y1,
                             double ux, double uy, yamd_rgba color) {
    double total = sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
    double t = 0.0;
    const double dash = 6.0, gap = 4.0;
    (void)ux;
    (void)uy;
    while (t < total - 6.0) {
        double e = t + dash;
        if (e > total) e = total;
        ren_line_px(ctx, x0 + (x1 - x0) * (t / total), y0 + (y1 - y0) * (t / total),
                    x0 + (x1 - x0) * (e / total), y0 + (y1 - y0) * (e / total), color, 1);
        t += dash + gap;
    }
}

static double ren_text_max_line_width(render_ctx *ctx, const char *text, double size) {
    double mw = 0.0;
    const char *p = text ? text : "";
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);
        char stackbuf[512];
        char *buf = n < sizeof stackbuf ? stackbuf : (char *)malloc(n + 1u);
        if (buf) {
            double w;
            memcpy(buf, p, n);
            buf[n] = '\0';
            w = ren_text_width(ctx, buf, size);
            if (w > mw) mw = w;
            if (buf != stackbuf) free(buf);
        }
        if (!nl) break;
        p = nl + 1;
    }
    return mw;
}

static yamd_rgba ren_mix_color(yamd_rgba a, yamd_rgba b, double t) {
    yamd_rgba r;
    r.r = (unsigned char)((double)a.r * (1.0 - t) + (double)b.r * t);
    r.g = (unsigned char)((double)a.g * (1.0 - t) + (double)b.g * t);
    r.b = (unsigned char)((double)a.b * (1.0 - t) + (double)b.b * t);
    r.a = 255;
    return r;
}

/* Renders one flow node with its shape (rect, round, diamond, cylinder). */
static void ren_flow_node_box(render_ctx *ctx, const yamd_box *c, double x, double y,
                              yamd_rgba fill, yamd_rgba border, yamd_rgba ink) {
    int shape = c->shape;
    if (shape == 1) { /* rounded */
        ren_fill_round_rect(ctx, x, y, c->w, c->h, 12, 12, 12, 12, border);
        ren_fill_round_rect(ctx, x + 1, y + 1, c->w - 2, c->h - 2, 11, 11, 11, 11, fill);
    } else if (shape == 2) { /* diamond */
        int rows = (int)(c->h + 0.5), iy;
        double cx = x + c->w * 0.5, cy = y + c->h * 0.5;
        for (iy = 0; iy < rows; iy++) {
            double fy = ((double)iy + 0.5) / (double)rows;
            double span = 1.0 - fabs(2.0 * fy - 1.0);
            double rw = c->w * span;
            ren_fill(ctx, cx - rw * 0.5, y + (double)iy, rw, 1.0, fill);
        }
        ren_line_px(ctx, cx, y, x + c->w, cy, border, 1);
        ren_line_px(ctx, x + c->w, cy, cx, y + c->h, border, 1);
        ren_line_px(ctx, cx, y + c->h, x, cy, border, 1);
        ren_line_px(ctx, x, cy, cx, y, border, 1);
    } else if (shape == 6) { /* cylinder */
        double eh = c->h * 0.30;
        if (eh > 22.0) eh = 22.0;
        if (eh < 10.0) eh = 10.0;
        ren_fill(ctx, x, y + eh * 0.5, c->w, c->h - eh, fill);
        {
            int r, rrows = (int)(eh + 0.5);
            for (r = 0; r < rrows; r++) {
                double fy = ((double)r + 0.5) / (double)rrows * 2.0 - 1.0;
                double hw = c->w * 0.5 * sqrt(fmax(0.0, 1.0 - fy * fy));
                ren_fill(ctx, x + c->w * 0.5 - hw, y + (double)r, hw * 2.0, 1.0, fill);
            }
        }
        {
            int i, segs = 32;
            for (i = 0; i < segs; i++) {
                double a0 = (double)i * 6.283185307179586 / (double)segs;
                double a1 = (double)(i + 1) * 6.283185307179586 / (double)segs;
                ren_line_px(ctx, x + c->w * 0.5 + cos(a0) * c->w * 0.5,
                            y + eh * 0.5 + sin(a0) * eh * 0.5,
                            x + c->w * 0.5 + cos(a1) * c->w * 0.5,
                            y + eh * 0.5 + sin(a1) * eh * 0.5, border, 1);
            }
            for (i = segs / 2; i < segs; i++) {
                double a0 = (double)i * 6.283185307179586 / (double)segs;
                double a1 = (double)(i + 1) * 6.283185307179586 / (double)segs;
                ren_line_px(ctx, x + c->w * 0.5 + cos(a0) * c->w * 0.5,
                            y + c->h - eh * 0.5 + sin(a0) * eh * 0.5,
                            x + c->w * 0.5 + cos(a1) * c->w * 0.5,
                            y + c->h - eh * 0.5 + sin(a1) * eh * 0.5, border, 1);
            }
        }
        ren_line_px(ctx, x, y + eh * 0.5, x, y + c->h - eh * 0.5, border, 1);
        ren_line_px(ctx, x + c->w, y + eh * 0.5, x + c->w, y + c->h - eh * 0.5, border, 1);
    } else {
        ren_fill(ctx, x, y, c->w, c->h, fill);
        ren_fill(ctx, x, y, c->w, 1.0, border);
        ren_fill(ctx, x, y + c->h - 1.0, c->w, 1.0, border);
        ren_fill(ctx, x, y, 1.0, c->h, border);
        ren_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border);
    }
    ren_text_centered(ctx, c->text, x + 6.0, y, c->w - 12.0, c->h, c->size > 0.0 ? c->size : 14.0,
                      ink);
}

/* Draws a precomputed enhanced edge polyline (canvas-local coords + ax/ay) with
 * continuous phase for dashed strokes so corners never break into odd dots. */
static void ren_draw_precomputed_route(render_ctx *ctx, const double *rp, int rn,
                                       double ax, double ay, yamd_rgba color, int dashed) {
    int i;
    double phase = 0.0;
    if (!rp || rn < 2) return;
    for (i = 1; i < rn; i++) {
        double x0 = ax + rp[(i - 1) * 2], y0 = ay + rp[(i - 1) * 2 + 1];
        double x1 = ax + rp[i * 2], y1 = ay + rp[i * 2 + 1];
        double dx = x1 - x0, dy = y1 - y0;
        double seg = sqrt(dx * dx + dy * dy);
        double pos = 0.0;
        if (seg < 1e-6) continue;
        if (!dashed) {
            ren_line_px(ctx, x0, y0, x1, y1, color, 1);
            continue;
        }
        while (pos < seg) {
            double cyc = fmod(phase + pos, 15.0);
            double span = (cyc < 9.0) ? (9.0 - cyc) : (15.0 - cyc);
            double end = pos + span;
            if (end > seg) end = seg;
            if (cyc < 9.0 && end > pos) {
                double ta = pos / seg, tb = end / seg;
                ren_line_px(ctx, x0 + dx * ta, y0 + dy * ta, x0 + dx * tb, y0 + dy * tb, color, 1);
            }
            pos = end;
        }
        phase = fmod(phase + seg, 15.0);
    }
}

/* Solid filled arrowhead at (xt,yt) pointing from (x0,y0) to (xt,yt). */
static void ren_filled_arrowhead(render_ctx *ctx, double x0, double y0, double xt, double yt,
                                 yamd_rgba color) {
    double dx = xt - x0, dy = yt - y0;
    double len = sqrt(dx * dx + dy * dy);
    double ux, uy, bx, by;
    int k;
    if (len < 1e-6) return;
    ux = dx / len; uy = dy / len;
    bx = xt - ux * 9.5; by = yt - uy * 9.5;
    for (k = 0; k <= 24; k++) {
        double off = -3.5 + (7.0 * (double)k) / 24.0;
        ren_line_px(ctx, xt, yt, bx + (-uy) * off, by + ux * off, color, 1);
    }
}

/* Computes shaft endpoints and quadratic control/midpoints for a flow edge so
 * the line pass and the top label pass agree on geometry. */
static void ren_flow_edge_geom(const yamd_box *from, const yamd_box *to, double ax, double ay,
                               double *sx, double *sy, double *ex, double *ey, double *cx,
                               double *cy, double *lx, double *ly, int *curved) {
    double x1 = ax + from->x + from->w * 0.5, y1 = ay + from->y + from->h * 0.5;
    double x2 = ax + to->x + to->w * 0.5, y2 = ay + to->y + to->h * 0.5;
    double dx = x2 - x1, dy = y2 - y1, len = sqrt(dx * dx + dy * dy);
    double ux = len > 1e-9 ? dx / len : 0.0, uy = len > 1e-9 ? dy / len : -1.0;
    ren_rect_edge_point(x1, y1, from->w, from->h, ux, uy, sx, sy);
    ren_rect_edge_point(x2, y2, to->w, to->h, -ux, -uy, ex, ey);
    *curved = (fabs(dy) >= fabs(dx)) ? (dy > 110.0 || dy <= 0.0) : (fabs(dx) > 200.0 || dx <= 0.0);
    if (*curved) {
        *cx = (*sx + *ex) * 0.5;
        *cy = (*sy + *ey) * 0.5;
        if (fabs(dy) >= fabs(dx)) {
            double bow = dy <= 0.0 ? 0.36 * fmin(fabs(dy), 900.0) : -48.0;
            *cx -= bow;
        } else {
            *cy += dx <= 0.0 ? -56.0 : 48.0;
        }
        *lx = 0.25 * (*sx) + 0.5 * (*cx) + 0.25 * (*ex);
        *ly = 0.25 * (*sy) + 0.5 * (*cy) + 0.25 * (*ey);
    } else {
        *cx = *lx = (*sx + *ex) * 0.5;
        *cy = *ly = (*sy + *ey) * 0.5;
    }
}

static double ren_overlap_area(double ax, double ay, double aw, double ah, double bx, double by,
                               double bw, double bh) {
    double ox = (ax + aw < bx + bw ? ax + aw : bx + bw) - (ax > bx ? ax : bx);
    double oy = (ay + ah < by + bh ? ay + ah : by + bh) - (ay > by ? ay : by);
    return (ox > 0.0 && oy > 0.0) ? ox * oy : 0.0;
}

/* Picks a label position near the quadratic (sx,sy)->(cx,cy)->(ex,ey) that
 * minimizes overlap with node boxes, group title strips and already placed
 * label rectangles; the first zero-overlap candidate wins. */
static void ren_pick_label_pos(const yamd_box *canvas, double ax, double ay, double sx,
                               double sy, double cx, double cy, double ex, double ey,
                               double lw, double lh, const double *placed, int placed_count,
                               double *out_lx, double *out_ly) {
    static const double ts[6] = {0.5, 0.34, 0.66, 0.22, 0.78, 0.12};
    static const double xoff[7] = {0.0, -0.35, 0.35, -0.65, 0.65, -1.0, 1.0};
    static const double yoff[3] = {0.0, -1.0, 1.0};
    double best_score = -1.0, best_x = 0.5 * (sx + ex), best_y = 0.5 * (sy + ey);
    int ti, xi, yi;
    for (ti = 0; ti < 6; ti++) {
        for (xi = 0; xi < 7; xi++) {
            for (yi = 0; yi < (xi == 0 ? 3 : 1); yi++) {
                double t = ts[ti], u = 1.0 - t;
                double qx = u * u * sx + 2.0 * u * t * cx + t * t * ex;
                double qy = u * u * sy + 2.0 * u * t * cy + t * t * ey;
                double cand_x = qx + xoff[xi] * lw;
                double cand_y = qy + yoff[yi] * (lh + 14.0);
                if (cand_x < ax + lw * 0.5 + 6.0) cand_x = ax + lw * 0.5 + 6.0;
                if (cand_x > ax + canvas->w - lw * 0.5 - 6.0)
                    cand_x = ax + canvas->w - lw * 0.5 - 6.0;
                if (cand_y < ay + lh * 0.5 + 4.0) cand_y = ay + lh * 0.5 + 4.0;
                double rx = cand_x - lw * 0.5, ry = cand_y - lh * 0.5;
                double score = 0.0;
                int k;
                const yamd_box *c;
                for (c = canvas->first_child; c; c = c->next) {
                    if (c->type == YAMD_BOX_DIAGRAM_NODE) {
                        score += 10.0 * ren_overlap_area(rx, ry, lw, lh, ax + c->x, ay + c->y,
                                                         c->w, c->h);
                    } else if (c->type == YAMD_BOX_DIAGRAM_GROUP) {
                        score += 50.0 * ren_overlap_area(rx, ry, lw, lh, ax + c->x, ay + c->y,
                                                         c->w, 34.0);
                    }
                }
                for (k = 0; k < placed_count; k++) {
                    const double *p = placed + k * 4;
                    score += 5.0 * ren_overlap_area(rx, ry, lw, lh, p[0], p[1], p[2], p[3]);
                }
                if (best_score < 0.0 || score < best_score) {
                    best_score = score;
                    best_x = cand_x;
                    best_y = cand_y;
                    if (score <= 0.0) goto found;
                }
            }
        }
    }
found:
    *out_lx = best_x;
    *out_ly = best_y;
}

/* Draws a diagram canvas: boxes and actors with their labels, edges and
 * message arrows between them. Edges are drawn from the node boxes' own
 * geometry, so a moved node moves its arrows with it. */
static void ren_diagram(render_ctx *ctx, const yamd_box *canvas, double ax, double ay,
                        yamd_theme_place place) {
    const yamd_box *c;
    yamd_rgba border = yamd_theme_color(ctx->theme, YAMD_THEME_TABLE_BORDER);
    yamd_rgba fill = yamd_theme_color(ctx->theme, YAMD_THEME_INLINE_CODE_BACKGROUND);
    yamd_rgba ink = yamd_theme_foreground(ctx->theme, canvas, place);
    yamd_rgba edge = yamd_theme_color(ctx->theme, YAMD_THEME_TEXT_MUTED);
    int sequence = 0;

    for (c = canvas->first_child; c; c = c->next) {
        if (c->type == YAMD_BOX_DIAGRAM_MESSAGE || c->type == YAMD_BOX_DIAGRAM_ACTOR)
            sequence = 1;
    }
    if (sequence) {
        /* Lifelines under the messages and actors. */
        for (c = canvas->first_child; c; c = c->next) {
            if (c->type != YAMD_BOX_DIAGRAM_ACTOR) continue;
            {
                double cx = ax + c->x + c->w / 2.0;
                ren_line_px(ctx, cx, ay + c->y + c->h, cx, ay + canvas->h - 4.0, edge, 1);
            }
        }
        for (c = canvas->first_child; c; c = c->next) {
            double x, y;
            if (c->type != YAMD_BOX_DIAGRAM_ACTIVATION) continue;
            x = ax + c->x;
            y = ay + c->y;
            ren_fill(ctx, x, y, c->w, c->h, fill);
            ren_fill(ctx, x, y, c->w, 1.0, border);
            ren_fill(ctx, x, y + c->h - 1.0, c->w, 1.0, border);
            ren_fill(ctx, x, y, 1.0, c->h, border);
            ren_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border);
        }
        for (c = canvas->first_child; c; c = c->next) {
            const yamd_box *a, *b;
            const char *aid, *bid;
            size_t alen, blen;
            double x1, x2, y, mid, size;
            if (c->type != YAMD_BOX_DIAGRAM_MESSAGE) continue;
            ren_split_ids(c->alt ? c->alt : "", &aid, &alen, &bid, &blen);
            a = ren_diagram_find(canvas, YAMD_BOX_DIAGRAM_ACTOR, aid, alen);
            b = ren_diagram_find(canvas, YAMD_BOX_DIAGRAM_ACTOR, bid, blen);
            if (!a || !b) continue;
            x1 = ax + a->x + a->w / 2.0;
            x2 = ax + b->x + b->w / 2.0;
            y = ay + c->y + c->h - 5.0;
            size = c->size > 0.0 ? c->size : 14.0;
            if (a == b) {
                double x0 = ax + a->x + a->w;
                double loop = 24.0;
                double y2 = y + 12.0;
                ren_line_px(ctx, x0, y, x0 + loop, y, edge, 1);
                ren_line_px(ctx, x0 + loop, y, x0 + loop, y2, edge, 1);
                ren_arrow(ctx, x0 + loop, y2, x0, y2, edge);
                ren_text_centered(ctx, c->text, ax + c->x, ay + c->y, c->w, c->h - 6.0, size,
                                  ink);
                continue;
            }
            if (fabs(x2 - x1) > 1e-6) ren_arrow(ctx, x1, y, x2, y, edge);
            mid = (x1 + x2) / 2.0;
            ren_text_centered(ctx, c->text, mid - 80.0, ay + c->y, 160.0, c->h - 6.0, size, ink);
        }
    } else {
        yamd_rgba page_bg = yamd_theme_color(ctx->theme, YAMD_THEME_BACKGROUND);
        yamd_rgba group_fill = ren_mix_color(fill, page_bg, 0.45);
        yamd_diag_flow_palette pal;
        int enhanced = 0;
        yamd_diag_flow_palette_for(ctx->theme, &pal);
        for (c = canvas->first_child; c; c = c->next) {
            if (c->type == YAMD_BOX_DIAGRAM_EDGE &&
                (c->style & YAMD_DIAG_EDGE_ENHANCED)) { enhanced = 1; break; }
        }
        if (enhanced) {
            border = pal.node_stroke;
            edge = pal.edge;
            group_fill = pal.group_fill;
        }
        /* Subgraph frames first so their fills sit under all edges. */
        for (c = canvas->first_child; c; c = c->next) {
            double x, y;
            if (c->type != YAMD_BOX_DIAGRAM_GROUP) continue;
            x = ax + c->x;
            y = ay + c->y;
            if (enhanced) {
                yamd_rgba gf = pal.group_fill;
                ren_fill(ctx, x, y, c->w, c->h, gf);
                ren_fill(ctx, x, y, c->w, 1.4, pal.group_stroke);
                ren_fill(ctx, x, y + c->h - 1.4, c->w, 1.4, pal.group_stroke);
                ren_fill(ctx, x, y, 1.4, c->h, pal.group_stroke);
                ren_fill(ctx, x + c->w - 1.4, y, 1.4, c->h, pal.group_stroke);
            } else {
                ren_fill(ctx, x, y, c->w, c->h, group_fill);
                ren_fill(ctx, x, y, c->w, 1.0, border);
                ren_fill(ctx, x, y + c->h - 1.0, c->w, 1.0, border);
                ren_fill(ctx, x, y, 1.0, c->h, border);
                ren_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border);
            }
        }
        for (c = canvas->first_child; c; c = c->next) {
            const yamd_box *from, *to;
            const char *fid, *tid;
            size_t flen, tlen;
            double sx, sy, ex, ey, cx, cy, lx, ly, ux, uy, len;
            int curved, dashed, bidir;
            if (c->type != YAMD_BOX_DIAGRAM_EDGE) continue;
            if (c->route_count >= 2 && c->route) {
                int last = c->route_count - 1, k;
                double tx = ax + c->route[last * 2], ty = ay + c->route[last * 2 + 1];
                double rx = ax + c->route[0], ry = ay + c->route[1];
                dashed = (c->style & YAMD_DIAG_EDGE_DASHED) != 0u;
                bidir = (c->style & YAMD_DIAG_EDGE_BIDIR) != 0u;
                ren_draw_precomputed_route(ctx, c->route, c->route_count, ax, ay, edge, dashed);
                k = last - 1;
                while (k > 0 && sqrt(pow(c->route[last * 2] - c->route[k * 2], 2) +
                                     pow(c->route[last * 2 + 1] - c->route[k * 2 + 1], 2)) < 9.0)
                    k--;
                ren_filled_arrowhead(ctx, ax + c->route[k * 2], ay + c->route[k * 2 + 1], tx, ty, edge);
                if (bidir) {
                    k = 1;
                    while (k < last && sqrt(pow(c->route[k * 2] - c->route[0], 2) +
                                            pow(c->route[k * 2 + 1] - c->route[1], 2)) < 9.0)
                        k++;
                    ren_filled_arrowhead(ctx, ax + c->route[k * 2], ay + c->route[k * 2 + 1], rx, ry, edge);
                }
                continue;
            }
            ren_split_ids(c->alt ? c->alt : c->text ? c->text : "", &fid, &flen, &tid, &tlen);
            from = ren_diagram_endpoint(canvas, fid, flen);
            to = ren_diagram_endpoint(canvas, tid, tlen);
            if (!from || !to || from == to) continue;
            ren_flow_edge_geom(from, to, ax, ay, &sx, &sy, &ex, &ey, &cx, &cy, &lx, &ly,
                               &curved);
            ux = ex - sx;
            uy = ey - sy;
            len = sqrt(ux * ux + uy * uy);
            if (len < 1e-6) continue;
            ux /= len;
            uy /= len;
            dashed = (c->style & YAMD_DIAG_EDGE_DASHED) != 0u;
            bidir = (c->style & YAMD_DIAG_EDGE_BIDIR) != 0u;
            if (curved) {
                int si;
                double prevx = 0.0, prevy = 0.0, end_dx, end_dy, end_len;
                for (si = 0; si <= 24; si++) {
                    double t = (double)si / 24.0, u = 1.0 - t;
                    double px = u * u * sx + 2.0 * u * t * cx + t * t * ex;
                    double py = u * u * sy + 2.0 * u * t * cy + t * t * ey;
                    if (si > 0 && (!dashed || (si % 5 < 3)))
                        ren_line_px(ctx, prevx, prevy, px, py, edge, 1);
                    prevx = px;
                    prevy = py;
                }
                end_dx = ex - cx;
                end_dy = ey - cy;
                end_len = sqrt(end_dx * end_dx + end_dy * end_dy);
                if (end_len > 1e-6) {
                    ren_arrow_bars(ctx, ex, ey, end_dx / end_len, end_dy / end_len, edge);
                    if (bidir) {
                        double bdx = 2.0 * (cx - sx), bdy = 2.0 * (cy - sy);
                        double bl = sqrt(bdx * bdx + bdy * bdy);
                        if (bl > 1e-6)
                            ren_arrow_bars(ctx, sx, sy, bdx / bl, bdy / bl, edge);
                    }
                }
            } else {
                if (dashed)
                    ren_dashed_shaft(ctx, sx, sy, ex, ey, ux, uy, edge);
                else
                    ren_line_px(ctx, sx, sy, ex, ey, edge, 1);
                ren_arrow_bars(ctx, ex, ey, ux, uy, edge);
                if (bidir) ren_arrow_bars(ctx, sx, sy, -ux, -uy, edge);
            }
        }
    }
    /* Nodes and actors on top of the lines. */
    for (c = canvas->first_child; c; c = c->next) {
        double x, y, size;
        if (c->type != YAMD_BOX_DIAGRAM_NODE && c->type != YAMD_BOX_DIAGRAM_ACTOR) continue;
        x = ax + c->x;
        y = ay + c->y;
        size = c->size > 0.0 ? c->size : 14.0;
        if (c->type == YAMD_BOX_DIAGRAM_NODE) {
            int enhanced_node = 0;
            const yamd_box *it;
            for (it = canvas->first_child; it; it = it->next) {
                if (it->type == YAMD_BOX_DIAGRAM_EDGE &&
                    (it->style & YAMD_DIAG_EDGE_ENHANCED)) { enhanced_node = 1; break; }
            }
            if (enhanced_node) {
                yamd_diag_flow_palette pal;
                yamd_diag_flow_palette_for(ctx->theme, &pal);
                ren_flow_node_box(ctx, c, x, y, pal.node_fill, pal.node_stroke, ink);
            } else {
                ren_flow_node_box(ctx, c, x, y, fill, border, ink);
            }
        } else {
            ren_fill(ctx, x, y, c->w, c->h, fill);
            ren_fill(ctx, x, y, c->w, 1.0, border);
            ren_fill(ctx, x, y + c->h - 1.0, c->w, 1.0, border);
            ren_fill(ctx, x, y, 1.0, c->h, border);
            ren_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border);
            ren_text_centered(ctx, c->text, x, y, c->w, c->h, size, ink);
        }
    }
    if (!sequence) {
        /* Labels and group titles on the very top pass so lines and node fills
         * never cut through label text. */
        yamd_rgba page_bg = yamd_theme_color(ctx->theme, YAMD_THEME_BACKGROUND);
        yamd_rgba group_fill = ren_mix_color(fill, page_bg, 0.45);
        yamd_diag_flow_palette pal;
        yamd_diag_flow_palette_for(ctx->theme, &pal);
        for (c = canvas->first_child; c; c = c->next) {
            if (c->type == YAMD_BOX_DIAGRAM_EDGE &&
                (c->style & YAMD_DIAG_EDGE_ENHANCED)) { group_fill = pal.group_fill; break; }
        }
        int edge_cap = 0, placed_count = 0;
        double *placed;
        for (c = canvas->first_child; c; c = c->next)
            if (c->type == YAMD_BOX_DIAGRAM_EDGE) edge_cap++;
        placed = (double *)calloc((size_t)(edge_cap > 0 ? edge_cap : 1) * 4u, sizeof(double));
        for (c = canvas->first_child; c; c = c->next) {
            if (c->type == YAMD_BOX_DIAGRAM_GROUP && c->text && c->text[0]) {
                double tw = ren_text_width(ctx, c->text, 13.0);
                double pw = tw + 12.0;
                if (pw > c->w - 12.0) pw = c->w - 12.0;
                ren_fill(ctx, ax + c->x + (c->w - pw) * 0.5, ay + c->y + 5.0, pw, 26.0, group_fill);
                ren_text_centered(ctx, c->text, ax + c->x + 4.0, ay + c->y + 5.0, c->w - 8.0,
                                  26.0, 13.0, ink);
            } else if (c->type == YAMD_BOX_DIAGRAM_EDGE && c->has_label_pos && c->text &&
                       c->text[0]) {
                double lsize = c->size > 0.0 ? c->size : 12.0;
                double mlw = ren_text_max_line_width(ctx, c->text, lsize);
                int nl = 1;
                double lw, lh, lx = ax + c->label_x, ly = ay + c->label_y;
                const char *p;
                for (p = c->text; *p; p++) if (*p == '\n') nl++;
                lw = mlw + 12.0;
                if (lw < 28.0) lw = 28.0;
                lh = (double)nl * (lsize * 1.4) + 6.0;
                ren_fill(ctx, lx - lw * 0.5, ly - lh * 0.5, lw, lh, pal.label_fill);
                ren_text_centered(ctx, c->text, lx - lw * 0.5, ly - lh * 0.5, lw, lh, lsize, ink);
            } else if (c->type == YAMD_BOX_DIAGRAM_EDGE && c->text && c->text[0]) {
                const yamd_box *from, *to;
                const char *fid, *tid;
                size_t flen, tlen;
                double sx, sy, ex, ey, cx, cy, lx, ly, lsize, mlw, lw, lh;
                int nl = 1, curved;
                const char *p;
                ren_split_ids(c->alt ? c->alt : c->text, &fid, &flen, &tid, &tlen);
                from = ren_diagram_endpoint(canvas, fid, flen);
                to = ren_diagram_endpoint(canvas, tid, tlen);
                if (!from || !to || from == to) continue;
                ren_flow_edge_geom(from, to, ax, ay, &sx, &sy, &ex, &ey, &cx, &cy, &lx, &ly,
                                   &curved);
                lsize = c->size > 0.0 ? c->size : 12.0;
                if (!(c->style & YAMD_DIAG_EDGE_ENHANCED)) {
                    /* Legacy flowcharts keep their historical label position. */
                    double x1 = from->x + from->w * 0.5 + ax, y1 = from->y + from->h * 0.5 + ay;
                    double x2 = to->x + to->w * 0.5 + ax, y2 = to->y + to->h * 0.5 + ay;
                    double ldx = x2 - x1, ldy = y2 - y1, llen = sqrt(ldx * ldx + ldy * ldy);
                    double lux = ldx / (llen > 1e-6 ? llen : 1.0), luy = ldy / (llen > 1e-6 ? llen : 1.0);
                    double r = 1.0e9, hw = to->w / 2.0 + 2.0, hh = to->h / 2.0 + 2.0;
                    if (fabs(lux) > 1e-9 && hw / fabs(lux) < r) r = hw / fabs(lux);
                    if (fabs(luy) > 1e-9 && hh / fabs(luy) < r) r = hh / fabs(luy);
                    if (r > llen) r = 0.0;
                    sx = x1; sy = y1;
                    ex = x2 - lux * r; ey = y2 - luy * r;
                    lx = (x1 + ex) * 0.5; ly = (y1 + ey) * 0.5;
                    if (curved) {
                        double lcx = (x1 + ex) * 0.5, lcy = (y1 + ey) * 0.5;
                        if (fabs(ldy) >= fabs(ldx)) lcx += 48.0;
                        else lcy += 48.0;
                        lx = 0.25 * x1 + 0.5 * lcx + 0.25 * ex;
                        ly = 0.25 * y1 + 0.5 * lcy + 0.25 * ey;
                    }
                    if (fabs(luy) >= fabs(lux))
                        ren_text_centered(ctx, c->text, lx - 40.0, ly - lsize * 0.5, 120.0,
                                          lsize, lsize, ink);
                    else
                        ren_text_centered(ctx, c->text, lx - 60.0, ly - lsize * 0.5 - 8.0, 120.0,
                                          lsize, lsize, ink);
                    continue;
                }
                mlw = ren_text_max_line_width(ctx, c->text, lsize);
                for (p = c->text; *p; p++) if (*p == '\n') nl++;
                lw = mlw + 12.0;
                lh = (double)nl * (lsize * 1.4) + 6.0;
                if (lw < 28.0) lw = 28.0;
                ren_pick_label_pos(canvas, ax, ay, sx, sy, cx, cy, ex, ey, lw, lh, placed,
                                   placed_count, &lx, &ly);
                if (placed && placed_count < edge_cap) {
                    double *r = placed + placed_count * 4;
                    r[0] = lx - lw * 0.5;
                    r[1] = ly - lh * 0.5;
                    r[2] = lw;
                    r[3] = lh;
                    placed_count++;
                }
                ren_fill(ctx, lx - lw * 0.5, ly - lh * 0.5, lw, lh, page_bg);
                ren_text_centered(ctx, c->text, lx - lw * 0.5, ly - lh * 0.5, lw, lh, lsize, ink);
            }
        }
        free(placed);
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

    if (box->type == YAMD_BOX_CANVAS) {
        ren_diagram(ctx, box, ax, ay, inner);
        return;
    }
    if (box->type == YAMD_BOX_TEXT) {
        double size = box->size > 0.0 ? box->size : (box->h > 0.0 ? box->h : YAMD_BOX_FONT_SIZE);
        if (box->text && ctx->options->draw_text) {
            yamd_rgba ink = yamd_theme_foreground(ctx->theme, box, inner);
            (void)ren_draw_glyphs(ctx, box, ax, ay + box->baseline, size, ink);
        }
        return;
    }
    if (box->type == YAMD_BOX_RULE) {
        /* Fraction bars (role NONE) draw in text ink; horizontal rules (ROLE_RULE)
         * keep the theme's lighter divider colour. */
        yamd_rgba rule = box->role == YAMD_BOX_ROLE_NONE
                             ? yamd_theme_foreground(ctx->theme, box, inner)
                             : yamd_theme_color(ctx->theme, YAMD_THEME_RULE);
        double th = box->h < 1.2 ? 1.2 : box->h;
        ren_fill(ctx, ax, ay, box->w, th, rule);
        return;
    }
    if (box->type == YAMD_BOX_FRAME) {
        /* BBox border: four filled edges inside the outer box, then the
         * container's children are painted on top as usual. */
        yamd_rgba border = yamd_theme_foreground(ctx->theme, box, inner);
        double limit = box->w < box->h ? box->w : box->h;
        double th = box->size > 0.0 ? box->size : 1.0;
        if (th > limit) th = limit;
        ren_fill(ctx, ax, ay, box->w, th, border);
        ren_fill(ctx, ax, ay + box->h - th, box->w, th, border);
        ren_fill(ctx, ax, ay, th, box->h, border);
        ren_fill(ctx, ax + box->w - th, ay, th, box->h, border);
    }
    if (box->type == YAMD_BOX_LINE_SEG) {
        yamd_rgba ink = yamd_theme_foreground(ctx->theme, box, inner);
        double th = box->size > 0.0 ? box->size : 1.2;
        if (box->checked)
            ren_stroke_line(ctx, ax, ay + box->h, ax + box->w, ay, th, ink);
        else
            ren_stroke_line(ctx, ax, ay, ax + box->w, ay + box->h, th, ink);
        return;
    }
    if (box->type == YAMD_BOX_RUN) {
        ren_run_surface(ctx, box, ax, ay, inner);
        if (ctx->options->draw_text) ren_run_text(ctx, box, ax, ay, inner);
    } else if (box->type == YAMD_BOX_IMAGE) {
        ren_image(ctx, box, ax, ay, inner);
    } else if (box->type == YAMD_BOX_CHECKBOX) {
        ren_checkbox(ctx, box, ax, ay);
    }

    /* The container's right edge, in `box`'s own coordinates: a child's surface
     * may reach it but not past it. */
    {
        double saved_clip = ctx->clip_x1;
        if (box->role == YAMD_BOX_ROLE_CODE) {
            double cw = ren_code_card_width(box, ax, avail);
            double edge = ax + cw - YAMD_CODE_PAD_X;
            if (edge < ax + 4.0) edge = ax + 4.0;
            if (!(ctx->clip_x1 > 0.0) || edge < ctx->clip_x1) ctx->clip_x1 = edge;
        }
        for (child = box->first_child; child; child = child->next) {
            ren_walk(ctx, child, ax, ay, inner, avail - box->x);
        }
        ctx->clip_x1 = saved_clip;
    }
}

void yamd_render_options_init(yamd_render_options *options) {
    if (!options) return;
    memset(options, 0, sizeof *options);
    options->scale = 1.0;
    options->draw_text = 1;
    options->text_opacity = 1.0;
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
    ctx.clip_x1 = 0.0;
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
