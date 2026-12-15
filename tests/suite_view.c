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

#include "core/doc.h"
#include "core/layout.h"
#include "core/md.h"
#include "core/render.h"
#include "core/theme.h"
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
    yamd_rgba page, code_bg;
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
        YAMD_CHECK(pixel_is(canvas, 200, (int)(code_top + 4.0), code_bg));
        YAMD_CHECK(pixel_is(canvas, 200, 5, page));
        /* The content column starts at the padding and ends at the padding
         * from the right edge: 24 .. 376. */
        YAMD_CHECK(pixel_is(canvas, 23, (int)(code_top + 4.0), page));
        YAMD_CHECK(pixel_is(canvas, 24, (int)(code_top + 4.0), code_bg));
        YAMD_CHECK(pixel_is(canvas, 375, (int)(code_top + 4.0), code_bg));
        YAMD_CHECK(pixel_is(canvas, 376, (int)(code_top + 4.0), page));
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

        /* A 100-point viewport over a taller document, so scrolling down by 30
         * is a real offset and the code band stays on screen. */
        YAMD_CHECK(total > 130.0);
        YAMD_CHECK_INT(yamd_doc_view_scroll_to(&view, 0.0), 0);
        paint_view(&view, ui, 400.0f, 100.0f);
        canvas = yamd_doc_view_canvas(&view);
        before = first_code_row(canvas, code_bg);
        YAMD_CHECK(before >= 0);
        /* The band's top row is `code_top`, rounded the way a fill rounds. */
        YAMD_CHECK(fabs((double)before - code_top) < 1.01);
        YAMD_CHECK_INT(yamd_doc_view_scroll_by(&view, 30.0), 0);
        YAMD_CHECK(fabs(yamd_doc_view_scroll_y(&view) - 30.0) < 0.01);
        paint_view(&view, ui, 400.0f, 100.0f);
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
        yamd_rgba dark_page, dark_code;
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
        YAMD_CHECK(pixel_is(canvas, 200, 5, dark_page));
        YAMD_CHECK(!pixel_is(canvas, 200, 5, page));
        /* The band is where it was in light; only its colour moved. */
        for (y = 0; y < 300; y++) {
            for (x = 0; x < 400; x++) {
                int is_light_page = pixel_is(&light_canvas, x, y, page);
                int is_dark_page = pixel_is(canvas, x, y, dark_page);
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

static const yamd_test_case k_cases[] = {
    { "TC-VIEW-001", "阅读视图：文档画进画布，像素等于 render 的像素", 4, case_view_document },
    { "TC-VIEW-002", "阅读视图：外壳的一帧里看得见文档（读回窗口像素）", 3, case_view_in_frame },
    { "TC-VIEW-003", "阅读视图：居中容器的块落在中间，未知尺寸图片保留 alt 占位", 4,
      case_view_center_label }
};

const yamd_test_suite yamd_suite_view = { "view", k_cases,
                                          (int)(sizeof k_cases / sizeof k_cases[0]) };
