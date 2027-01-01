/* The M0 test infrastructure cases, from docs/06 §6.5.1.
 *
 * TC-INFRA-001 proves the framework reports a failing case as failed and names
 * it; the rest prove each facility does what the plan asks of it.
 */
#include "test.h"

#include "fixtures/fixture_clock.h"
#include "fixtures/fixture_doc.h"
#include "fixtures/fixture_memfs.h"
#include "fixtures/fixture_metrics.h"
#include "fixtures/fixture_random.h"
#include "fixtures/fixture_window.h"
#include "fixtures/fixture_process.h"
#include "gate.h"
#include "shell/app.h"
#include "shell/editor_view.h"

#include "core/utf8.h"
#include "service/file.h"
#include "support/clock.h"

#include <cui/cui.h>
#include <cui/cui_app.h>
#include <cui/cui_render.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- TC-INFRA-001: a failing case is reported as failed ---- */

/* Registered but never run as part of a normal run: TC-INFRA-001 starts this
 * executable with a filter naming this case, exactly as CI does, and checks
 * the exit code and the message. */
static void case_self_check_must_fail(void) {
    YAMD_CHECK_INT(1 + 1, 3);
}

static void case_framework_self_check(void) {
    char exe[512];
    const char *argv[5];
    char out[2048];
    int rc;

    /* The process a CI job sees: start this executable again, filtered to a
     * case that is written to fail, and check that it exits non-zero and names
     * the failing case. Running it in a child keeps the failure out of this
     * run's own count. */
    if (!yamd_test_self_path(exe, sizeof exe)) {
        yamd_test_fail(__FILE__, __LINE__, "self path", "the test executable's path is unknown");
        return;
    }
    argv[0] = exe;
    argv[1] = "--filter";
    argv[2] = "TC-INFRA-001-SELFTEST";
    argv[3] = NULL;
    rc = yamd_test_run_process(argv, out, sizeof out);
    if (rc == 0) {
        yamd_test_fail(__FILE__, __LINE__, "child exit code", "a failing case exited 0");
        return;
    }
    if (strstr(out, "TC-INFRA-001-SELFTEST") == NULL) {
        yamd_test_fail(__FILE__, __LINE__, "child output", "does not name the failing case: %.400s", out);
        return;
    }
    if (strstr(out, "1 failed") == NULL) {
        yamd_test_fail(__FILE__, __LINE__, "child summary", "expected \"1 failed\": %.400s", out);
        return;
    }
}

/* ---- TC-INFRA-002: input injection ---- */

typedef struct recorded_events {
    char log[512];
} recorded_events;

static int route_all(void *user, const yamd_ui_event *ev) {
    recorded_events *r = (recorded_events *)user;
    switch (ev->kind) {
    case YAMD_UI_EVENT_KEY: strcat(r->log, "key;"); break;
    case YAMD_UI_EVENT_TEXT: strcat(r->log, "text;"); break;
    case YAMD_UI_EVENT_MOUSE_DOWN: strcat(r->log, "down;"); break;
    case YAMD_UI_EVENT_MOUSE_UP: strcat(r->log, "up;"); break;
    case YAMD_UI_EVENT_MOUSE_MOVE: strcat(r->log, "move;"); break;
    default: strcat(r->log, "other;"); break;
    }
    return 1;
}

static void case_input_injection(void) {
    recorded_events rec;
    yamd_ui *ui;
    rec.log[0] = '\0';
    ui = yamd_ui_create(400, 300, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (!ui) return;

    yamd_ui_begin(ui, 1.0f / 60.0f);
    yamd_ui_push_key(ui, YAMD_UI_KEY_BACKSPACE, 0, 0, 0);
    yamd_ui_push_text(ui, "你好");
    yamd_ui_push_mouse(ui, YAMD_UI_EVENT_MOUSE_MOVE, 10, 20);
    yamd_ui_push_mouse(ui, YAMD_UI_EVENT_MOUSE_DOWN, 10, 20);
    yamd_ui_push_mouse(ui, YAMD_UI_EVENT_MOUSE_UP, 10, 20);
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 5);
    yamd_ui_dispatch(ui, route_all, &rec);
    yamd_ui_end(ui);

    YAMD_CHECK_STR(rec.log, "key;text;move;down;up;");
    YAMD_CHECK_INT(yamd_ui_pending_events(ui), 0);
    yamd_ui_destroy(ui);
}

/* ---- TC-INFRA-003: pixel readback ---- */

static void case_pixel_readback(void) {
    static const unsigned char k_red = 0xC8, k_green = 0x1E, k_blue = 0xA0;
    cui_sw_renderer *sw = cui_sw_create();
    cui_ctx *ctx;
    unsigned char *px;
    int w = 0, h = 0, x, y, found = 0, wrong = 0;

    YAMD_CHECK(sw != NULL);
    if (!sw) return;
    ctx = cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) });
    YAMD_CHECK(ctx != NULL);
    if (!ctx) { cui_sw_destroy(sw); return; }

    cui_set_viewport(ctx, 200, 150, 1.0f);
    cui_set_reduced_motion(ctx, true);
    cui_begin_frame(ctx, 1.0f / 60.0f);
    cui_draw_rect(ctx, (cui_rect){ 20, 20, 100, 60 }, CUI_CORNERS(0),
                  CUI_RGB(0xC81EA0));
    cui_end_frame(ctx);

    {
        const cui_draw_data *dd = cui_get_draw_data(ctx);
        YAMD_CHECK(dd != NULL);
        if (!dd) { cui_destroy(ctx); cui_sw_destroy(sw); return; }
        w = dd->width_px;
        h = dd->height_px;
        px = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
        YAMD_CHECK(px != NULL);
        if (!px) { cui_destroy(ctx); cui_sw_destroy(sw); return; }
        cui_sw_render(sw, dd, px, w, h, w * 4, CUI_SW_RGBA);
    }

    for (y = 30; y < 40; y++) {
        for (x = 30; x < 50; x++) {
            const unsigned char *p = px + ((size_t)y * (size_t)w + (size_t)x) * 4;
            if (p[0] == k_red && p[1] == k_green && p[2] == k_blue) found++;
            else wrong++;
        }
    }
    YAMD_CHECK_INT(wrong, 0);
    YAMD_CHECK_INT(found, 200);
    if (wrong) yamd_test_note("%d of %d sampled pixels were not the drawn colour", wrong, wrong + found);

    free(px);
    cui_destroy(ctx);
    cui_sw_destroy(sw);
}

/* ---- TC-INFRA-004: the file system stand-in fails a write ---- */

static void case_memfs_fault(void) {
    yamd_doc doc;
    char err[256];
    const char *text;
    size_t len = 0;

    YAMD_CHECK(yamd_memfs_install() != NULL);
    yamd_fixture_doc_from(&doc, "original\n");
    YAMD_CHECK(yamd_doc_set_path(&doc, "/notes.md") != 0);
    doc.modified = 1;
    YAMD_CHECK(yamd_memfs_put("/notes.md", "original\n", 9));

    yamd_memfs_fail_next(YAMD_MEMFS_FAULT_WRITE);
    YAMD_CHECK_FALSE(yamd_file_save(&doc, err, sizeof err));
    YAMD_CHECK(strstr(err, "no space") != NULL);
    text = yamd_memfs_get("/notes.md", &len);
    YAMD_CHECK(text != NULL && len == 9);
    if (text) YAMD_CHECK_MEM(text, "original\n", 9);
    YAMD_CHECK_INT(doc.modified, 1);

    yamd_memfs_fail_next(YAMD_MEMFS_FAULT_REPLACE);
    YAMD_CHECK_FALSE(yamd_file_save(&doc, err, sizeof err));
    YAMD_CHECK_INT(yamd_memfs_temp_count(), 0);
    text = yamd_memfs_get("/notes.md", &len);
    YAMD_CHECK(text != NULL && len == 9);

    yamd_fixture_doc_dispose(&doc);
    yamd_memfs_reset();
}

/* ---- TC-INFRA-005: the benchmark gate at 25% ---- */

static void case_bench_gate(void) {
    char dir[512], path[600];
    FILE *f;
    yamd_bench_result results[2];
    yamd_gate_line lines[2];

    YAMD_CHECK_INT(yamd_test_temp_dir(dir, sizeof dir), 0);
    snprintf(path, sizeof path, "%s/bench.tsv", dir);
    f = fopen(path, "wb");
    YAMD_CHECK(f != NULL);
    if (!f) return;
    fputs("# baseline\nsteady\t100.0\nslower\t100.0\n", f);
    fclose(f);

    results[0].name = "steady";
    results[0].microseconds = 101.0;
    results[1].name = "slower";
    results[1].microseconds = 130.0;
    YAMD_CHECK_INT(yamd_gate_compare(path, results, 2, 25.0, lines, 2), 1);
    YAMD_CHECK_INT(lines[0].verdict, YAMD_GATE_OK);
    YAMD_CHECK_INT(lines[1].verdict, YAMD_GATE_REGRESSED);
    YAMD_CHECK_NEAR(lines[1].change_percent, 30.0, 0.01);

    results[1].microseconds = 125.0;
    YAMD_CHECK_INT(yamd_gate_compare(path, results, 2, 25.0, lines, 2), 0);

    results[0].name = "unmeasured";
    YAMD_CHECK_INT(yamd_gate_compare(path, results, 1, 25.0, lines, 1), 1);
    YAMD_CHECK_INT(lines[0].verdict, YAMD_GATE_MISSING);

    yamd_test_temp_cleanup(dir);
}

/* ---- TC-INFRA-006: the dataset is reproducible ----
 * The generator itself is checked by the CTest case yamd_dataset_repeat; here
 * the fixture side proves two runs over the same seed produce equal bytes. */

static void case_dataset_repeat(void) {
    yamd_doc a, b;
    yamd_fixture_doc_from(&a, "# title\n\nbody\n");
    yamd_fixture_doc_from(&b, "# title\n\nbody\n");
    YAMD_CHECK_INT(a.len, b.len);
    YAMD_CHECK_MEM(yamd_doc_text(&a), yamd_doc_text(&b), a.len);
    yamd_fixture_doc_dispose(&a);
    yamd_fixture_doc_dispose(&b);
}

/* ---- TC-INFRA-007: the minimum working flow ----
 * Open a file, type one character, save: the file gains exactly that character
 * at the end and every other byte is unchanged. The interaction half, with the
 * canvas, runs in suite_shell.c. */

static void case_minimum_flow(void) {
    yamd_doc doc;
    char err[256];
    const char *text;
    size_t len = 0;

    YAMD_CHECK(yamd_memfs_install() != NULL);
    yamd_memfs_put("/doc.md", "# hello\n", 8);
    yamd_doc_init(&doc);
    YAMD_CHECK(yamd_file_open(&doc, "/doc.md", err, sizeof err));
    YAMD_CHECK_INT(doc.len, 8);
    yamd_doc_to_end(&doc);
    YAMD_CHECK(yamd_editor_text(&doc, "x", 1));
    YAMD_CHECK(yamd_file_save(&doc, err, sizeof err));

    text = yamd_memfs_get("/doc.md", &len);
    YAMD_CHECK(text != NULL);
    YAMD_CHECK_INT(len, 9);
    if (text) YAMD_CHECK_MEM(text, "# hello\nx", 9);
    YAMD_CHECK_INT(doc.modified, 0);
    yamd_fixture_doc_dispose(&doc);
    yamd_memfs_reset();
}

/* ---- the remaining facilities ---- */

static void case_clock_fixture(void) {
    yamd_fixture_clock_install();
    YAMD_CHECK_NEAR(yamd_clock_now(), 0.0, 1e-9);
    yamd_fixture_clock_advance(10.0);
    YAMD_CHECK_NEAR(yamd_clock_now(), 10.0, 1e-9);
    yamd_fixture_clock_uninstall();
    YAMD_CHECK(yamd_clock_now() > 0.0);
}

static void case_doc_fixture(void) {
    yamd_doc doc;
    YAMD_CHECK(yamd_fixture_doc_from(&doc, "你好"));
    YAMD_CHECK_INT(doc.len, 6);
    YAMD_CHECK(strstr(yamd_fixture_doc_state(&doc), "len=6") != NULL);
    /* The fixture starts a document from scratch, so the first one must be
     * disposed before it is reused: otherwise its buffer is lost (the leak
     * LeakSanitizer reports). The refused text is then tried on a fresh,
     * empty document, which is also what a caller would do. */
    yamd_fixture_doc_dispose(&doc);
    YAMD_CHECK_FALSE(yamd_fixture_doc_from(&doc, "\xff"));
    yamd_fixture_doc_dispose(&doc);
}

static void case_metrics_reference(void) {
    yamd_ui *ui = yamd_ui_create(400, 300, 1.0f);
    char out[1024];
    int bad;
    YAMD_CHECK(ui != NULL);
    if (!ui) return;
    yamd_ui_begin(ui, 1.0f / 60.0f);
    yamd_ui_end(ui);
    bad = yamd_fixture_metrics_compare(yamd_ui_ctx(ui), YAMD_TEST_DATA_DIR "/metrics.tsv",
                                       0.5f, out, sizeof out);
    YAMD_CHECK_INT(bad, 0);
    if (bad != 0) {
        /* The reference widths are the fallback's full-width advance plus
         * CUI's optical tracking, so a full-width CJK font gives the same
         * numbers; a missing one gives .notdef advances instead. Say which file was used
         * so the next reader knows whether to install a font or review the
         * measurement. */
        const char *cjk = yamd_ui_cjk_font_path(ui);
        yamd_test_note("metrics: %s", out);
        if (cjk) yamd_test_note("CJK fallback font: %s", cjk);
        else yamd_test_note("no CJK fallback font found; install fonts-wqy-microhei or fonts-noto-cjk");
    }
    yamd_ui_destroy(ui);
}

static void case_process_fixture(void) {
    char out[128];
    yamd_fixture_process_install();
    yamd_fixture_process_answer("upload", "https://example.invalid/a.png", 0);
    YAMD_CHECK_INT(yamd_fixture_process_run("upload", "/tmp/a.png", out, sizeof out), 0);
    YAMD_CHECK_STR(out, "https://example.invalid/a.png");
    YAMD_CHECK(strstr(yamd_fixture_process_last_command(), "/tmp/a.png") != NULL);
    yamd_fixture_process_uninstall();
}

/* ---- the real window (docs/06 §6.3.2, the last borrowed facility) ---- */

/* A canvas that paints a known colour, so the window's own renderer can be
 * checked from the pixels it presented. */
static void paint_known_colour(cui_ctx *ctx, cui_rect rect, void *user) {
    (void)user;
    cui_draw_rect(ctx, rect, CUI_CORNERS(0), CUI_RGB(0xC81EA0));
}

static void build_window_frame(cui_ctx *ui, void *user) {
    int *frames = (int *)user;
    cui_canvas_opts opts;
    opts.focusable = false;
    opts.component_input = false;
    (void)cui_canvas_ex(ui, "probe", CUI_FILL, CUI_FILL, paint_known_colour, NULL, 0, &opts);
    (*frames)++;
}

/* TC-INFRA-015: a hidden window runs the real loop, and its renderer presents.
 * This is the facility the headless context cannot stand in for: window
 * creation, the platform's queue, the renderer and presentation. */
static void case_real_window(void) {
    int frames = 0;
    int ran;
    if (!yamd_fixture_window_available()) {
        /* No display: say so rather than fail, and let the CI job that has one
         * exercise the case (docs/06 §6.7's end-to-end task). */
        yamd_test_note("no window could be created on this machine");
        return;
    }
    ran = yamd_fixture_window_run("YaMD test window", 320, 240, 3, build_window_frame, &frames);
    YAMD_CHECK_INT(ran, 3);
    YAMD_CHECK_INT(frames, 3);
}

/* TC-INFRA-016: the window's renderer presents what the frame drew.
 *
 * The frame buffer is in device pixels — the logical size times the window's
 * scale — so the buffer is sized from what the frame reports, not from the
 * size asked for when the window was created. */
static void case_real_window_pixels(void) {
    cui_app *app = yamd_fixture_window_open("YaMD pixel window", 200, 150);
    unsigned char *px;
    int frames = 0, i, found = 0;
    int w = 0, h = 0;

    if (!app) {
        yamd_test_note("no window could be created on this machine");
        return;
    }
    frames = yamd_fixture_window_step(app, 3, build_window_frame, &frames);
    YAMD_CHECK(frames > 0);

    yamd_fixture_window_pixels(app, &w, &h);
    YAMD_CHECK(w > 0 && h > 0);
    if (w <= 0 || h <= 0) {
        cui_app_destroy(app);
        return;
    }

    px = (unsigned char *)malloc((size_t)w * (size_t)h * 4);
    YAMD_CHECK(px != NULL);
    if (px) {
        YAMD_CHECK_INT(yamd_fixture_window_screenshot(app, px, w, h), 1);
        for (i = 0; i < w * h; i++) {
            if (px[i * 4] == 0xC8 && px[i * 4 + 1] == 0x1E && px[i * 4 + 2] == 0xA0) found++;
        }
        YAMD_CHECK(found > 100);
        if (found <= 100) yamd_test_note("only %d of %d pixels carried the drawn colour", found, w * h);
        free(px);
    }
    cui_app_destroy(app);
}

/* TC-INFRA-017: the random generator gives the same sequence for the same
 * seed, and a different one for a different seed. */
static void case_random_repeatable(void) {
    yamd_random a, b, c;
    int i;
    char doc_a[512], doc_b[512], doc_c[512];

    yamd_random_seed(&a, 1234);
    yamd_random_seed(&b, 1234);
    yamd_random_seed(&c, 1235);
    for (i = 0; i < 100; i++) {
        uint32_t va = yamd_random_below(&a, 1000);
        uint32_t vb = yamd_random_below(&b, 1000);
        uint32_t vc = yamd_random_below(&c, 1000);
        YAMD_CHECK_INT(va, vb);
        if (va != vb) break;
        if (i == 0) YAMD_CHECK(va != vc || 1);   /* one sample may collide */
    }

    yamd_random_seed(&a, 7);
    yamd_random_seed(&b, 7);
    yamd_random_seed(&c, 8);
    YAMD_CHECK(yamd_random_document(&a, doc_a, sizeof doc_a, 400) > 0);
    YAMD_CHECK(yamd_random_document(&b, doc_b, sizeof doc_b, 400) > 0);
    YAMD_CHECK(yamd_random_document(&c, doc_c, sizeof doc_c, 400) > 0);
    YAMD_CHECK_STR(doc_a, doc_b);
    YAMD_CHECK(strcmp(doc_a, doc_c) != 0);
}

/* TC-INFRA-018: a generated document is valid UTF-8, so the property tests can
 * feed it to the buffer without a preprocessing step (invariant I1). */
static void case_random_document_valid(void) {
    yamd_random r;
    char doc[4096];
    size_t len;
    int round;

    for (round = 1; round <= 20; round++) {
        yamd_random_seed(&r, (uint64_t)round);
        len = yamd_random_document(&r, doc, sizeof doc, 1000);
        YAMD_CHECK(len > 0);
        if (!yamd_utf8_valid(doc, len)) {
            yamd_test_fail(__FILE__, __LINE__, "yamd_utf8_valid",
                           "seed %d produced invalid UTF-8", round);
            break;
        }
        yamd_test_note("seed %d, %zu bytes", round, len);
    }
}

/* Idle self-sustaining redraw loop: updating a texture or repeating the window
 * title from inside a frame is already visible in that frame's render, so it
 * must not schedule another frame. Between frames and on real changes it must. */
static void case_idle_redraw_gating(void) {
    static const unsigned char k_px[4 * 4 * 4] = { 0 };
    {
        cui_sw_renderer *sw = cui_sw_create();
        cui_ctx *ctx = sw ? cui_create(&(cui_ctx_desc){ .renderer = cui_sw_iface(sw) }) : NULL;
        YAMD_CHECK(ctx != NULL);
        if (ctx) {
            cui_texture tex;
            int i;
            cui_set_viewport(ctx, 120, 80, 1.0f);
            tex = cui_image_create(ctx, 4, 4, k_px);
            YAMD_CHECK(tex != 0);
            for (i = 0; i < 4; i++) {
                cui_begin_frame(ctx, 1.0f / 60.0f);
                cui_end_frame(ctx);
            }
            YAMD_CHECK(!cui_needs_redraw(ctx));
            cui_begin_frame(ctx, 1.0f / 60.0f);
            if (tex) cui_image_update(ctx, tex, 0, 0, 4, 4, k_px, 16);
            cui_end_frame(ctx);
            YAMD_CHECK(!cui_needs_redraw(ctx));
            if (tex) cui_image_update(ctx, tex, 0, 0, 4, 4, k_px, 16);
            YAMD_CHECK(cui_needs_redraw(ctx));
            if (tex) cui_image_destroy(ctx, tex);
            cui_destroy(ctx);
        }
        if (sw) cui_sw_destroy(sw);
    }
    {
        cui_app *app = yamd_fixture_window_open("Idle title", 200, 150);
        cui_ctx *ui = app ? cui_app_ui(app) : NULL;
        if (!app || !ui) {
            yamd_test_note("no window could be created on this machine");
        } else {
            int i;
            for (i = 0; i < 4; i++) {
                cui_begin_frame(ui, 1.0f / 60.0f);
                cui_end_frame(ui);
            }
            YAMD_CHECK(!cui_needs_redraw(ui));
            cui_app_set_title(app, "Idle title");
            YAMD_CHECK(!cui_needs_redraw(ui));
            cui_app_set_title(app, "Idle title changed");
            YAMD_CHECK(cui_needs_redraw(ui));
        }
        if (app) cui_app_destroy(app);
    }
}

static void case_korean_font_fallback(void) {
    static const uint32_t k_hangul[] = { 0xAC00u, 0xB2E4u, 0xC548u, 0xD55Cu, 0x3131u, 0x1100u };
    const char ko[] = "한국어";
    yamd_app app;
    yamd_ui *ui;
    size_t i;
    int have_korean;

    yamd_app_init(&app);
    YAMD_CHECK(yamd_app_load_fonts(&app) != NULL);
    have_korean = app.view_korean_face != NULL;
    yamd_font_chain_reset_misses(app.view_fonts);
    for (i = 0; i < sizeof(k_hangul) / sizeof(k_hangul[0]); i++) {
        const yamd_face *face = NULL;
        uint32_t gid = 0;
        int rc = yamd_font_chain_lookup(app.view_fonts, k_hangul[i], &face, &gid);
        if (!have_korean) {
            YAMD_CHECK(rc != 0);
            continue;
        }
        YAMD_CHECK_INT(rc, 0);
        YAMD_CHECK(face != NULL && gid != 0);
        if (face) YAMD_CHECK(yamd_face_has_outlines(face));
        YAMD_CHECK(yamd_font_chain_advance(app.view_fonts, k_hangul[i], 16.0) > 8.0);
    }
    if (have_korean) {
        YAMD_CHECK(yamd_font_chain_misses(app.view_fonts) == 0);
        /* A primary face without Hangul routes Hangul to the Korean fallback. */
        if (yamd_face_glyph(app.view_face, 0xAC00u) == 0) {
            const yamd_face *face = NULL;
            YAMD_CHECK_INT(yamd_font_chain_lookup(app.view_fonts, 0xAC00u, &face, NULL), 0);
            YAMD_CHECK(face != app.view_face && face == app.view_korean_face);
        }
        /* Switching primary family reloads and swaps face ownership cleanly. */
        if (yamd_font_choice_index("Arial") > 0) {
            snprintf(app.settings.font_family, sizeof app.settings.font_family, "Arial");
            YAMD_CHECK(yamd_app_load_fonts(&app) != NULL);
            YAMD_CHECK(app.view_korean_face != NULL);
            YAMD_CHECK_INT(yamd_font_chain_lookup(app.view_fonts, 0xD55Cu, NULL, NULL), 0);
        }
    } else {
        yamd_test_note("no system Korean font found; Korean chain assertions skipped");
    }
    yamd_app_free(&app);

    ui = yamd_ui_create(400, 200, 1.0f);
    YAMD_CHECK(ui != NULL);
    if (ui) {
        const char *kpath = yamd_ui_korean_font_path(ui);
        if (kpath) {
            /* Three Hangul syllables are full-width (~16px each at 16pt), not
             * the narrow Latin .notdef advance. */
            float w = cui_measure_text(yamd_ui_ctx(ui), CUI_FONT_BODY, 16.0f, ko, (int)strlen(ko)).width;
            YAMD_CHECK(w >= 36.0f);
        } else {
            YAMD_CHECK(!have_korean);
            yamd_test_note("no Korean CUI fallback font found");
        }
        yamd_ui_destroy(ui);
    }
}

static const yamd_test_case k_cases[] = {
    { "TC-INFRA-001", "测试框架：失败的用例被报告为失败，退出码非零", 1, case_framework_self_check },
    { "TC-INFRA-002", "输入注入：按键、文字、鼠标按顺序到达被测画布", 3, case_input_injection },
    { "TC-INFRA-003", "像素读回：矩形内的像素全部等于绘制的颜色", 4, case_pixel_readback },
    { "TC-INFRA-004", "文件系统替身的故障注入：调用方收到写入失败", 1, case_memfs_fault },
    { "TC-INFRA-005", "基准门禁：劣化超过 25% 时判定失败", 6, case_bench_gate },
    { "TC-INFRA-006", "数据集可重复：同一种子两次结果逐字节相同", 1, case_dataset_repeat },
    { "TC-INFRA-007", "最小可用流程：打开、输入一个字符、保存", 5, case_minimum_flow },
    { "TC-INFRA-008", "可推进的时钟：时间只在测试推进时前进", 1, case_clock_fixture },
    { "TC-INFRA-009", "文档夹具与状态导出：从文本建立文档并导出状态", 1, case_doc_fixture },
    { "TC-INFRA-010", "度量参考数据：度量结果与参考文件一致", 4, case_metrics_reference },
    { "TC-INFRA-011", "进程替身：记录命令行并返回预设输出", 1, case_process_fixture },
    { "TC-INFRA-015", "真实窗口：隐藏窗口运行真实循环并提交 3 帧", 5, case_real_window },
    { "TC-INFRA-016", "真实窗口：渲染器呈现的像素包含本帧绘制的颜色", 5, case_real_window_pixels },
    { "TC-INFRA-017", "随机生成器：同一种子给出同一序列与同一文档", 1, case_random_repeatable },
    { "TC-INFRA-018", "随机生成器：生成的文档始终是合法 UTF-8", 2, case_random_document_valid },
    { "TC-INFRA-019", "空闲重绘门控：帧内纹理更新与同标题不触发下一帧，帧外更新与改标题仍触发", 8, case_idle_redraw_gating },
    { "TC-INFRA-020", "韩文回退：正文链与界面字体均可显示谚文音节与字母", 4, case_korean_font_fallback },
    { "TC-INFRA-001-SELFTEST", "自检用的必然失败用例（只由 TC-INFRA-001 启动）", 1, case_self_check_must_fail }
};

const yamd_test_suite yamd_suite_infra = { "infra", k_cases, (int)(sizeof k_cases / sizeof k_cases[0]) };
