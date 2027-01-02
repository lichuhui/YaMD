/* M3 drawing cases: the box tree, a theme and a font chain, turned into pixels
 * (docs/06 §6.5.4, TC-REN-001).
 *
 * These are L4 checks on the canvas, one step after the box snapshots: every
 * assertion names a pixel and the colour it must have. The fixture font draws a
 * square whose edges land on whole pixels at 16 pixels per em, so "inside",
 * "outside" and "edge" stay distinguishable without tolerances.
 *
 * The strongest check here is not any single colour but the pair: the same
 * document under both themes must put non-page pixels in exactly the same
 * places. That is "switching the theme changes the colours and nothing else"
 * - the acceptance of TC-LAY-011, now read off the pixels instead of the tree.
 */
#include "test.h"

#include "core/canvas.h"
#include "core/font_chain.h"
#include "core/font_file.h"
#include "core/layout.h"
#include "core/md.h"
#include "core/png.h"
#include "core/raster.h"
#include "core/render.h"
#include "core/theme.h"

#include "font_fixture.h"
#include "png_fixture.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int rgba_same(yamd_rgba a, yamd_rgba b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static int pixel_is(const yamd_canvas *canvas, int x, int y, yamd_rgba color) {
    return rgba_same(yamd_canvas_at(canvas, x, y), color);
}

static int count_color(const yamd_canvas *canvas, int x0, int y0, int x1, int y1, yamd_rgba color) {
    int x, y, n = 0;
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            if (pixel_is(canvas, x, y, color)) n++;
        }
    }
    return n;
}

/* The bounding box of everything that is not `background`, plus how many pixels
 * it holds. A glyph's exact top row depends on the baseline rounding, so the
 * assertion is on the ink's extent rather than on a single assumed row. */
static int ink_bbox(const yamd_canvas *canvas, yamd_rgba background, int *x0, int *y0, int *x1,
                    int *y1) {
    int x, y, count = 0;
    *x0 = canvas->width;
    *y0 = canvas->height;
    *x1 = -1;
    *y1 = -1;
    for (y = 0; y < canvas->height; y++) {
        for (x = 0; x < canvas->width; x++) {
            if (pixel_is(canvas, x, y, background)) continue;
            count++;
            if (x < *x0) *x0 = x;
            if (y < *y0) *y0 = y;
            if (x > *x1) *x1 = x;
            if (y > *y1) *y1 = y;
        }
    }
    return count;
}

static yamd_box *render_layout(const char *markdown, double width, const yamd_font_chain *fonts) {
    yamd_md_options md_options;
    yamd_layout_options options;
    yamd_md_document *doc;
    yamd_box *column;

    yamd_md_options_typora(&md_options);
    yamd_layout_options_init(&options);
    options.width = width;
    options.fonts = fonts;
    doc = yamd_md_parse(markdown, strlen(markdown), &md_options);
    if (!doc) return NULL;
    column = yamd_layout_document(doc, &options);
    yamd_md_free(doc);
    return column;
}

/* Draws one document under one theme, for the single-block cases. Returns 0 when
 * the canvas holds the drawing; the caller frees `*column` and `*canvas`. */
static int render_one(const char *markdown, double width, yamd_theme_kind kind,
                      const yamd_font_chain *fonts, int draw_text, yamd_box **column,
                      yamd_canvas *canvas, yamd_theme *theme) {
    yamd_render_options options;

    yamd_theme_init(theme, kind);
    if (yamd_canvas_init(canvas, (int)width, 200) != 0) return -1;
    *column = render_layout(markdown, width, fonts);
    if (!*column) {
        yamd_canvas_free(canvas);
        return -1;
    }
    yamd_render_options_init(&options);
    options.draw_text = draw_text;
    options.width = width;
    if (yamd_render_draw(theme, *column, fonts, &options, canvas) != 0) return -1;
    return 0;
}

/* The same, with the selection [sel_start, sel_end) set: the renderer paints
 * the highlight behind the selected run's glyphs. */
static int render_one_selected(const char *markdown, double width, yamd_theme_kind kind,
                               const yamd_font_chain *fonts, size_t sel_start, size_t sel_end,
                               yamd_box **column, yamd_canvas *canvas, yamd_theme *theme) {
    yamd_render_options options;

    yamd_theme_init(theme, kind);
    if (yamd_canvas_init(canvas, (int)width, 200) != 0) return -1;
    *column = render_layout(markdown, width, fonts);
    if (!*column) {
        yamd_canvas_free(canvas);
        return -1;
    }
    yamd_render_options_init(&options);
    options.draw_text = 1;
    options.width = width;
    options.sel_start = sel_start;
    options.sel_end = sel_end;
    if (yamd_render_draw(theme, *column, fonts, &options, canvas) != 0) return -1;
    return 0;
}

/* A decoded picture and its bytes, for the two image callbacks. The size comes
 * from the header (the layout's contract) and the pixels from a decode that
 * happens once, on first use. */
typedef struct image_fixture {
    const unsigned char *png;
    size_t len;
    yamd_image *decoded;
} image_fixture;

static int fixture_image_size(void *ctx, const char *src, size_t len, double *width,
                              double *height) {
    image_fixture *fixture = (image_fixture *)ctx;
    yamd_png_info info;
    (void)src;
    (void)len;
    if (!fixture) return 0;
    if (yamd_png_probe(fixture->png, fixture->len, &info) != YAMD_PNG_OK) return 0;
    *width = (double)info.width;
    *height = (double)info.height;
    return 1;
}

static int fixture_image_pixels(void *ctx, const char *src, size_t len, const unsigned char **rgba,
                                int *width, int *height) {
    image_fixture *fixture = (image_fixture *)ctx;
    (void)src;
    (void)len;
    if (!fixture) return -1;
    if (!fixture->decoded) fixture->decoded = yamd_png_decode(fixture->png, fixture->len, NULL);
    if (!fixture->decoded) return -1;
    *rgba = fixture->decoded->pixels;
    *width = (int)fixture->decoded->width;
    *height = (int)fixture->decoded->height;
    return 0;
}

/* A 30 x 20 RGB PNG split into four differently coloured quadrants, filtered
 * with None: the fixture's simplest legal stream, because the decoder is already
 * covered by TC-IMG-*. Four colours, not one, because a solid image cannot tell
 * "reads the right pixel" from "reads pixel 0" - the same reason every fixture
 * in this suite has to be able to fail. */
static unsigned char *fixture_quad_png(size_t *out_len) {
    unsigned char *rows;
    unsigned char *filtered;
    unsigned char *png;
    int filters[20];
    int x, y;

    rows = (unsigned char *)malloc((size_t)30 * 20 * 3);
    if (!rows) return NULL;
    for (y = 0; y < 20; y++) {
        for (x = 0; x < 30; x++) {
            size_t at = ((size_t)y * 30 + (size_t)x) * 3;
            rows[at + 0] = (unsigned char)(x < 15 ? 10 : 200);
            rows[at + 1] = (unsigned char)(y < 10 ? 20 : 100);
            rows[at + 2] = (unsigned char)(x < 15 ? 30 : 50);
        }
    }
    for (y = 0; y < 20; y++) filters[y] = 0;
    filtered = png_fixture_filter(rows, (size_t)30 * 3, 20, 3, filters, out_len);
    free(rows);
    if (!filtered) return NULL;
    png = png_fixture_build(30, 20, 8, 2, 0, filtered, *out_len, 0, NULL, 0, NULL,
                            PNG_FIXTURE_ZIP_STORED, out_len);
    free(filtered);
    return png;
}

static void case_render_canvas(void) {
    yamd_theme light;
    yamd_theme dark;
    yamd_theme theme;
    yamd_canvas canvas;
    yamd_box *column = NULL;
    yamd_render_options options;
    yamd_rgba page, code_bg, head_bg, border, rule, bar, inline_bg, ink;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int dark_page_pixels = 0;

    /* --- A code block is a card spanning its column, not just its longest line. */
    YAMD_CHECK_INT(render_one("```\nx = 1\n```\n", 240.0, YAMD_THEME_LIGHT, NULL, 0, &column,
                              &canvas, &theme),
                   0);
    if (column) {
        page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
        code_bg = yamd_theme_color(&theme, YAMD_THEME_CODE_BACKGROUND);
        head_bg = yamd_theme_color(&theme, YAMD_THEME_CODE_HEADER_BACKGROUND);
        border = yamd_theme_color(&theme, YAMD_THEME_CODE_BORDER);
        /* The card starts on the column edge with a one-point border and a
         * rounded top-left corner; inside the rim the 40-point header is the
         * header token. Its right edge reaches the 240-point column even though
         * the block's own width is its longest line. */
        YAMD_CHECK(pixel_is(&canvas, 100, 0, border));
        YAMD_CHECK(pixel_is(&canvas, 5, 5, head_bg));
        YAMD_CHECK(pixel_is(&canvas, 235, 20, head_bg));
        YAMD_CHECK(pixel_is(&canvas, 0, 20, border));
        YAMD_CHECK(pixel_is(&canvas, 239, 20, border));
        /* A hairline divides the header from the padded body, whose surface is
         * the code background from y = 41 down to the card's bottom at 93.6. */
        YAMD_CHECK(pixel_is(&canvas, 100, 40, border));
        YAMD_CHECK(pixel_is(&canvas, 100, 60, code_bg));
        YAMD_CHECK(pixel_is(&canvas, 200, 60, code_bg));
        /* The card is 40 + 14 + 25.6 + 14 = 93.6 tall, then 12 points of
         * paragraph space show the page. */
        YAMD_CHECK(pixel_is(&canvas, 100, 100, page));
        yamd_box_free(column);
        yamd_canvas_free(&canvas);
        column = NULL;
    }

    /* --- A table: rounded outer card, tinted header, horizontal hairlines,
     * and NO vertical grid line between columns. */
    YAMD_CHECK_INT(render_one("| a | b |\n| - | - |\n| 1 | 2 |\n", 240.0, YAMD_THEME_LIGHT, NULL,
                              0, &column, &canvas, &theme),
                   0);
    if (column) {
        page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
        head_bg = yamd_theme_color(&theme, YAMD_THEME_TABLE_HEAD_BACKGROUND);
        border = yamd_theme_color(&theme, YAMD_THEME_TABLE_BORDER);
        YAMD_CHECK(pixel_is(&canvas, 60, 0, border));    /* top frame */
        YAMD_CHECK(pixel_is(&canvas, 0, 10, border));    /* left frame */
        YAMD_CHECK(pixel_is(&canvas, 0, 0, page));       /* rounded top-left corner */
        YAMD_CHECK(pixel_is(&canvas, 60, 10, head_bg));
        /* Two 120-point columns; body row is the second 41.6-point band. */
        YAMD_CHECK(pixel_is(&canvas, 60, 50, page));
        YAMD_CHECK(pixel_is(&canvas, 119, 10, head_bg)); /* no vertical line */
        YAMD_CHECK(pixel_is(&canvas, 120, 10, head_bg));
        YAMD_CHECK(pixel_is(&canvas, 119, 50, page));
        /* Header bottom hairline: y = 41.6 - 1 = 40.6, rounded to row 41. */
        YAMD_CHECK(pixel_is(&canvas, 60, 41, border));
        YAMD_CHECK(pixel_is(&canvas, 60, 42, page));
        YAMD_CHECK(pixel_is(&canvas, 60, 82, border));   /* card bottom border */
        YAMD_CHECK(pixel_is(&canvas, 60, 83, page));
        yamd_box_free(column);
        yamd_canvas_free(&canvas);
        column = NULL;
    }

    /* --- A thematic break is the rule token, one point tall. ---------------- */
    YAMD_CHECK_INT(render_one("p\n\n---\n", 240.0, YAMD_THEME_LIGHT, NULL, 0, &column, &canvas,
                              &theme),
                   0);
    if (column) {
        page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
        rule = yamd_theme_color(&theme, YAMD_THEME_RULE);
        /* The paragraph is 25.6 tall, then 12 points of its space and 12 of the
         * rule's: 49.6, rounded to row 50. */
        YAMD_CHECK(pixel_is(&canvas, 10, 50, rule));
        YAMD_CHECK(pixel_is(&canvas, 239, 50, rule));
        YAMD_CHECK(pixel_is(&canvas, 10, 49, page));
        YAMD_CHECK(pixel_is(&canvas, 10, 51, page));
        yamd_box_free(column);
        yamd_canvas_free(&canvas);
        column = NULL;
    }

    /* --- A quote is a rounded tinted callout panel spanning the column, with a
     * rounded accent pill floating in its left gutter (10pt inset, 4pt wide)
     * and 10pt top/bottom inner padding; text stays at x = 24. ------------- */
    YAMD_CHECK_INT(render_one("> q\n", 240.0, YAMD_THEME_LIGHT, NULL, 0, &column, &canvas, &theme),
                   0);
    if (column) {
        yamd_rgba quote_bg = yamd_theme_color(&theme, YAMD_THEME_QUOTE_BACKGROUND);
        bar = yamd_theme_color(&theme, YAMD_THEME_QUOTE_BAR);
        page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
        YAMD_CHECK(pixel_is(&canvas, 9, 20, quote_bg));  /* gutter left of bar */
        YAMD_CHECK(pixel_is(&canvas, 12, 20, bar));      /* bar centre */
        YAMD_CHECK(pixel_is(&canvas, 13, 20, bar));
        YAMD_CHECK(pixel_is(&canvas, 14, 20, quote_bg)); /* right of bar */
        YAMD_CHECK(pixel_is(&canvas, 0, 20, quote_bg));  /* panel left edge */
        /* The tint reaches the column's right edge, not just the text. */
        YAMD_CHECK(pixel_is(&canvas, 100, 5, quote_bg));
        YAMD_CHECK(pixel_is(&canvas, 235, 20, quote_bg));
        YAMD_CHECK(pixel_is(&canvas, 100, 44, quote_bg));
        YAMD_CHECK(pixel_is(&canvas, 100, 46, page));    /* panel bottom is 45.6 */
        YAMD_CHECK(pixel_is(&canvas, 0, 0, page));       /* rounded corner */
        yamd_box_free(column);
        yamd_canvas_free(&canvas);
        column = NULL;
    }

    /* --- Inline code is a rounded pill inset 0.12em from the run's box. ----- */
    YAMD_CHECK_INT(render_one("a `b` c\n", 240.0, YAMD_THEME_LIGHT, NULL, 0, &column, &canvas,
                              &theme),
                   0);
    if (column) {
        page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
        inline_bg = yamd_theme_color(&theme, YAMD_THEME_INLINE_CODE_BACKGROUND);
        /* "a " is 12 points with the reference metric, "b" is 9.6 wide and
         * starts at 12; the run box is 4.8..20.8, painted as a rounded pill
         * spanning rows 5..20 and columns 12..21. */
        YAMD_CHECK(pixel_is(&canvas, 10, 12, page));
        YAMD_CHECK(pixel_is(&canvas, 14, 12, inline_bg));
        YAMD_CHECK(pixel_is(&canvas, 21, 12, inline_bg));
        YAMD_CHECK(pixel_is(&canvas, 22, 12, page));
        YAMD_CHECK(pixel_is(&canvas, 16, 5, inline_bg)); /* centre of top row */
        YAMD_CHECK(pixel_is(&canvas, 16, 20, inline_bg));
        YAMD_CHECK(pixel_is(&canvas, 12, 5, page));      /* rounded pill corner */
        YAMD_CHECK(pixel_is(&canvas, 16, 4, page));      /* above run box */
        YAMD_CHECK(pixel_is(&canvas, 16, 21, page));     /* below run box */
        yamd_box_free(column);
        yamd_canvas_free(&canvas);
        column = NULL;
    }

    /* --- A glyph: coverage times the text token, on the run's baseline. ----- */
    {
        unsigned char *bytes = NULL;
        size_t len = 0;
        yamd_face *face = NULL;
        yamd_face_status status = YAMD_FACE_OK;
        yamd_font_chain *chain = NULL;
        int ink_count;

        if (font_fixture_build("Yamd Fixture", font_fixture_latin_glyphs, font_fixture_latin_count, 0,
                               &bytes, &len) == 0) {
            face = NULL;
            if (yamd_face_load_memory(bytes, len, &face, &status) == 0 && face) {
                chain = yamd_font_chain_new();
                if (chain) YAMD_CHECK_INT(yamd_font_chain_add(chain, face), 0);
            }
        }
        YAMD_CHECK(chain != NULL);
        if (chain) {
            YAMD_CHECK_INT(render_one("A\n", 240.0, YAMD_THEME_LIGHT, chain, 1, &column, &canvas,
                                      &theme),
                           0);
            if (column) {
                page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
                ink = yamd_theme_color(&theme, YAMD_THEME_TEXT);
                /* One em is 16 pixels, so the fixture's square [128, 896] lands
                 * on [2, 14] inside the glyph box: whole-pixel edges, exact
                 * coverage, no grey to argue about. */
                YAMD_CHECK(pixel_is(&canvas, 8, 9, ink));
                ink_count = ink_bbox(&canvas, page, &x0, &y0, &x1, &y1);
                YAMD_CHECK(ink_count >= 100);
                YAMD_CHECK(x0 >= 1 && x0 <= 3);
                YAMD_CHECK(x1 >= 13 && x1 <= 15);
                YAMD_CHECK(y0 >= 2 && y0 <= 5);
                YAMD_CHECK(y1 >= 13 && y1 <= 16);
                /* Below the baseline the run's box is empty: the square does not
                 * hang, and nothing painted a shadow. */
                YAMD_CHECK(count_color(&canvas, 0, 18, 240, 200, ink) == 0);
                yamd_box_free(column);
                column = NULL;
            }
            yamd_canvas_free(&canvas);

            /* The same square at heading size: a run is placed from its own
             * `size`, not from the body size, so an h1's em is 32 points and its
             * ink is a 24-point square - twice the 12-point one above. A
             * renderer that measured the glyph at the body size would pass every
             * body assertion and fail only here. */
            YAMD_CHECK_INT(render_one("# A\n", 240.0, YAMD_THEME_LIGHT, chain, 1, &column, &canvas,
                                      &theme),
                           0);
            if (column) {
                page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
                ink_count = ink_bbox(&canvas, page, &x0, &y0, &x1, &y1);
                YAMD_CHECK(ink_count >= 300);
                YAMD_CHECK(x1 - x0 + 1 >= 20);
                YAMD_CHECK(y1 - y0 + 1 >= 20);
                yamd_box_free(column);
                column = NULL;
            }
            yamd_canvas_free(&canvas);
        }
        if (chain) yamd_font_chain_free(chain);
        if (face) yamd_face_free(face);
        free(bytes);
    }

    /* --- A picture: the decoder's RGBA, scaled to the box, no placeholder. -- */
    {
        size_t png_len = 0;
        unsigned char *png = fixture_quad_png(&png_len);
        image_fixture fixture;

        YAMD_CHECK(png != NULL);
        if (png) {
            yamd_md_options md_options;
            yamd_layout_options layout_options;
            yamd_md_document *doc;
            yamd_rgba top_left = {10, 20, 30, 255};
            yamd_rgba top_right = {200, 20, 50, 255};
            yamd_rgba bottom_left = {10, 100, 30, 255};
            yamd_rgba bottom_right = {200, 100, 50, 255};

            memset(&fixture, 0, sizeof fixture);
            fixture.png = png;
            fixture.len = png_len;
            yamd_md_options_typora(&md_options);
            yamd_layout_options_init(&layout_options);
            layout_options.width = 240.0;
            layout_options.image_size = fixture_image_size;
            layout_options.image_ctx = &fixture;
            doc = yamd_md_parse("![p](a.png)\n", sizeof "![p](a.png)\n" - 1, &md_options);
            YAMD_CHECK(doc != NULL);
            column = doc ? yamd_layout_document(doc, &layout_options) : NULL;
            YAMD_CHECK(column != NULL);
            if (column) {
                yamd_theme_init(&theme, YAMD_THEME_LIGHT);
                YAMD_CHECK_INT(yamd_canvas_init(&canvas, 240, 200), 0);
                yamd_render_options_init(&options);
                options.width = 240.0;
                options.image_pixels = fixture_image_pixels;
                options.image_ctx = &fixture;
                YAMD_CHECK_INT(yamd_render_draw(&theme, column, NULL, &options, &canvas), 0);
                /* 30 x 20 at the top-left corner, bottom edge on the baseline.
                 * Four quadrants, so a blit that always samples (0,0) fails. */
                YAMD_CHECK(pixel_is(&canvas, 5, 5, top_left));
                YAMD_CHECK(pixel_is(&canvas, 25, 5, top_right));
                YAMD_CHECK(pixel_is(&canvas, 5, 15, bottom_left));
                YAMD_CHECK(pixel_is(&canvas, 25, 15, bottom_right));
                YAMD_CHECK(pixel_is(&canvas, 0, 0, top_left));
                YAMD_CHECK(pixel_is(&canvas, 29, 19, bottom_right));
                /* The row is 20 points of picture plus 8 of descent, so the page
                 * resumes below 28. */
                page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
                YAMD_CHECK(pixel_is(&canvas, 30, 10, page));
                YAMD_CHECK(pixel_is(&canvas, 10, 20, page));
                yamd_canvas_free(&canvas);
                yamd_box_free(column);
                column = NULL;
            }
            yamd_md_free(doc);
            yamd_image_free(fixture.decoded);
            free(png);
        }
    }

    /* --- Both themes put their ink in the same pixels. ---------------------- */
    /* A header that shares the page colour in one theme (white on white) is
     * still a surface: the mask counts "page or header" as background so the
     * border and body ink stay comparable across themes. */
    {
        static const char k_doc[] = "# Title\n"
                                    "\n"
                                    "text with `code` and ==mark==.\n"
                                    "\n"
                                    "> quoted\n"
                                    "\n"
                                    "```\n"
                                    "c\n"
                                    "```\n"
                                    "\n"
                                    "---\n"
                                    "\n"
                                    "| a | b |\n"
                                    "| - | - |\n"
                                    "| 1 | 2 |\n"
                                    "\n"
                                    "last\n";
        yamd_box *one = render_layout(k_doc, 240.0, NULL);
        yamd_box *two = render_layout(k_doc, 240.0, NULL);
        yamd_canvas light_canvas, dark_canvas;
        yamd_rgba light_page, dark_page, light_head, dark_head;
        int x, y, mismatch = 0, light_ink = 0, dark_ink = 0;

        YAMD_CHECK(one != NULL);
        YAMD_CHECK(two != NULL);
        yamd_theme_init(&light, YAMD_THEME_LIGHT);
        yamd_theme_init(&dark, YAMD_THEME_DARK);
        YAMD_CHECK_INT(yamd_canvas_init(&light_canvas, 240, 300), 0);
        YAMD_CHECK_INT(yamd_canvas_init(&dark_canvas, 240, 300), 0);
        yamd_render_options_init(&options);
        options.width = 240.0;
        if (one && two) {
            YAMD_CHECK_INT(yamd_render_draw(&light, one, NULL, &options, &light_canvas), 0);
            YAMD_CHECK_INT(yamd_render_draw(&dark, two, NULL, &options, &dark_canvas), 0);
        }
        light_page = yamd_theme_color(&light, YAMD_THEME_BACKGROUND);
        dark_page = yamd_theme_color(&dark, YAMD_THEME_BACKGROUND);
        light_head = yamd_theme_color(&light, YAMD_THEME_CODE_HEADER_BACKGROUND);
        dark_head = yamd_theme_color(&dark, YAMD_THEME_CODE_HEADER_BACKGROUND);
        for (y = 0; y < 300; y++) {
            for (x = 0; x < 240; x++) {
                int is_page_light = pixel_is(&light_canvas, x, y, light_page) ||
                                    pixel_is(&light_canvas, x, y, light_head);
                int is_page_dark = pixel_is(&dark_canvas, x, y, dark_page) ||
                                   pixel_is(&dark_canvas, x, y, dark_head);
                if (!is_page_light) light_ink++;
                if (!is_page_dark) dark_ink++;
                if (is_page_light != is_page_dark) mismatch++;
            }
        }
        /* A mismatch is either a surface that exists in one theme only, or a
         * geometry that moved - both are failures of "the theme is colour". */
        YAMD_CHECK_INT(mismatch, 0);
        YAMD_CHECK(light_ink > 2000);
        YAMD_CHECK_INT(dark_ink, light_ink);
        /* And the two themes are actually different: checking the mask alone
         * would pass if both tables were identical. */
        YAMD_CHECK(!rgba_same(yamd_canvas_at(&light_canvas, 5, 5),
                              yamd_canvas_at(&dark_canvas, 5, 5)));
        dark_page_pixels = count_color(&dark_canvas, 0, 0, 240, 300, dark_page);
        YAMD_CHECK(dark_page_pixels > 0);
        yamd_canvas_free(&light_canvas);
        yamd_canvas_free(&dark_canvas);
        yamd_box_free(one);
        yamd_box_free(two);
    }

    /* --- The clip is two numbers, and row 0 is the origin. ------------------ */
    {
        yamd_box *doc = render_layout("x\n\n```\nc\n```\n", 240.0, NULL);
        yamd_canvas clipped;

        YAMD_CHECK(doc != NULL);
        if (doc) {
            yamd_theme_init(&theme, YAMD_THEME_LIGHT);
            code_bg = yamd_theme_color(&theme, YAMD_THEME_CODE_BACKGROUND);
            YAMD_CHECK_INT(yamd_canvas_init(&clipped, 240, 60), 0);
            yamd_render_options_init(&options);
            options.width = 240.0;
            /* The paragraph is 25.6 tall, then 12 points of space: the code
             * block starts at 37.6. Put the origin there: the first row of the
             * canvas is the first row of the block. */
            options.origin_y = 37.6;
            options.viewport = 30.0;
            YAMD_CHECK_INT(yamd_render_draw(&theme, doc, NULL, &options, &clipped), 0);
            {
                yamd_rgba card_head = yamd_theme_color(&theme, YAMD_THEME_CODE_HEADER_BACKGROUND);
                yamd_rgba card_edge = yamd_theme_color(&theme, YAMD_THEME_CODE_BORDER);
                YAMD_CHECK(pixel_is(&clipped, 100, 0, card_edge));
                YAMD_CHECK(pixel_is(&clipped, 100, 20, card_head));
                YAMD_CHECK(count_color(&clipped, 0, 0, 240, 60, card_head) > 0);
                /* The body starts 40 points down, so row 45 is its surface. */
                YAMD_CHECK(pixel_is(&clipped, 100, 45, code_bg));
                YAMD_CHECK(count_color(&clipped, 0, 0, 240, 60, code_bg) > 0);
            }
            yamd_canvas_free(&clipped);

            /* A viewport that ends above the block paints none of it. */
            YAMD_CHECK_INT(yamd_canvas_init(&clipped, 240, 60), 0);
            options.origin_y = 0.0;
            options.viewport = 20.0;
            YAMD_CHECK_INT(yamd_render_draw(&theme, doc, NULL, &options, &clipped), 0);
            YAMD_CHECK_INT(count_color(&clipped, 0, 0, 240, 60, code_bg), 0);
            yamd_canvas_free(&clipped);
            yamd_box_free(doc);
        }
    }

    /* --- A translucent fill blends, and the direction is observable. -------- */
    {
        yamd_canvas blend;
        yamd_rgba black = {0, 0, 0, 64};
        yamd_rgba white = {255, 255, 255, 255};

        YAMD_CHECK_INT(yamd_canvas_init(&blend, 20, 20), 0);
        yamd_canvas_clear(&blend, white);
        yamd_canvas_fill(&blend, 0.0, 0.0, 20.0, 20.0, black);
        /* 64/255 of black over white is (255 * 191 + 127) / 255 = 191. A blend
         * that weighed the destination by the source alpha instead puts 64
         * there, so the two answers are 127 apart - not a rounding difference a
         * tolerance could hide. */
        YAMD_CHECK_INT(yamd_canvas_at(&blend, 5, 5).r, 191);
        YAMD_CHECK_INT(yamd_canvas_at(&blend, 5, 5).a, 255);
        yamd_canvas_free(&blend);
    }

    /* --- Missing input is refused, not crashed into. ------------------------ */
    YAMD_CHECK_INT(yamd_canvas_init(&canvas, 0, 10), -1);
    YAMD_CHECK_INT(yamd_canvas_init(&canvas, 10, -1), -1);
    yamd_canvas_free(&canvas);
    YAMD_CHECK_INT(yamd_render_draw(&light, NULL, NULL, NULL, &canvas), -1);
    {
        /* A canvas that failed to initialise has no pixels; a renderer that
         * trusted its caller would write through a NULL row here. */
        yamd_box dummy;
        memset(&dummy, 0, sizeof dummy);
        YAMD_CHECK_INT(yamd_render_draw(&light, &dummy, NULL, NULL, &canvas), -1);
    }
    YAMD_CHECK_INT(yamd_canvas_at(&canvas, 0, 0).a, 0);
    YAMD_CHECK_INT(yamd_canvas_at(NULL, 0, 0).a, 0);
    YAMD_CHECK_INT(yamd_canvas_image(&canvas, NULL, 1, 1, 0, 0, 1, 1), -1);
    YAMD_CHECK_INT(yamd_canvas_image(NULL, NULL, 1, 1, 0, 0, 1, 1), -1);
}

static int first_ink_x(const yamd_canvas *canvas, int row, yamd_rgba page) {
    int x, y;
    for (y = 0; y < canvas->height; y++)
        for (x = 0; x < canvas->width; x++)
            if (y == row && !pixel_is(canvas, x, y, page)) return x;
    return -1;
}

/* TC-REN-002: bold and italic are made at the composite, since the chain has no
 * bold or oblique face (lookup is by coverage). With the fixture's square glyph
 * the three shapes are exact:
 *   regular  a square, its left edge the same on the top row and the bottom one;
 *   bold     the same square drawn once more a sixteenth of an em to the right,
 *            so there is ink further right than the regular one - a plain copy
 *            of the regular glyph would fail this;
 *   italic   the same square sheared about the baseline: the top row starts
 *            further right than the bottom row. */
static void case_render_bold_italic(void) {
    unsigned char *bytes = NULL;
    size_t len = 0;
    yamd_face *face = NULL;
    yamd_face_status status = YAMD_FACE_OK;
    yamd_font_chain *chain = NULL;
    yamd_theme theme;
    yamd_box *column = NULL;
    yamd_canvas canvas;
    yamd_rgba page;
    int x0, y0, x1, y1, rx0, rx1, count_regular, count_bold;
    int bottom_row, top_row;
    int rx_left;

    if (font_fixture_build("Yamd Fixture", font_fixture_latin_glyphs, font_fixture_latin_count, 0,
                           &bytes, &len) != 0) {
        yamd_test_note("could not build the fixture face");
        return;
    }
    if (yamd_face_load_memory(bytes, len, &face, &status) != 0 || !face) {
        free(bytes);
        return;
    }
    chain = yamd_font_chain_new();
    YAMD_CHECK(chain != NULL);
    if (!chain) {
        yamd_face_free(face);
        free(bytes);
        return;
    }
    YAMD_CHECK_INT(yamd_font_chain_add(chain, face), 0);

    /* Regular "A": the reference for both. */
    YAMD_CHECK_INT(render_one("A\n", 240.0, YAMD_THEME_LIGHT, chain, 1, &column, &canvas, &theme), 0);
    page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
    count_regular = ink_bbox(&canvas, page, &x0, &y0, &x1, &y1);
    rx0 = x0; rx1 = x1;
    top_row = y0 + 1;
    bottom_row = y1 - 1;
    rx_left = first_ink_x(&canvas, top_row, page);
    YAMD_CHECK(rx_left >= 0);
    YAMD_CHECK_INT(first_ink_x(&canvas, bottom_row, page), rx_left); /* upright: same edge */
    yamd_box_free(column);
    column = NULL;
    yamd_canvas_free(&canvas);

    /* Bold: more ink, and further right. */
    YAMD_CHECK_INT(render_one("**A**\n", 240.0, YAMD_THEME_LIGHT, chain, 1, &column, &canvas, &theme),
                   0);
    count_bold = ink_bbox(&canvas, page, &x0, &y0, &x1, &y1);
    if (!(count_bold > count_regular && x1 >= rx1 + 1))
        yamd_test_note("bold ink %d vs regular %d; x1 %d vs %d", count_bold, count_regular, x1, rx1);
    YAMD_CHECK(count_bold > count_regular);
    YAMD_CHECK(x1 >= rx1 + 1);
    YAMD_CHECK(x0 <= rx0 + 1); /* it grew to the right, not to the left */
    yamd_box_free(column);
    column = NULL;
    yamd_canvas_free(&canvas);

    /* Italic: the top row leans right of the bottom row by a few pixels. */
    YAMD_CHECK_INT(render_one("*A*\n", 240.0, YAMD_THEME_LIGHT, chain, 1, &column, &canvas, &theme),
                   0);
    (void)ink_bbox(&canvas, page, &x0, &y0, &x1, &y1);
    top_row = y0 + 1;
    bottom_row = y1 - 1;
    {
        int top_left = first_ink_x(&canvas, top_row, page);
        int bottom_left = first_ink_x(&canvas, bottom_row, page);
        if (!(top_left >= bottom_left + 2))
            yamd_test_note("italic top row starts at %d, bottom row at %d", top_left, bottom_left);
        YAMD_CHECK(top_left >= bottom_left + 2);
        /* And it still ends within the advance the layout charged: the shear
         * moves pixels a few columns, it does not break the line. */
        YAMD_CHECK(x1 <= rx1 + 4);
    }
    yamd_box_free(column);
    yamd_canvas_free(&canvas);
    yamd_font_chain_free(chain);
    yamd_face_free(face);
    free(bytes);
}

/* TC-REN-003: the decoration rules. Drawn without fonts the glyph layer paints
 * nothing, so the only ink a run can leave is the rule itself - each style is
 * a pixel count and a position:
 *   plain text    no ink at all - the rules must not leak onto ordinary words;
 *   ~~A~~         one horizontal rule across the run, above the baseline;
 *   [A](url)      one horizontal rule below the baseline, spanning the label
 *                 (the theme's link colour is the run's ink; the rule is too).
 * The link rule sits lower than the strike rule on the same paragraph. */
static void case_render_rules(void) {
    yamd_theme theme;
    yamd_box *column = NULL;
    yamd_canvas canvas;
    yamd_rgba page;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0, n, strike_y = -1, link_y = -1;

    YAMD_CHECK_INT(render_one("A\n", 240.0, YAMD_THEME_LIGHT, NULL, 1, &column, &canvas, &theme),
                   0);
    page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
    n = ink_bbox(&canvas, page, &x0, &y0, &x1, &y1);
    YAMD_CHECK_INT(n, 0);
    yamd_box_free(column);
    column = NULL;
    yamd_canvas_free(&canvas);

    YAMD_CHECK_INT(render_one("~~A~~\n", 240.0, YAMD_THEME_LIGHT, NULL, 1, &column, &canvas,
                              &theme),
                   0);
    page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
    n = ink_bbox(&canvas, page, &x0, &y0, &x1, &y1);
    if (n == 0) yamd_test_note("strikethrough left no ink");
    YAMD_CHECK(n > 0);
    /* One point tall, as wide as the label's advance (8 points at this size),
     * and above where the link rule goes. */
    YAMD_CHECK(y1 - y0 <= 1);
    YAMD_CHECK(x1 - x0 >= 6);
    strike_y = y0;
    YAMD_CHECK(strike_y >= 8 && strike_y <= 16);
    /* The rule takes the run's own ink: the text token for a struck word. */
    YAMD_CHECK(pixel_is(&canvas, (x0 + x1) / 2, (y0 + y1) / 2,
                        yamd_theme_color(&theme, YAMD_THEME_TEXT)));
    yamd_box_free(column);
    column = NULL;
    yamd_canvas_free(&canvas);

    YAMD_CHECK_INT(render_one("[A](url)\n", 240.0, YAMD_THEME_LIGHT, NULL, 1, &column, &canvas,
                              &theme),
                   0);
    page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
    n = ink_bbox(&canvas, page, &x0, &y0, &x1, &y1);
    if (n == 0) yamd_test_note("link underline left no ink");
    YAMD_CHECK(n > 0);
    YAMD_CHECK(y1 - y0 <= 1);
    YAMD_CHECK(x1 - x0 >= 6);
    link_y = y0;
    YAMD_CHECK(link_y >= 15 && link_y <= 22);
    YAMD_CHECK(link_y > strike_y);
    /* A link's rule is in the link token, not the body ink. */
    YAMD_CHECK(pixel_is(&canvas, (x0 + x1) / 2, (y0 + y1) / 2,
                        yamd_theme_color(&theme, YAMD_THEME_LINK)));
    yamd_box_free(column);
    yamd_canvas_free(&canvas);
}

/* TC-REN-004: the selection is painted underneath the ink. With a real glyph
 * face, the selected run's glyph pixels must survive the highlight: the plain
 * document and the one with the first "A" selected have the same number of
 * text-coloured pixels, and some of them lie inside the highlight rectangle.
 * The old order filled the bar after drawing its glyphs, so the bar replaced
 * the selected text with a blank blue rectangle. */
static void case_render_selection_under_ink(void) {
    unsigned char *bytes = NULL;
    size_t len = 0;
    yamd_face *face = NULL;
    yamd_face_status status = YAMD_FACE_OK;
    yamd_font_chain *chain = NULL;
    yamd_theme theme;
    yamd_box *column = NULL;
    yamd_canvas canvas;
    yamd_rgba page, ink, sel;
    int ink_plain, ink_selected, sel_pixels, ink_in_bar = 0;
    int x, y, sx0, sy0, sx1, sy1;

    if (font_fixture_build("Yamd Fixture", font_fixture_latin_glyphs, font_fixture_latin_count, 0,
                           &bytes, &len) != 0) {
        yamd_test_note("could not build the fixture face");
        return;
    }
    if (yamd_face_load_memory(bytes, len, &face, &status) != 0 || !face) {
        free(bytes);
        return;
    }
    chain = yamd_font_chain_new();
    YAMD_CHECK(chain != NULL);
    if (!chain) {
        yamd_face_free(face);
        free(bytes);
        return;
    }
    YAMD_CHECK_INT(yamd_font_chain_add(chain, face), 0);

    YAMD_CHECK_INT(render_one("A A\n", 240.0, YAMD_THEME_LIGHT, chain, 1, &column, &canvas, &theme),
                   0);
    page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
    ink = yamd_theme_color(&theme, YAMD_THEME_TEXT);
    if (column) {
        ink_plain = count_color(&canvas, 0, 0, canvas.width, canvas.height, ink);
        YAMD_CHECK(ink_plain > 50);
        YAMD_CHECK(count_color(&canvas, 0, 0, canvas.width, canvas.height,
                               yamd_theme_color(&theme, YAMD_THEME_SELECTION_BACKGROUND)) == 0);
        yamd_box_free(column);
        column = NULL;
    } else {
        ink_plain = 0;
    }
    yamd_canvas_free(&canvas);

    YAMD_CHECK_INT(render_one_selected("A A\n", 240.0, YAMD_THEME_LIGHT, chain, 0, 1, &column,
                                       &canvas, &theme),
                   0);
    sel = yamd_theme_color(&theme, YAMD_THEME_SELECTION_BACKGROUND);
    sel_pixels = count_color(&canvas, 0, 0, canvas.width, canvas.height, sel);
    ink_selected = count_color(&canvas, 0, 0, canvas.width, canvas.height, ink);
    YAMD_CHECK(sel_pixels > 0);
    /* Every glyph pixel of the plain drawing is still there: the highlight did
     * not erase the selected "A". */
    YAMD_CHECK_INT(ink_selected, ink_plain);
    sx0 = canvas.width;
    sy0 = canvas.height;
    sx1 = -1;
    sy1 = -1;
    for (y = 0; y < canvas.height; y++) {
        for (x = 0; x < canvas.width; x++) {
            if (!pixel_is(&canvas, x, y, sel)) continue;
            if (x < sx0) sx0 = x;
            if (x > sx1) sx1 = x;
            if (y < sy0) sy0 = y;
            if (y > sy1) sy1 = y;
        }
    }
    if (sx1 >= sx0 && sy1 >= sy0)
        ink_in_bar = count_color(&canvas, sx0, sy0, sx1 + 1, sy1 + 1, ink);
    if (ink_in_bar == 0) yamd_test_note("the highlight bar has no glyph ink inside it");
    YAMD_CHECK(ink_in_bar > 0);
    /* And the page outside the bar is still the page (one glyph wide bar). */
    if (sx1 >= sx0 && sx1 + 4 < canvas.width)
        YAMD_CHECK(pixel_is(&canvas, sx1 + 4, sy0, page) || pixel_is(&canvas, sx1 + 4, sy0, ink));
    if (column) yamd_box_free(column);
    yamd_canvas_free(&canvas);
    yamd_font_chain_free(chain);
    yamd_face_free(face);
    free(bytes);
}

/* Finds the first image box and its top-left in the column coordinates. */
static int find_image_box_at(const yamd_box *box, double ox, double oy, const yamd_box **out,
                             double *ix, double *iy) {
    const yamd_box *child;
    double ax, ay;
    if (!box) return 0;
    ax = ox + box->x;
    ay = oy + box->y;
    if (box->type == YAMD_BOX_IMAGE) {
        *out = box;
        *ix = ax;
        *iy = ay;
        return 1;
    }
    for (child = box->first_child; child; child = child->next)
        if (find_image_box_at(child, ax, ay, out, ix, iy)) return 1;
    return 0;
}

/* TC-REN-005: a centred wrapper puts its block's ink in the middle, and an
 * image without pixels draws the alt-text label as a tinted pill at the box
 * the layout gave it. The document has only the image inside the wrapper, so
 * the pill's centre must sit at half the canvas width and its fill is the
 * inline-code token rather than the page. */
static void case_render_center_label(void) {
    static const char k_md[] =
        "<div align=\"center\">\n"
        "\n"
        "![badge](https://example.invalid/badge.svg)\n"
        "\n"
        "</div>\n";
    yamd_md_options md_options;
    yamd_layout_options layout_options;
    yamd_render_options options;
    yamd_md_document *doc;
    yamd_box *column;
    yamd_canvas canvas;
    yamd_theme theme;
    const yamd_box *image = NULL;
    yamd_rgba page, pill;
    double ix = 0.0, iy = 0.0;
    int px, py;

    yamd_md_options_typora(&md_options);
    doc = yamd_md_parse(k_md, sizeof k_md - 1, &md_options);
    YAMD_CHECK(doc != NULL);
    if (!doc) return;
    yamd_layout_options_init(&layout_options);
    layout_options.width = 240.0;
    layout_options.image_label_fallback = 1;
    column = yamd_layout_document(doc, &layout_options);
    YAMD_CHECK(column != NULL);
    if (!column) {
        yamd_md_free(doc);
        return;
    }
    YAMD_CHECK(find_image_box_at(column, 0.0, 0.0, &image, &ix, &iy));
    YAMD_CHECK(image != NULL);
    if (!image) {
        yamd_box_free(column);
        yamd_md_free(doc);
        return;
    }
    YAMD_CHECK_NEAR(ix + image->w / 2.0, 120.0, 0.001);
    YAMD_CHECK(image->alt != NULL && strcmp(image->alt, "badge") == 0);

    yamd_theme_init(&theme, YAMD_THEME_LIGHT);
    YAMD_CHECK_INT(yamd_canvas_init(&canvas, 240, 200), 0);
    yamd_render_options_init(&options);
    options.width = 240.0;
    YAMD_CHECK_INT(yamd_render_draw(&theme, column, NULL, &options, &canvas), 0);
    page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
    pill = yamd_theme_color(&theme, YAMD_THEME_INLINE_CODE_BACKGROUND);
    px = (int)(ix + 2.0);
    py = (int)(iy + 2.0);
    YAMD_CHECK(pixel_is(&canvas, px, py, pill));
    YAMD_CHECK(pixel_is(&canvas, (int)(ix - 2.0), py, page));
    YAMD_CHECK(pixel_is(&canvas, (int)(ix + image->w + 1.0), py, page));

    yamd_canvas_free(&canvas);
    yamd_box_free(column);
    yamd_md_free(doc);
}

/* TC-REN-006: glyph coverage is gamma-corrected before compositing (0.82,
 * the curve CUI's native text atlas uses). A 50% coverage sample must land at
 * the gamma value, not at linear 128: without the curve dark-on-light edges
 * read lighter than the source view's text and the rendered document looks
 * fuzzy next to it. Zero and full coverage stay exact. */
static void case_render_glyph_gamma(void) {
    yamd_theme theme;
    yamd_canvas canvas;
    yamd_bitmap bmp;
    yamd_rgba page, ink, got;
    unsigned char cov;
    int cov_gamma;

    yamd_theme_init(&theme, YAMD_THEME_LIGHT);
    page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
    ink = yamd_theme_color(&theme, YAMD_THEME_TEXT);
    YAMD_CHECK_INT(yamd_canvas_init(&canvas, 3, 1), 0);
    yamd_canvas_clear(&canvas, page);
    memset(&bmp, 0, sizeof bmp);
    bmp.width = 1;
    bmp.height = 1;
    bmp.pixels = &cov;

    cov = 128;
    cov_gamma = (int)(pow(128.0 / 255.0, 0.82) * 255.0 + 0.5);
    YAMD_CHECK_INT(cov_gamma, 145);
    yamd_canvas_glyph(&canvas, &bmp, 0.0, 0.0, ink);
    got = yamd_canvas_at(&canvas, 0, 0);
    YAMD_CHECK_INT(got.r, ((unsigned)ink.r * (unsigned)cov_gamma +
                           (unsigned)page.r * (255u - (unsigned)cov_gamma) + 127u) / 255u);
    YAMD_CHECK_INT(got.g, ((unsigned)ink.g * (unsigned)cov_gamma +
                           (unsigned)page.g * (255u - (unsigned)cov_gamma) + 127u) / 255u);
    YAMD_CHECK_INT(got.b, ((unsigned)ink.b * (unsigned)cov_gamma +
                           (unsigned)page.b * (255u - (unsigned)cov_gamma) + 127u) / 255u);
    /* Linear coverage would have produced a lighter pixel. */
    YAMD_CHECK(got.r != ((unsigned)ink.r * 128u + (unsigned)page.r * 127u + 127u) / 255u ||
               ink.r == page.r);

    /* Empty coverage leaves the page, full coverage is the ink exactly. */
    yamd_canvas_clear(&canvas, page);
    cov = 0;
    yamd_canvas_glyph(&canvas, &bmp, 0.0, 0.0, ink);
    YAMD_CHECK(pixel_is(&canvas, 0, 0, page));
    cov = 255;
    yamd_canvas_glyph(&canvas, &bmp, 1.0, 0.0, ink);
    YAMD_CHECK(pixel_is(&canvas, 1, 0, ink));
    /* The sheared blit shares the same curve. */
    yamd_canvas_clear(&canvas, page);
    cov = 128;
    yamd_canvas_glyph_sheared(&canvas, &bmp, 2.0, 0.0, ink, 0.21, 0.0);
    YAMD_CHECK(pixel_is(&canvas, 2, 0, got));

    yamd_canvas_free(&canvas);
}

static const yamd_box *find_styled_run(const yamd_box *box, unsigned flag, double oy,
                                       double *abs_y) {
    const yamd_box *hit = NULL;
    double ay = oy + box->y;
    for (const yamd_box *c = box->first_child; c; c = c->next) {
        hit = find_styled_run(c, flag, ay, abs_y);
        if (hit) return hit;
    }
    if (box->type == YAMD_BOX_RUN && (box->style & flag)) {
        *abs_y = ay;
        return box;
    }
    return NULL;
}

static const yamd_box *find_role(const yamd_box *box, yamd_box_role role, double *abs_y) {
    double ay = *abs_y + box->y;
    for (const yamd_box *c = box->first_child; c; c = c->next) {
        const yamd_box *hit = find_role(c, role, &ay);
        if (hit) return hit;
    }
    if (box->role == role) {
        *abs_y = ay;
        return box;
    }
    return NULL;
}

/* TC-REN-007: 文档元素美化回归——斑马纹、引用内边距、超链接下划线避让下行部、
 * 任务勾选强调色与对勾、六套内置主题的表/引用配色对比度。 */
static void case_render_style_beautify(void) {
    yamd_theme theme;
    yamd_box *column = NULL;
    yamd_canvas canvas;
    yamd_rgba page, alt, border, muted, link;
    const yamd_box *run, *quote;

    /* 1. Alternating body rows carry the zebra tint; header and odd rows do not. */
    YAMD_CHECK_INT(render_one("| h |\n|-|\n|r1|\n|r2|\n|r3|\n", 240.0, YAMD_THEME_LIGHT, NULL, 0,
                              &column, &canvas, &theme),
                   0);
    page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
    alt = yamd_theme_color(&theme, YAMD_THEME_TABLE_ALT_BACKGROUND);
    border = yamd_theme_color(&theme, YAMD_THEME_TABLE_BORDER);
    YAMD_CHECK(pixel_is(&canvas, 60, 20, yamd_theme_color(&theme, YAMD_THEME_TABLE_HEAD_BACKGROUND)));
    YAMD_CHECK(pixel_is(&canvas, 60, 60, page)); /* body row 1: plain */
    YAMD_CHECK(pixel_is(&canvas, 60, 90, alt));  /* body row 2: zebra */
    YAMD_CHECK(pixel_is(&canvas, 60, 130, page));/* body row 3: plain again */
    YAMD_CHECK(pixel_is(&canvas, 60, 82, border));/* row 1 bottom hairline */
    yamd_box_free(column);
    yamd_canvas_free(&canvas);

    /* 2. Quote inner vertical padding places first line's top at LAY_QUOTE_PAD_Y = 10. */
    YAMD_CHECK_INT(render_one("> hello\n", 240.0, YAMD_THEME_LIGHT, NULL, 0, &column, &canvas,
                              &theme),
                   0);
    {
        double qy = 0.0;
        quote = find_role(column, YAMD_BOX_ROLE_QUOTE, &qy);
        YAMD_CHECK(quote != NULL && quote->first_child != NULL);
        if (quote && quote->first_child) {
            YAMD_CHECK_NEAR(qy, 0.0, 0.001);
            YAMD_CHECK_NEAR(quote->first_child->y, 10.0, 0.001);
            YAMD_CHECK_NEAR(quote->h, 25.6 + 20.0, 0.001);
        }
    }
    yamd_box_free(column);
    yamd_canvas_free(&canvas);

    /* 3. Link underline sits 0.15em below the baseline (at least 2pt), clear of
     * descenders, whereas a plain underline sits at +2pt. */
    YAMD_CHECK_INT(render_one("[g](url)\n", 240.0, YAMD_THEME_LIGHT, NULL, 1, &column, &canvas,
                              &theme),
                   0);
    {
        double ry = 0.0, baseline, expected_row;
        run = find_styled_run(column, YAMD_FONT_LINK, 0.0, &ry);
        YAMD_CHECK(run != NULL);
        link = yamd_theme_color(&theme, YAMD_THEME_LINK);
        if (run) {
            baseline = ry + run->baseline;
            expected_row = floor(baseline + 0.15 * run->size + 0.5);
            YAMD_CHECK(count_color(&canvas, 0, (int)expected_row, 240,
                                   (int)expected_row + 1, link) > 0);
            YAMD_CHECK(count_color(&canvas, 0, (int)floor(baseline + 0.5),
                                   240, (int)floor(baseline + 0.5) + 1, link) == 0);
        }
    }
    yamd_box_free(column);
    yamd_canvas_free(&canvas);

    /* 4. Checkbox: unchecked is a muted rounded outline with a page-coloured
     * centre; checked fills with LINK accent and draws a contrasting tick. */
    {
        yamd_box box;
        yamd_render_options ropts;
        yamd_theme_init(&theme, YAMD_THEME_LIGHT);
        yamd_canvas_init(&canvas, 64, 64);
        yamd_render_options_init(&ropts);
        ropts.draw_text = 0;
        page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
        link = yamd_theme_color(&theme, YAMD_THEME_LINK);
        yamd_canvas_clear(&canvas, page);

        memset(&box, 0, sizeof box);
        box.type = YAMD_BOX_CHECKBOX;
        box.w = 16.0;
        box.h = 16.0;
        box.checked = 1;
        YAMD_CHECK_INT(yamd_render_block(&theme, &box, 8.0, 8.0, NULL, &ropts, &canvas), 0);
        YAMD_CHECK(count_color(&canvas, 0, 0, 64, 64, link) > 60);
        {
            yamd_rgba white = { 255, 255, 255, 255 };
            YAMD_CHECK(count_color(&canvas, 8, 8, 26, 26, white) >= 6);
        }

        box.checked = 0;
        muted = yamd_theme_color(&theme, YAMD_THEME_TEXT_MUTED);
        yamd_canvas_clear(&canvas, page);
        YAMD_CHECK_INT(yamd_render_block(&theme, &box, 8.0, 8.0, NULL, &ropts, &canvas), 0);
        YAMD_CHECK(pixel_is(&canvas, 16, 16, page)); /* empty centre */
        YAMD_CHECK(count_color(&canvas, 8, 8, 26, 26, muted) >= 20);
        YAMD_CHECK(count_color(&canvas, 8, 8, 26, 26, link) == 0);
        yamd_canvas_free(&canvas);

        /* Night theme: bright accent tick flips to dark ink so it stays legible. */
        yamd_theme_init(&theme, YAMD_THEME_DARK);
        box.checked = 1;
        yamd_canvas_init(&canvas, 64, 64);
        yamd_canvas_clear(&canvas, yamd_theme_color(&theme, YAMD_THEME_BACKGROUND));
        YAMD_CHECK_INT(yamd_render_block(&theme, &box, 8.0, 8.0, NULL, &ropts, &canvas), 0);
        {
            yamd_rgba dark_ink = { 13, 17, 23, 255 };
            YAMD_CHECK(count_color(&canvas, 8, 8, 26, 26, dark_ink) >= 6);
        }
        yamd_canvas_free(&canvas);
    }

    /* 5. Palette harmony across all six built-in themes: quote bar contrasts
     * with its panel, zebra is a distinct subtle step from page and header, and
     * quote body ink (TEXT_MUTED) keeps WCAG AA contrast on its panel. */
    {
        static const char *names[6] = { "github", "night", "newsprint", "pixyll", "whitey", "gothic" };
        size_t i;
        for (i = 0; i < 6; i++) {
            yamd_theme t;
            yamd_rgba bg, head, talt, qbar, qbg, tmuted;
            YAMD_CHECK_INT(yamd_theme_init_named(&t, names[i]), 1);
            bg = yamd_theme_color(&t, YAMD_THEME_BACKGROUND);
            head = yamd_theme_color(&t, YAMD_THEME_TABLE_HEAD_BACKGROUND);
            talt = yamd_theme_color(&t, YAMD_THEME_TABLE_ALT_BACKGROUND);
            qbar = yamd_theme_color(&t, YAMD_THEME_QUOTE_BAR);
            qbg = yamd_theme_color(&t, YAMD_THEME_QUOTE_BACKGROUND);
            tmuted = yamd_theme_color(&t, YAMD_THEME_TEXT_MUTED);
            YAMD_CHECK(!rgba_same(talt, bg));
            YAMD_CHECK(!rgba_same(talt, head));
            YAMD_CHECK(!rgba_same(qbar, qbg));
            YAMD_CHECK(yamd_theme_contrast(qbar, qbg) >= 2.0);
            YAMD_CHECK(yamd_theme_contrast(tmuted, qbg) >= 4.5);
        }
    }
}

/* 6. GitHub Alerts (FR-MD-017): a quote with admonition 1..5 reserves a 26pt
 * header strip, paints its theme accent bar and tinted panel, draws a kind
 * icon in the header, and keeps every kind visually distinct. Plain quotes
 * keep their original height (checked in TC-REN-001). */
static void case_render_alerts(void) {
    static const char *const docs[5] = {
        "> [!NOTE]\n> body\n", "> [!TIP]\n> body\n", "> [!IMPORTANT]\n> body\n",
        "> [!WARNING]\n> body\n", "> [!CAUTION]\n> body\n"
    };
    static const char *const titles[5] = { "Note", "Tip", "Important", "Warning", "Caution" };
    yamd_rgba accents[5], tints[5];
    int i, j;

    for (i = 0; i < 5; i++) {
        yamd_theme theme;
        yamd_canvas canvas;
        yamd_box *column = NULL;
        const yamd_box *quote;
        double qy = 0.0;

        YAMD_CHECK_INT(render_one(docs[i], 240.0, YAMD_THEME_LIGHT, NULL, 0, &column, &canvas,
                                  &theme),
                       0);
        YAMD_CHECK(column != NULL);
        if (!column) continue;
        quote = find_role(column, YAMD_BOX_ROLE_QUOTE, &qy);
        YAMD_CHECK(quote != NULL);
        if (quote) {
            yamd_rgba page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
            yamd_rgba accent = yamd_theme_color(&theme,
                                                (yamd_theme_token)(YAMD_THEME_ALERT_NOTE + i));
            yamd_rgba tint = yamd_theme_admonition_background(&theme, i + 1);
            yamd_rgba ink = { 255, 255, 255, 255 };
            if (yamd_theme_luminance(accent) > 0.35) {
                ink.r = 13; ink.g = 17; ink.b = 23; ink.a = 255;
            }
            YAMD_CHECK_INT(quote->admonition, i + 1);
            YAMD_CHECK_NEAR(quote->h, 71.6, 0.01); /* 25.6 body + 20 pad + 26 header */
            YAMD_CHECK_NEAR(qy, 0.0, 0.01);
            /* Accent bar (x 10..14) spans the full panel including the header. */
            YAMD_CHECK(pixel_is(&canvas, 12, 30, accent));
            YAMD_CHECK(pixel_is(&canvas, 12, 60, accent));
            /* The tinted panel covers both header and body, then stops at 71.6. */
            YAMD_CHECK(pixel_is(&canvas, 100, 5, tint));
            YAMD_CHECK(pixel_is(&canvas, 100, 45, tint));
            YAMD_CHECK(pixel_is(&canvas, 100, 72, page));
            /* The 14pt icon badge sits at the content indent in the header. */
            YAMD_CHECK(count_color(&canvas, 24, 16, 38, 30, accent) > 70);
            YAMD_CHECK(count_color(&canvas, 24, 16, 38, 30, ink) >= 4);
            accents[i] = accent;
            tints[i] = tint;
            YAMD_CHECK(strcmp(yamd_theme_admonition_title(i + 1), titles[i]) == 0);
        }
        yamd_box_free(column);
        yamd_canvas_free(&canvas);
    }
    for (i = 0; i < 5; i++) {
        YAMD_CHECK(!rgba_same(accents[i], tints[i]));
        for (j = i + 1; j < 5; j++) {
            YAMD_CHECK(!rgba_same(accents[i], accents[j]));
            YAMD_CHECK(!rgba_same(tints[i], tints[j]));
        }
    }

    /* Dark themes use their own accent and tint tokens, never the light pair. */
    {
        yamd_theme dark;
        yamd_theme_init(&dark, YAMD_THEME_DARK);
        for (i = 0; i < 5; i++) {
            YAMD_CHECK(!rgba_same(yamd_theme_color(&dark,
                                                   (yamd_theme_token)(YAMD_THEME_ALERT_NOTE + i)),
                                  accents[i]));
            YAMD_CHECK(!rgba_same(yamd_theme_admonition_background(&dark, i + 1), tints[i]));
        }
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-REN-001", "绘制：页面、代码底、表头底、线、引用条、字形与图片落到像素上", 4,
      case_render_canvas },
    { "TC-REN-002", "粗斜体字形：粗体更宽更实、斜体上端右倾，都由合成而来", 4,
      case_render_bold_italic },
    { "TC-REN-003", "装饰线：删除线穿过字身上方、链接下划线在基线下方，普通文字不被画线", 4,
      case_render_rules },
    { "TC-REN-004", "选区在墨迹之下：选中字的字形仍画出墨色，高亮条只垫在字后面", 4,
      case_render_selection_under_ink },
    { "TC-REN-005", "居中容器与图片占位：居中块的盒子落在中间，无像素的图片画出 alt 标签底色", 4,
      case_render_center_label },
    { "TC-REN-006", "字形 gamma 合成：50% 覆盖按 0.82 曲线变深（145 而非 128）、0/255 覆盖保持页面/墨色、倾斜路径同曲线", 4,
      case_render_glyph_gamma },
    { "TC-REN-007", "样式美化：表格斑马纹、引用内边距、链接下划线避让、勾选强调色与六套主题对比度", 4,
      case_render_style_beautify },
    { "TC-REN-008", "GitHub Alerts 绘制（FR-MD-017）：5 种提示块各有标题、图标、强调色与底色且互不相同，面板保留 26pt 头部", 4,
      case_render_alerts }
};

const yamd_test_suite yamd_suite_render = { "render", k_cases,
                                            (int)(sizeof k_cases / sizeof k_cases[0]) };
