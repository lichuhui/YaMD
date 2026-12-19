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
#include "core/md.h"
#include "core/font_chain.h"
#include "core/font_file.h"
#include "core/theme.h"
#include "service/export_docx.h"
#include "service/export_epub.h"
#include "service/export_odt.h"
#include "service/export_rtf.h"
#include "service/image.h"
#include "service/image_export.h"
#include "service/io.h"
#include "service/pdf.h"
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

/* Opening is a one-shot event, so its measurement is not a distribution: the
 * machine can add time to a run but not take it away, and the number that
 * describes the code is the best of a few. docs/05 NFR-PERF-006/007 are the
 * thresholds those minima are held to; the medians are printed beside them so
 * the noise is visible rather than hidden. Five runs, because the minimum of
 * three still moved by 12% between runs of the same binary on this machine and
 * the minimum of five does not. */
#define OPEN_RUNS 5
#define OPEN_BUDGET_DM_FIRST_MS 100.0
#define OPEN_BUDGET_DM_READY_MS 300.0
#define OPEN_BUDGET_DL_FIRST_MS 300.0
#define OPEN_BUDGET_DL_READY_MS 1500.0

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

/* Shared CI runners are virtual machines with noisy neighbours: a single
 * scheduling pause can push one frame past 16.7 ms even though P99 passes.
 * YAMD_TEST_TIMING=0 withholds the clock verdicts (like a sanitizer build
 * does) while every structural assertion and the printed timings stay. It is
 * set only for the macOS build-matrix job; local runs and the other two
 * platforms still hold the NFR thresholds. */
#if PERF_TIMED
static int perf_timing_enabled(void) {
    const char *v = getenv("YAMD_TEST_TIMING");
    return !(v && strcmp(v, "0") == 0);
}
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
    /* yamd_face_load_memory copies the bytes; the built font buffer is ours. */
    free(bytes);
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
    /* The window opens on the rendered view already; saying so outright keeps
     * this case independent of which mode the next milestone makes the default. */
    YAMD_CHECK_INT(app.shell.render, 1);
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
        /* The wheel toward the reader (a negative delta) reads forward, which
         * is the direction a frame-timing case wants: new blocks to lay out. */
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
    if (perf_timing_enabled()) {
        YAMD_CHECK(p99 <= PERF_BUDGET_MS);
        /* NFR-PERF-017 asks for a dropped-frame rate of at most 0.1%: in 120
         * frames that is zero, and one frame over budget is already 0.83%. */
        YAMD_CHECK_INT(dropped, 0);
    } else {
        yamd_test_note("shared-runner timing: the frame times above are measured, not judged");
    }
#else
    yamd_test_note("sanitizer build: the frame times above are measured, not judged");
#endif

    /* Printed only when the case is red, and the first line is the one that
     * explains the commonest way this case fails: the wheel moved the document
     * by some other amount than three lines. */
    yamd_test_note("scroll %.1f -> %.1f points, one line is %.1f, reading=%d", before, after,
                   app.shell.view.layout.font_size * app.shell.view.layout.line_height,
                   app.shell.render);
    yamd_test_note("D-L 1080x720: blocks=%d laid=%d visited=%d median=%.2f ms p99=%.2f ms "
                   "max=%.2f ms mean=%.2f ms dropped=%d fonts=%s",
                   blocks, laid, yamd_doc_view_visited(&app.shell.view), median, p99, samples[PERF_FRAMES - 1],
                   sum / (double)PERF_FRAMES, dropped, app.view_fonts ? "system" : "none");

    yamd_app_free(&app);
    yamd_ui_destroy(ui);
    yamd_test_temp_cleanup(dir);
}

/* ---- TC-LAY-014: opening a document ------------------------------------- */

/* The mechanism, without a clock: a deferred parse is the same tree as an eager
 * one once the inlines have been asked for, and until then the blocks really do
 * have no children - which is the whole reason the open got cheaper. Comparing
 * dumps rather than pixels means the check covers every block type the text
 * has, not just the ones this window happened to paint. */
static void check_deferred_inlines(void) {
    static const char k_text[] =
        "# Title *one*\n\n"
        "A paragraph with `code`, **strong**, a [link](https://example.com) and an "
        "emoji :smile:.\n\n"
        "- first item\n- second *item*\n\n"
        "1. one\n2. two\n\n"
        "| a | b |\n|---|--:|\n| 1 | 2 |\n\n"
        "> quoted *text*\n\n"
        "> [!note]\n> An admonition body.\n\n"
        "Text with a footnote reference[^n].\n\n"
        "[^n]: The note itself.\n\n"
        "```c\nint main(void) { return 0; }\n```\n";
    yamd_md_options eager_options, deferred_options;
    yamd_md_document *eager, *deferred;
    yamd_md_node *root;
    yamd_md_buf dump_eager, dump_deferred;

    yamd_md_options_typora(&eager_options);
    deferred_options = eager_options;
    deferred_options.defer_inlines = 1;
    eager = yamd_md_parse(k_text, sizeof k_text - 1, &eager_options);
    deferred = yamd_md_parse(k_text, sizeof k_text - 1, &deferred_options);
    YAMD_CHECK(eager != NULL);
    YAMD_CHECK(deferred != NULL);
    if (!eager || !deferred) {
        yamd_md_free(eager);
        yamd_md_free(deferred);
        return;
    }

    /* An eager parse has nothing left to do; a deferred one has. */
    YAMD_CHECK_INT(yamd_md_inlines_pending(yamd_md_root_const(eager)), 0);
    YAMD_CHECK_INT(yamd_md_inlines_pending(yamd_md_root_const(deferred)), 1);
    /* And the deferred paragraph really is childless: this is the thing that
     * makes the open cheaper, so it is asserted rather than assumed. */
    {
        const yamd_md_node *block = yamd_md_root_const(deferred)->first_child;
        int with_children = 0;
        for (; block; block = block->next) {
            if (block->first_child && block->type != YAMD_MD_LIST &&
                block->type != YAMD_MD_TABLE && block->type != YAMD_MD_BLOCK_QUOTE)
                with_children++;
        }
        YAMD_CHECK_INT(with_children, 0);
    }

    root = yamd_md_root(deferred);
    YAMD_CHECK_INT(yamd_md_ensure_inlines(deferred, root), 0);
    YAMD_CHECK_INT(yamd_md_inlines_pending(yamd_md_root_const(deferred)), 0);

    yamd_md_buf_init(&dump_eager);
    yamd_md_buf_init(&dump_deferred);
    yamd_md_dump(eager, &dump_eager);
    yamd_md_dump(deferred, &dump_deferred);
    YAMD_CHECK_INT((int)dump_deferred.len, (int)dump_eager.len);
    YAMD_CHECK(dump_deferred.data && dump_eager.data &&
               memcmp(dump_deferred.data, dump_eager.data, dump_eager.len) == 0);

    /* Asking twice is not a second set of children. */
    YAMD_CHECK_INT(yamd_md_ensure_inlines(deferred, root), 0);
    yamd_md_buf_free(&dump_deferred);
    yamd_md_buf_init(&dump_deferred);
    yamd_md_dump(deferred, &dump_deferred);
    YAMD_CHECK_INT((int)dump_deferred.len, (int)dump_eager.len);
    YAMD_CHECK(dump_deferred.data && dump_eager.data &&
               memcmp(dump_deferred.data, dump_eager.data, dump_eager.len) == 0);

    /* Asking for one block parses that block and not the document - and then
     * asking for the rest parses the rest without giving the first block a
     * second set of children. The second half is the one that matters: an
     * `ensure` that re-parsed what it was given would still pass the first. */
    {
        yamd_md_document *one = yamd_md_parse(k_text, sizeof k_text - 1, &deferred_options);
        YAMD_CHECK(one != NULL);
        if (one) {
            yamd_md_node *first = yamd_md_root(one)->first_child;
            YAMD_CHECK(first != NULL);
            if (first) {
                YAMD_CHECK_INT(yamd_md_ensure_inlines(one, first), 0);
                YAMD_CHECK_INT((int)first->inlines_pending, 0);
                YAMD_CHECK_INT(yamd_md_inlines_pending(yamd_md_root_const(one)), 1);
                YAMD_CHECK_INT(yamd_md_ensure_inlines(one, yamd_md_root(one)), 0);
                YAMD_CHECK_INT(yamd_md_inlines_pending(yamd_md_root_const(one)), 0);
                yamd_md_buf_free(&dump_deferred);
                yamd_md_buf_init(&dump_deferred);
                yamd_md_dump(one, &dump_deferred);
                YAMD_CHECK_INT((int)dump_deferred.len, (int)dump_eager.len);
                YAMD_CHECK(dump_deferred.data && dump_eager.data &&
                           memcmp(dump_deferred.data, dump_eager.data, dump_eager.len) == 0);
            }
            yamd_md_free(one);
        }
    }

    yamd_md_buf_free(&dump_deferred);
    yamd_md_buf_free(&dump_eager);
    yamd_md_free(deferred);
    yamd_md_free(eager);
}

/* The middle of a handful of samples: with three, the second smallest. */
static double pick_median(const double *values, int n) {
    double copy[OPEN_RUNS];
    int i, j;
    for (i = 0; i < n; i++) copy[i] = values[i];
    for (i = 1; i < n; i++) {
        double v = copy[i];
        for (j = i; j > 0 && copy[j - 1] > v; j--) copy[j] = copy[j - 1];
        copy[j] = v;
    }
    return copy[n / 2];
}

/* One document, opened OPEN_RUNS times from cold: the frame that opens it and
 * the most expensive thing a reader can then ask for. */
static int measure_open(const char *path, double *first_best, double *ready_best,
                        double *first_median, double *ready_median, int *blocks_out,
                        int *painted_out) {
    double first[OPEN_RUNS], ready[OPEN_RUNS];
    int run, i;

    for (run = 0; run < OPEN_RUNS; run++) {
        yamd_app app;
        yamd_ui *ui;
        double open_ms, first_ms, ready_ms;

        yamd_app_init(&app);
        {
            double t0 = yamd_clock_system();
            if (!yamd_app_start(&app, path)) {
                yamd_app_free(&app);
                return 0;
            }
            open_ms = (yamd_clock_system() - t0) * 1000.0;
        }
        /* The view the window opens on: no mode command, so what is measured is
         * what a reader gets on open. */
        ui = yamd_ui_create(1080, 720, 1.0f);
        if (!ui) {
            yamd_app_free(&app);
            return 0;
        }
        {
            double t0 = yamd_clock_system();
            yamd_ui_begin(ui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, ui);
            yamd_ui_end(ui);
            first_ms = open_ms + (yamd_clock_system() - t0) * 1000.0;
        }
        /* The reader jumps to the end: with block-lazy layout there is no later
         * moment when "the whole document is ready", and this is the worst
         * thing that can be asked of what is left after the first screen. Two
         * jumps, because the first one measures a new screen and makes the
         * document taller (the same reason TC-VIEW-001 jumps twice). */
        {
            double t0 = yamd_clock_system();
            (void)yamd_doc_view_scroll_to(&app.shell.view, 1e12);
            yamd_ui_begin(ui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, ui);
            yamd_ui_end(ui);
            (void)yamd_doc_view_scroll_to(&app.shell.view, 1e12);
            yamd_ui_begin(ui, 1.0f / 60.0f);
            (void)yamd_app_frame(&app, ui);
            yamd_ui_end(ui);
            ready_ms = first_ms + (yamd_clock_system() - t0) * 1000.0;
        }
        if (run == 0) {
            *blocks_out = yamd_doc_view_block_count(&app.shell.view);
            *painted_out = painted_pixels(&app.shell.view, YAMD_THEME_LIGHT);
        }
        first[run] = first_ms;
        ready[run] = ready_ms;
        yamd_app_free(&app);
        yamd_ui_destroy(ui);
    }

    *first_best = first[0];
    *ready_best = ready[0];
    for (i = 1; i < OPEN_RUNS; i++) {
        if (first[i] < *first_best) *first_best = first[i];
        if (ready[i] < *ready_best) *ready_best = ready[i];
    }
    *first_median = pick_median(first, OPEN_RUNS);
    *ready_median = pick_median(ready, OPEN_RUNS);
    {
        int r;
        yamd_test_note("runs (first):");
        for (r = 0; r < OPEN_RUNS; r++) yamd_test_note("  %.1f ms (ready %.1f ms)", first[r], ready[r]);
    }
    return 1;
}

/* Generates a dataset document and measures opening it. */
static void check_open(const char *kind, double first_budget, double ready_budget) {
    char dir[512], path[600];
    const char *argv[8];
    double first_best = 0.0, ready_best = 0.0, first_median = 0.0, ready_median = 0.0;
    int blocks = 0, painted = 0, rc;

    if (yamd_test_temp_dir(dir, sizeof dir) != 0) {
        yamd_test_fail(__FILE__, __LINE__, "yamd_test_temp_dir", "no temporary directory");
        return;
    }
    snprintf(path, sizeof path, "%s/%s.md", dir, kind);
    argv[0] = YAMD_DATASET_PATH;
    argv[1] = "--kind";
    argv[2] = kind;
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

    YAMD_CHECK(measure_open(path, &first_best, &ready_best, &first_median, &ready_median, &blocks,
                            &painted));
    /* The document really was opened and painted: a frame that drew nothing
     * would be fast, and a document that failed to parse would be faster. */
    YAMD_CHECK(blocks > (kind[2] == 'L' ? 50000 : 5000));
    YAMD_CHECK(painted > 1000);

#if PERF_TIMED
    if (perf_timing_enabled()) {
        YAMD_CHECK(first_best <= first_budget);
        YAMD_CHECK(ready_best <= ready_budget);
    } else {
        yamd_test_note("shared-runner timing: the open times above are measured, not judged");
    }
#else
    yamd_test_note("sanitizer build: the open times above are measured, not judged");
#endif
    yamd_test_note("%s: first frame best=%.1f ms median=%.1f ms (budget %.0f); "
                   "ready best=%.1f ms median=%.1f ms (budget %.0f); blocks=%d",
                   kind, first_best, first_median, first_budget, ready_best, ready_median,
                   ready_budget, blocks);
    yamd_test_temp_cleanup(dir);
}

/* TC-LAY-014. The clock half opens both documents docs/05 names - D-M and D-L -
 * and holds the best of OPEN_RUNS to NFR-PERF-006/007. The other half asks the
 * question a clock cannot: is the deferred parse the same tree? */
static void case_open_performance(void) {
    check_deferred_inlines();
    check_open("D-M", OPEN_BUDGET_DM_FIRST_MS, OPEN_BUDGET_DM_READY_MS);
    check_open("D-L", OPEN_BUDGET_DL_FIRST_MS, OPEN_BUDGET_DL_READY_MS);
}

/* Both halves run under one id: they ask one question - "does a scrolling
 * frame fit in a frame?" - and the cache is half of the answer. A separate id
 * would have to be invented for a mechanism, and the plan has no id for it. */
static void case_scroll_frame_time(void) {
    check_glyph_cache();
    check_frame_time();
}


/* ---- TC-IO-014: export time (docs/05 §5.3.7 NFR-PERF-037..041) ----------
 *
 * The same datasets the open/scroll cases use: D-M (1 MB) and D-L (10 MB),
 * seed 1. Each row runs the public export entry point and the same atomic
 * write the Export command uses (`yamd_export_write_file`), and keeps the
 * median of three runs. The option set is the one a fresh Export dialog has:
 * light theme, no outline/embed/theme CSS, PDF A4/57pt margins/bookmarks,
 * image 640px/16pt/quality 90 PNG and JPEG, strict off. System font when the
 * app finds one; an empty image cache rooted at the dataset folder.
 *
 * PNG and JPEG render the NFR-PERF-039 bounded range (a screen-sized
 * selection/visible range at source bytes [262089, 264192), line-expanded)
 * instead of the whole document: a single 640px-wide image of a 1MB or 10MB
 * document is taller than the 16384px image cap. The range is earlier than
 * D-M's end, so both datasets share those bytes; the two image outputs must
 * hash equal, which proves the range path renders only its slice. The other
 * six formats export the whole document.
 *
 * Timing verdicts are withheld under sanitizers and YAMD_TEST_TIMING=0, as
 * for TC-LAY-013/014; every structural check still runs.
 */
#define IO_PERF_RUNS 3
#define IO_PERF_RANGE_START 262089u
#define IO_PERF_RANGE_END 264192u

static unsigned long long io_perf_hash(const unsigned char *data, size_t len) {
    unsigned long long h = 1469598103934665603ull;
    size_t i;
    for (i = 0; i < len; i++) {
        h ^= (unsigned long long)data[i];
        h *= 1099511628211ull;
    }
    return h;
}

static int io_perf_signature_ok(int format, const unsigned char *data, size_t len,
                                size_t input_len) {
    static const unsigned char k_png[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (!data || len == 0) return 0;
    if (format == 2) {
        if (len <= 10000 || memcmp(data, k_png, 8) != 0) return 0;
        return 1;
    }
    if (format == 3) {
        if (len <= 10000 || data[0] != 0xFF || data[1] != 0xD8 || data[2] != 0xFF) return 0;
        return 1;
    }
    if (len <= input_len / 4) return 0;
    if (format == 0) return len >= 15 && memcmp(data, "<!DOCTYPE html>", 15) == 0;
    if (format == 1) return len >= 8 && memcmp(data, "%PDF-1.7", 8) == 0;
    if (format == 4 || format == 5 || format == 7)
        return len >= 4 && data[0] == 'P' && data[1] == 'K' && data[2] == 3 && data[3] == 4;
    if (format == 6) return len >= 6 && memcmp(data, "{\\rtf1", 6) == 0;
    return 0;
}

static int io_perf_once(int format, const char *text, size_t len, yamd_font_chain *fonts,
                        yamd_image_cache *images, const char *dir, size_t range_start,
                        size_t range_end, double *ms, unsigned long long *hash_out,
                        size_t *out_len, char *err, size_t err_cap) {
    static const char *const k_ext[] = {"html", "pdf", "png", "jpg",
                                        "docx", "odt", "rtf", "epub"};
    char path[1200];
    unsigned char *out = NULL;
    size_t out_len_local = 0;
    int ok = 0;
    double t0, t2;

    err[0] = '\0';
    *hash_out = 0;
    *out_len = 0;
    snprintf(path, sizeof path, "%s/export.%s", dir, k_ext[format]);
    t0 = yamd_clock_system();
    if (format == 0) {
        yamd_html_export_options ho;
        char *html = NULL;
        yamd_html_export_options_init(&ho);
        ho.title = "Document";
        ok = yamd_export_html(text, len, &ho, &html, &out_len_local, err, err_cap);
        out = (unsigned char *)html;
    } else if (format == 1) {
        yamd_pdf_options po;
        yamd_pdf_options_init(&po);
        po.title = "Document";
        ok = yamd_export_pdf(text, len, &po, fonts, images, NULL, NULL, &out, &out_len_local,
                             err, err_cap);
    } else if (format == 2 || format == 3) {
        yamd_image_export_options io;
        yamd_image_export_options_init(&io);
        io.format = format == 2 ? YAMD_IMAGE_FORMAT_PNG : YAMD_IMAGE_FORMAT_JPEG;
        io.range_start = range_start;
        io.range_end = range_end;
        ok = yamd_export_image(text, len, &io, fonts, images, NULL, NULL, &out, &out_len_local,
                               err, err_cap);
    } else if (format == 4 || format == 5) {
        if (format == 4)
            ok = yamd_export_docx(text, len, 0, &out, &out_len_local, err, err_cap);
        else
            ok = yamd_export_odt(text, len, 0, &out, &out_len_local, err, err_cap);
    } else if (format == 6) {
        char *rtf = NULL;
        ok = yamd_export_rtf(text, len, 0, &rtf, &out_len_local, err, err_cap);
        out = (unsigned char *)rtf;
    } else if (format == 7) {
        ok = yamd_export_epub(text, len, 0, &out, &out_len_local, err, err_cap);
    }
    if (!ok) {
        free(out);
        return 0;
    }
    if (!yamd_export_write_file((const char *)out, out_len_local, path, NULL, NULL, err,
                                err_cap)) {
        free(out);
        return 0;
    }
    t2 = yamd_clock_system();
    *ms = (t2 - t0) * 1000.0;
    *out_len = out_len_local;
    if (format == 2 || format == 3) *hash_out = io_perf_hash(out, out_len_local);
    if (!io_perf_signature_ok(format, out, out_len_local, len)) {
        snprintf(err, err_cap, "unexpected output shape (%lu bytes)", (unsigned long)out_len_local);
        free(out);
        return 0;
    }
    free(out);
    return 1;
}

/* With the clock verdict withheld (sanitizers or YAMD_TEST_TIMING=0) one
 * export per format already proves the output shape and the D-M/D-L image
 * range hash equality; repeating the 10 MB work three times would only make
 * the structural run slower. */
static int io_perf_run_count(void) {
#if PERF_TIMED
    if (perf_timing_enabled()) return IO_PERF_RUNS;
#endif
    return 1;
}

static int io_perf_measure(int format, const char *name, const char *text, size_t len,
                           yamd_font_chain *fonts, yamd_image_cache *images, const char *dir,
                           size_t range_start, size_t range_end, double *median_ms,
                           unsigned long long *hash_out, size_t *len_out) {
    double samples[IO_PERF_RUNS];
    char err[256];
    int r, runs = io_perf_run_count();
    *hash_out = 0;
    *len_out = 0;
    for (r = 0; r < runs; r++) {
        unsigned long long hash = 0;
        size_t out_len = 0;
        if (!io_perf_once(format, text, len, fonts, images, dir, range_start, range_end,
                          &samples[r], &hash, &out_len, err, sizeof err)) {
            yamd_test_note("%s export failed: %s", name, err[0] ? err : "unknown error");
            return 0;
        }
        if (r > 0 && (format == 2 || format == 3) &&
            (hash != *hash_out || out_len != *len_out)) {
            yamd_test_note("%s output is not deterministic across runs", name);
            return 0;
        }
        *hash_out = hash;
        *len_out = out_len;
    }
    *median_ms = pick_median(samples, runs);
    return 1;
}

static void check_export_dataset(const char *kind, yamd_font_chain *fonts,
                                 unsigned long long image_hash[2], size_t image_len[2],
                                 int *image_seen) {
    static const struct {
        int format;
        const char *name;
    } k_formats[] = {
        {0, "HTML"}, {1, "PDF"}, {2, "PNG"}, {3, "JPEG"},
        {4, "DOCX"}, {5, "ODT"}, {6, "RTF"}, {7, "ePub"},
    };
    const double k_dm_budget[] = {200.0, 1000.0, 500.0, 500.0, 500.0, 500.0, 500.0, 700.0};
    const double k_dl_budget[] = {2000.0, 10000.0, 500.0, 500.0, 5000.0, 5000.0, 5000.0, 7000.0};
    char dir[512], path[600], *text = NULL;
    size_t len = 0, i;
    FILE *f;
    long n;
    const char *argv[8];
    int rc;
    yamd_image_cache *images = NULL;

    if (yamd_test_temp_dir(dir, sizeof dir) != 0) {
        yamd_test_fail(__FILE__, __LINE__, "yamd_test_temp_dir", "no temporary directory");
        return;
    }
    snprintf(path, sizeof path, "%s/%s.md", dir, kind);
    argv[0] = YAMD_DATASET_PATH;
    argv[1] = "--kind";
    argv[2] = kind;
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
    f = fopen(path, "rb");
    if (!f) {
        yamd_test_fail(__FILE__, __LINE__, "fopen", "cannot read generated dataset");
        yamd_test_temp_cleanup(dir);
        return;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) <= 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        yamd_test_fail(__FILE__, __LINE__, "dataset size", "cannot size generated dataset");
        yamd_test_temp_cleanup(dir);
        return;
    }
    text = (char *)malloc((size_t)n + 1);
    if (!text || fread(text, 1, (size_t)n, f) != (size_t)n) {
        free(text);
        fclose(f);
        yamd_test_fail(__FILE__, __LINE__, "dataset read", "cannot read generated dataset");
        yamd_test_temp_cleanup(dir);
        return;
    }
    fclose(f);
    text[n] = '\0';
    len = (size_t)n;

    if (!fonts) yamd_test_note("no system font: %s export timings have no glyphs", kind);
    images = yamd_image_cache_new();
    if (images) yamd_image_cache_set_base_dir(images, dir);

    for (i = 0; i < sizeof k_formats / sizeof k_formats[0]; i++) {
        int fmt = k_formats[i].format;
        int is_image = fmt == 2 || fmt == 3;
        double median = 0.0, budget = kind[2] == 'L' ? k_dl_budget[i] : k_dm_budget[i];
        unsigned long long hash = 0;
        size_t out_len = 0;
        int ok;
        ok = io_perf_measure(fmt, k_formats[i].name, text, len, fonts, images, dir,
                             is_image ? IO_PERF_RANGE_START : 0,
                             is_image ? IO_PERF_RANGE_END : 0, &median, &hash, &out_len);
        YAMD_CHECK(ok);
        if (!ok) continue;
        if (is_image) {
            if (*image_seen) {
                YAMD_CHECK_INT((long long)hash, (long long)image_hash[fmt - 2]);
                YAMD_CHECK_INT((long long)out_len, (long long)image_len[fmt - 2]);
            } else {
                image_hash[fmt - 2] = hash;
                image_len[fmt - 2] = out_len;
            }
        }
        yamd_test_note("%s %s: median %.1f ms (budget %.0f), out=%lu bytes%s", kind,
                       k_formats[i].name, median, budget, (unsigned long)out_len,
                       is_image ? " [range]" : "");
#if PERF_TIMED
        if (perf_timing_enabled()) {
            YAMD_CHECK(median <= budget);
        } else {
            yamd_test_note("shared-runner timing: the export times above are measured, not judged");
        }
#else
        yamd_test_note("sanitizer build: the export times above are measured, not judged");
        (void)budget;
#endif
    }
    if (kind[2] == 'M') *image_seen = 1;
    yamd_image_cache_free(images);
    free(text);
    yamd_test_temp_cleanup(dir);
}

static void case_export_performance(void) {
    yamd_app font_app;
    yamd_font_chain *fonts = NULL;
    unsigned long long image_hash[2] = {0, 0};
    size_t image_len[2] = {0, 0};
    int image_seen = 0;

    yamd_app_init(&font_app);
    font_app.settings_path[0] = '\0';
    (void)yamd_app_start(&font_app, NULL);
    fonts = font_app.view_fonts;
    check_export_dataset("D-M", fonts, image_hash, image_len, &image_seen);
    check_export_dataset("D-L", fonts, image_hash, image_len, &image_seen);
    yamd_app_free(&font_app);
}

static const yamd_test_case k_cases[] = {
    { "TC-LAY-013", "滚动帧时间：同一偏移重画不再读字形轮廓，D-L 滚动 P99 不超过 16.7 毫秒", 6,
      case_scroll_frame_time },
    { "TC-LAY-014", "打开性能：D-M 首屏 100 毫秒、D-L 首屏 300 毫秒，全文就绪 1.5 秒", 6,
      case_open_performance },
    { "TC-IO-014", "导出耗时：D-M 与 D-L 的 HTML/PDF/图片范围/DOCX/ODT/RTF/ePub 达到 NFR-PERF-037 至 041", 6,
      case_export_performance }
};

const yamd_test_suite yamd_suite_perf = { "perf", k_cases,
                                          (int)(sizeof k_cases / sizeof k_cases[0]) };
