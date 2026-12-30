/* The reading view: a Markdown document painted into a frame (docs/03 §3.2,
 * docs/06 §6.5.4).
 *
 * TC-VIEW-001 is a pixel-level check of `shell/doc_view` in a headless context;
 * TC-VIEW-002 runs the same thing through three real frames of the shell and
 * reads the window back with the software renderer - "the document is in the
 * frame", which is what a person would call "it opens".
 *
 * The strongest assertion is not any single colour: it is that the view's
 * pixels are `render`'s pixels. The view may decide *which* blocks to draw and
 * where the scroll is; it may not invent a geometry. So the test lays the same
 * document out again, draws it straight into a canvas with the same scroll
 * offset, and compares every pixel of the content area.
 */
#include "test.h"

#include <cui/cui_render.h>

#include "core/doc.h"
#include "core/font_chain.h"
#include "core/font_file.h"
#include "core/glyph_cache.h"
#include "core/layout.h"
#include "core/md.h"
#include "core/raster.h"
#include "core/render.h"
#include "core/theme.h"
#include "font_fixture.h"
#include "png_fixture.h"
#include "service/image.h"
#include "service/settings.h"
#include "shell/app.h"
#include "shell/doc_view.h"
#include "shell/shell.h"
#include "shell/ui_cui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int same_rgba(yamd_rgba a, yamd_rgba b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static int pixel_is(const yamd_canvas *canvas, int x, int y, yamd_rgba color) {
    return same_rgba(yamd_canvas_at(canvas, x, y), color);
}

/* One document that has every surface the view paints: a paragraph, a code
 * block, a quote (its bar), a table (its head and its grid) and a rule. */
static const char k_doc[] = "# Title\n"
                            "\n"
                            "para\n"
                            "\n"
                            "```\n"
                            "code\n"
                            "```\n"
                            "\n"
                            "one\n"
                            "\n"
                            "two\n"
                            "\n"
                            "three\n"
                            "\n"
                            "four\n"
                            "\n"
                            "five\n"
                            "\n"
                            "six\n";

static void paint_view(yamd_doc_view *view, yamd_ui *ui, float w, float h) {
    YAMD_CHECK_INT(yamd_doc_view_paint(view, ui, 0.0f, 0.0f, w, h), 0);
}

/* The first row of the canvas that holds the code background inside the content
 * column, or -1. */
static int first_code_row(const yamd_canvas *canvas, yamd_rgba code_bg) {
    int y;
    if (!canvas) return -1;
    for (y = 0; y < canvas->height; y++) {
        if (pixel_is(canvas, 200, y, code_bg)) return y;
    }
    return -1;
}

static void case_view_document(void) {
    yamd_ui *ui = yamd_ui_create(400, 300, 1.0f);
    yamd_doc_view view;
    yamd_theme light, dark;
    yamd_canvas reference;
    yamd_rgba page, code_bg, head_bg, edge;
    const yamd_canvas *canvas;
    double code_top = -1.0;
    double total = 0.0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_theme_init(&light, YAMD_THEME_LIGHT);
    yamd_theme_init(&dark, YAMD_THEME_DARK);
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, k_doc, sizeof k_doc - 1), 0);
    yamd_doc_view_set_theme(&view, YAMD_THEME_LIGHT);

    /* --- The page, the margin, and the code block's band. ----------------- */
    paint_view(&view, ui, 400.0f, 300.0f);
    canvas = yamd_doc_view_canvas(&view);
    YAMD_CHECK(canvas != NULL);
    if (!canvas) {
        yamd_doc_view_free(&view);
        yamd_ui_destroy(ui);
        return;
    }
    YAMD_CHECK_INT(canvas->width, 400);
    YAMD_CHECK_INT(canvas->height, 300);
    page = yamd_theme_color(&light, YAMD_THEME_BACKGROUND);
    code_bg = yamd_theme_color(&light, YAMD_THEME_CODE_BACKGROUND);
    head_bg = yamd_theme_color(&light, YAMD_THEME_CODE_HEADER_BACKGROUND);
    edge = yamd_theme_color(&light, YAMD_THEME_CODE_BORDER);
    /* An h1 is 32 points, so its line box is 51.2 and it carries 19.2 above and
     * 4.8 below: the paragraph starts at 75.2, is 25.6 tall, and the code block
     * begins at 112.8 (75.2 + 25.6 + 12). Both are checked against the layout
     * rather than against a remembered number: the whole point of the view is
     * that the boxes decide. */
    {
        yamd_md_options md_options;
        yamd_layout_options options;
        yamd_md_document *doc;
        yamd_box *column;
        const yamd_box *block;

        yamd_md_options_typora(&md_options);
        yamd_layout_options_init(&options);
        options.width = 352.0;
        doc = yamd_md_parse(k_doc, sizeof k_doc - 1, &md_options);
        YAMD_CHECK(doc != NULL);
        column = doc ? yamd_layout_document(doc, &options) : NULL;
        YAMD_CHECK(column != NULL);
        if (column) {
            /* The column has already stacked its children, so the code box's
             * own `y` is its top in document coordinates. */
            for (block = column->first_child; block; block = block->next) {
                if (block->role == YAMD_BOX_ROLE_CODE) {
                    code_top = block->y;
                    break;
                }
            }
        }
        if (column) total = column->h;
        /* The view's total is the index's; the column's height is the same sum. */
        YAMD_CHECK(fabs(view.total_height - (column ? column->h : 0.0)) < 0.01);
        /* The block opens with its 40-point header strip; the code surface sits
         * below the divider. Both span the content column (24 .. 376) inside
         * the one-point border. */
        YAMD_CHECK(pixel_is(canvas, 200, (int)(code_top + 20.0), head_bg));
        YAMD_CHECK(pixel_is(canvas, 200, (int)(code_top + 50.0), code_bg));
        YAMD_CHECK(pixel_is(canvas, 200, 5, page));
        /* The content column starts at the padding and ends at the padding
         * from the right edge: 24 .. 376. */
        YAMD_CHECK(pixel_is(canvas, 23, (int)(code_top + 20.0), page));
        YAMD_CHECK(pixel_is(canvas, 24, (int)(code_top + 20.0), edge));
        YAMD_CHECK(pixel_is(canvas, 25, (int)(code_top + 20.0), head_bg));
        YAMD_CHECK(pixel_is(canvas, 375, (int)(code_top + 20.0), edge));
        YAMD_CHECK(pixel_is(canvas, 376, (int)(code_top + 20.0), page));
        yamd_box_free(column);
        yamd_md_free(doc);
    }
    YAMD_CHECK(code_top > 0.0);
    YAMD_CHECK(total > 0.0);

    /* --- The view is a window onto `render`, not a second renderer. ------- */
    {
        yamd_md_options md_options;
        yamd_layout_options options;
        yamd_render_options ropts;
        yamd_md_document *doc;
        yamd_box *column;
        int x, y, mismatch = 0;

        yamd_md_options_typora(&md_options);
        yamd_layout_options_init(&options);
        options.width = 352.0;
        doc = yamd_md_parse(k_doc, sizeof k_doc - 1, &md_options);
        YAMD_CHECK(doc != NULL);
        column = doc ? yamd_layout_document(doc, &options) : NULL;
        YAMD_CHECK(column != NULL);
        /* A 120-point viewport, so the 20-point scroll is a real offset: a
         * document shorter than the window clamps to 0 and the comparison would
         * pass without ever testing the scroll. */
        YAMD_CHECK_INT(yamd_canvas_init(&reference, 352, 120), 0);
        yamd_render_options_init(&ropts);
        ropts.width = 352.0;
        ropts.origin_y = 20.0;
        ropts.viewport = 120.0;
        YAMD_CHECK_INT(yamd_render_draw(&light, column, NULL, &ropts, &reference), 0);
        YAMD_CHECK_INT(yamd_doc_view_scroll_to(&view, 20.0), 0);
        paint_view(&view, ui, 400.0f, 120.0f);
        canvas = yamd_doc_view_canvas(&view);
        if (canvas && canvas->height == 120) {
            for (y = 0; y < 120; y++) {
                for (x = 0; x < 352; x++) {
                    if (!same_rgba(yamd_canvas_at(canvas, x + 24, y),
                                   yamd_canvas_at(&reference, x, y))) {
                        mismatch++;
                    }
                }
            }
        }
        /* One mismatched pixel is a geometry the view invented. */
        YAMD_CHECK_INT(mismatch, 0);
        yamd_canvas_free(&reference);
        yamd_box_free(column);
        yamd_md_free(doc);
    }

    /* --- Scrolling moves the band by exactly the offset. ------------------ */
    {
        int before, after;

        /* A 200-point viewport over a taller document, so scrolling down by 30
         * is a real offset and the code surface (header + body) stays on
         * screen. */
        YAMD_CHECK(total > 230.0);
        YAMD_CHECK_INT(yamd_doc_view_scroll_to(&view, 0.0), 0);
        paint_view(&view, ui, 400.0f, 200.0f);
        canvas = yamd_doc_view_canvas(&view);
        before = first_code_row(canvas, code_bg);
        YAMD_CHECK(before >= 0);
        /* The code surface starts below the 40-point header and its divider. */
        YAMD_CHECK(fabs((double)before - code_top - (YAMD_CODE_HEADER_HEIGHT + 1.0)) < 1.51);
        YAMD_CHECK_INT(yamd_doc_view_scroll_by(&view, 30.0), 0);
        YAMD_CHECK(fabs(yamd_doc_view_scroll_y(&view) - 30.0) < 0.01);
        paint_view(&view, ui, 400.0f, 200.0f);
        canvas = yamd_doc_view_canvas(&view);
        after = first_code_row(canvas, code_bg);
        YAMD_CHECK(after >= 0);
        /* Thirty points down is exactly thirty rows: one row of error here would
         * be an offset applied twice. */
        YAMD_CHECK_INT(before - after, 30);
    }

    /* --- A short document cannot scroll past its end. --------------------- */
    {
        static const char k_short[] = "one line\n";
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, k_short, sizeof k_short - 1), 0);
        paint_view(&view, ui, 400.0f, 300.0f);
    }
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&view, 1e9), 0);
    YAMD_CHECK(fabs(yamd_doc_view_scroll_y(&view)) < 0.01);

    /* --- A long one keeps the index lazy and clamps at the bottom. -------- */
    {
        char *long_doc;
        size_t len = 0, cap = 0;
        int i;
        cap = 64;
        long_doc = (char *)malloc(cap);
        YAMD_CHECK(long_doc != NULL);
        if (long_doc) {
            long_doc[0] = '\0';
            for (i = 0; i < 60; i++) {
                const char *para = "p\n\n";
                size_t need = len + strlen(para) + 1;
                if (need > cap) {
                    char *bigger;
                    while (cap < need) cap *= 2;
                    bigger = (char *)realloc(long_doc, cap);
                    YAMD_CHECK(bigger != NULL);
                    if (!bigger) break;
                    long_doc = bigger;
                }
                memcpy(long_doc + len, para, strlen(para));
                len += strlen(para);
                long_doc[len] = '\0';
            }
            YAMD_CHECK_INT(yamd_doc_view_set_source(&view, long_doc, len), 0);
            paint_view(&view, ui, 400.0f, 300.0f);
            YAMD_CHECK_INT(yamd_doc_view_block_count(&view), 60);
            /* One screen plus one above and one below: nowhere near 60. */
            YAMD_CHECK(yamd_doc_view_laid_count(&view) < 40);
            YAMD_CHECK(yamd_doc_view_laid_count(&view) > 0);
            /* The index's total is a mixture: measured blocks are 37.6 tall
             * (25.6 of line plus 12 below), the rest are estimated at one line
             * box, 25.6. So it sits strictly between the two extremes - the
             * document is neither all-estimate nor all-measure, which is what
             * "lazy" means and what invariant I7 bounds. */
            total = yamd_doc_view_total_height(&view);
            YAMD_CHECK(total > 60.0 * 25.6);
            YAMD_CHECK(total < 60.0 * 37.6);
            /* A jump to the bottom measures blocks, which makes the document
             * taller, so the first clamp lands above the end. A second one is
             * the bottom of what is now known - which is what a reader sees
             * after one End key: convergence, not a promise about the future. */
            YAMD_CHECK_INT(yamd_doc_view_scroll_to(&view, 1e9), 0);
            YAMD_CHECK_INT(yamd_doc_view_scroll_to(&view, 1e9), 0);
            total = yamd_doc_view_total_height(&view);
            YAMD_CHECK(fabs(yamd_doc_view_scroll_y(&view) - (total - 300.0)) < 0.01);
            YAMD_CHECK(yamd_doc_view_laid_count(&view) < 40);
            /* Measuring the last blocks cannot pass the all-measured height. */
            YAMD_CHECK(yamd_doc_view_total_height(&view) <= 60.0 * 37.6);
            /* And the blocks it released really are released. */
            YAMD_CHECK(yamd_doc_view_laid_count(&view) < 40);
            free(long_doc);
        }
    }

    /* --- A narrower window rewraps: the document gets taller. ------------- */
    {
        static const char k_words[] =
            "one two three four five six seven eight nine ten eleven twelve thirteen fourteen "
            "fifteen sixteen seventeen eighteen nineteen twenty\n";
        double before;
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, k_words, sizeof k_words - 1), 0);
        paint_view(&view, ui, 400.0f, 300.0f);
        before = yamd_doc_view_total_height(&view);
        paint_view(&view, ui, 200.0f, 300.0f);
        YAMD_CHECK(yamd_doc_view_total_height(&view) > before);
        /* The canvas follows the rect: 200 x 300 pixels at scale 1. */
        canvas = yamd_doc_view_canvas(&view);
        YAMD_CHECK(canvas != NULL);
        if (canvas) {
            YAMD_CHECK_INT(canvas->width, 200);
            YAMD_CHECK_INT(canvas->height, 300);
        }
    }

    /* --- The theme changes the colours at the same pixels. ---------------- */
    {
        yamd_rgba dark_page, dark_code, light_head, dark_head;
        int light_ink = 0, dark_ink = 0, mismatch = 0, x, y;
        yamd_canvas light_canvas;

        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, k_doc, sizeof k_doc - 1), 0);
        paint_view(&view, ui, 400.0f, 300.0f);
        canvas = yamd_doc_view_canvas(&view);
        YAMD_CHECK(canvas != NULL);
        YAMD_CHECK_INT(yamd_canvas_init(&light_canvas, 400, 300), 0);
        if (canvas) {
            memcpy(light_canvas.pixels, canvas->pixels, (size_t)400 * 300 * 4);
            yamd_doc_view_set_theme(&view, YAMD_THEME_DARK);
            paint_view(&view, ui, 400.0f, 300.0f);
            canvas = yamd_doc_view_canvas(&view);
        }
        dark_page = yamd_theme_color(&dark, YAMD_THEME_BACKGROUND);
        dark_code = yamd_theme_color(&dark, YAMD_THEME_CODE_BACKGROUND);
        light_head = yamd_theme_color(&light, YAMD_THEME_CODE_HEADER_BACKGROUND);
        dark_head = yamd_theme_color(&dark, YAMD_THEME_CODE_HEADER_BACKGROUND);
        YAMD_CHECK(pixel_is(canvas, 200, 5, dark_page));
        YAMD_CHECK(!pixel_is(canvas, 200, 5, page));
        /* The surfaces are where they were in light; only the colours moved.
         * A header that shares the page colour in one theme still counts as
         * background so the ink masks stay comparable. */
        for (y = 0; y < 300; y++) {
            for (x = 0; x < 400; x++) {
                int is_light_page = pixel_is(&light_canvas, x, y, page) ||
                                    pixel_is(&light_canvas, x, y, light_head);
                int is_dark_page = pixel_is(canvas, x, y, dark_page) ||
                                   pixel_is(canvas, x, y, dark_head);
                if (!is_light_page) light_ink++;
                if (!is_dark_page) dark_ink++;
                if (is_light_page != is_dark_page) mismatch++;
            }
        }
        YAMD_CHECK_INT(mismatch, 0);
        YAMD_CHECK_INT(dark_ink, light_ink);
        YAMD_CHECK(light_ink > 1000);
        /* The band is still a band, now in the dark code colour. */
        {
            int found = 0;
            for (y = 0; y < 300 && !found; y++)
                if (pixel_is(canvas, 200, y, dark_code)) found = 1;
            YAMD_CHECK(found);
        }
        yamd_canvas_free(&light_canvas);
        yamd_doc_view_set_theme(&view, YAMD_THEME_LIGHT);
    }

    /* --- No source, no rectangle: refused, not crashed into. -------------- */
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, NULL, 0), 0);
    paint_view(&view, ui, 400.0f, 300.0f);
    YAMD_CHECK_INT(yamd_doc_view_block_count(&view), 0);
    canvas = yamd_doc_view_canvas(&view);
    YAMD_CHECK(canvas != NULL);
    if (canvas) YAMD_CHECK(pixel_is(canvas, 200, 200, page));
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, NULL, 0.0f, 0.0f, 100.0f, 100.0f), -1);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 0.0f, 100.0f), -1);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 100.0f, 0.0f), -1);

    yamd_doc_view_free(&view);
    yamd_ui_destroy(ui);
}

/* Reads one pixel out of a frame the software renderer drew. */
static yamd_rgba frame_pixel(const unsigned char *rgba, int width, int x, int y) {
    const unsigned char *p = rgba + ((size_t)y * (size_t)width + (size_t)x) * 4u;
    yamd_rgba c;
    c.r = p[0];
    c.g = p[1];
    c.b = p[2];
    c.a = p[3];
    return c;
}

static void case_view_in_frame(void) {
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_app app;
    yamd_theme light;
    unsigned char *rgba;
    int i;
    int cx, cy;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_theme_init(&light, YAMD_THEME_LIGHT);
    yamd_app_init(&app);
    /* set_text returns 1 on success (core/doc.h). */
    YAMD_CHECK_INT(yamd_doc_set_text(&app.doc, k_doc, sizeof k_doc - 1), 1);

    /* The window opens on the rendered view (docs/03 §3.1): the document, not
     * its source. This is the state a person sees, so it is the state the case
     * starts from - not one the test picks. */
    YAMD_CHECK_INT(app.shell.render, 1);
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    /* The canvas is an image now, so no text run was recorded - and the image
     * covers the canvas rectangle. */
    YAMD_CHECK(!yamd_ui_drew_text(ui, "para"));
    YAMD_CHECK(app.shell.canvas_w > 0.0f);
    YAMD_CHECK(app.shell.canvas_h > 0.0f);

    rgba = (unsigned char *)malloc((size_t)800 * 600 * 4);
    YAMD_CHECK(rgba != NULL);
    if (rgba) {
        yamd_ui_render(ui, rgba, 800, 600);
        cx = (int)app.shell.canvas_x;
        cy = (int)app.shell.canvas_y;
        /* The page inside the canvas: the head of the document is a page-coloured
         * margin, not the window's background. */
        YAMD_CHECK(same_rgba(frame_pixel(rgba, 800, cx + 4, cy + 4),
                             yamd_theme_color(&light, YAMD_THEME_BACKGROUND)));
        /* And the code block is a band inside it: the document reached pixels. */
        {
            yamd_rgba code_bg = yamd_theme_color(&light, YAMD_THEME_CODE_BACKGROUND);
            int found = 0, x, y;
            for (y = cy; y < cy + (int)app.shell.canvas_h && !found; y++) {
                for (x = cx + 24; x < cx + (int)app.shell.canvas_w - 24; x++) {
                    if (same_rgba(frame_pixel(rgba, 800, x, y), code_bg)) {
                        found = 1;
                        break;
                    }
                }
            }
            YAMD_CHECK(found);
        }
        free(rgba);
    }

    /* Switching to source mode draws the Markdown as text instead: the same
     * canvas, the same document, a different question asked of it. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SOURCE_MODE), 1);
    YAMD_CHECK_INT(app.shell.render, 0);
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);
    YAMD_CHECK(yamd_ui_drew_text(ui, "```") || yamd_ui_drew_text(ui, "para"));

    /* And back: the text runs are gone, the pixels are not. */
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SOURCE_MODE), 1);
    YAMD_CHECK_INT(app.shell.render, 1);
    for (i = 0; i < 2; i++) {
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
    }
    YAMD_CHECK(!yamd_ui_drew_text(ui, "para"));

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
}

/* Finds the first image box under a block. */
static const yamd_box *find_image_in(const yamd_box *box) {
    const yamd_box *child;
    if (!box) return NULL;
    if (box->type == YAMD_BOX_IMAGE) return box;
    for (child = box->first_child; child; child = child->next) {
        const yamd_box *hit = find_image_in(child);
        if (hit) return hit;
    }
    return NULL;
}

/* TC-VIEW-003: the reading view applies the HTML centre wrapper and the
 * offline image label through the lazy index. The wrapper's two tag blocks
 * have no boxes, the heading and image paragraph lines are centred inside the
 * content column, the image keeps its alt text for the label, and the block
 * after the closing tag is left aligned again. */
static void case_view_center_label(void) {
    static const char k_md[] =
        "<div align=\"center\">\n"
        "\n"
        "# Hi\n"
        "\n"
        "![badge](https://example.invalid/badge.svg)\n"
        "\n"
        "</div>\n"
        "\n"
        "Tail\n";
    yamd_ui *ui = yamd_ui_create(400, 300, 1.0f);
    yamd_doc_view view;
    yamd_theme theme;
    const yamd_box *box, *line, *image;
    const yamd_canvas *canvas;
    yamd_rgba pill;
    int px, py, found = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, k_md, sizeof k_md - 1), 0);
    yamd_theme_init(&theme, YAMD_THEME_LIGHT);
    yamd_doc_view_set_theme(&view, YAMD_THEME_LIGHT);
    paint_view(&view, ui, 400.0f, 300.0f);
    YAMD_CHECK_INT(yamd_doc_view_block_count(&view), 5);
    YAMD_CHECK(yamd_doc_view_block_box(&view, 0) == NULL);
    YAMD_CHECK(yamd_doc_view_block_box(&view, 3) == NULL);

    box = yamd_doc_view_block_box(&view, 1);
    YAMD_CHECK(box != NULL);
    if (box) {
        line = box->first_child;
        YAMD_CHECK(line != NULL);
        if (line) {
            YAMD_CHECK_NEAR(line->x, (view.content_width - line->w) / 2.0, 0.001);
            YAMD_CHECK(line->x > 0.0);
        }
    }
    box = yamd_doc_view_block_box(&view, 2);
    YAMD_CHECK(box != NULL);
    if (box) {
        line = box->first_child;
        YAMD_CHECK(line != NULL);
        if (line) YAMD_CHECK_NEAR(line->x, (view.content_width - line->w) / 2.0, 0.001);
        image = find_image_in(box);
        YAMD_CHECK(image != NULL);
        if (image) {
            YAMD_CHECK(image->alt != NULL && strcmp(image->alt, "badge") == 0);
            YAMD_CHECK(image->w > 0.0);
        }
    }
    box = yamd_doc_view_block_box(&view, 4);
    YAMD_CHECK(box != NULL);
    if (box) {
        line = box->first_child;
        YAMD_CHECK(line != NULL);
        if (line) YAMD_CHECK_NEAR(line->x, 0.0, 0.001);
    }

    canvas = yamd_doc_view_canvas(&view);
    YAMD_CHECK(canvas != NULL);
    pill = yamd_theme_color(&theme, YAMD_THEME_INLINE_CODE_BACKGROUND);
    if (canvas) {
        for (py = 0; py < canvas->height && !found; py++)
            for (px = 0; px < canvas->width; px++)
                if (pixel_is(canvas, px, py, pill)) {
                    found = 1;
                    break;
                }
    }
    YAMD_CHECK(found);
    yamd_doc_view_free(&view);
    yamd_ui_destroy(ui);
}

/* A solid-colour RGBA PNG so the view test can look for one exact pixel
 * colour on the canvas after the real decoder and image cache have run. */
static unsigned char *view_solid_png(uint32_t w, uint32_t h, unsigned char r, unsigned char g,
                                     unsigned char b, size_t *out_len) {
    unsigned char *rows = (unsigned char *)malloc((size_t)w * h * 4);
    unsigned char *filtered, *file;
    size_t flen = 0, len = 0;
    size_t i;

    if (!rows) return NULL;
    for (i = 0; i < (size_t)w * h; i++) {
        rows[i * 4 + 0] = r;
        rows[i * 4 + 1] = g;
        rows[i * 4 + 2] = b;
        rows[i * 4 + 3] = 255;
    }
    filtered = png_fixture_filter(rows, (size_t)w * 4, h, 4, NULL, &flen);
    free(rows);
    if (!filtered) return NULL;
    file = png_fixture_build(w, h, 8, 6, 0, filtered, flen, 0, NULL, 0, NULL,
                             PNG_FIXTURE_ZIP_STORED, &len);
    free(filtered);
    if (file) *out_len = len;
    return file;
}

static int view_write_file(const char *path, const unsigned char *data, size_t len) {
    FILE *f = fopen(path, "wb");
    size_t wrote;
    if (!f) return 0;
    wrote = fwrite(data, 1, len, f);
    if (fclose(f) != 0) return 0;
    return wrote == len;
}

static int view_canvas_has(const yamd_canvas *canvas, yamd_rgba color) {
    int x, y;
    if (!canvas) return 0;
    for (y = 0; y < canvas->height; y++)
        for (x = 0; x < canvas->width; x++)
            if (pixel_is(canvas, x, y, color)) return 1;
    return 0;
}

typedef struct view_fake_net {
    const unsigned char *bytes;
    size_t len;
    int calls;
    char url[512];
} view_fake_net;

static int view_fake_fetch(void *user, const char *url, unsigned char **data, size_t *len) {
    view_fake_net *net = (view_fake_net *)user;
    unsigned char *copy;
    net->calls++;
    do { char *dst_p = net->url; size_t mn = strlen(url); if (mn >= sizeof net->url) mn = sizeof net->url - 1; memcpy(dst_p, url, mn); dst_p[mn] = '\0'; } while (0);
    if (!net->bytes || net->len == 0) return -1;
    copy = (unsigned char *)malloc(net->len);
    if (!copy) return -1;
    memcpy(copy, net->bytes, net->len);
    *data = copy;
    *len = net->len;
    return 0;
}

/* TC-VIEW-004: the reading view actually draws local and cached-remote
 * pictures. A relative path resolves against the directory of the document
 * synced from its path; the layout box takes the PNG's real 30x20 size and the
 * canvas holds the picture's own colour, not the alt-text pill. Remote access
 * is off on a bare view, enabled for this test, fetched once through a fake
 * fetcher (shields URL rewritten to `.png`), and a second view on the same
 * cache directory paints the same colour without calling the fetcher. The
 * application turns remote caching on when it starts. */
static void case_view_images(void) {
    /* FR-IMG-003 */
    static const char k_local_md[] = "![pic](pic.png)\n";
    static const char k_remote_md[] = "![r](https://img.shields.io/badge/x-y-green)\n";
    char dir[1024], cache_dir[1100], md_path[1100], pic_path[1100];
    unsigned char *local_png, *remote_png;
    size_t local_len = 0, remote_len = 0;
    yamd_ui *ui;
    yamd_doc doc;
    yamd_doc_view view, view2;
    yamd_app app;
    view_fake_net net, net2;
    yamd_rgba local_color = { 200, 30, 40, 255 };
    yamd_rgba remote_color = { 10, 200, 80, 255 };
    const yamd_canvas *canvas;
    const yamd_box *block, *image;

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(cache_dir, sizeof cache_dir, "%s/images", dir);
    snprintf(md_path, sizeof md_path, "%s/note.md", dir);
    snprintf(pic_path, sizeof pic_path, "%s/pic.png", dir);
    local_png = view_solid_png(30, 20, 200, 30, 40, &local_len);
    remote_png = view_solid_png(40, 10, 10, 200, 80, &remote_len);
    YAMD_CHECK(local_png != NULL);
    YAMD_CHECK(remote_png != NULL);
    ui = yamd_ui_create(400, 300, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui || !local_png || !remote_png) {
        free(local_png);
        free(remote_png);
        if (ui) yamd_ui_destroy(ui);
        yamd_test_temp_cleanup(dir);
        return;
    }
    YAMD_CHECK_INT(view_write_file(pic_path, local_png, local_len), 1);

    yamd_doc_init(&doc);
    YAMD_CHECK_INT(yamd_doc_set_text(&doc, k_local_md, sizeof k_local_md - 1), 1);
    yamd_doc_set_path(&doc, md_path);
    yamd_doc_view_init(&view);
    YAMD_CHECK(yamd_doc_view_image_cache(&view) != NULL);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(yamd_doc_view_image_cache(&view)), 0);
    yamd_doc_view_set_image_cache_dir(&view, cache_dir);
    YAMD_CHECK_INT(yamd_doc_view_sync(&view, &doc), 0);
    paint_view(&view, ui, 400.0f, 300.0f);
    block = yamd_doc_view_block_box(&view, 0);
    YAMD_CHECK(block != NULL);
    image = block ? find_image_in(block) : NULL;
    YAMD_CHECK(image != NULL);
    if (image) {
        YAMD_CHECK_NEAR(image->w, 30.0, 0.001);
        YAMD_CHECK_NEAR(image->h, 20.0, 0.001);
    }
    canvas = yamd_doc_view_canvas(&view);
    YAMD_CHECK(view_canvas_has(canvas, local_color));

    /* Remote on + fake fetcher: one download, the real image is on the canvas. */
    yamd_doc_view_set_remote_images(&view, 1);
    memset(&net, 0, sizeof net);
    net.bytes = remote_png;
    net.len = remote_len;
    yamd_image_cache_set_fetch(yamd_doc_view_image_cache(&view), view_fake_fetch, &net);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, k_remote_md, sizeof k_remote_md - 1), 0);
    paint_view(&view, ui, 400.0f, 300.0f);
    block = yamd_doc_view_block_box(&view, 0);
    image = block ? find_image_in(block) : NULL;
    YAMD_CHECK(image != NULL);
    if (image) {
        YAMD_CHECK_NEAR(image->w, 40.0, 0.001);
        YAMD_CHECK_NEAR(image->h, 10.0, 0.001);
    }
    YAMD_CHECK_INT(net.calls, 1);
    YAMD_CHECK_STR(net.url, "https://img.shields.io/badge/x-y-green.png");
    canvas = yamd_doc_view_canvas(&view);
    YAMD_CHECK(view_canvas_has(canvas, remote_color));
    paint_view(&view, ui, 400.0f, 300.0f);
    YAMD_CHECK_INT(net.calls, 1);

    /* A fresh view on the same cache directory reads the downloaded local file
     * with no fetch, and paints the picture. */
    yamd_doc_view_init(&view2);
    memset(&net2, 0, sizeof net2);
    net2.bytes = remote_png;
    net2.len = remote_len;
    yamd_doc_view_set_image_cache_dir(&view2, cache_dir);
    yamd_doc_view_set_remote_images(&view2, 1);
    yamd_image_cache_set_fetch(yamd_doc_view_image_cache(&view2), view_fake_fetch, &net2);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view2, k_remote_md, sizeof k_remote_md - 1), 0);
    paint_view(&view2, ui, 400.0f, 300.0f);
    YAMD_CHECK_INT(net2.calls, 0);
    YAMD_CHECK_INT(yamd_image_cache_cache_hits(yamd_doc_view_image_cache(&view2)), 1);
    canvas = yamd_doc_view_canvas(&view2);
    YAMD_CHECK(view_canvas_has(canvas, remote_color));
    yamd_doc_view_free(&view2);

    /* Remote images are off by default (FR-IMG-004); enabling is explicit. */
    yamd_app_init(&app);
    YAMD_CHECK(yamd_doc_view_image_cache(&app.shell.view) != NULL);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(yamd_doc_view_image_cache(&app.shell.view)), 0);
    yamd_doc_view_set_remote_images(&app.shell.view, 1);
    YAMD_CHECK_INT(yamd_image_cache_remote_allowed(yamd_doc_view_image_cache(&app.shell.view)), 1);
    yamd_app_free(&app);

    yamd_doc_view_free(&view);
    yamd_doc_free(&doc);
    yamd_ui_destroy(ui);
    free(local_png);
    free(remote_png);
    yamd_test_temp_cleanup(dir);
}


/* TC-VIEW-005: 文档画布纹理以设备像素 1:1 贴到窗口。缩放 100%/125%/150% 且
 * 画布矩形起点和尺寸带小数时，窗口读回的每个像素都必须与视图画布的对应
 * 像素完全相同；若贴图矩形未对齐设备像素，线性采样会把文字与色块边缘
 * 混成相邻像素（字发虚）。 */
static void case_view_pixel_aligned(void) {
    static const float k_scales[] = { 1.0f, 1.25f, 1.5f, 2.0f };
    int si;

    for (si = 0; si < 4; si++) {
        float scale = k_scales[si];
        yamd_ui *ui = yamd_ui_create(400, 300, scale);
        yamd_doc_view view;
        const yamd_canvas *cv;
        unsigned char *fb;
        int fw, fh, px0, py0, x, y, mismatch = 0, first_x = -1, first_y = -1;
        float rx = 7.3f, ry = 5.6f, rw = 300.5f, rh = 200.25f;

        YAMD_CHECK(ui != NULL);
        if (!ui) continue;
        yamd_doc_view_init(&view);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, k_doc, sizeof k_doc - 1), 0);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, rx, ry, rw, rh), 0);
        yamd_ui_end(ui);
        cv = yamd_doc_view_canvas(&view);
        YAMD_CHECK(cv != NULL);
        if (!cv) {
            yamd_doc_view_free(&view);
            yamd_ui_destroy(ui);
            continue;
        }
        YAMD_CHECK_INT(cv->width, (int)floor((double)rw * scale + 0.5));
        YAMD_CHECK_INT(cv->height, (int)floor((double)rh * scale + 0.5));
        fw = (int)floor(400.0 * scale + 0.5);
        fh = (int)floor(300.0 * scale + 0.5);
        fb = (unsigned char *)malloc((size_t)fw * (size_t)fh * 4u);
        YAMD_CHECK(fb != NULL);
        if (!fb) {
            yamd_doc_view_free(&view);
            yamd_ui_destroy(ui);
            continue;
        }
        memset(fb, 0, (size_t)fw * (size_t)fh * 4u);
        yamd_ui_render(ui, fb, fw, fh);
        px0 = (int)floorf(rx * scale + 0.5f);
        py0 = (int)floorf(ry * scale + 0.5f);
        for (y = 0; y < cv->height; y++) {
            for (x = 0; x < cv->width; x++) {
                yamd_rgba want = yamd_canvas_at(cv, x, y);
                yamd_rgba got = frame_pixel(fb, fw, px0 + x, py0 + y);
                if (!same_rgba(want, got)) {
                    if (mismatch == 0) {
                        first_x = x;
                        first_y = y;
                    }
                    mismatch++;
                }
            }
        }
        if (mismatch) yamd_test_note("scale %.2f: %d pixels differ from the canvas (first %d,%d)", scale, mismatch, first_x, first_y);
        YAMD_CHECK_INT(mismatch, 0);
        free(fb);
        yamd_doc_view_free(&view);
        yamd_ui_destroy(ui);
    }
}

/* Same mix as glyph_cache.c's glyph_hash: picks cache entries whose glyph
 * memo lands in a different direct-mapped slot, so the first glyph's memo is
 * still present when its table is rehashed. */
static uint64_t test_glyph_memo_slot(const yamd_face *face, uint32_t gid, double px, int pad) {
    uint64_t bits = 0;
    uint64_t h = (uint64_t)(uintptr_t)face;
    memcpy(&bits, &px, sizeof bits);
    h ^= bits + 0x9E3779B97F4A7C15ull;
    h ^= (uint64_t)gid * 0xC2B2AE3D27D4EB4Full;
    h ^= (uint64_t)(unsigned)pad * 0x165667B19E3779F9ull;
    h ^= h >> 29;
    h *= 0xBF58476D1CE4E5B9ull;
    h ^= h >> 32;
    return h & 511u;
}

/* TC-VIEW-006: 字形缓存的槽表扩容后，之前查过的字形仍要返回新槽里的
 * 位图。缓存表从 512 槽扩到 1024 槽时旧槽数组被释放；若快捷 memo 仍保存
 * 指向旧数组的 `&entry->bitmap`，重画前面出现过的字形就读已释放内存
 * （README 这类超过 384 个字形/字号组合的文档打开或滚动时随机闪退）。
 * 修复后重查同一字形的位图地址必须属于新表，且像素不变。 */
static void case_glyph_cache_rehash(void) {
    unsigned char *bytes = NULL;
    size_t len = 0;
    yamd_face *face = NULL;
    yamd_face_status status = YAMD_FACE_OK;
    yamd_glyph_cache *cache;
    yamd_glyph_slot first, again, other;
    unsigned first_pixel;
    int misses_before;

    YAMD_CHECK_INT(font_fixture_build("YamdTest", font_fixture_latin_glyphs,
                                      font_fixture_latin_count, 0, &bytes, &len),
                   0);
    YAMD_CHECK(bytes != NULL);
    if (!bytes) return;
    YAMD_CHECK_INT(yamd_face_load_memory(bytes, len, &face, &status), 0);
    YAMD_CHECK(face != NULL);
    if (!face) {
        free(bytes);
        return;
    }
    cache = yamd_glyph_cache_new(0);
    YAMD_CHECK(cache != NULL);
    if (!cache) {
        yamd_face_free(face);
        free(bytes);
        return;
    }
    memset(&first, 0, sizeof first);
    YAMD_CHECK_INT(yamd_glyph_cache_get(cache, face, 1, 16.0, 1, &first), 0);
    YAMD_CHECK(first.bitmap != NULL);
    first_pixel = first.bitmap ? yamd_bitmap_at(first.bitmap, 4, 4) : 0;
    YAMD_CHECK_INT(first_pixel, 255);
    YAMD_CHECK_INT(yamd_glyph_cache_entries(cache), 1);

    /* Enough distinct (glyph, pixel size) pairs to cross the 3/4 load of the
     * 512-slot table and force a rehash while staying inside the byte
     * budget, so the table itself is rebuilt and the old array freed. The
     * added glyphs deliberately hash to other memo slots so the first glyph's
     * memo is still there to be (wrongly) served after the rehash. */
    {
        uint64_t first_memo = test_glyph_memo_slot(face, 1, 16.0, 1);
        int added = 0, step = 0;
        while (added < 386 && step < 20000) {
            double px = 16.0 + 0.01 * (double)(step / 3 + 1);
            uint32_t gid = (uint32_t)(1 + step % 3);
            step++;
            if (test_glyph_memo_slot(face, gid, px, 1) == first_memo) continue;
            memset(&other, 0, sizeof other);
            YAMD_CHECK_INT(yamd_glyph_cache_get(cache, face, gid, px, 1, &other), 0);
            added++;
        }
        YAMD_CHECK(added >= 386);
    }
    YAMD_CHECK(yamd_glyph_cache_entries(cache) > 384);
    /* The rehash moved the entries rather than dropping them: the lookup
     * of an existing glyph stays a hit. */
    misses_before = yamd_glyph_cache_misses(cache);
    memset(&again, 0, sizeof again);
    YAMD_CHECK_INT(yamd_glyph_cache_get(cache, face, 1, 16.0, 1, &again), 0);
    YAMD_CHECK(again.bitmap != NULL);
    YAMD_CHECK_INT(yamd_glyph_cache_misses(cache), misses_before);
    if (again.bitmap) {
        /* The memo before the fix returned the old slot address. After the
         * rehash the entry lives in a newly allocated array, so the address
         * must differ; its pixels and origin are unchanged. */
        YAMD_CHECK(again.bitmap != first.bitmap);
        YAMD_CHECK(again.bitmap->pixels != NULL);
        YAMD_CHECK_INT(yamd_bitmap_at(again.bitmap, 4, 4), first_pixel);
        YAMD_CHECK_NEAR(again.origin_x, first.origin_x, 1e-9);
        YAMD_CHECK_NEAR(again.origin_y, first.origin_y, 1e-9);
    }

    yamd_glyph_cache_free(cache);
    yamd_face_free(face);
    free(bytes);
}

/* TC-VIEW-007: the window adapter takes its scale and viewport from the CUI
 * context instead of assuming 1.0. A 200% window borrows a context whose DPI
 * scale is 2; a missed scale renders the document canvas at logical size and
 * lets CUI stretch the texture, blurring every glyph. The scale is read from
 * the context each frame, so moving to another monitor updates it too. */
static void case_view_adapter_scale(void) {
    yamd_ui *owner = yamd_ui_create(800, 600, 2.0f);
    yamd_ui *adapter;
    cui_ctx *ctx;

    YAMD_CHECK(owner != NULL);
    if (!owner) return;
    ctx = yamd_ui_ctx(owner);
    adapter = yamd_ui_create_for_ctx(ctx);
    YAMD_CHECK(adapter != NULL);
    if (adapter) {
        YAMD_CHECK_NEAR((double)yamd_ui_scale(adapter), 2.0, 0.001);
        cui_set_viewport(ctx, 800.0f, 600.0f, 1.25f);
        YAMD_CHECK_NEAR((double)yamd_ui_scale(adapter), 1.25, 0.001);
        cui_set_viewport(ctx, 800.0f, 600.0f, 2.0f);
        YAMD_CHECK_NEAR((double)yamd_ui_scale(adapter), 2.0, 0.001);
        /* The scale follows the context for an adapter made by yamd_ui_create
         * too (monitor DPI change mid-session). */
        YAMD_CHECK_NEAR((double)yamd_ui_scale(owner), 2.0, 0.001);
        cui_set_viewport(ctx, 800.0f, 600.0f, 1.5f);
        YAMD_CHECK_NEAR((double)yamd_ui_scale(owner), 1.5, 0.001);
        yamd_ui_destroy(adapter);
    }
    yamd_ui_destroy(owner);
}

static void case_footnote_end_reach(void) {
    /* FR-FIND-006, FR-MD-015 */
    const char *src =
        "para one\n\npara two\n\npara three\n\npara four\n\npara five\n\n"
        "para six\n\npara seven\n\npara eight\n\nref[^n]\n\n[^n]: footnote tail words\n";
    size_t len = strlen(src);
    yamd_ui *ui = yamd_ui_create(400, 300, 1.0f);
    yamd_doc_view view;
    double x = 0.0, y = 0.0, h = 0.0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_doc_view_init(&view);
    view.follow = 1; /* editing canvas: reveal/follow and marker expansion */
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, src, len), 0);
    yamd_doc_view_set_theme(&view, YAMD_THEME_LIGHT);
    paint_view(&view, ui, 400.0f, 300.0f);
    YAMD_CHECK(yamd_doc_view_total_height(&view) > 300.0);

    view.caret = len;
    view.sel_start = len;
    view.sel_end = len;
    yamd_doc_view_reveal(&view);
    paint_view(&view, ui, 400.0f, 300.0f);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, len, &x, &y, &h), 0);
    YAMD_CHECK(y >= view.scroll_y - 1.0);
    YAMD_CHECK(y + h <= view.scroll_y + view.height + 2.0);

    /* Scroll back to the top while leaving caret at len, then reveal again:
     * the caret value did not change, so reveal alone must bring it back. */
    yamd_doc_view_scroll_to(&view, 0.0);
    paint_view(&view, ui, 400.0f, 300.0f);
    YAMD_CHECK(yamd_doc_view_scroll_y(&view) < 50.0);
    yamd_doc_view_reveal(&view);
    paint_view(&view, ui, 400.0f, 300.0f);
    YAMD_CHECK(yamd_doc_view_scroll_y(&view) > 50.0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, len, &x, &y, &h), 0);
    YAMD_CHECK(y >= view.scroll_y - 1.0 && y + h <= view.scroll_y + view.height + 2.0);

    yamd_doc_view_free(&view);
    yamd_ui_destroy(ui);
}

static void case_front_matter_caret_escape(void) {
    const char *src =
        "---\ntitle: Demo\nauthor: QA\n---\n\n# First Visible Heading\n\n"
        "first body paragraph text\n\nsecond body paragraph text\n";
    size_t len = strlen(src), next = 0, paged = 0;
    yamd_ui *ui = yamd_ui_create(800, 600, 1.0f);
    yamd_doc_view view;
    double x = 0.0, y = 0.0, h = 0.0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_doc_view_init(&view);
    view.follow = 1;
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, src, len), 0);
    yamd_doc_view_set_theme(&view, YAMD_THEME_LIGHT);
    paint_view(&view, ui, 800.0f, 600.0f);

    {
        size_t start_at = 0;
        YAMD_CHECK_INT(yamd_doc_view_start_offset(&view, &start_at), 1);
        YAMD_CHECK(start_at > 0);
        YAMD_CHECK_INT(yamd_doc_view_caret(&view, start_at, &x, &y, &h), 0);
        YAMD_CHECK(y > 10.0); /* on the visible heading, not hidden front matter */
    }
    YAMD_CHECK_INT(yamd_doc_view_move_line(&view, 0, 1, &next), 0);
    YAMD_CHECK(next > 0);
    YAMD_CHECK_INT(yamd_doc_view_page(&view, 0, 1, &paged), 0);
    YAMD_CHECK(paged > next);

    yamd_doc_view_free(&view);
    yamd_ui_destroy(ui);
}

static void case_view_stale_ui_texture_lifetime(void) {
    const char *src = "# Title\n\nbody text for stale ui texture lifetime\n";
    size_t len = strlen(src);
    yamd_ui *ui1 = yamd_ui_create(800, 600, 1.0f);
    yamd_ui *ui2 = NULL;
    yamd_doc_view view;

    YAMD_CHECK(ui1 != NULL);
    if (!ui1) return;
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, src, len), 0);
    paint_view(&view, ui1, 800.0f, 600.0f);
    /* A window closes (its ui is destroyed) while the view still holds the
     * texture created on it. Painting next onto a different-sized ui must not
     * touch the freed ui through view->image_ui. */
    yamd_ui_destroy(ui1);
    ui2 = yamd_ui_create(900, 650, 1.0f);
    YAMD_CHECK(ui2 != NULL);
    if (ui2) {
        paint_view(&view, ui2, 900.0f, 650.0f);
        YAMD_CHECK(view.image_ui == ui2);
        yamd_ui_destroy(ui2);
    }
    /* Freeing the view after that ui is gone must not dereference stale
     * image_ui either. */
    yamd_doc_view_free(&view);

    /* Direct free without an intervening repaint on another ui. */
    ui1 = yamd_ui_create(800, 600, 1.0f);
    YAMD_CHECK(ui1 != NULL);
    if (ui1) {
        yamd_doc_view_init(&view);
        YAMD_CHECK_INT(yamd_doc_view_set_source(&view, src, len), 0);
        paint_view(&view, ui1, 800.0f, 600.0f);
        yamd_ui_destroy(ui1);
        yamd_doc_view_free(&view);
    }
}

/* TC-VIEW-011: body column width defaults to the recommended 760pt, centers
 * inside wide windows, falls back to 24pt margins on narrow windows, and keeps
 * caret, hit testing, table geometry and painted quote panels on the same left
 * origin when the preferred width changes. */
static void case_view_content_width(void) {
    const char *src =
        "Body paragraph text for measuring column geometry.\n\n"
        "> Quote panel inside body column.\n\n"
        "| Left | Right |\n| --- | --- |\n| a | b |\n";
    yamd_ui *ui = yamd_ui_create(1200, 800, 1.0f);
    yamd_doc_view view;
    double x = 0.0, y = 0.0, h = 0.0, x2 = 0.0, l = 0.0, t = 0.0, w = 0.0, bh = 0.0;
    size_t hit_off = 0;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_doc_view_init(&view);
    YAMD_CHECK(yamd_doc_view_preferred_width(&view) == (double)YAMD_CONTENT_WIDTH_DEFAULT);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, src, strlen(src)), 0);
    yamd_doc_view_set_theme(&view, YAMD_THEME_LIGHT);

    /* Default 760pt on a 1200pt canvas: left edge = (1200 - 760) / 2 = 220. */
    paint_view(&view, ui, 1200.0f, 800.0f);
    YAMD_CHECK(view.content_width == 760.0);
    YAMD_CHECK(view.col_left == 220.0);
    YAMD_CHECK(yamd_doc_view_column_left(&view) == 220.0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 0, &x, &y, &h), 0);
    YAMD_CHECK(fabs(x - 220.0) < 0.01);
    /* A point 30pt to the right of the line start maps to an offset in the
     * paragraph whose caret lands back on that x. */
    YAMD_CHECK_INT(yamd_doc_view_hit(&view, x + 30.0, y + h * 0.5, &hit_off), 0);
    YAMD_CHECK(hit_off > 0 && hit_off < 40);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, hit_off, &x2, &y, &h), 0);
    YAMD_CHECK(fabs(x2 - (x + 30.0)) < 6.0);

    {
        yamd_rgba page_bg = yamd_theme_color(&view.theme, YAMD_THEME_BACKGROUND);
        yamd_rgba q_bg = yamd_theme_color(&view.theme, YAMD_THEME_QUOTE_BACKGROUND);
        int i, qy = -1, min_x = -1, qindex = -1, tindex = -1;
        for (i = 0; i < yamd_doc_view_block_count(&view); i++) {
            const yamd_box *b = yamd_doc_view_block_box(&view, i);
            if (b && b->role == YAMD_BOX_ROLE_QUOTE) {
                qindex = i;
                qy = (int)((b->y + b->h * 0.5) - yamd_doc_view_scroll_y(&view));
            } else if (b && b->role == YAMD_BOX_ROLE_TABLE) {
                tindex = i;
            }
        }
        YAMD_CHECK(qindex >= 0 && tindex >= 0);
        if (qy >= 0 && qy < 800) {
            for (i = 0; i < 1200; i++) {
                if (pixel_is(&view.canvas, i, qy, q_bg)) { min_x = i; break; }
            }
            YAMD_CHECK(min_x >= 219 && min_x <= 221);
            YAMD_CHECK(pixel_is(&view.canvas, 80, qy, page_bg));
            YAMD_CHECK(pixel_is(&view.canvas, 1100, qy, page_bg));
        }
        if (tindex >= 0) {
            YAMD_CHECK_INT(yamd_doc_view_table_rect(&view, tindex, &l, &t, &w, &bh), 1);
            YAMD_CHECK(fabs(l - 220.0) < 0.01);
            YAMD_CHECK(fabs(w - 760.0) < 0.01);
            YAMD_CHECK_INT(yamd_doc_view_table_hit(&view, l + 4.0,
                                                   t + yamd_doc_view_scroll_y(&view) + bh * 0.5,
                                                   &qindex, NULL, NULL, NULL, NULL, NULL, NULL), 1);
            YAMD_CHECK_INT(qindex, tindex);
        }
    }

    /* Custom preferred width 900pt: left edge = (1200 - 900) / 2 = 150. */
    yamd_doc_view_set_content_width(&view, 900.0);
    YAMD_CHECK(yamd_doc_view_preferred_width(&view) == 900.0);
    paint_view(&view, ui, 1200.0f, 800.0f);
    YAMD_CHECK(view.content_width == 900.0);
    YAMD_CHECK(view.col_left == 150.0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 0, &x, &y, &h), 0);
    YAMD_CHECK(fabs(x - 150.0) < 0.01);

    /* Narrow window narrower than preferred width + margins: full width with
     * 24pt margins and left-aligned caret. */
    paint_view(&view, ui, 600.0f, 800.0f);
    YAMD_CHECK(view.content_width == 552.0);
    YAMD_CHECK(view.col_left == 24.0);
    YAMD_CHECK_INT(yamd_doc_view_caret(&view, 0, &x, &y, &h), 0);
    YAMD_CHECK(fabs(x - 24.0) < 0.01);

    /* Non-positive preferred widths are ignored. */
    yamd_doc_view_set_content_width(&view, -10.0);
    YAMD_CHECK(yamd_doc_view_preferred_width(&view) == 900.0);

    yamd_doc_view_free(&view);
    yamd_ui_destroy(ui);
}

/* TC-VIEW-012: an overlong code line (natural width far beyond the body
 * column) must not widen the code card past the configured content width, nor
 * paint glyphs, selection or card background into the right page margin. */
static void case_view_code_card_width_cap(void) {
    char longline[221];
    char src[1024];
    yamd_ui *ui = yamd_ui_create(1200, 800, 1.0f);
    yamd_doc_view view;
    double l = 0.0, t = 0.0, w = 0.0, h = 0.0, cx = 0.0, cy = 0.0, ch = 0.0;
    size_t long_end;
    int pass;

    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    memset(longline, 'a', sizeof longline - 1);
    longline[sizeof longline - 1] = '\0';
    snprintf(src, sizeof src, "```c\nint x = 1;\n%s\nshort();\n```\n\nAfter paragraph\n", longline);
    long_end = (size_t)(strstr(src, "\nshort();") - src);

    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, src, strlen(src)), 0);
    yamd_doc_view_set_theme(&view, YAMD_THEME_LIGHT);

    for (pass = 0; pass < 2; pass++) {
        const yamd_box *box;
        yamd_rgba page_bg, code_bg;
        int x, y, y0, y1, all_page, inner_hit = 0;
        if (pass == 1) yamd_doc_view_set_code_wrap(&view, 1);
        paint_view(&view, ui, 1200.0f, 800.0f);
        YAMD_CHECK(view.col_left == 220.0 && view.content_width == 760.0);
        YAMD_CHECK_INT(yamd_doc_view_code_block_box(&view, 0, &l, &t, &w, &h), 1);
        YAMD_CHECK(fabs(l - 220.0) < 0.01);
        YAMD_CHECK(fabs(w - 760.0) < 0.01);
        box = yamd_doc_view_block_box(&view, 0);
        if (pass == 0 && box) YAMD_CHECK(box->w > 1500.0);

        page_bg = yamd_theme_color(&view.theme, YAMD_THEME_BACKGROUND);
        code_bg = yamd_theme_color(&view.theme, YAMD_THEME_CODE_BACKGROUND);
        y0 = (int)floor(t - yamd_doc_view_scroll_y(&view) + YAMD_CODE_HEADER_HEIGHT + 4.0);
        y1 = (int)ceil(t - yamd_doc_view_scroll_y(&view) + h - 6.0);
        all_page = 1;
        for (y = y0; y <= y1 && y < view.canvas.height; y++) {
            for (x = (int)ceil(l + w); x < view.canvas.width; x++) {
                if (!pixel_is(&view.canvas, x, y, page_bg)) { all_page = 0; break; }
            }
            if (!all_page) break;
            if (pixel_is(&view.canvas, (int)l + 300, y, code_bg)) inner_hit = 1;
        }
        YAMD_CHECK(all_page);
        YAMD_CHECK(inner_hit);

        if (pass == 0) {
            YAMD_CHECK_INT(yamd_doc_view_caret(&view, long_end, &cx, &cy, &ch), 0);
            YAMD_CHECK(cx > l + w * 0.5);
            YAMD_CHECK(cx <= l + w - 3.5);
        }
    }

    yamd_doc_view_free(&view);
    yamd_ui_destroy(ui);
}

/* ---- TC-VIEW-013: partial canvas texture uploads ---------------------- */

static struct {
    void (*orig)(void *, cui_texture, int, int, int, int, const void *, int);
    const unsigned char *canvas_px;
    cui_texture tex;
    int pw, ph;
    int calls, rows, bad_rect, bad_data;
} g_up_probe;

static void view_counting_tex_update(void *user, cui_texture tex, int x, int y, int w, int h,
                                     const void *pixels, int stride) {
    if (tex == g_up_probe.tex) {
        g_up_probe.calls++;
        g_up_probe.rows += h;
        if (x != 0 || y < 0 || y + h > g_up_probe.ph || w != g_up_probe.pw ||
            stride != g_up_probe.pw * 4) {
            g_up_probe.bad_rect++;
        } else {
            const unsigned char *src = (const unsigned char *)pixels;
            for (int r = 0; r < h; r++) {
                if (memcmp(src + (size_t)r * (size_t)stride,
                           g_up_probe.canvas_px + (size_t)(y + r) * (size_t)g_up_probe.pw * 4,
                           (size_t)g_up_probe.pw * 4) != 0) {
                    g_up_probe.bad_data++;
                    break;
                }
            }
        }
    }
    g_up_probe.orig(user, tex, x, y, w, h, pixels, stride);
}

static void case_view_partial_upload(void) {
    static const char k_src[] =
        "# Partial upload heading\n\n"
        "Paragraph one with enough words to wrap across a couple of lines in the body column.\n\n"
        "Paragraph two with different words so moving the caret changes rendered marks.\n\n"
        "Paragraph three and some more text for coverage of several bands in the canvas.";
    yamd_ui *ui = yamd_ui_create(600, 400, 1.0f);
    cui_sw_renderer *probe_sw = cui_sw_create();
    yamd_doc_view view;
    int rc0 = -1, rc1 = -1;
    YAMD_CHECK(ui != NULL && probe_sw != NULL);
    if (!ui || !probe_sw) {
        if (ui) yamd_ui_destroy(ui);
        if (probe_sw) cui_sw_destroy(probe_sw);
        return;
    }
    {
        cui_renderer_iface iface = cui_sw_iface(probe_sw);
        g_up_probe.orig = iface.texture_update;
        iface.texture_update = view_counting_tex_update;
        cui_set_renderer(yamd_ui_ctx(ui), &iface);
    }
    yamd_doc_view_init(&view);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, k_src, sizeof k_src - 1), 0);
    yamd_ui_begin(ui, 0.0f);
    rc0 = yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 600.0f, 400.0f);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(rc0, 0);
    YAMD_CHECK(view.image != YAMD_UI_IMAGE_NONE);

    /* Probe sanity (positive control): a direct full update of view.image IS counted. */
    g_up_probe.pw = view.canvas.width;
    g_up_probe.ph = view.canvas.height;
    g_up_probe.canvas_px = view.canvas.pixels;
    g_up_probe.tex = (cui_texture)view.image;
    g_up_probe.calls = g_up_probe.rows = g_up_probe.bad_rect = g_up_probe.bad_data = 0;
    yamd_ui_image_update(ui, view.image, view.canvas.width, view.canvas.height, view.canvas.pixels);
    YAMD_CHECK(g_up_probe.calls == 1 && g_up_probe.rows == view.canvas.height &&
               g_up_probe.bad_rect == 0 && g_up_probe.bad_data == 0);

    g_up_probe.calls = g_up_probe.rows = g_up_probe.bad_rect = g_up_probe.bad_data = 0;
    /* Unchanged repaint (dt = 0 keeps the caret blink phase fixed). */
    yamd_ui_begin(ui, 0.0f);
    (void)yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 600.0f, 400.0f);
    yamd_ui_end(ui);
    YAMD_CHECK(g_up_probe.calls == 0 && g_up_probe.rows == 0);

    /* Caret move changes a small part of the canvas, not the whole height. */
    g_up_probe.calls = g_up_probe.rows = g_up_probe.bad_rect = g_up_probe.bad_data = 0;
    g_up_probe.pw = view.canvas.width;
    g_up_probe.ph = view.canvas.height;
    g_up_probe.canvas_px = view.canvas.pixels;
    g_up_probe.tex = (cui_texture)view.image;
    view.sel_start = (sizeof k_src) / 3;
    view.sel_end = view.sel_start + 25;
    yamd_ui_begin(ui, 0.0f);
    (void)yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 600.0f, 400.0f);
    yamd_ui_end(ui);
    YAMD_CHECK(g_up_probe.calls > 0 && g_up_probe.rows > 0);
    YAMD_CHECK(g_up_probe.rows < g_up_probe.ph / 2);
    YAMD_CHECK(g_up_probe.bad_rect == 0 && g_up_probe.bad_data == 0);

    /* Resize recreates the picture; after that unchanged frames upload nothing again. */
    g_up_probe.calls = g_up_probe.rows = 0;
    yamd_ui_begin(ui, 0.0f);
    rc1 = yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 640.0f, 360.0f);
    yamd_ui_end(ui);
    YAMD_CHECK_INT(rc1, 0);
    g_up_probe.calls = g_up_probe.rows = g_up_probe.bad_rect = g_up_probe.bad_data = 0;
    g_up_probe.pw = view.canvas.width;
    g_up_probe.ph = view.canvas.height;
    g_up_probe.canvas_px = view.canvas.pixels;
    g_up_probe.tex = (cui_texture)view.image;
    yamd_ui_begin(ui, 0.0f);
    (void)yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 640.0f, 360.0f);
    yamd_ui_end(ui);
    YAMD_CHECK(g_up_probe.calls == 0 && g_up_probe.bad_rect == 0 && g_up_probe.bad_data == 0);

    yamd_doc_view_free(&view);
    yamd_ui_destroy(ui);
    cui_sw_destroy(probe_sw);
}

static const yamd_test_case k_cases[] = {
    { "TC-VIEW-001", "阅读视图：文档画进画布，像素等于 render 的像素", 4, case_view_document },
    { "TC-VIEW-002", "阅读视图：外壳的一帧里看得见文档（读回窗口像素）", 3, case_view_in_frame },
    { "TC-VIEW-003", "阅读视图：居中容器的块落在中间，未知尺寸图片保留 alt 占位", 4,
      case_view_center_label },
    { "TC-VIEW-004", "阅读视图图片：本地相对路径真像素、远程只下一次后按本地缓存复用、应用默认关闭网络图片可显式开启", 4,
      case_view_images },
    { "TC-VIEW-005", "阅读视图高 DPI 像素对齐：100%/125%/150%/200% 且矩形位置与尺寸带小数时窗口像素与视图画布逐像素一致（无线性采样发虚）", 4,
      case_view_pixel_aligned },
    { "TC-VIEW-006", "字形缓存扩容：跨过 512 槽表的 3/4 扩容后重查早先字形返回新槽位图与相同像素、原有点/原点不变", 4,
      case_glyph_cache_rehash },
    { "TC-VIEW-007", "窗口适配器缩放：create_for_ctx 取上下文 DPI（2.0），cui_set_viewport 改缩放后 yamd_ui_scale 实时跟随（1.25/1.5/2.0），不再固定 1.0", 4,
      case_view_adapter_scale },
    { "TC-VIEW-008", "文末脚注定义与滚动可达：文末脚注定义渲染可见，caret 在 doc->len 时 reveal 滚入视口，滚走后重复 reveal 仍回到底部", 4,
      case_footnote_end_reach },
    { "TC-VIEW-009", "front matter 隐藏块中光标不消失且可跨块移动：caret=0 映射到可见标题行，Down 与 PageDown 可离开 front matter 下移", 4,
      case_front_matter_caret_escape },
    { "TC-VIEW-010", "阅读视图纹理生命周期：旧 ui 先销毁后换尺寸重绘或直接释放视图都不再访问已释放 ui", 3,
      case_view_stale_ui_texture_lifetime },
    { "TC-VIEW-011", "正文栏宽：默认推荐 760pt 宽屏居中、窄窗铺满、自定义宽度与光标/命中/表格/引用像素左原点一致", 4,
      case_view_content_width },
    { "TC-VIEW-012", "代码卡片宽度上限：超长代码行不撑破设定栏宽，框外右侧像素无卡片/文字溢出，末端光标夹在框内", 4,
      case_view_code_card_width_cap },
    { "TC-VIEW-013", "阅读视图纹理部分上传：无变化 0 行、局部选区只传部分行且像素逐行一致、缩放后仍 0 行", 11,
      case_view_partial_upload }
};

const yamd_test_suite yamd_suite_view = { "view", k_cases,
                                          (int)(sizeof k_cases / sizeof k_cases[0]) };
