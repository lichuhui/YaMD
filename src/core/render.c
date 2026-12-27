#include "core/render.h"

#include "core/font.h"
#include "core/layout.h"
#include "core/font_chain.h"
#include "core/glyph_cache.h"
#include "core/grapheme.h"
#include "core/raster.h"
#include "core/utf8.h"
#include "service/search.h"

#include <math.h>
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

static void ren_text_at(render_ctx *ctx, const char *text, double x, double baseline, double size,
                        yamd_rgba ink);

static void ren_fill(const render_ctx *ctx, double x, double y, double w, double h,
                     yamd_rgba color) {
    if (color.a == 0) return;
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
        if (run->style & (YAMD_FONT_LINK | YAMD_FONT_UNDERLINE))
            ren_fill(ctx, ax, baseline + REN_UNDERLINE_OFFSET, w, REN_LINE, ink);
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

/* A surface the block owns. Only the three that mean something as a rectangle
 * are painted here; everything else shows the page.
 *
 * `avail` is the right edge of the container, in the same coordinates as `ax`:
 * a code block's own width is its longest line (it never wraps), so painting
 * only that would leave a short block with a short background patch. The card
 * spans the block's column (or its own width when the code is wider) - the box
 * still decides where the card starts and how tall it is. */
static void ren_block_surface(render_ctx *ctx, const yamd_box *box, double ax, double ay,
                              double avail, yamd_theme_place place) {
    switch (box->role) {
    case YAMD_BOX_ROLE_CODE: {
        double w = avail - ax;
        if (box->w > w) w = box->w;
        ren_code_block(ctx, box, ax, ay, w, place);
        break;
    }
    case YAMD_BOX_ROLE_TABLE_HEAD:
        ren_fill(ctx, ax, ay, avail - ax, box->h,
                 yamd_theme_background(ctx->theme, box, place));
        break;
    case YAMD_BOX_ROLE_QUOTE: {
        /* A quote is a callout: a tinted panel the width of the column with a
         * bar down its left edge, so its content reads as one block instead of
         * relying on the faint bar alone. The bar sits on top of the panel. */
        double w = avail - ax;
        double r = 6.0;
        if (box->w > w) w = box->w;
        if (box->h > 0.0 && r > box->h * 0.5) r = box->h * 0.5;
        ren_fill_round_rect(ctx, ax, ay, w, box->h, r, r, r, r,
                            yamd_theme_color(ctx->theme, YAMD_THEME_QUOTE_BACKGROUND));
        ren_fill(ctx, ax, ay, REN_QUOTE_BAR, box->h,
                 yamd_theme_color(ctx->theme, YAMD_THEME_QUOTE_BAR));
        break;
    }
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

/* Centers text inside a box (x, y, w, h) in document coordinates. */
static void ren_text_centered(render_ctx *ctx, const char *text, double x, double y, double w,
                              double h, double size, yamd_rgba ink) {
    double tw = ren_text_width(ctx, text, size);
    double ascent = ctx->fonts ? yamd_font_chain_ascent(ctx->fonts, size) : size * 0.8;
    double descent = ctx->fonts ? yamd_font_chain_descent(ctx->fonts, size) : size * 0.2;
    double tx = x + (w - tw) / 2.0;
    double ty = y + (h - (ascent + descent)) / 2.0 + ascent;
    if (tx < x + 2.0) tx = x + 2.0;
    ren_text_at(ctx, text, tx, ty, size, ink);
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
        for (c = canvas->first_child; c; c = c->next) {
            const yamd_box *from, *to;
            const char *fid, *tid;
            size_t flen, tlen;
            double x1, y1, x2, y2, dx, dy, len, ux, uy, r, hw, hh;
            double ex, ey, cx, cy, lx, ly;
            int curved;
            if (c->type != YAMD_BOX_DIAGRAM_EDGE) continue;
            ren_split_ids(c->alt ? c->alt : c->text ? c->text : "", &fid, &flen, &tid, &tlen);
            from = ren_diagram_find(canvas, YAMD_BOX_DIAGRAM_NODE, fid, flen);
            to = ren_diagram_find(canvas, YAMD_BOX_DIAGRAM_NODE, tid, tlen);
            if (!from || !to) continue;
            x1 = ax + from->x + from->w / 2.0;
            y1 = ay + from->y + from->h / 2.0;
            x2 = ax + to->x + to->w / 2.0;
            y2 = ay + to->y + to->h / 2.0;
            dx = x2 - x1;
            dy = y2 - y1;
            len = sqrt(dx * dx + dy * dy);
            if (len < 1e-6) continue;
            ux = dx / len;
            uy = dy / len;
            hw = to->w / 2.0 + 2.0;
            hh = to->h / 2.0 + 2.0;
            r = 1.0e9;
            if (fabs(ux) > 1e-9) {
                double v = hw / fabs(ux);
                if (v < r) r = v;
            }
            if (fabs(uy) > 1e-9) {
                double v = hh / fabs(uy);
                if (v < r) r = v;
            }
            if (r > len) r = 0.0;
            ex = x2 - ux * r;
            ey = y2 - uy * r;
            curved = (fabs(dy) >= fabs(dx)) ? (dy > 110.0 || dy <= 0.0)
                                            : (fabs(dx) > 200.0 || dx <= 0.0);
            lx = (x1 + ex) / 2.0;
            ly = (y1 + ey) / 2.0;
            if (curved) {
                int si;
                double prevx = 0.0, prevy = 0.0;
                cx = (x1 + ex) / 2.0;
                cy = (y1 + ey) / 2.0;
                if (fabs(dy) >= fabs(dx))
                    cx += 48.0;
                else
                    cy += 48.0;
                for (si = 0; si <= 16; si++) {
                    double t = (double)si / 16.0, u = 1.0 - t;
                    double px = u * u * x1 + 2.0 * u * t * cx + t * t * ex;
                    double py = u * u * y1 + 2.0 * u * t * cy + t * t * ey;
                    if (si > 0) ren_line_px(ctx, prevx, prevy, px, py, edge, 1);
                    prevx = px;
                    prevy = py;
                }
                {
                    double tx = ex - cx, ty = ey - cy;
                    double tl = sqrt(tx * tx + ty * ty);
                    if (tl > 1e-6) {
                        tx /= tl;
                        ty /= tl;
                        ren_line_px(ctx, ex, ey, ex - tx * 6.0 + ty * 3.6,
                                    ey - ty * 6.0 - tx * 3.6, edge, 1);
                        ren_line_px(ctx, ex, ey, ex - tx * 6.0 - ty * 3.6,
                                    ey - ty * 6.0 + tx * 3.6, edge, 1);
                    }
                }
                lx = 0.25 * x1 + 0.5 * cx + 0.25 * ex;
                ly = 0.25 * y1 + 0.5 * cy + 0.25 * ey;
            } else {
                ren_arrow(ctx, x1, y1, ex, ey, edge);
            }
            if (c->text && c->text[0]) {
                double lsize = c->size > 0.0 ? c->size : 12.0;
                if (fabs(uy) >= fabs(ux))
                    ren_text_centered(ctx, c->text, lx - 40.0, ly - lsize * 0.5, 120.0, lsize,
                                      lsize, ink);
                else
                    ren_text_centered(ctx, c->text, lx - 60.0, ly - lsize * 0.5 - 8.0, 120.0,
                                      lsize, lsize, ink);
            }
        }
    }
    /* Nodes and actors on top of the lines. */
    for (c = canvas->first_child; c; c = c->next) {
        double x, y, size;
        if (c->type != YAMD_BOX_DIAGRAM_NODE && c->type != YAMD_BOX_DIAGRAM_ACTOR) continue;
        x = ax + c->x;
        y = ay + c->y;
        ren_fill(ctx, x, y, c->w, c->h, fill);
        ren_fill(ctx, x, y, c->w, 1.0, border);
        ren_fill(ctx, x, y + c->h - 1.0, c->w, 1.0, border);
        ren_fill(ctx, x, y, 1.0, c->h, border);
        ren_fill(ctx, x + c->w - 1.0, y, 1.0, c->h, border);
        size = c->size > 0.0 ? c->size : 14.0;
        ren_text_centered(ctx, c->text, x, y, c->w, c->h, size, ink);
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
