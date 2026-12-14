/* M3 performance cases: what a frame costs (docs/06 TC-LAY-013, docs/05
 * NFR-PERF-017).
 *
 * Two halves, because a frame time on its own is a number nobody can act on.
 *
 * The first half is deterministic and has no clock in it: the reading view
 * paints the same offset twice and must not read a single glyph outline the
 * second time. That is what the glyph cache is for, and "the outline was read
 * again" is a fact a test can assert on any machine, however fast or busy.
 *
 * The second half measures. It opens the 10 MB document from the dataset
 * generator, scrolls a notch per frame through the same frame the window runs
 * (`yamd_ui_begin` / `yamd_app_frame` / `yamd_ui_end`), and requires the P99 of
 * those frames to be inside the 16.7 ms of a 60 Hz frame. The option set is
 * part of the result (docs/05 §5.2.3): 1080x720 points, one notch = 3 lines,
 * theme light, the system face when this machine has one and no software
 * rasterization - which is the headless stand-in for a GPU, not part of a
 * window's frame. `yamd_scroll_bench` measures the same thing from a shell and
 * records the number in docs/verification/m3-progress.md.
 *
 * The three bugs this case was written for are all of one shape: work per
 * frame that grew with the document instead of with the screen. They are worth
 * naming because the measurement is what found them:
 *
 *   - the status bar asked for the caret's line by scanning from byte 0, which
 *     is the whole file when the caret sits at the end: 33 ms on 10 MB;
 *   - the painter asked every block in the document whether it had a box:
 *     118,000 calls to paint 39 blocks;
 *   - every glyph was rasterized from its outline on every frame: 12 ms of a
 *     16.7 ms budget for text that had not changed.
 */
#include "test.h"

#include "core/canvas.h"
#include "core/doc.h"
#include "core/font_chain.h"
#include "core/font_file.h"
#include "core/theme.h"
#include "shell/app.h"
#include "shell/doc_view.h"
#include "shell/ui_cui.h"
#include "support/clock.h"

#include "font_fixture.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PERF_FRAMES 120
#define PERF_BUDGET_MS 16.7

/* A sanitizer build is ten times slower by design, so the frame budget is not
 * something it can be judged against: under ASan the case still scrolls the
 * whole document and still checks every count, and only the two verdicts that
 * read a clock are withheld. Saying that here is the point - a threshold that
 * silently became "whatever this build manages" would be no threshold. */
#if defined(__SANITIZE_ADDRESS__)
#define PERF_TIMED 0
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PERF_TIMED 0
#endif
#endif
#ifndef PERF_TIMED
#define PERF_TIMED 1
#endif

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

/* The sample at `fraction` of the sorted array, nearest rank: with 120 frames
 * the 99th percentile is the 118th smallest, which is the second worst frame -
 * one outlier does not decide the verdict, two do. */
static double percentile(const double *sorted, int n, double fraction) {
    int index = (int)(fraction * (double)n);
    if (index >= n) index = n - 1;
    if (index < 0) index = 0;
    return sorted[index];
}

/* The face the drawing cases use: four glyphs whose coverage is exact. */
static yamd_font_chain *fixture_chain(yamd_face **face_out) {
    unsigned char *bytes = NULL;
    size_t len = 0;
    yamd_face *face = NULL;
    yamd_face_status status = YAMD_FACE_OK;
    yamd_font_chain *chain = NULL;

    if (font_fixture_build("Yamd Fixture", font_fixture_latin_glyphs, font_fixture_latin_count, 0,
                           &bytes, &len) != 0) {
        return NULL;
    }
    if (yamd_face_load_memory(bytes, len, &face, &status) == 0 && face) {
        chain = yamd_font_chain_new();
        if (chain && yamd_font_chain_add(chain, face) != 0) {
            yamd_font_chain_free(chain);
            chain = NULL;
        }
    }
    if (!chain && face) {
        yamd_face_free(face);
        face = NULL;
    }
    *face_out = face;
    return chain;
}

/* Counts the pixels of the last paint that are not the page colour. A frame
 * that painted nothing would pass a timing test and fail this one. */
static int painted_pixels(const yamd_doc_view *view, yamd_theme_kind kind) {
    yamd_theme theme;
    const yamd_canvas *canvas = yamd_doc_view_canvas(view);
    yamd_rgba page;
    int x, y, count = 0;

    if (!canvas) return 0;
    yamd_theme_init(&theme, kind);
    page = yamd_theme_color(&theme, YAMD_THEME_BACKGROUND);
    for (y = 0; y < canvas->height; y++) {
        for (x = 0; x < canvas->width; x++) {
            yamd_rgba at = yamd_canvas_at(canvas, x, y);
            if (at.r != page.r || at.g != page.g || at.b != page.b) count++;
        }
    }
    return count;
}

/* The first half: the same offset twice reads no outline the second time. */
static void check_glyph_cache(void) {
    static const char k_text[] =
        "ABCD\n\nBCDA\n\nCDAB\n\nDABC\n\nABCD\n\nBCDA\n\nCDAB\n\nDABC\n\n"
        "ABCD\n\nBCDA\n\nCDAB\n\nDABC\n\nABCD\n\nBCDA\n\nCDAB\n\nDABC\n\n";
    yamd_doc_view view;
    yamd_ui *ui;
    yamd_face *face = NULL;
    yamd_font_chain *chain = fixture_chain(&face);
    int after_first, after_same, after_scroll, drawn;

    YAMD_CHECK(chain != NULL);
    if (!chain) return;
    ui = yamd_ui_create(320, 200, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_font_chain_free(chain);
        yamd_face_free(face);
        return;
    }

    yamd_doc_view_init(&view);
    yamd_doc_view_set_fonts(&view, chain);
    YAMD_CHECK_INT(yamd_doc_view_set_source(&view, k_text, sizeof k_text - 1), 0);

    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 320.0f, 200.0f), 0);
    after_first = yamd_doc_view_glyph_misses(&view);
    YAMD_CHECK(after_first > 0);
    drawn = painted_pixels(&view, YAMD_THEME_LIGHT);
    YAMD_CHECK(drawn > 100);

    /* Same offset, same pixels: not one outline may be read again. */
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 320.0f, 200.0f), 0);
    after_same = yamd_doc_view_glyph_misses(&view);
    YAMD_CHECK_INT(after_same, after_first);
    YAMD_CHECK_INT(painted_pixels(&view, YAMD_THEME_LIGHT), drawn);

    /* New text is the other half of the contract: a cache that never grows
     * would draw nothing, and one that always misses would pass the pair
     * above only by being disabled. The fixture document has 16 paragraphs of
     * four letters, so a scroll to the end brings glyphs that the first screen
     * did not use... or, when every letter was already on screen, exactly none.
     * Either way the count must not go backwards. */
    YAMD_CHECK_INT(yamd_doc_view_scroll_to(&view, 1e6), 0);
    YAMD_CHECK_INT(yamd_doc_view_paint(&view, ui, 0.0f, 0.0f, 320.0f, 200.0f), 0);
    after_scroll = yamd_doc_view_glyph_misses(&view);
    YAMD_CHECK(after_scroll >= after_first);

    yamd_doc_view_free(&view);
    yamd_ui_destroy(ui);
    yamd_font_chain_free(chain);
    yamd_face_free(face);
}

/* The second half: 120 scrolling frames of the 10 MB document stay inside the
 * frame budget. */
static void check_frame_time(void) {
    char dir[512], path[600];
    const char *argv[8];
    yamd_app app;
    yamd_ui *ui;
    double samples[PERF_FRAMES];
    double before, after, p99, median, sum = 0.0;
    int i, dropped = 0, blocks, laid, rc;

    if (yamd_test_temp_dir(dir, sizeof dir) != 0) {
        yamd_test_fail(__FILE__, __LINE__, "yamd_test_temp_dir", "no temporary directory");
        return;
    }
    snprintf(path, sizeof path, "%s/D-L.md", dir);
    argv[0] = YAMD_DATASET_PATH;
    argv[1] = "--kind";
    argv[2] = "D-L";
    argv[3] = "--seed";
    argv[4] = "1";
    argv[5] = "--out";
    argv[6] = path;
    argv[7] = NULL;
    rc = yamd_test_run_process(argv, NULL, 0);
    YAMD_CHECK_INT(rc, 0);
    if (rc != 0) {
        yamd_test_temp_cleanup(dir);
        return;
    }

    yamd_app_init(&app);
    YAMD_CHECK_INT(yamd_app_start(&app, path), 1);
    YAMD_CHECK_INT(yamd_app_command(&app, YAMD_CMD_SOURCE_MODE), 1);
    YAMD_CHECK_INT(app.shell.reading, 1);
    ui = yamd_ui_create(1080, 720, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) {
        yamd_app_free(&app);
        yamd_test_temp_cleanup(dir);
        return;
    }
    /* Said out loud rather than hidden: without a face the frame draws
     * surfaces and no glyphs, and the number below is smaller than a reader's.
     * The 10 MB document is what makes the other two wrecks visible either
     * way. */
    if (!app.view_fonts) yamd_test_note("no system font on this machine: the frames have no glyphs");

    /* The first frame parses the index along with the paint; it is the open
     * cost (TC-LAY-014), not the scroll cost. */
    yamd_ui_begin(ui, 1.0f / 60.0f);
    (void)yamd_app_frame(&app, ui);
    yamd_ui_end(ui);

    blocks = yamd_doc_view_block_count(&app.shell.view);
    YAMD_CHECK(blocks > 50000); /* the generator's D-L is about 118,000 blocks */
    before = yamd_doc_view_scroll_y(&app.shell.view);

    for (i = 0; i < PERF_FRAMES; i++) {
        double t0;
        yamd_ui_push_scroll(ui, 540.0f, 360.0f, 0.0f, -1.0f);
        t0 = yamd_clock_system();
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        samples[i] = (yamd_clock_system() - t0) * 1000.0;
        sum += samples[i];
    }

    after = yamd_doc_view_scroll_y(&app.shell.view);
    laid = yamd_doc_view_laid_count(&app.shell.view);

    /* The frames must have been different frames: one notch is three lines of
     * 16-point text at line height 1.6, so 120 notches move the reader
     * 120 * 3 * 25.6 = 9216 points. A frame loop that scrolled nothing would
     * otherwise get a wonderful P99. */
    YAMD_CHECK(after > before + (double)PERF_FRAMES * 3.0 * 20.0);
    /* Still lazy while scrolling: the index keeps about one screen of boxes
     * either side, not 118,000. */
    YAMD_CHECK(laid > 0);
    YAMD_CHECK(laid < 200);
    /* And the frame asked about a screenful, not the document: 118,000 blocks
     * would each be one call to be told "no box". */
    YAMD_CHECK(yamd_doc_view_visited(&app.shell.view) < 200);
    /* The last frame painted a page's worth of content. */
    YAMD_CHECK(painted_pixels(&app.shell.view, YAMD_THEME_LIGHT) > 1000);
    /* And its glyphs came from the cache: a second paint of the same offset
     * reads no outline. */
    {
        int misses = yamd_doc_view_glyph_misses(&app.shell.view);
        yamd_ui_begin(ui, 1.0f / 60.0f);
        (void)yamd_app_frame(&app, ui);
        yamd_ui_end(ui);
        YAMD_CHECK_INT(yamd_doc_view_glyph_misses(&app.shell.view), misses);
    }

    qsort(samples, PERF_FRAMES, sizeof samples[0], compare_double);
    for (i = 0; i < PERF_FRAMES; i++) {
        if (samples[i] > PERF_BUDGET_MS) dropped++;
    }
    median = percentile(samples, PERF_FRAMES, 0.50);
    p99 = percentile(samples, PERF_FRAMES, 0.99);
#if PERF_TIMED
    YAMD_CHECK(p99 <= PERF_BUDGET_MS);
    /* NFR-PERF-017 asks for a dropped-frame rate of at most 0.1%: in 120
     * frames that is zero, and one frame over budget is already 0.83%. */
    YAMD_CHECK_INT(dropped, 0);
#else
    yamd_test_note("sanitizer build: the frame times above are measured, not judged");
#endif

    /* Printed only when the case is red, and the first line is the one that
     * explains the commonest way this case fails: the wheel moved the document
     * by some other amount than three lines. */
    yamd_test_note("scroll %.1f -> %.1f points, one line is %.1f, reading=%d", before, after,
                   app.shell.view.layout.font_size * app.shell.view.layout.line_height,
                   app.shell.reading);
    yamd_test_note("D-L 1080x720: blocks=%d laid=%d visited=%d median=%.2f ms p99=%.2f ms "
                   "max=%.2f ms mean=%.2f ms dropped=%d fonts=%s",
                   blocks, laid, yamd_doc_view_visited(&app.shell.view), median, p99, samples[PERF_FRAMES - 1],
                   sum / (double)PERF_FRAMES, dropped, app.view_fonts ? "system" : "none");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* Both halves run under one id: they ask one question - "does a scrolling
 * frame fit in a frame?" - and the cache is half of the answer. A separate id
 * would have to be invented for a mechanism, and the plan has no id for it. */
static void case_scroll_frame_time(void) {
    check_glyph_cache();
    check_frame_time();
}

static const yamd_test_case k_cases[] = {
    { "TC-LAY-013", "滚动帧时间：同一偏移重画不再读字形轮廓，D-L 滚动 P99 不超过 16.7 毫秒", 6,
      case_scroll_frame_time }
};

const yamd_test_suite yamd_suite_perf = { "perf", k_cases,
                                          (int)(sizeof k_cases / sizeof k_cases[0]) };
